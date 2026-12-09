// Kerosene - Kerosene-run missions: the Mission Selector's Start Mission, with objectives, a timer, a way to pass
// and a way to fail.
//
// GTA VI 1.0.2.1 has no mission, checkpoint or script-flow native, so a plugin can't start one of the game's own
// story missions (docs/KNOWN-LIMITS.md): a plugin thread belongs to the script program it was ticked inside, and a
// mission is a program of its own, with no native that launches one. What a plugin can do is run a mission itself,
// and this file does: a spot and a kind from missions.txt become a playable mission, built only from calls already
// checked in game (the Ped Spawner's creation, bodyguards' combat tasks, the menu's blips, its landing, the wallet).
//
// Kind (missions.txt's kind column, case ignored; anything else is Eliminate):
//   Eliminate  put down the targets around the spot
//   Rampage    put down more of them, against a clock
//   Survive    hold the spot while they come in waves
//   Delivery   take a car from the spot to the drop 350 m away
//   Hit        put down one hard target
//
// A short 'time' on the mission is the clock it starts with (Rampage and Eliminate), so a mission's own row sets its
// length. Failing: you go down, you leave the area, or the clock runs out. Passing: the objective is met. Both are
// said on screen, the run's own peds are taken out of the world, and a passed mission is marked done in missions.ini.
//
// Everything that waits (model loads, ped creation) runs on the worker fiber through jobs::post; the run is read and
// driven from the UI fiber's tick, and its targets arrive through one list under a lock, so neither fiber touches the
// other's half-written state.
#include "kerosene.h"

#include <mutex>

namespace missionrun {
namespace {

enum class Kind { Eliminate, Rampage, Survive, Delivery, Hit };
enum class Stage { Idle, Running, Passed, Failed };

struct Run {
    Stage stage = Stage::Idle;
    Kind kind = Kind::Eliminate;
    std::string id, name, place, vehicle;
    Vector3 at{};
    double ends = 0;       // a timed objective's deadline
    double nextWave = 0;   // Survive: when the next pair arrives
    bool armed = false;    // you've reached the spot: until then the run can't be failed, and its clock hasn't started
    int goal = 3;          // targets to put down (counted), or the clock in seconds
    double length = 600;   // the clock, in seconds, from the mission's own time column
    int cash = 2000;
    std::string why;       // the fail line
} g_run;

std::vector<Ped> g_made;        // the peds this run put in the world (UI fiber)
std::vector<Vehicle> g_cars;    // and its vehicles (Delivery's getaway car)
std::vector<Ped> g_pending;     // handed over by the spawn jobs (worker fiber)
std::vector<Vehicle> g_pendingCars;
std::mutex g_lock;
int g_spawned = 0, g_alive = 0;
Vector3 g_drop{};
int g_blip = 0, g_dropBlip = 0;
double g_nextCount = 0;
constexpr float kLeaveM = 400.f;   // further than this from the spot and the mission is over
constexpr float kDropM = 9.f;      // Delivery: close enough to the drop
constexpr float kSpotM = 45.f;     // Survive: close enough to still be holding the spot

// The opposition: the ped the lab's own `bg enemy` uses, which is proven to spawn and fight.
const char* const kEnemyModel = "a_m_y_aa_touristglam_casual_heavy_mid_00";

Kind kindOf(const std::string& s) {
    const std::string k = util::lower(util::trim(s));
    if (k == "rampage") return Kind::Rampage;
    if (k == "survive" || k == "stakeout" || k == "hold") return Kind::Survive;
    if (k == "delivery" || k == "getaway" || k == "race") return Kind::Delivery;
    if (k == "hit") return Kind::Hit;
    return Kind::Eliminate;
}

std::string clockText(double secs) {
    const int s = std::max(0, int(secs));
    return util::fmt("%d:%02d", s / 60, s % 60);
}

void dropBlips() {
    if (g_blip) engine::blips::remove(g_blip);
    if (g_dropBlip) engine::blips::remove(g_dropBlip);
    g_blip = g_dropBlip = 0;
}

// Everything this run made goes away, the way the vehicle spawner's Despawn Previous does it. A car's rider is one of
// the run's own targets: it goes with the car, so nobody is left sitting in a deleted seat.
void clearWorld() {
    for (Vehicle& v : g_cars) {
        if (!game::exists(v)) continue;
        for (int seat = -1; seat < 3; ++seat) {
            Ped occ = VEHICLE::GET_PED_IN_VEHICLE_SEAT(v, seat);
            if (!occ.valid() || !game::exists(occ) || PED::IS_PED_A_PLAYER(occ)) continue;
            for (Ped& p : g_made)
                if (p == occ) {
                    game::deleteEntity(occ);
                    break;
                }
        }
        game::deleteEntity(v);
    }
    g_cars.clear();
    for (Ped& p : g_made)
        if (game::exists(p)) game::deleteEntity(p);
    g_made.clear();
    {
        std::lock_guard<std::mutex> lock(g_lock);
        g_pending.clear();
        g_pendingCars.clear();
    }
    dropBlips();
    g_spawned = g_alive = 0;
}

void finish(Stage stage, const std::string& why) {
    if (g_run.stage != Stage::Running) return;
    g_run.stage = stage;
    g_run.why = why;
    clearWorld();
    if (stage == Stage::Passed) {
        util::notify("%s complete", g_run.name.c_str());
        if (g_run.cash > 0) {
            const wallet::Result r = wallet::add(g_run.cash);
            if (r == wallet::Result::Ok) util::notify("Paid $%d", g_run.cash);
            else util::log("missionrun: the $%d reward: %s", g_run.cash, wallet::text(r));
        }
        if (!g_run.id.empty()) missions::markDone(g_run.id, true);
        util::log("missionrun: %s passed (%s)", g_run.name.c_str(), why.c_str());
    } else {
        util::notify("%s failed: %s", g_run.name.c_str(), why.c_str());
        util::log("missionrun: %s failed (%s)", g_run.name.c_str(), why.c_str());
    }
}

// Delivery's car, made on the worker fiber at the spot: the Vehicle Spawner's creation, on the ground.
void spawnGetaway(const std::string& model, Vector3 at) {
    const uint64_t key = util::modelKey(model);
    if (!key) {
        util::notify("%s: no model key", model.c_str());
        return;
    }
    const std::string name = models::prettyName(model);
    const std::string label = "Mission: " + name;
    if (!jobs::post(label.c_str(), [key, name, at] {
            if (!game::loadModel(key, 5000)) return util::notify("Mission: %s didn't load", name.c_str());
            Vector3 p = at;
            float ground = 0.f;
            if (game::groundZ(p, &ground)) p.z = ground + 0.2f;
            else p.z = at.z + 0.5f;
            Vehicle v;
            const bool ok = game::createVehicle(key, p, 0.f, &v);
            game::releaseModel(key);
            if (!ok) return util::notify("Mission: couldn't make the %s", name.c_str());
            std::lock_guard<std::mutex> lock(g_lock);
            g_pendingCars.push_back(v);
        }))
        util::notify("Mission: too much waiting on the game to make the car");
}

// The opposition arrives on the worker fiber: the creation waits for the game, the UI fiber keeps drawing.
void spawnEnemies(int n, bool tough) {
    const uint64_t key = util::modelKey(kEnemyModel);
    if (!key) return util::notify("Mission: the enemy model has no key");
    if (n <= 0) return;
    const Vector3 at = g_run.at;
    const int set = g_run.kind == Kind::Hit ? 2 : 1;
    if (!jobs::post("Mission", [n, tough, key, at, set] {
            if (!game::loadModel(key, 5000)) return util::notify("Mission: the enemy model didn't load");
            const Ped me = game::me();
            std::vector<Ped> made;
            for (int i = 0; i < n; ++i) {
                // A ring 22 m out, each one on the ground, facing the spot.
                const float ang = float(i) * 6.28318f / float(std::max(1, n)) + float(rand() % 100) * 0.04f;
                Vector3 p = game::vec(at.x + std::sin(ang) * 22.f, at.y + std::cos(ang) * 22.f, at.z + 1.5f);
                float ground = 0.f;
                if (game::groundZ(p, &ground)) p.z = ground + 0.1f;
                Ped e;
                if (!game::createPed(key, p, ang + 3.14159f, &e)) continue;
                ENTITY::SET_ENTITY_AS_MISSION_ENTITY(e, TRUE, TRUE);  // as the lab's own enemy spawn does
                engine::entity::keep(toHandle(e));
                if (tough) engine::entity::setHealth(toHandle(e), 400);
                engine::ped::giveWeaponSet(toHandle(e), set);
                engine::ped::setAim(toHandle(e), tough ? 70 : 45, tough ? 90 : 60);
                if (game::exists(me)) engine::ped::fight(toHandle(e), toHandle(me));
                made.push_back(e);
            }
            game::releaseModel(key);
            std::lock_guard<std::mutex> lock(g_lock);
            for (const Ped& p : made) g_pending.push_back(p);
            if (made.empty()) util::notify("Mission: the game created no one");
        }))
        util::notify("Mission: too much waiting on the game to spawn the opposition");
}

}  // namespace

bool active() { return g_run.stage == Stage::Running; }
std::string status() {
    if (g_run.stage == Stage::Idle) return std::string();
    if (g_run.stage == Stage::Running) return g_run.name;
    return g_run.name + (g_run.stage == Stage::Passed ? " (complete)" : " (failed)");
}

// Start a mission at a spot. Called from the Mission page's Start Mission row (UI fiber); the spawning it needs is
// posted to the worker fiber, and the run is live as soon as this returns.
void start(const std::string& id, const std::string& name, const std::string& place, Vector3 at,
           const std::string& kind, const std::string& vehicle, int minutes) {
    if (g_run.stage == Stage::Running) finish(Stage::Failed, "another mission started");
    clearWorld();  // belt and braces: a finished run has already cleaned up
    g_run = Run{};
    g_run.stage = Stage::Running;
    g_run.id = id;
    g_run.name = name;
    g_run.place = place;
    g_run.at = at;
    g_run.vehicle = vehicle;
    g_run.kind = kindOf(kind);
    const double now = util::now();
    const int clock = std::max(2, std::min(30, minutes));  // the mission's own time, in minutes
    switch (g_run.kind) {
    case Kind::Rampage:
        g_run.goal = 8;
        g_run.cash = 6000;
        g_run.ends = now + clock * 60.0;
        spawnEnemies(8, false);
        util::notify("%s: put down 8 in %s", name.c_str(), clockText(g_run.ends - now).c_str());
        break;
    case Kind::Survive:
        g_run.goal = clock * 30;  // the clock, in seconds: hold out that long
        g_run.cash = 5000;
        g_run.ends = now + g_run.goal;
        g_run.nextWave = now + 20.0;
        spawnEnemies(2, false);
        util::notify("%s: hold out for %s", name.c_str(), clockText(g_run.ends - now).c_str());
        break;
    case Kind::Delivery:
        g_run.goal = 1;
        g_run.cash = 4000;
        g_run.ends = now + clock * 60.0;
        {
            // A drop 350 m out, on the ground when there is any: the same ground probe every spawn uses.
            const float ang = float(rand() % 628) * 0.01f;
            Vector3 d = game::vec(at.x + std::sin(ang) * 350.f, at.y + std::cos(ang) * 350.f, at.z);
            float ground = 0.f;
            if (game::groundZ(d, &ground)) d.z = ground;
            g_drop = d;
            g_dropBlip = engine::blips::addAt(toVec3(d), util::joaat("blip_style_objective"));
            if (g_dropBlip) engine::blips::setIcon(g_dropBlip, util::joaat("blip_objective"));
        }
        spawnEnemies(2, false);
        if (!vehicle.empty() && vehicle != "-") spawnGetaway(vehicle, at);  // the mission's own car, waiting at the spot
        util::notify("%s: get to the drop, %s on the clock", name.c_str(), clockText(g_run.ends - now).c_str());
        break;
    case Kind::Hit:
        g_run.goal = 1;
        g_run.cash = 8000;
        g_run.ends = now + clock * 60.0;
        spawnEnemies(1, true);
        util::notify("%s: one target, and he shoots back", name.c_str());
        break;
    case Kind::Eliminate:
    default:
        g_run.goal = 3;
        g_run.cash = 3000;
        g_run.ends = now + clock * 60.0;
        spawnEnemies(3, false);
        util::notify("%s: clear them out", name.c_str());
        break;
    }
    g_blip = engine::blips::addAt(toVec3(at), util::joaat("blip_style_mission"));
    if (g_blip) engine::blips::setIcon(g_blip, util::joaat("blip_objective"));
    g_nextCount = now;
    util::log("missionrun: %s at %s (%.1f, %.1f, %.1f), kind %d, clock %s", name.c_str(), place.c_str(), at.x, at.y, at.z,
              int(g_run.kind), clockText(g_run.ends - now).c_str());
}

void stop() {
    if (g_run.stage == Stage::Running) {
        g_run.stage = Stage::Idle;
        clearWorld();
        util::notify("%s abandoned", g_run.name.c_str());
        util::log("missionrun: %s abandoned", g_run.name.c_str());
    }
    g_run = Run{};
}

// UI fiber, every frame. Also called when the menu is open: a mission runs while you play, not while you browse.
void tick(double now) {
    if (g_run.stage != Stage::Running) return;
    {
        std::lock_guard<std::mutex> lock(g_lock);
        for (const Ped& p : g_pending) {
            g_made.push_back(p);
            ++g_spawned;
        }
        for (const Vehicle& v : g_pendingCars) g_cars.push_back(v);
        g_pending.clear();
        g_pendingCars.clear();
    }
    const Ped me = game::me();
    const bool alive = game::exists(me);
    if (!alive) return;  // loading, or between characters: neither pass nor fail

    if (now >= g_nextCount) {  // a few times a second is plenty for counting
        g_nextCount = now + 0.25;
        int up = 0;
        for (const Ped& p : g_made)
            if (game::exists(p) && !engine::entity::isDead(toHandle(p))) ++up;
        g_alive = up;
    }

    if (ENTITY::IS_ENTITY_DEAD(me)) return finish(Stage::Failed, "you went down");
    const Vector3 where = game::coords(game::mover());
    // The landing is a job: Start Mission returns long before it finishes, and the player is still where they were.
    // Until they've reached the spot the run is not armed: nothing fails, and the clock has not started.
    if (!g_run.armed) {
        if (game::dist(where, g_run.at) > kLeaveM) {
            if (game::dist(game::coords(me), g_run.at) > 40.f) return;  // still on the way
            g_run.armed = true;
        } else {
            g_run.armed = true;
        }
        const double travel = now - (g_run.ends - double(g_run.goal < 100 ? g_run.goal : 0) * 0.0);
        (void)travel;
        if (g_run.armed) {  // the clock starts on arrival, not on the press
            const double length = g_run.kind == Kind::Survive ? double(g_run.goal) : g_run.length;
            g_run.ends = now + length;
            g_run.nextWave = now + 20.0;
            if (g_run.kind == Kind::Survive) g_run.goal = int(length);
            util::log("missionrun: armed at the spot, %s on the clock", clockText(length).c_str());
        }
    }
    if (!g_run.armed) return;
    if (g_run.kind != Kind::Delivery && game::dist(where, g_run.at) > kLeaveM)
        return finish(Stage::Failed, "you left the area");

    switch (g_run.kind) {
    case Kind::Survive:
        if (now >= g_run.nextWave) {  // two more every 20 s, up to a point
            g_run.nextWave = now + 20.0;
            if (g_alive < 6) spawnEnemies(2, false);
        }
        if (game::dist(where, g_run.at) > kSpotM) return finish(Stage::Failed, "you let go of the spot");
        if (now >= g_run.ends) return finish(Stage::Passed, "you held out");
        break;
    case Kind::Delivery:
        if (game::dist(where, g_drop) <= kDropM) return finish(Stage::Passed, "you made the drop");
        if (now >= g_run.ends) return finish(Stage::Failed, "out of time");
        break;
    case Kind::Hit:
    case Kind::Rampage:
    case Kind::Eliminate:
    default:
        if (g_spawned > 0 && g_alive == 0) return finish(Stage::Passed, "the targets are down");
        if (now >= g_run.ends) return finish(Stage::Failed, "out of time");
        break;
    }
}

// UI fiber: the mission's own line under the selector's HUD line.
void draw() {
    if (g_run.stage != Stage::Running || ui::hidden() || !game::exists(game::me())) return;
    std::string objective;
    switch (g_run.kind) {
    case Kind::Survive:
        objective = util::fmt("Hold out  %s   %d left", clockText(std::max(0.0, g_run.ends - util::now())), g_alive);
        break;
    case Kind::Delivery: {
        const float d = game::dist(game::coords(game::mover()), g_drop);
        const std::string away = d < 1000.f ? util::fmt("%.0f m", d) : util::fmt("%.1f km", d / 1000.f);
        objective = util::fmt("Reach the drop  %s  %s", away.c_str(), clockText(std::max(0.0, g_run.ends - util::now())).c_str());
        break;
    }
    default:
        objective = util::fmt("%d of %d down   %s", std::max(0, g_spawned - g_alive), g_run.goal,
                              clockText(std::max(0.0, g_run.ends - util::now())).c_str());
        break;
    }
    const std::string line = g_run.name + "   " + objective;
    const float size = 0.0165f;
    const float w = std::min(0.66f, float(util::utf8Len(line)) * size * 0.56f / ui::winAspect() + ui::PX(26));
    const float x = 0.5f - w * 0.5f, y = 0.020f + ui::PY(34), h = ui::PY(30);
    ui::rect(x, y, w, h, 0x0A0713E0u);
    ui::rect(x, y, ui::PX(3), h, ui::accent2());
    ui::text(line, x + ui::PX(12), y + h * 0.5f, size, 0xFFFFFFFFu, 0);
}

}  // namespace missionrun
