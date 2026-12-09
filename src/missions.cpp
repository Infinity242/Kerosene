// Kerosene - Mission Selector: the mission list, each mission's spot on the map, and the scene it needs.
//
// GTA VI 1.0.2.1 has no mission, checkpoint or script-flow native (docs/KNOWN-LIMITS.md), so a plugin can't start one
// of the game's own story missions or skip one of its checkpoints. What this page does instead is list them, take you
// to one, dress the world for it, and play a Kerosene mission of its own at that spot, on calls already proven in game:
//   * the list (Kerosene\missions.txt): by chapter, searchable, nearest first, favourites, recent and what's still
//     to do. tools\extract_missions.py rebuilds it from your own game files;
//   * Start Mission: Kerosene runs the mission itself (missionrun.cpp: its targets, a clock, a pass and a fail);
//   * Jump to Start: the mission's spot through the menu's landing (teleport.cpp), so you arrive on the ground (or
//     the water) and never under it;
//   * a marker for it on the game's own map (engine::blips: the calls behind Visuals > Game Minimap Blips);
//   * the scene: the mission's time of day and weather (weather.cpp), its weapon set (the game's own loadouts) and
//     its vehicle, made clear of you on the ground (game.cpp's creation, the Vehicle Spawner's path);
//   * a HUD line with the mission and how far it is, and a word when you arrive;
//   * the spot a community-placed map gets wrong: Set Spot From Here, saved to missions_fixes.txt (the way
//     Locations > Fix Last Location works), and Done / Favourite, saved to missions.ini.
//
// Data (all in Kerosene\, all plain text):
//   missions.txt        id|chapter|kind|name|x|y|z|time|weather|vehicle|weapons|flags|note
//                       x y z 0 0 0 (or the flag noposition): that mission has no spot yet
//                       time HH:MM, weather a weather type (weather.cpp), vehicle a model name from vehicles.txt,
//                       weapons one of the game's sets (Basic / Gunslinger / Heavy / Stealth, or 0-3)
//   missions_fixes.txt  id|x|y|z: exact spots saved in game
//   missions.ini        favourites, what's done, the last mission, the HUD switches
#include "kerosene.h"

#include <cstdlib>
#include <map>

namespace missions {
namespace {

// How close counts as "you're here", and how many missions Recent keeps.
constexpr float kArriveM = 25.f;
constexpr int kRecentMax = 15;

struct Mission {
    std::string id, chapter, kind, name, time, weather, vehicle, flags, note, key;  // key: lower-case, for search
    float x = 0, y = 0, z = 0;   // as in missions.txt
    bool hasPos = false;         // a spot in the file, or a fix saved in game
    bool fixed = false;          // exact spot, from missions_fixes.txt
    float fx = 0, fy = 0, fz = 0;
    int weapons = -1;            // the game's weapon set, or -1
};

std::vector<Mission> g_ms;
std::vector<std::string> g_chapters;
std::map<std::string, bool> g_fav, g_done;  // by mission id
std::vector<std::string> g_recent;          // mission ids, newest first
std::string g_lastId;                       // the current mission last time, from missions.ini
struct Switches { bool hud = true, marker = true; } S;

int g_current = -1;   // the mission the HUD and the map marker show
int g_sel = -1;       // the mission open on the Mission page

enum class Mode { All, Search, Chapter, Nearest, Recent, Favourite, Todo };
Mode g_mode = Mode::All;
std::string g_chapter, g_query;

int g_root = -1, g_list = -1, g_mission = -1, g_chapters = -1;

int g_blip = 0, g_blipFor = -1;  // the marker, and the mission it was made for
int g_arrivedAt = -1;            // the mission you've been told you're at (out of kArriveM it resets)
double g_nextBlip = 0;           // a failed blip is retried every few seconds

std::wstring listPath() { return util::dataDir() + L"missions.txt"; }
std::wstring fixesPath() { return util::dataDir() + L"missions_fixes.txt"; }
std::wstring iniPath() { return util::dataDir() + L"missions.ini"; }

bool isNone(const std::string& s) { return s.empty() || s == "-"; }

void addUnique(std::vector<std::string>& v, const std::string& s) {
    if (s.empty()) return;
    if (std::find(v.begin(), v.end(), s) == v.end()) v.push_back(s);
}

int find(const std::string& id) {
    for (size_t i = 0; i < g_ms.size(); ++i)
        if (g_ms[i].id == id) return int(i);
    return -1;
}

bool favourite(const Mission& m) {
    auto it = g_fav.find(m.id);
    return it != g_fav.end() && it->second;
}
bool completed(const Mission& m) {
    auto it = g_done.find(m.id);
    return it != g_done.end() && it->second;
}

// "Basic", "Gunslinger", "Heavy", "Stealth" (or 0-3); -1 for none or unknown.
int weaponSet(const std::string& s) {
    if (isNone(s)) return -1;
    for (int i = 0; i < game::kWeaponSetCount; ++i)
        if (util::lower(s) == util::lower(game::kWeaponSetNames[i])) return i;
    if (s.find_first_not_of("0123456789") == std::string::npos) {
        const int n = atoi(s.c_str());
        return n >= 0 && n < game::kWeaponSetCount ? n : -1;
    }
    return -1;
}

bool parseTime(const std::string& s, int* hour, int* minute) {
    if (isNone(s)) return false;
    int h = 0, m = 0;
    if (sscanf(s.c_str(), "%d:%d", &h, &m) < 1 || h < 0 || h > 23) return false;
    *hour = h;
    *minute = std::max(0, std::min(59, m));
    return true;
}

// ---- files -------------------------------------------------------------------------------------
void saveIni() {
    util::Ini ini;
    ini.seti("hud", S.hud ? 1 : 0);
    ini.seti("marker", S.marker ? 1 : 0);
    std::string recent;
    for (size_t i = 0; i < g_recent.size(); ++i) recent += (i ? "," : "") + g_recent[i];
    ini.set("recent", recent);
    ini.set("last", g_current >= 0 ? g_ms[size_t(g_current)].id : std::string());
    for (const auto& kv : g_fav)
        if (kv.second) ini.set("fav." + kv.first, "1");
    for (const auto& kv : g_done)
        if (kv.second) ini.set("done." + kv.first, "1");
    if (!ini.save(iniPath(), "# Kerosene mission selector: favourites, what's done, the last mission, the HUD switches\n"))
        util::log("missions: couldn't save missions.ini");
}

void loadIni() {
    util::Ini ini;
    g_fav.clear();
    g_done.clear();
    g_recent.clear();
    if (!ini.load(iniPath())) return;
    S.hud = ini.geti("hud", S.hud ? 1 : 0) != 0;
    S.marker = ini.geti("marker", S.marker ? 1 : 0) != 0;
    g_lastId = util::trim(ini.get("last"));
    for (const std::string& id : util::split(ini.get("recent"), ','))
        if (!util::trim(id).empty() && g_recent.size() < size_t(kRecentMax)) g_recent.push_back(util::trim(id));
    for (const auto& kv : ini.kv) {  // the Ini keeps every key: the per-mission flags are read from it directly
        if (kv.first.rfind("fav.", 0) == 0 && kv.second != "0" && !kv.second.empty()) g_fav[kv.first.substr(4)] = true;
        else if (kv.first.rfind("done.", 0) == 0 && kv.second != "0" && !kv.second.empty()) g_done[kv.first.substr(5)] = true;
    }
}

void saveFixes() {
    std::string out = "# Kerosene: exact mission spots you saved with Mission Selector > Set Spot From Here (id|x|y|z)\n";
    for (const Mission& m : g_ms)
        if (m.fixed) out += util::fmt("%s|%.2f|%.2f|%.2f\n", m.id.c_str(), m.fx, m.fy, m.fz);
    if (!util::writeFile(fixesPath(), out)) util::notify("Couldn't save missions_fixes.txt");
}

// ---- what a mission means to the menu -----------------------------------------------------------
Vector3 spot(const Mission& m) {
    if (m.fixed) return game::vec(m.fx, m.fy, m.fz);
    return game::vec(m.x, m.y, m.z);
}

std::string distanceText(const Mission& m) {
    if (!m.hasPos || !game::exists(game::mover())) return std::string();
    const float d = game::dist(game::coords(game::mover()), spot(m));
    return d < 1000.f ? util::fmt("%.0f m", d) : util::fmt("%.1f km", d / 1000.f);
}

std::string describe(const Mission& m) {
    std::string s = m.chapter + "  |  " + m.kind;
    if (!m.note.empty()) s += "  |  " + m.note;
    if (m.fixed) s += "  |  Exact spot checked in game.";
    else if (m.hasPos) s += "  |  Approximate map position: go there and use Set Spot From Here to nail it.";
    else s += "  |  No spot yet: stand where the mission starts and use Set Spot From Here.";
    if (!isNone(m.time)) s += "  Time " + m.time + ".";
    if (!isNone(m.weather)) s += "  Weather " + m.weather + ".";
    if (!isNone(m.vehicle)) s += "  Vehicle " + models::prettyName(m.vehicle) + ".";
    if (m.weapons >= 0) s += std::string("  Weapons: the game's ") + game::kWeaponSetNames[m.weapons] + " loadout.";
    return s;
}

// ---- the marker ---------------------------------------------------------------------------------
void dropBlip() {
    if (g_blip) engine::blips::remove(g_blip);
    g_blip = 0;
    g_blipFor = -1;
}

bool setMarker(int i) {
    dropBlip();
    if (i < 0 || i >= int(g_ms.size())) return false;
    const Mission& m = g_ms[size_t(i)];
    if (!m.hasPos) {
        util::notify("%s has no spot yet", m.name.c_str());
        return false;
    }
    if (!engine::blips::available()) {
        util::notify("This game build has no map blips for a plugin");
        return false;
    }
    const Vector3 at = spot(m);
    g_blip = engine::blips::addAt(engine::Vec3{at.x, at.y, at.z}, util::joaat("blip_style_mission"));
    if (!g_blip) {
        util::log("missions: the game made no blip for %s", m.name.c_str());
        util::notify("The game made no blip");
        return false;
    }
    engine::blips::setIcon(g_blip, util::joaat("blip_objective"));
    g_blipFor = i;
    return true;
}

// ---- the mission's scene ------------------------------------------------------------------------
void spawnMissionVehicle(const std::string& model) {
    const uint64_t key = util::modelKey(model);
    if (!key) {
        util::notify("%s: no model key", model.c_str());
        return;
    }
    const std::string name = models::prettyName(model);
    const std::string label = "Spawning " + name;
    if (!jobs::post(label.c_str(), [key, name]() {
            if (!game::loadModel(key, 5000)) {
                util::notify("%s didn't load", name.c_str());
                return;
            }
            const Ped me = game::me();
            if (!game::exists(me)) {
                game::releaseModel(key);
                return;
            }
            // Clear of you and on the ground, the way the Vehicle Spawner does it.
            Vector3 at = game::offset(me, 0.f, 6.f, 0.f);
            float ground = 0.f;
            if (game::groundZ(at, &ground)) at.z = ground + 0.2f;
            else at.z = game::coords(me).z + 0.5f;
            Vehicle v;
            const bool ok = game::createVehicle(key, at, game::heading(me), &v);
            game::releaseModel(key);
            util::notify(ok ? "%s spawned" : "Couldn't spawn %s", name.c_str());
        }))
        return;
}

void setScene(int i) {
    if (i < 0 || i >= int(g_ms.size())) return;
    const Mission& m = g_ms[size_t(i)];
    std::string did;
    int hour = -1, minute = 0;
    if (parseTime(m.time, &hour, &minute)) {
        CLOCK::SET_CLOCK_TIME(hour, minute, 0, FALSE);
        did += util::fmt("%s%02d:%02d", did.empty() ? "" : ", ", hour, minute);
    }
    if (!isNone(m.weather) && weather::applyName(m.weather))
        did += (did.empty() ? "" : ", ") + m.weather;
    if (!isNone(m.vehicle)) {
        spawnMissionVehicle(m.vehicle);
        did += (did.empty() ? "" : ", ") + models::prettyName(m.vehicle);
    }
    if (m.weapons >= 0 && game::exists(game::me())) {
        game::giveWeaponSet(game::me(), m.weapons);
        did += (did.empty() ? "" : ", ") + std::string(game::kWeaponSetNames[m.weapons]);
    }
    if (did.empty()) util::notify("%s has no scene to set", m.name.c_str());
    else util::notify("%s: %s", m.name.c_str(), did.c_str());
    util::log("missions: scene for %s: %s", m.name.c_str(), did.empty() ? "nothing listed" : did.c_str());
}

// ---- current, recent, jump ----------------------------------------------------------------------
void addRecent(const std::string& id) {
    g_recent.erase(std::remove(g_recent.begin(), g_recent.end(), id), g_recent.end());
    g_recent.insert(g_recent.begin(), id);
    if (g_recent.size() > size_t(kRecentMax)) g_recent.resize(size_t(kRecentMax));
}

void setCurrent(int i) {
    if (i < 0 || i >= int(g_ms.size())) return;
    g_current = i;
    g_arrivedAt = -1;
    addRecent(g_ms[size_t(i)].id);
    if (S.marker) setMarker(i);
    saveIni();
}

void clearCurrent() {
    g_current = -1;
    g_arrivedAt = -1;
    dropBlip();
    saveIni();
}

bool jumpTo(int i) {
    if (i < 0 || i >= int(g_ms.size())) return false;
    const Mission& m = g_ms[size_t(i)];
    if (!m.hasPos) {
        util::notify("%s has no spot yet: stand where it starts and use Set Spot From Here", m.name.c_str());
        return false;
    }
    const Vector3 at = spot(m);
    teleport::Request r;
    r.to = at;
    // A saved spot, or a height from the file: that exact place. Otherwise: the ground under it.
    r.mode = (m.fixed || at.z > 1.f) ? teleport::Mode::Exact : teleport::Mode::Ground;
    r.label = m.name;
    if (!teleport::go(r)) return false;
    setCurrent(i);
    return true;
}

// Where you stand becomes the mission's spot, saved as that exact place (height included).
void setSpotHere(int i) {
    if (i < 0 || i >= int(g_ms.size())) return;
    Mission& m = g_ms[size_t(i)];
    const Entity e = game::mover();
    if (!game::exists(e)) return util::notify("No player to read a spot from");
    const Vector3 here = game::coords(e);
    const float off = m.hasPos ? game::dist(here, spot(m)) : 0.f;
    m.fixed = true;
    m.fx = here.x;
    m.fy = here.y;
    m.fz = here.z;
    m.hasPos = true;
    g_arrivedAt = -1;
    saveFixes();
    if (off > 0.f) util::notify("%s: spot saved (%.0f m from the map position)", m.name.c_str(), off);
    else util::notify("%s: spot saved", m.name.c_str());
    ui::refresh();
}

void clearSpot(int i) {
    if (i < 0 || i >= int(g_ms.size())) return;
    Mission& m = g_ms[size_t(i)];
    if (!m.fixed) return util::notify("%s has no saved spot", m.name.c_str());
    m.fixed = false;
    m.hasPos = (std::fabs(m.x) > 0.5f || std::fabs(m.y) > 0.5f);
    saveFixes();
    util::notify("%s: back to its map position", m.name.c_str());
    ui::refresh();
}

// ---- the list -----------------------------------------------------------------------------------
std::vector<int> selection() {
    std::vector<int> idx;
    const std::string q = util::lower(g_query);
    switch (g_mode) {
    case Mode::Chapter:
        for (size_t i = 0; i < g_ms.size(); ++i)
            if (g_ms[i].chapter == g_chapter) idx.push_back(int(i));
        break;
    case Mode::Search:
        for (size_t i = 0; i < g_ms.size(); ++i)
            if (q.empty() || g_ms[i].key.find(q) != std::string::npos) idx.push_back(int(i));
        break;
    case Mode::Favourite:
        for (size_t i = 0; i < g_ms.size(); ++i)
            if (favourite(g_ms[i])) idx.push_back(int(i));
        break;
    case Mode::Todo:
        for (size_t i = 0; i < g_ms.size(); ++i)
            if (!completed(g_ms[i])) idx.push_back(int(i));
        break;
    case Mode::Recent:
        for (const std::string& id : g_recent) {
            const int i = find(id);
            if (i >= 0) idx.push_back(i);
        }
        break;
    case Mode::Nearest: {
        if (!game::exists(game::mover())) {  // no player yet (loading): every mission, nothing to sort by
            for (size_t i = 0; i < g_ms.size(); ++i) idx.push_back(int(i));
            break;
        }
        const Vector3 p = game::coords(game::mover());
        std::vector<std::pair<float, int>> byDist;
        for (size_t i = 0; i < g_ms.size(); ++i)
            if (g_ms[i].hasPos) byDist.push_back({game::dist(p, spot(g_ms[i])), int(i)});
        std::sort(byDist.begin(), byDist.end());
        for (size_t k = 0; k < byDist.size() && k < 40; ++k) idx.push_back(byDist[k].second);
        break;
    }
    case Mode::All:
    default:
        for (size_t i = 0; i < g_ms.size(); ++i) idx.push_back(int(i));
        break;
    }
    if (g_mode == Mode::All || g_mode == Mode::Chapter || g_mode == Mode::Search || g_mode == Mode::Favourite ||
        g_mode == Mode::Todo)
        std::sort(idx.begin(), idx.end(), [](int a, int b) { return util::lower(g_ms[size_t(a)].name) < util::lower(g_ms[size_t(b)].name); });
    return idx;
}

int countIf(bool doneList) {
    int n = 0;
    for (const Mission& m : g_ms) n += (doneList ? completed(m) : favourite(m)) ? 1 : 0;
    return n;
}

void rebuildList(ui::Menu& m) {
    switch (g_mode) {
    case Mode::Search: m.title = "Search Missions"; break;
    case Mode::Chapter: m.title = g_chapter; break;
    case Mode::Nearest: m.title = "Nearest Missions"; break;
    case Mode::Recent: m.title = "Recent Missions"; break;
    case Mode::Favourite: m.title = "Favourite Missions"; break;
    case Mode::Todo: m.title = "Not Done Yet"; break;
    default: m.title = "All Missions"; break;
    }
    if (g_mode == Mode::Search)
        m.action("Search...", "Type part of a name, a chapter, a kind or a note.", [] {
            ui::textInput("Search missions (name, chapter or kind):", g_query, [](const std::string& s) {
                g_query = util::trim(s);
                g_mode = Mode::Search;
                ui::refresh();
            });
        }).val([] { return g_query.empty() ? std::string("(type)") : "\"" + g_query + "\""; });
    const std::vector<int> idx = selection();
    if (idx.empty()) {
        m.info(g_mode == Mode::Search ? "No matches" : "Nothing here",
               g_mode == Mode::Search ? "Nothing in missions.txt matches that."
                                      : "Add missions to missions.txt (or rebuild it with tools\\extract_missions.py).");
        return;
    }
    for (int i : idx) {
        if (m.items.size() >= 400) break;  // a very long list stays quick to draw: the rest is one filter away
        const Mission& ms = g_ms[size_t(i)];
        std::string label = ms.name;
        if (favourite(ms)) label += "  *";
        if (completed(ms)) label += "  (done)";
        const bool isCur = g_current == i;
        m.link(label, g_mission, describe(ms), [i] { g_sel = i; });
        m.val([i, isCur] { return isCur && distanceText(g_ms[size_t(i)]).empty() ? std::string("current")
                              : distanceText(g_ms[size_t(i)]); });
    }
}

void rebuildMission(ui::Menu& m) {
    if (g_sel < 0 || g_sel >= int(g_ms.size())) {
        m.info("No mission open", "Pick one from the list.");
        return;
    }
    const int i = g_sel;
    const Mission& ms = g_ms[size_t(i)];
    m.title = ms.name;
    const bool isCur = g_current == i, isFav = favourite(ms), isDone = completed(ms);

    // Start Mission: Kerosene runs the mission itself (missionrun.cpp). The spot and the kind come from
    // missions.txt, the clock from the mission's time, so this needs a spot to be playable at all.
    m.action(missionrun::active() ? "Restart Mission" : "Start Mission",
             "Plays it here: you're put at the spot through the menu's landing, and Kerosene runs the mission (Eliminate, "
             "Rampage, Survive, Delivery or Hit, from the mission's kind), with targets, a clock, a pass and a fail, and "
             "a cash reward. Its own targets are cleaned up when it ends. This is Kerosene's mission, not the game's own.",
             [i] {
                 const Mission& x = g_ms[size_t(i)];
                 if (!x.hasPos) return util::notify("%s has no spot yet: Set This Spot From Here first", x.name.c_str());
                 const Vector3 at = spot(x);
                 teleport::Request r;
                 r.to = at;
                 r.mode = (x.fixed || at.z > 1.f) ? teleport::Mode::Exact : teleport::Mode::Ground;
                 r.label = x.name;
                 if (!teleport::go(r)) return;  // it says why
                 setCurrent(i);
                 int minutes = 10;
                 int h = 0, mnt = 0;
                 if (parseTime(x.time, &h, &mnt)) {
                     // A row's own clock: the hour is its minutes budget (05:30 -> 5 minutes), the rest adds on.
                     minutes = std::max(2, std::min(30, (h > 0 ? h : 10) + (mnt >= 30 ? 1 : 0)));
                 }
                 missionrun::start(x.id, x.name, x.note.empty() ? x.chapter : x.note, at, x.kind, x.vehicle, minutes);
                 ui::refresh();
             });
    if (!ms.hasPos) m.na();
    if (missionrun::active())
        m.action("Stop Mission", "Abandon the run: its targets are taken out of the world and nothing is paid.", [] {
            missionrun::stop();
            ui::refresh();
        });
    m.action("Jump to Start", ms.hasPos ? "Just the landing: the mission's spot, on the ground (or the water) once it has loaded. Makes it the current mission, but starts no run."
                                         : "No spot yet: stand where the mission starts, then use Set Spot From Here.",
             [i] { if (!jumpTo(i)) ui::refresh(); });
    if (!ms.hasPos) m.na();
    m.action(isCur ? "Clear Current Mission" : "Set As Current Mission",
             "The current mission is the one the HUD line and the map marker follow.",
             [i, isCur] {
                 if (isCur) clearCurrent();
                 else setCurrent(i);
                 ui::refresh();
             })
        .val([isCur] { return isCur ? std::string("yes") : std::string(); });
    // The scene sets the clock and the weather from the file, so its badges go on the row itself: each of those is a
    // call the menu's Time & Weather page already makes, but that a mission row's own values behave the same is
    // this page's business, not something checked in game yet.
    m.action("Apply The Mission's Scene",
             "Sets the time of day and the weather it lists, gives you its weapon set and spawns its vehicle clear of you "
             "on the ground. A run sets its own time and weather when it starts; use this to look around the spot first.",
             [i] { setScene(i); });
    if (!isNone(ms.time) || !isNone(ms.weather) || !isNone(ms.vehicle) || ms.weapons >= 0) m.exp();
    m.action("Set This Spot From Here",
             "Stand where the mission really starts, then press this: that becomes the mission's exact spot, height included, "
             "saved to missions_fixes.txt.",
             [i] { setSpotHere(i); });
    if (ms.fixed)
        m.action("Forget The Saved Spot", "Back to the position in missions.txt.", [i] { clearSpot(i); });
    m.action(isDone ? "Mark Not Done" : "Mark Done", "Kept in missions.ini. The selector doesn't read the game's own mission progress (there's no native for it).",
             [i, isDone] {
                 const std::string id = g_ms[size_t(i)].id;
                 g_done[id] = !isDone;
                 saveIni();
                 util::notify("%s: %s", g_ms[size_t(i)].name.c_str(), isDone ? "not done" : "done");
                 ui::refresh();
             })
        .val([isDone] { return isDone ? std::string("done") : std::string(); });
    m.action(isFav ? "Take Out Of Favourites" : "Add To Favourites", "Favourites are kept in missions.ini and listed on the main page.",
             [i, isFav] {
                 g_fav[g_ms[size_t(i)].id] = !isFav;
                 saveIni();
                 ui::refresh();
             })
        .val([isFav] { return isFav ? std::string("yes") : std::string(); });
    m.info("Chapter", "How missions.txt groups it.", [i] { return g_ms[size_t(i)].chapter; })
        .info("Kind", "", [i] { return g_ms[size_t(i)].kind; })
        .info("Distance", "From you now.", [i] { return distanceText(g_ms[size_t(i)]).empty() ? std::string("n/a") : distanceText(g_ms[size_t(i)]); })
        .info("Spot", "Approximate until checked in game: Set Spot From Here makes it exact.", [i] {
            const Mission& x = g_ms[size_t(i)];
            if (!x.hasPos) return std::string("none yet");
            const Vector3 p = spot(x);
            return util::fmt("%.1f  %.1f  %.1f%s", p.x, p.y, p.z, x.fixed ? "  (checked)" : "  (map)");
        })
        .info("Time", "The scene's time of day.", [i] { return isNone(g_ms[size_t(i)].time) ? std::string("any") : g_ms[size_t(i)].time; })
        .info("Weather", "The scene's weather (a weather type of this game).", [i] { return isNone(g_ms[size_t(i)].weather) ? std::string("any") : g_ms[size_t(i)].weather; })
        .info("Vehicle", "Spawned by Apply The Mission's Scene.", [i] {
            const Mission& x = g_ms[size_t(i)];
            return isNone(x.vehicle) ? std::string("none") : models::prettyName(x.vehicle);
        })
        .info("Weapon Set", "One of the game's own loadouts.", [i] {
            const int w = g_ms[size_t(i)].weapons;
            return w >= 0 ? std::string(game::kWeaponSetNames[w]) : std::string("none");
        });
    if (!ms.note.empty()) m.info("Note", "From missions.txt.", [i] { return g_ms[size_t(i)].note; });
}

}  // namespace

// ---- public --------------------------------------------------------------------------------------
void load() {
    g_ms.clear();
    g_chapters.clear();
    for (const std::string& raw : util::readLines(listPath())) {
        const std::string line = util::trim(raw);
        if (line.empty() || line[0] == '#') continue;
        std::vector<std::string> p = util::split(line, '|');
        if (p.size() < 7) continue;
        Mission m;
        m.id = util::trim(p[0]);
        m.chapter = util::trim(p[1]);
        m.kind = util::trim(p[2]);
        m.name = util::trim(p[3]);
        m.x = strtof(p[4].c_str(), nullptr);
        m.y = strtof(p[5].c_str(), nullptr);
        m.z = strtof(p[6].c_str(), nullptr);
        m.time = p.size() > 7 ? util::trim(p[7]) : std::string();
        m.weather = p.size() > 8 ? util::trim(p[8]) : std::string();
        m.vehicle = p.size() > 9 ? util::trim(p[9]) : std::string();
        m.weapons = weaponSet(p.size() > 10 ? util::trim(p[10]) : std::string());
        m.flags = p.size() > 11 ? util::trim(p[11]) : std::string();
        m.note = p.size() > 12 ? util::trim(p[12]) : std::string();
        if (m.id.empty() || m.name.empty()) continue;
        if (m.chapter.empty()) m.chapter = "Missions";
        if (m.kind.empty()) m.kind = "Mission";
        const bool finite = std::isfinite(m.x) && std::isfinite(m.y) && std::isfinite(m.z);
        if (!finite) m.x = m.y = m.z = 0.f;
        m.hasPos = finite && (std::fabs(m.x) > 0.5f || std::fabs(m.y) > 0.5f) && m.flags.find("noposition") == std::string::npos;
        if (!m.hasPos) m.x = m.y = m.z = 0.f;
        m.key = util::lower(m.name + " " + m.chapter + " " + m.kind + " " + m.note + " " + m.id);
        addUnique(g_chapters, m.chapter);
        g_ms.push_back(m);
    }
    for (const std::string& raw : util::readLines(fixesPath())) {
        const std::string line = util::trim(raw);
        if (line.empty() || line[0] == '#') continue;
        std::vector<std::string> p = util::split(line, '|');
        if (p.size() < 4) continue;
        for (Mission& m : g_ms)
            if (m.id == util::trim(p[0])) {
                m.fixed = true;
                m.fx = strtof(p[1].c_str(), nullptr);
                m.fy = strtof(p[2].c_str(), nullptr);
                m.fz = strtof(p[3].c_str(), nullptr);
                m.hasPos = std::isfinite(m.fx) && std::isfinite(m.fy) && std::isfinite(m.fz);
            }
    }
    std::sort(g_chapters.begin(), g_chapters.end());
    loadIni();
    dropBlip();
    g_current = g_lastId.empty() ? -1 : find(g_lastId);
    g_sel = g_current;
    g_arrivedAt = -1;
    int done = 0, fav = 0, spots = 0;
    for (const Mission& m : g_ms) {
        done += completed(m) ? 1 : 0;
        fav += favourite(m) ? 1 : 0;
        spots += m.hasPos ? 1 : 0;
    }
    util::log("missions: %zu loaded in %zu chapters, %d with a spot, %d done, %d favourite", g_ms.size(), g_chapters.size(), spots, done, fav);
}

int menuId() { return g_root; }

std::string current() { return g_current >= 0 && g_current < int(g_ms.size()) ? g_ms[size_t(g_current)].name : std::string(); }

void markDone(const std::string& id, bool done) {
    if (id.empty()) return;
    g_done[id] = done;
    saveIni();
    ui::refresh();
}

int buildMenu() {
    g_root = ui::create("Mission Selector", "missions");
    g_chapters = ui::create("By Chapter", "missions");
    g_list = ui::create("Missions", "missions");
    g_mission = ui::create("Mission", "missions");

    ui::get(g_list).rebuild = [](ui::Menu& m) { rebuildList(m); };
    ui::get(g_mission).rebuild = [](ui::Menu& m) { rebuildMission(m); };

    ui::get(g_chapters).rebuild = [](ui::Menu& m) {
        for (const std::string& c : g_chapters) {
            const std::string chapter = c;
            int n = 0;
            for (const Mission& ms : g_ms) n += ms.chapter == chapter ? 1 : 0;
            m.link(c, g_list, util::fmt("%d mission%s, A to Z.", n, n == 1 ? "" : "s"), [chapter] {
                g_chapter = chapter;
                g_mode = Mode::Chapter;
            });
            m.val([n] { return std::to_string(n); });
        }
    };

    ui::get(g_root).rebuild = [](ui::Menu& m) {
        m.action("Search...", "Find a mission by name, chapter, kind or note.", [] {
            ui::textInput("Search missions (name, chapter or kind):", g_query, [](const std::string& s) {
                g_query = util::trim(s);
                g_mode = Mode::Search;
                ui::push(g_list);
            });
        }).val([] { return g_query.empty() ? std::string("(type)") : "\"" + g_query + "\""; });
        m.link("All Missions", g_list, "Every mission in missions.txt, A to Z. Pick one for its page: Jump to Start, its scene, and the spot.",
               [] { g_mode = Mode::All; })
            .val([] { return std::to_string(g_ms.size()); });
        m.link("By Chapter", g_chapters, "The chapters missions.txt groups them in.")
            .val([] { return std::to_string(g_chapters.size()); });
        m.link("Nearest to You", g_list, "The 40 closest missions that have a spot, with distances.", [] { g_mode = Mode::Nearest; });
        m.link("Not Done Yet", g_list, "Every mission you haven't marked done on its page.", [] { g_mode = Mode::Todo; })
            .val([] { return util::fmt("%d of %zu", countIf(false), g_ms.size()); });
        m.link("Favourites", g_list, "The missions you starred.", [] { g_mode = Mode::Favourite; })
            .val([] { return std::to_string(countIf(true)); });
        m.link("Recent", g_list, "What you've jumped to or made current this session.", [] { g_mode = Mode::Recent; });
        if (g_current >= 0 && g_current < int(g_ms.size())) {
            const int cur = g_current;
            m.link("Current: " + g_ms[size_t(cur)].name, g_mission, "The mission the HUD line and the map marker follow.", [cur] { g_sel = cur; })
                .val([cur] { return distanceText(g_ms[size_t(cur)]); });
        } else {
            m.info("Current Mission", "None yet: open a mission and press Set As Current Mission (or Jump to Start).",
                   [] { return std::string("none"); });
        }
        m.action("Jump to a Random Mission", "One at random among the missions that have a spot. For when the list is too long.", [] {
            std::vector<int> idx;
            for (size_t i = 0; i < g_ms.size(); ++i)
                if (g_ms[i].hasPos) idx.push_back(int(i));
            if (idx.empty()) return util::notify("No mission has a spot yet");
            jumpTo(idx[size_t(rand()) % idx.size()]);
        });
        m.action("Set the Current Mission's Spot From Here",
                 "For the current mission: where you stand becomes its exact spot (missions_fixes.txt).", [] {
                     if (g_current < 0) return util::notify("No current mission: pick one first");
                     setSpotHere(g_current);
                 });
        m.toggle("Mission HUD", &S.hud, "A line at the top of the screen with the current mission and how far it is, and a word when you arrive.",
                 [] { saveIni(); });
        m.toggle("Map Marker", &S.marker, "The current mission on the game's own map and minimap (the game's mission blip style). Off takes it off.",
                 [] {
                     if (!S.marker) dropBlip();
                     else if (g_current >= 0) setMarker(g_current);
                     saveIni();
                 })
            .exp();
        m.info("Map Blips", "Whether this game build has the blip natives a plugin needs for the marker.",
               [] { return std::string(engine::blips::available() ? "available" : "missing in this build"); });
        m.action("Reload Missions", "Re-read missions.txt, missions_fixes.txt and missions.ini.", [] {
            load();
            ui::refresh();
            util::notify("%zu missions loaded", g_ms.size());
        });
        if (missionrun::active())
            m.action("Stop The Running Mission", "Abandon the run in progress.", [] {
                missionrun::stop();
                ui::refresh();
            })
                .val([] { return missionrun::status(); });
        m.info("What a run is", "Start Mission plays a Kerosene mission: its targets, a clock, a pass and a fail, built from "
              "calls checked in game. The game's own story missions can't be started by a plugin in 1.0.2.1 (no script-flow "
              "native: docs\\KNOWN-LIMITS.md).",
              [] { return std::string(missionrun::active() ? "a run is live" : "Kerosene's own"); });
    };
    return g_root;
}

// UI fiber, every frame: the marker for the current mission, and the word when you arrive.
void tick(double now) {
    if (!S.marker || g_current < 0 || g_current >= int(g_ms.size())) {
        dropBlip();
        return;
    }
    if (g_blipFor != g_current) dropBlip();
    if (!game::exists(game::me())) return;  // not in the game yet
    if (g_blip && !engine::blips::exists(g_blip)) {  // the game took it away (a reload, a respawn): make it again
        g_blip = 0;
        g_blipFor = -1;
        g_nextBlip = now + 1.0;
    }
    if (!g_blip && now >= g_nextBlip) {
        g_nextBlip = now + 5.0;
        setMarker(g_current);
    }
    // "You're here", once, per arrival.
    const Mission& m = g_ms[size_t(g_current)];
    if (!m.hasPos) return;
    const float d = game::dist(game::coords(game::mover()), spot(m));
    if (d <= kArriveM && g_arrivedAt != g_current) {
        g_arrivedAt = g_current;
        util::notify("You're at %s", m.name.c_str());
    } else if (d > kArriveM * 3.f && g_arrivedAt == g_current) {
        g_arrivedAt = -1;
    }
}

void draw() {
    if (!S.hud || ui::hidden() || g_current < 0 || g_current >= int(g_ms.size())) return;
    if (!game::exists(game::me())) return;
    const Mission& m = g_ms[size_t(g_current)];
    std::string line = m.name;
    if (m.hasPos) {
        const float d = game::dist(game::coords(game::mover()), spot(m));
        line += d < 1000.f ? util::fmt("   %.0f m", d) : util::fmt("   %.1f km", d / 1000.f);
        if (d <= kArriveM) line += "   (here)";
    }
    const float size = 0.0165f;
    const float w = std::min(0.66f, float(util::utf8Len(line)) * size * 0.56f / ui::winAspect() + ui::PX(26));
    const float x = 0.5f - w * 0.5f, y = 0.020f, h = ui::PY(30);
    ui::rect(x, y, w, h, 0x0A0713E0u);
    ui::rect(x, y, ui::PX(3), h, ui::accent());
    ui::text(line, x + ui::PX(12), y + h * 0.5f, size, 0xFFFFFFFFu, 0);
}

}  // namespace missions
