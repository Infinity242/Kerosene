// Kerosene - Rest of World: the places the game only streams while a story moment needs them.
//
// GTA VI ships more world than free roam mounts. The layout manifest lists dedicated packs for it -
// pack\story000_restofworld, pack\core_restofworld - and those are the maps behind the endings that take the story out
// of Leonida. During ordinary play they are in the package but not mounted, which is why teleporting to one puts you
// through the floor: the collision was never streamed.
//
// The engine already knows how to mount one on demand. A "world state" is a named entry in a table the scripts use
// (SCRIPT::_WORLD_STATE_*), and the story requests the one it needs:
//
//   _WORLD_STATE_IS_VALID(hash)                    -> BOOL    is there a state with this name?
//   _WORLD_STATE_REQUEST(state, requester, p2, p3) -> BOOL    ask for it, at priority 5; true when it exists
//   _WORLD_STATE_IS_ACTIVE(group, state)           -> BOOL    is it the active one?
//   _WORLD_STATE_RELEASE_REQUEST(state, requester) -> void    let it go again
//
// So the way in is: find a name that IS_VALID accepts, REQUEST it, then place the player once it is active. Nothing
// here is an address; the four ids are per-build and live in src/builds/worldstates.h.
//
// NAMES
// A world state's name is a hash, and the hash is not of a name we know yet: the names are content, hashed by the
// game's own tooling. The names file (data\worldstates.txt) therefore holds the spellings worth testing, and the
// page's Test row asks the game which of them exist. Anything the game says yes to becomes a Request button.
#include "kerosene.h"
#include "builds/worldstates.h"

#include <map>

namespace rworld {
namespace {

struct Place {
    std::string name;      // what the menu calls it
    std::string token;     // what was hashed (a game name, or 0xHASH)
    uint32_t hash = 0;
    bool coordinates = false;
    Vector3 at{};
    std::string state;     // not tested / not in this build / found / requested / active / released
};

std::vector<Place> g_places;
int g_root = -1;
uint32_t g_requester = 0;  // this script's own name, the way the game's scripts identify themselves
double g_nextPoll = 0;
uint32_t g_polling = 0;

std::wstring listPath() { return util::dataDir() + L"worldstates.txt"; }

worldstates::Natives g_n;

uint32_t parseHash(const std::string& s) {
    if (s.size() > 2 && s[0] == '0' && (s[1] == 'x' || s[1] == 'X')) return uint32_t(strtoul(s.c_str(), nullptr, 16));
    const bool digits = !s.empty() && s.find_first_not_of("0123456789") == std::string::npos;
    if (digits) return uint32_t(strtoul(s.c_str(), nullptr, 10));
    return util::joaat(s.c_str());
}

void setState(uint32_t hash, const std::string& s) {
    for (Place& p : g_places)
        if (p.hash == hash) p.state = s;
}

}  // namespace

void load() {
    g_places.clear();
    g_n = worldstates::forBuild(KEROSENE_GAME_BUILD);
    for (const std::string& raw : util::readLines(listPath())) {
        const std::string line = util::trim(raw);
        if (line.empty() || line[0] == '#') continue;
        const std::vector<std::string> c = util::split(line, '|');
        if (c.size() < 2) continue;
        Place p;
        p.name = util::trim(c[0]);
        p.token = util::trim(c[1]);
        if (p.name.empty() || p.token.empty()) continue;
        p.hash = parseHash(p.token);
        if (!p.hash) continue;
        // The position is optional, which is why the first two columns of the file are the only required ones. Reading
        // c[2] unconditionally indexed past the end of a two-column line and faulted the whole script on load.
        const std::vector<std::string> xyz = c.size() > 2 ? util::split(util::trim(c[2]), ',') : std::vector<std::string>();
        if (xyz.size() >= 3) {
            p.at = game::vec(strtof(xyz[0].c_str(), nullptr), strtof(xyz[1].c_str(), nullptr), strtof(xyz[2].c_str(), nullptr));
            p.coordinates = std::fabs(p.at.x) > 0.5f || std::fabs(p.at.y) > 0.5f;
        }
        p.state = "not tested";
        g_places.push_back(p);
    }
    // The requester id the game's own scripts pass is the hash of the script's name.
    g_requester = util::joaat("kerosene_rworld");
    util::log("rworld: %zu places, world-state natives %s; requester 0x%08X", g_places.size(),
              worldstates::complete(g_n) ? "complete" : "incomplete", g_requester);
}

bool supported(std::string* why) {
    if (worldstates::complete(g_n)) return true;
    if (why) *why = "this build's world-state natives are not identified yet";
    return false;
}

// Test one hash: IS_VALID is read-only, so asking about a name costs nothing.
void test(uint32_t hash) {
    if (!g_n.isValid || !game::nativeOk(g_n.isValid)) {
        setState(hash, "can't test: no native");
        return;
    }
    const BOOL valid = vh::invoke<BOOL>(g_n.isValid, hash);
    setState(hash, valid ? "found" : "not in this build");
}

void testAll() {
    for (const Place& p : g_places) test(p.hash);
    int found = 0;
    for (const Place& p : g_places) found += p.state == "found" ? 1 : 0;
    util::log("rworld: tested %zu names, %d exist in this build", g_places.size(), found);
    util::notify("%d of %zu world states exist in this build", found, g_places.size());
    ui::refresh();
}

// Ask the game to mount a world state. The request is refused (and says so) when the name isn't one of its own.
bool request(uint32_t hash) {
    std::string why;
    if (!supported(&why)) {
        setState(hash, why);
        return false;
    }
    if (!game::nativeOk(g_n.isValid) || !vh::invoke<BOOL>(g_n.isValid, hash)) {
        setState(hash, "not in this build");
        util::notify("That world state isn't in this build");
        ui::refresh();
        return false;
    }
    // p2 and p3 are hashes the story passes alongside the state; 0 is what a plain request uses.
    const BOOL asked = vh::invoke<BOOL>(g_n.request, hash, g_requester, 0u, 0u);
    setState(hash, asked ? "requested" : "request refused");
    util::log("rworld: request 0x%08X as 0x%08X: %s", hash, g_requester, asked ? "accepted" : "refused");
    if (asked) {
        g_polling = hash;
        g_nextPoll = util::now() + 0.5;
        util::notify("Loading it: this takes a moment");
    } else {
        util::notify("The game refused the request");
    }
    ui::refresh();
    return asked != FALSE;
}

void release(uint32_t hash) {
    if (!g_n.release || !game::nativeOk(g_n.release)) return;
    vh::invoke<void>(g_n.release, hash, g_requester);
    setState(hash, "released");
    util::log("rworld: released 0x%08X", hash);
    util::notify("Released");
    ui::refresh();
}

void tick(double now) {
    if (!g_polling || now < g_nextPoll) return;
    g_nextPoll = now + 1.0;
    if (!g_n.isActive || !game::nativeOk(g_n.isActive)) {
        g_polling = 0;
        return;
    }
    // IS_ACTIVE takes the group and the state; our own state is its own group (0), which is what a plain request is.
    const BOOL active = vh::invoke<BOOL>(g_n.isActive, 0u, g_polling);
    if (!active) return;
    const uint32_t done = g_polling;
    setState(done, "active: the world is mounted");
    g_polling = 0;
    util::log("rworld: 0x%08X is active now", done);
    // Place the player if the table knows where this place is. The ground streams with the world, so this is the one
    // moment a teleport there can land.
    for (const Place& p : g_places) {
        if (p.hash != done || !p.coordinates) continue;
        teleport::Request r;
        r.to = p.at;
        r.mode = teleport::Mode::Ground;
        r.label = p.name;
        teleport::go(r);
        util::log("rworld: going to %s at %.1f, %.1f, %.1f", p.name.c_str(), p.at.x, p.at.y, p.at.z);
        break;
    }
    util::notify("Mounted: the world state is active");
    ui::refresh();
}

int buildMenu() {
    g_root = ui::create("Rest of World", "world");
    ui::get(g_root).rebuild = [](ui::Menu& m) {
        std::string why;
        const bool ok = supported(&why);
        m.info("What this is", "The maps GTA VI only mounts while a story moment needs them: the packs named "
              "story000_restofworld and core_restofworld. Free roam doesn't load them, which is why a teleport there "
              "falls through the floor. Requesting the world state makes the game mount one.",
              [] { return g_polling ? std::string("loading...") : std::string(); });
        m.info("Natives", ok ? "The world-state natives this needs are in the running game."
                              : "This build's world-state natives aren't identified yet, so nothing can be mounted.",
               [ok] { return std::string(ok ? "yes" : "not yet"); });
        m.action("Test Every Name", "Ask the game which of the names in worldstates.txt it actually has. This only "
                 "reads, so it is always safe.", [] { testAll(); });
        if (!ok) m.na();
        int found = 0;
        for (const Place& p : g_places)
            found += (p.state == "found" || p.state.rfind("active", 0) == 0) ? 1 : 0;
        m.info("Found", "Names the game accepted, out of the ones in the table.", [found] {
            return util::fmt("%d of %zu", found, g_places.size());
        });
        for (size_t i = 0; i < g_places.size(); ++i) {
            const uint32_t hash = g_places[i].hash;
            const std::string token = g_places[i].token;
            const std::string label = g_places[i].name;
            const bool hasPos = g_places[i].coordinates;
            const std::string state = g_places[i].state;
            const bool known = state == "found" || state.rfind("active", 0) == 0 || state == "requested";
            const bool active = state.rfind("active", 0) == 0;
            m.action(label, util::fmt("%s  /  0x%08X. Request mounts it once the game confirms it has this one.",
                                      token.c_str(), hash),
                     [hash] { request(hash); });
            if (!ok || !known) m.na();
            m.val([i] { return g_places[i].state; });
            if (active) {
                m.action(label + " (release)", "Let the world state go again, the way the story script does.",
                         [hash] { release(hash); });
                if (hasPos) {
                    const Vector3 at = g_places[i].at;
                    m.action(label + " (go there)", "Put you at the place once it is mounted.", [at, label] {
                        teleport::Request r;
                        r.to = at;
                        r.mode = teleport::Mode::Ground;
                        r.label = label;
                        teleport::go(r);
                    });
                }
            } else if (hasPos && known) {
                m.val([] { return std::string("has a position"); });
            }
        }
        m.action("Reload The Table", "Re-read data\\worldstates.txt.", [] {
            load();
            ui::refresh();
            util::notify("%zu places loaded", g_places.size());
        });
        m.info("Adding names", "worldstates.txt is one place per line: Name|token|x,y,z. The token is a game name "
              "(hashed with joaat) or 0xHASH. Anything Test Every Name reports as 'found' is one of the game's own.",
              [] { return std::string(); });
    };
    return g_root;
}

}  // namespace rworld
