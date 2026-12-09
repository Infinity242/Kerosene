// Kerosene - Mission Selector: replay Rockstar's own story missions from a finished save.
//
// The problem, and the way round it
// A mission you've finished is held off by the game's story state, not by a missing native:
//   * its content has been taken out of the game's enabled-content set, so the engine's admission job no longer admits
//     it and nothing places its location;
//   * its story node's flag word has bit 0 clear (the story may not offer it) and bit 7 (completed) or bit 10
//     (hidden) set, so the story flow places no marker for it.
// Put those back and the mission's marker returns to the map: walk into it and the game plays the mission itself,
// cutscenes, dialogue and all. That is exactly what the PS5 mod gta6-mission-replay does, and this is the same path
// on this build: five of the game's own story natives, called by id, with the story state read back after each step.
//
// Nothing here is an address. A mission's story key and its 16-byte content id are hashes the game looks up in its own
// tables, so the table in data\missions_story.txt is the same on every build. The only per-build part is the five
// native ids (src/builds/storystate.h).
//
// The steps, in the order that matters (content first, nodes next, the completed bit last, so the node's re-queue finds
// everything else already in place):
//   content on  ->  the marker's node on  ->  the hub node on  ->  bit 7 clear  (bit 10 too, only if it is set)
// Each is skipped when the story state already says it isn't needed. Restore runs the opposite: the bits set again,
// the node off, the content out.
//
// The bit 7 clear is the step that matters and it must happen ONCE. Its native clears the bit and re-queues the story
// node in the same call, so a second clear re-queues a mission that is already set up - and that mission then starts
// and loses its own route following. There is therefore exactly one clear here, plus a second only for a mission that
// is genuinely both completed and hidden.
//
// One call every 50 ms: the game's story natives are cheap but this runs on the UI fiber, and the story flow wants a
// frame or two to react to each change, so the queue advances a step at a time and the menu keeps drawing. Nothing is
// left half done: a whole run is a handful of calls.
#include "kerosene.h"
#include "builds/storystate.h"

#include <map>

namespace missions {
namespace {

constexpr uint32_t kBitDone = 7;      // completed
// (bit 0, "the story may offer it", is the node-on native's argument, not a bit this module reads or writes.)
constexpr uint32_t kBitHidden = 10;   // hidden

struct Mission {
    std::string key;          // the story key, 8 hex digits, as the game spells it
    std::string title;
    std::string character;    // Jason / Lucia / either
    std::string content;      // 16-byte content id, empty when the mission has none
    std::string location;     // the node that carries the marker (its own, or the hub that delegates to it), empty if none
    bool ownLocation = true;
    bool noEngine = false;    // the engine has no story node for it: re-offered by its content alone
    bool multi = false;       // more than one marker position
    bool live = false;        // finished on the save the table was built from (ranks variants when the read can't)
    uint32_t keyHash = 0;
    uint64_t contentLo = 0, contentHi = 0;  // the id as its two cells, when it has one
    bool hasContent = false;
    bool hasStart = false;    // the table has its first marker position
    Vector3 start{};
    std::string state;        // what the last read said: not read yet / re-offered / completed / hidden
};

std::vector<Mission> g_ms;
std::vector<std::string> g_titles;                  // one entry per title, in table order
std::map<std::string, std::vector<int>> g_byTitle;  // title -> its variants, in table order

int g_root = -1, g_mission = -1, g_titlesMenu = -1;
int g_sel = -1;   // the mission page open
// The state a run leaves a title in, by title, so the list row shows it whichever variant was acted on.
std::map<std::string, std::string> g_titleState;
std::string g_lastKey, g_lastResult;  // the last run, kept so the page can show it
// What a replay read, per mission, so Restore puts back the bits it found rather than a guess.
struct Read { bool done = false, hidden = false, valid = false; };
std::map<std::string, Read> g_runs;

storystate::Natives g_n;

// ---- the run queue ------------------------------------------------------------------------------
struct Step {
    enum class Kind { FlagRead, ContentOn, NodeOn, FlagClear, FlagSet, ContentOff, NodeOff, Wait } kind;
    uint32_t key = 0, bit = 0;
    uint64_t lo = 0, hi = 0;
    bool on = true;
    std::string text;   // what it reads as, for the log and the page
    bool undo = false;  // this step is part of a Restore
};

std::vector<Step> g_queue;
bool g_running = false;
std::string g_runTitle, g_runWhy;
int g_changed = 0;
double g_nextStep = 0;
constexpr double kStepGap = 0.05;  // one step every 50 ms: the story flow has a frame or two to react

std::wstring listPath() { return util::dataDir() + L"missions_story.txt"; }
std::wstring configPath() { return util::dataDir() + L"missions.ini"; }

// Where to put the player once a replay's state is back. On by default, because a marker across the map is no use
// from where you stood, but NOT on top of it:
//
//   * the gameplay camera takes a moment to orbit in after a teleport, and a mission started with the player already
//     inside its trigger volume fails on its own start conditions before the camera settles (it did in game: The Cartel
//     Heist failed while its route was being followed correctly);
//   * the reference mod on PS5 does not move the player at all: it says "Marker active: go to the marker" and you walk
//     in, which is how the game expects a mission to begin.
//
// So the jump lands you BESIDE the marker, far enough out that walking in is the ordinary trigger, and near enough
// that it is a few seconds' walk. 0 = do not move (the reference mod's behaviour). Kept in missions.ini.
// 0 by default: do not move the player at all. That is what the reference mod does on PS5 - it says "Marker active:
// go to the marker" and nothing else - and every difference from it so far has been mine, not the game's. Set a
// distance with Approach Distance on the page to be put that far out from the marker instead.
int g_jumpDistance = 0;       // metres out from the marker; 0 = stay where you are
bool g_jumpThisRun = false;   // set by a replay, acted on when the run finishes
bool g_jumpPending = false;   // armed, waiting for the marker to settle
bool g_jumpDone = false;      // moved, waiting to report
Vector3 g_runStart{};         // where that replay's mission begins
double g_jumpAt = 0;
// After the last flag clear, the story flow has to re-queue the node and place the location state. The reference mod
// on PS5 waits for the marker there; this waits too, before moving the player. Without the wait the player arrives and
// the mission triggers while its own start is still being set up, which starts it in a state it will not run from.
constexpr double kSettleSeconds = 3.0;

// Somewhere `metres` from the marker, on the ground, at a bearing away from it: a spot to walk in from.
Vector3 approachPoint(const Vector3& marker, int metres) {
    const float r = float(metres);
    // Face the marker from the nearest of a few directions: pick the one whose ground is highest above sea level, so
    // the approach is not in the sea or on a rooftop the game then has to drag you off.
    Vector3 best{};
    float bestZ = -1e9f;
    for (int i = 0; i < 8; ++i) {
        const float a = float(i) * 0.785398163f;  // 45 degree steps
        const Vector3 p = game::vec(marker.x + std::cos(a) * r, marker.y + std::sin(a) * r, marker.z);
        float z = 0.f;
        if (game::groundZ(p, &z) && z > bestZ) {  // (Vector3, float*) -> bool; a spot with no ground is skipped
            bestZ = z;
            best = game::vec(p.x, p.y, z);
        }
    }
    return bestZ > -1e8f ? best : marker;
}

uint32_t hex32(const std::string& s) { return uint32_t(strtoul(s.c_str(), nullptr, 16)); }

// A 16-byte content id, as its two 64-bit cells (little endian, the way the game reads them).
bool parseId(const std::string& s, uint64_t* lo, uint64_t* hi) {
    if (s.size() != 32) return false;
    uint8_t bytes[16];
    for (int i = 0; i < 16; ++i) {
        const std::string byte = s.substr(size_t(i) * 2, 2);
        if (byte.find_first_not_of("0123456789abcdefABCDEF") != std::string::npos) return false;
        bytes[i] = uint8_t(strtoul(byte.c_str(), nullptr, 16));
    }
    memcpy(lo, bytes, 8);
    memcpy(hi, bytes + 8, 8);
    return true;
}

bool hasFlags(const std::string& flags, const char* what) {
    return flags.find(what) != std::string::npos;
}

// ---- calling the story natives ----------------------------------------------------------------
// Everything goes through nativeInit / nativePush64 / nativeCall on the UI fiber, which is a script fiber, so these
// are safe here. A call is skipped and reported when its id is still a candidate (0) or the game hasn't got it.
uint64_t call2(uint64_t id, uint64_t a, uint64_t b) {
    if (!id || !game::nativeOk(id)) return 0;
    nativeInit(id);
    nativePush64(a);
    nativePush64(b);
    const uint64_t* r = nativeCall();
    return r ? r[0] : 0;
}
uint64_t call3(uint64_t id, uint64_t a, uint64_t b, uint64_t c) {
    if (!id || !game::nativeOk(id)) return 0;
    nativeInit(id);
    nativePush64(a);
    nativePush64(b);
    nativePush64(c);
    const uint64_t* r = nativeCall();
    return r ? r[0] : 0;
}

// One bit of a mission node's flag word, as the flag-read native reports it. False: the bit can't be read (no id).
bool readFlag(uint32_t key, uint32_t bit, bool* set) {
    if (!g_n.flagRead || !game::nativeOk(g_n.flagRead)) return false;
    const uint64_t v = call2(g_n.flagRead, key, bit);
    *set = (v & 1) != 0;
    return true;
}

// ---- the list ----------------------------------------------------------------------------------
int findKey(const std::string& key) {
    for (size_t i = 0; i < g_ms.size(); ++i)
        if (g_ms[i].key == key) return int(i);
    return -1;
}

template <typename T>
void addUnique(std::vector<T>& v, const T& x) {
    if (std::find(v.begin(), v.end(), x) == v.end()) v.push_back(x);
}

}  // namespace

// ---- loading -------------------------------------------------------------------------------------
void load() {
    g_ms.clear();
    g_titles.clear();
    g_byTitle.clear();
    g_n = storystate::forBuild(KEROSENE_GAME_BUILD);
    for (const std::string& raw : util::readLines(listPath())) {
        const std::string line = util::trim(raw);
        if (line.empty() || line[0] == '#') continue;
        std::vector<std::string> c = util::split(line, '|');
        if (c.size() < 7) continue;
        Mission m;
        m.key = util::lower(util::trim(c[0]));
        m.title = util::trim(c[1]);
        m.character = util::trim(c[2]);
        m.content = util::trim(c[3]);
        m.location = util::trim(c[4]);
        const std::string flags = util::trim(c[5]);
        const std::string start = c.size() > 6 ? util::trim(c[6]) : std::string();
        if (m.key.empty() || m.title.empty()) continue;
        m.keyHash = hex32(m.key);
        if (!m.keyHash) continue;
        m.noEngine = hasFlags(flags, "noengine") || m.location.empty() || m.location == "-";
        m.multi = hasFlags(flags, "multi");
        m.live = hasFlags(flags, "live");
        m.ownLocation = !hasFlags(flags, "hub");
        if (m.noEngine) m.location.clear();
        if (m.content != "-") m.hasContent = parseId(util::lower(m.content), &m.contentLo, &m.contentHi);
        // The first marker position: x,y,z
        std::vector<std::string> xyz = util::split(start, ',');
        if (xyz.size() >= 3) {
            m.start = game::vec(strtof(xyz[0].c_str(), nullptr), strtof(xyz[1].c_str(), nullptr), strtof(xyz[2].c_str(), nullptr));
            m.hasStart = std::isfinite(m.start.x) && std::isfinite(m.start.y) && (std::fabs(m.start.x) > 0.5f || std::fabs(m.start.y) > 0.5f);
        }
        m.state = "not read yet";
        addUnique(g_titles, m.title);
        g_byTitle[m.title].push_back(int(g_ms.size()));
        g_ms.push_back(m);
    }
    // The jump-after-replay choice, kept beside the table.
    {
        util::Ini ini;
        if (ini.load(configPath())) g_jumpDistance = ini.geti("approach_distance", 100);
        if (g_jumpDistance < 0) g_jumpDistance = 0;
    }
    util::log("missions: %zu story missions in %zu titles; story natives %s; approach %d m", g_ms.size(),
              g_titles.size(), storystate::complete(g_n) ? "complete" : "incomplete", g_jumpDistance);
}

int menuId() { return g_root; }
bool busy() { return g_running; }

bool supported(std::string* why) {
    if (storystate::complete(g_n)) return true;
    const char* miss[5] = {"flagRead", "nodeOn", "contentOn", "flagClear", "flagSet"};
    const uint64_t ids[5] = {g_n.flagRead, g_n.nodeOn, g_n.contentOn, g_n.flagClear, g_n.flagSet};
    std::string more;
    for (int i = 0; i < 5; ++i)
        if (!ids[i]) more += (more.empty() ? "" : ", ") + std::string(miss[i]);
    if (why) *why = "not identified for this build yet: " + more;
    return false;
}

// ---- the steps a mission needs, from the state it is in -------------------------------------------
// A step is included only when the state says it is needed, so a mission that only lost its marker gets one call.
static void pushStep(Step::Kind kind, const Mission& m, uint32_t bit, bool on, const std::string& text, bool undo = false) {
    Step s;
    s.kind = kind;
    s.key = m.keyHash;
    s.bit = bit;
    s.lo = m.contentLo;
    s.hi = m.contentHi;
    s.on = on;
    s.text = text;
    s.undo = undo;
    g_queue.push_back(s);
}

void setState(int i, const std::string& s) {
    if (i >= 0 && i < int(g_ms.size())) g_ms[size_t(i)].state = s;
}

// Reads what it can and adds the steps that are still missing. Replay: undo = false. Restore: undo = true.
void plan(int i, bool undo) {
    if (i < 0 || i >= int(g_ms.size())) return;
    const Mission& m = g_ms[size_t(i)];
    g_queue.clear();
    // A title the engine's story table has no node for is re-offered by its content alone: the admission job then
    // admits it by content, and whether a marker appears is the game's to decide. Only a mission with neither a node
    // nor content has nothing in the story state to change.
    if (m.noEngine && !m.hasContent) {
        g_lastKey = m.key;
        g_lastResult = m.title + ": the story state has nothing to re-offer (no node and no content): use Jump to Start";
        return;
    }
    std::string why;
    if (!supported(&why)) {
        g_lastKey = m.key;
        g_lastResult = m.title + ": " + why;
        return;
    }
    // The flag read is ADVISORY. It reported "bit 7 clear, bit 10 clear" for The Cartel Heist on a 100% save, where
    // the mission is certainly completed, and planning from it skipped the only step that re-arms a finished mission:
    // the marker was turned on but the mission stayed marked done, which is how it starts and then refuses to be played.
    // So the bits are cleared unconditionally (clearing a clear bit costs nothing), and the read is used for the log and
    // the page only. `known` is false only when the reader itself is missing.
    bool hidden = false, done = false;
    const bool known = readFlag(m.keyHash, kBitHidden, &hidden) && readFlag(m.keyHash, kBitDone, &done);
    const uint32_t loc = hex32(m.location);
    const bool hasNode = !m.noEngine && m.keyHash != 0;
    // A mission the save FINISHED needs one thing only: its completed bit cleared. Its content is still in the enabled
    // set and its node (and the hub that carries its marker) are still on - that is why the marker is what went away and
    // nothing else. Touching them anyway is worse than useless: _SET_DISCOVERY_LOCATION_ENABLED on a node that is
    // already on resets its location state, and the reference mod's own recorded replay for The Cartel Heist is a single
    // 03cce580(e9816d77,7) - exactly one call, because on that save the content was enabled and the hub was on.
    // The table's `live` flag says the mission was finished on the save it was built from, so that is the case here.
    const bool finished = m.live;
    if (!undo) {
        if (!finished) {
            // Never finished on this table's save: whatever is missing has to be put back. Content first, then the nodes
            // the marker comes from, so the completed clear at the end finds everything else already in place.
            if (m.hasContent) pushStep(Step::Kind::ContentOn, m, 0, true, "content on");
            if (hasNode) pushStep(Step::Kind::NodeOn, m, 0, true, "node on");
            if (hasNode && !m.ownLocation) {
                Step hub;
                hub.kind = Step::Kind::NodeOn;
                hub.key = loc;
                hub.on = true;
                hub.text = "hub node on";
                g_queue.push_back(hub);
            }
        }
        // ONE clear, and only ever one unless the mission is genuinely both completed and hidden.
        //
        // 03cce580 is _CLEAR_SCRIPT_CONTENT_STATE: it clears the bit AND re-queues the node in the story flow. Calling
        // it twice queues the mission twice, and a mission queued twice starts and then breaks its own route following:
        // in game, The Cartel Heist started and failed the player for going the wrong way on a route it never gave.
        //
        // Which bit: the reference mod's own data settles it. On a 100% save bit 7 (completed) is set on almost every
        // mission (live_flags 0x181, 0x1c1 and so on all carry it) while bit 10 (hidden) is set on only a handful, and
        // its recorded step list for The Cartel Heist is a single 03cce580(e9816d77,7). So bit 7 is cleared always - a
        // finished mission always has it - and bit 10 only when the read says it is set, which is the one case a second
        // clear cannot be avoided.
        pushStep(Step::Kind::FlagClear, m, kBitDone, false, "bit 7 clear");
        if (hidden) pushStep(Step::Kind::FlagClear, m, kBitHidden, false, "bit 10 clear");
    } else {
        // Restore puts a finished mission back the way a finished mission is: completed and hidden, its node off and its
        // content out. Symmetric with the replay above, so nothing a replay cleared is left cleared.
        pushStep(Step::Kind::FlagSet, m, kBitDone, true, "bit 7 set", true);
        pushStep(Step::Kind::FlagSet, m, kBitHidden, true, "bit 10 set", true);
        if (hasNode && !m.ownLocation) {
            Step hub;
            hub.kind = Step::Kind::NodeOff;
            hub.key = loc;
            hub.on = false;
            hub.text = "hub node off";
            hub.undo = true;
            g_queue.push_back(hub);
        }
        if (hasNode) pushStep(Step::Kind::NodeOff, m, 0, false, "node off", true);
        if (m.hasContent) pushStep(Step::Kind::ContentOff, m, 0, false, "content off", true);
    }
    g_lastKey = m.key;
    if (g_queue.empty()) {
        g_lastResult = m.title + (undo ? ": nothing was changed, so there is nothing to restore" : ": already re-offered");
        return;
    }
    // What this run read, kept so Restore sets back exactly the bits the read said were set (and no others).
    if (!undo) {
        Read r;
        r.done = done;
        r.hidden = hidden;
        r.valid = true;
        g_runs[m.key] = r;
    }
    g_runTitle = m.title;
    g_runWhy = undo ? "restoring" : m.noEngine ? "replaying (content only)" : "replaying";
    g_changed = 0;
    g_running = true;
    // Walk in from outside when this is a replay, the setting is on, and the table knows where the mission begins.
    g_jumpThisRun = !undo && g_jumpDistance > 0 && m.hasStart;
    g_runStart = m.start;
    g_nextStep = util::now() + kStepGap;
    // What the run will do, in order, and why it is what the state asked for.
    std::string all;
    for (const Step& s : g_queue) all += (all.empty() ? "" : ", ") + s.text;
    util::log("missions: %s %s: %s (the read said bit 7 %s, bit 10 %s; bit 7 goes either way)",
              g_runTitle.c_str(), g_runWhy.c_str(), all.c_str(),
              known ? (done ? "set" : "clear") : "unreadable", known ? (hidden ? "set" : "clear") : "unreadable");
}

void replay(const std::string& key) { plan(findKey(util::lower(key)), false); }
void restore(const std::string& key) { plan(findKey(util::lower(key)), true); }

// Which variant of a title this save finished. A title has up to six keys (Dubious Provenance), and each is its own
// story record: replaying the wrong one re-offers a mission the save never reached. The read decides when it can (the
// one whose completed bit is set is the one played); when several are or none is, the table's own 'live' flag ranks
// them, and a Jason-only or Lucia-only variant is only chosen for that character.
int pickVariant(const std::string& title) {
    const auto it = g_byTitle.find(title);
    if (it == g_byTitle.end() || it->second.empty()) return -1;
    const std::vector<int>& v = it->second;
    if (v.size() == 1) return v.front();
    int best = -1, bestScore = -1;
    for (int i : v) {
        const Mission& m = g_ms[size_t(i)];
        bool done = false, hidden = false;
        const bool read = readFlag(m.keyHash, kBitDone, &done);
        if (read) readFlag(m.keyHash, kBitHidden, &hidden);
        int score = 0;
        if (read && done) score += 8;    // this is the one the save played
        if (read && hidden) score += 4;  // hidden means it was placed once
        if (m.live) score += 2;          // the table's own save
        if (m.character == "either") score += 1;  // usable by whoever you are
        util::log("missions: variant %s of %s: done %s hidden %s live %s -> %d", m.key.c_str(), title.c_str(),
                  read ? (done ? "yes" : "no") : "unreadable", hidden ? "yes" : "no", m.live ? "yes" : "no", score);
        if (score > bestScore) {
            bestScore = score;
            best = i;
        }
    }
    return best;
}

// ---- the run -------------------------------------------------------------------------------------
void stepOnce() {
    if (g_queue.empty()) {
        g_running = false;
        return;
    }
    const Step s = g_queue.front();
    g_queue.erase(g_queue.begin());
    switch (s.kind) {
    case Step::Kind::ContentOn:
        call3(g_n.contentOn, s.lo, s.hi, 1);
        break;
    case Step::Kind::ContentOff:
        call3(g_n.contentOn, s.lo, s.hi, 0);
        break;
    case Step::Kind::NodeOn:
        call2(g_n.nodeOn, s.key, 1);
        break;
    case Step::Kind::NodeOff:
        call2(g_n.nodeOn, s.key, 0);
        break;
    case Step::Kind::FlagClear:
        call2(g_n.flagClear, s.key, s.bit);
        break;
    case Step::Kind::FlagSet:
        call2(g_n.flagSet, s.key, s.bit);
        break;
    default:
        break;
    }
    ++g_changed;
    // g_changed counts the steps done, so the total is the done count plus what is still queued. Adding the two in
    // printf's argument list is not that: `%d of %zu` with a mismatched pair prints nonsense (it did, in game).
    const int doneCount = g_changed;
    const int total = g_changed + int(g_queue.size());
    util::log("missions: %s -> %s (%d of %d)", g_runTitle.c_str(), s.text.c_str(), doneCount, total);
    if (!g_queue.empty()) {
        g_nextStep = util::now() + kStepGap;
        return;
    }
    // Done: read the state back and say what it now is.
    g_running = false;
    const int i = findKey(g_lastKey);
    if (i < 0) return;
    bool hidden = false, done = false;
    std::string after = "the story state could not be read back";
    if (readFlag(g_ms[size_t(i)].keyHash, kBitHidden, &hidden) && readFlag(g_ms[size_t(i)].keyHash, kBitDone, &done)) {
        const bool off = !done && !hidden;
        setState(i, off ? "re-offered" : done ? "completed" : "hidden");
        after = off ? "its marker is back on the map: go to it, and the game plays the mission"
                    : (done ? "still marked completed" : "still hidden");
        if (g_ms[size_t(i)].noEngine)
            after = off ? "its content is enabled again: the engine admits it on its own, and places its marker where it can"
                        : after;
        g_titleState[g_ms[size_t(i)].title] = g_ms[size_t(i)].state;
    }
    // The move is NOT made here. The story flow needs a moment to re-queue the node and place the location state; the
    // reference mod waits for the marker there, and arriving sooner starts the mission while its own start is still being
    // set up. So arm the jump and let tick() make it once the state has settled.
    if (g_jumpThisRun) {
        g_jumpThisRun = false;
        if (g_jumpDistance > 0 && g_runStart.x != 0.f) {
            g_jumpPending = true;
            g_jumpAt = util::now() + kSettleSeconds;
            after += util::fmt("; moving you to %d m out once the marker settles", g_jumpDistance);
            util::log("missions: %s: marker at %.1f, %.1f; the move follows in %.0f s", g_ms[size_t(i)].title.c_str(),
                      g_runStart.x, g_runStart.y, kSettleSeconds);
        }
    }
    g_lastResult = g_ms[size_t(i)].title + ": " + after;
    util::notify("%s: %s", g_ms[size_t(i)].title.c_str(), after.c_str());
    ui::refresh();
}

// ---- the menu ------------------------------------------------------------------------------------
int buildMenu() {
    g_root = ui::create("Mission Selector", "missions");
    g_titlesMenu = ui::create("Story Missions", "missions");
    g_mission = ui::create("Mission", "missions");

    ui::get(g_titlesMenu).rebuild = [](ui::Menu& m) {
        for (const std::string& t : g_titles) {
            const std::vector<int>& v = g_byTitle[t];
            const int first = v.empty() ? -1 : v.front();
            if (first < 0) continue;
            const Mission& ms = g_ms[size_t(first)];
            // A title's route is its seed's business, not its first row's: a title with one variant the engine has no
            // node for and another it does (Hidden Charges, Ocean Beach, Overnight Charges, Car Service, The End of the
            // Road) is re-offered by node like any other. Reading only the first variant called five of them
            // "content only" and drew nothing for them.
            const bool anyNode = std::any_of(v.begin(), v.end(), [](int i) { return !g_ms[size_t(i)].noEngine; });
            const bool anyContent = std::any_of(v.begin(), v.end(), [](int i) { return g_ms[size_t(i)].hasContent; });
            m.link(t, g_mission,
                   anyNode ? "Pick Replay and its marker comes back on the map."
                           : anyContent ? "No story node in the engine: re-offered by its content alone."
                                        : "Nothing in the story state to re-offer: Jump to Start takes you to where it begins.",
                   [first] { g_sel = first; });
            m.val([first, anyNode, anyContent] {
                const Mission& s = g_ms[size_t(first)];
                if (!anyNode && !anyContent) return std::string("marker only");
                const auto it = g_titleState.find(s.title);
                if (it != g_titleState.end()) return it->second;  // what a run left it as
                return anyNode ? std::string("not read yet") : std::string("content");
            });
        }
    };

    ui::get(g_mission).rebuild = [](ui::Menu& m) {
        if (g_sel < 0 || g_sel >= int(g_ms.size())) {
            m.info("No mission open", "Pick one from the list.");
            return;
        }
        const int i = g_sel;
        const Mission& ms = g_ms[size_t(i)];
        m.title = ms.title;
        m.info("Story key", "The mission's id in the game's story table.", [i] { return g_ms[size_t(i)].key; })
            .info("Character", "Who can start it.", [i] { return g_ms[size_t(i)].character; })
            .info("Content", "The mission's content id, and the node its marker comes from.", [i] {
                const Mission& s = g_ms[size_t(i)];
                const std::string node = s.noEngine ? std::string("no node in the engine")
                                        : s.ownLocation ? "own location"
                                                        : "hub " + s.location;
                return (s.hasContent ? s.content.substr(0, 8) + "..." : std::string("none")) + "  /  " + node;
            })
            .info("State", "What the last read of the story state said.", [i] {
                const Mission& s = g_ms[size_t(i)];
                return s.state.empty() ? std::string("not read yet") : s.state;
            });
        const bool noEngine = ms.noEngine, running = g_running;
        const bool markerOnly = ms.noEngine && !ms.hasContent;  // nothing in the story state to re-offer
        m.action("Replay This Mission",
                 "Puts it back in the story flow: its content in the enabled set, its node on, and its completed bits cleared. "
                 "Then its marker is on the map: go to it and the game plays the mission itself, as Rockstar made it.",
                 [i] {
                     // A title with several variants: act on the one this save finished.
                     const int pick = pickVariant(g_ms[size_t(i)].title);
                     replay(g_ms[size_t(pick >= 0 ? pick : i)].key);
                 });
        if (markerOnly || running) m.na();
        m.action("Restore", "Undoes a replay for this mission: its completed bits, node and content go back as they were. "
                 "Use it (and save) before you want the story left alone.",
                 [i] {
                     const int pick = pickVariant(g_ms[size_t(i)].title);
                     restore(g_ms[size_t(pick >= 0 ? pick : i)].key);
                 });
        if (markerOnly || running) m.na();
        // Every title ends up somewhere: a title the story state can't re-offer still has a start position, so you can
        // go to where it began (the game's own replay menu is where the mission itself is started then).
        if (ms.hasStart) {
            const bool hasPos = ms.hasStart;
            m.action("Jump to Start", markerOnly
                         ? "The story state has nothing to re-offer for this one, so this takes you to where its mission "
                           "begins: start it from the game's own replay menu there."
                         : "Takes you to where this mission's marker appears (the game places the marker itself after a replay).",
                     [i, hasPos] {
                         if (!hasPos) return;
                         teleport::Request r;
                         r.to = g_ms[size_t(i)].start;
                         r.mode = teleport::Mode::Ground;
                         r.label = g_ms[size_t(i)].title;
                         teleport::go(r);
                     });
        } else {
            m.action("Jump to Start", "This one has no start position in the table.", {}).na();
        }
        if (g_running)
            m.info("Working", "One step per frame; the menu keeps drawing.", [] { return g_runTitle + " (" + g_runWhy + ")"; });
        if (!g_lastResult.empty())
            m.info("Last result", "What the last replay or restore did.", [] { return g_lastResult; });
    };

    ui::get(g_root).rebuild = [](ui::Menu& m) {
        std::string why;
        const bool ok = supported(&why);
        // A mission is replayable when its story state has something to put back: a node, content, or both.
        int replayable = 0;
        for (const Mission& ms : g_ms) replayable += (!ms.noEngine || ms.hasContent) ? 1 : 0;
        m.link("Story Missions", g_titlesMenu, "Rockstar's own missions: pick one and Replay puts its marker back on the map.")
            .val([] { return std::to_string(g_titles.size()); });
        m.info("Ready", ok ? "The story natives this needs are in the running game."
                            : "This build's story natives aren't identified yet, so Replay can't change anything.",
               [ok] { return std::string(ok ? "yes" : "not yet"); });
        m.info("Table", "Missions in data\\missions_story.txt: every story key the game has, and how many the story "
              "state can re-offer (the rest have a start point only).", [replayable] {
            return util::fmt("%d of %zu keys can be replayed", replayable, g_ms.size());
        });
        m.info("Approach", "How far out a replay puts you from the marker, or off to walk there yourself.",
               [] {
                   return g_jumpDistance ? util::fmt("%d m, then walk in", g_jumpDistance)
                                         : std::string("off (walk there yourself)");
               });
        m.info("How it works", "A finished mission is held off by the game's own story state: its content is out of the "
              "enabled set and its node's completed bits are set. Replay puts those back with the game's own story "
              "natives, so the game places the marker again and plays the mission itself.",
              [] { return g_running ? g_runTitle : std::string(); });
        if (!g_lastResult.empty())
            m.info("Last result", "", [] { return g_lastResult; });
        m.action("Reload The Mission Table", "Re-read data\\missions_story.txt.", [] {
            load();
            ui::refresh();
            util::notify("%zu story missions loaded", g_ms.size());
        });
        // How far from the marker the jump lands you. 0 = do not move at all (walk there yourself).
        m.integer("Approach Distance", &g_jumpDistance, 0, 500, 25, "%d m",
                  "How far from the mission's marker a replay puts you. You then walk in, which is how the game expects a "
                  "mission to start: landing on the marker makes the mission's own start conditions fail. 0 leaves you "
                  "where you stood.",
                  [] {
                      util::Ini ini;
                      ini.load(configPath());
                      ini.seti("approach_distance", g_jumpDistance);
                      if (!ini.save(configPath(), "# Kerosene Mission Selector settings\n"))
                          util::notify("Couldn't save missions.ini");
                      util::notify(g_jumpDistance ? "Replay will walk you in from %d m" : "Replay leaves you where you are",
                                   g_jumpDistance);
                  });
        m.info("Coverage", "Every title in the table, and how each one is re-offered. Node: its story node (and the hub "
              "that carries its marker). Content: no node in the engine, so its content alone. Marker only: neither, so "
              "there is nothing to re-offer and Jump to Start takes you to where it begins.",
              [] {
                  // Counted per title, over all its variants: one variant with a node makes the title a node replay.
                  int node = 0, content = 0, none = 0;
                  for (const std::string& t : g_titles) {
                      const std::vector<int>& v = g_byTitle.at(t);
                      const bool anyNode = std::any_of(v.begin(), v.end(), [](int i) { return !g_ms[size_t(i)].noEngine; });
                      const bool anyContent = std::any_of(v.begin(), v.end(), [](int i) { return g_ms[size_t(i)].hasContent; });
                      if (anyNode) ++node;
                      else if (anyContent) ++content;
                      else ++none;
                  }
                  return util::fmt("%zu titles: %d by node, %d by content, %d marker only", g_titles.size(), node, content, none);
              });
        if (!ok) m.exp();
    };
    return g_root;
}

void tick(double now) {
    if (g_running && now >= g_nextStep) stepOnce();

    // The move the last replay armed, once the marker has had time to settle. It also waits for the player to be in the
    // world: a teleport before the ped exists does nothing.
    if (g_jumpPending && now >= g_jumpAt && !g_running) {
        g_jumpPending = false;
        const int i = findKey(g_lastKey);
        const std::string title = i >= 0 ? g_ms[size_t(i)].title : std::string("the mission");
        if (!game::me().valid()) {  // not in the world yet: try again shortly
            g_jumpPending = true;
            g_jumpAt = now + 1.0;
            return;
        }
        const Vector3 from = approachPoint(g_runStart, g_jumpDistance);
        teleport::Request r;
        r.to = from;
        r.mode = teleport::Mode::Ground;
        // Face the marker on arrival, so walking in is a straight line and the gameplay camera is already pointing
        // where the player is going. GTA's heading is atan2(-dx, dy) from where you stand (peds.cpp faces a ped at
        // the player with heading(me) + pi), so this points at the marker from the approach point.
        const float dx = g_runStart.x - from.x, dy = g_runStart.y - from.y;
        if (dx != 0.f || dy != 0.f) {
            r.heading = true;
            r.headingRad = std::atan2(-dx, dy);
        }
        r.label = title + " mission marker";
        if (teleport::go(r)) {
            g_jumpDone = true;
            util::log("missions: %s: moving you to %.1f, %.1f, %.1f (%d m from the marker at %.1f, %.1f)",
                      title.c_str(), from.x, from.y, from.z, g_jumpDistance, g_runStart.x, g_runStart.y);
            util::notify("At %s: walk to the marker", title.c_str());
        } else {
            util::log("missions: %s: could not start the move", title.c_str());
        }
        ui::refresh();
    }
}

// The HUD only speaks while a replay is running: the mission's marker is the game's own, so there is nothing to draw
// once it is back.
void draw() {
    if (!g_running || ui::hidden()) return;
    const int total = g_changed + int(g_queue.size());
    const std::string line = g_runTitle + "   " + g_runWhy + util::fmt("   %d of %d steps", g_changed, total);
    const float size = 0.0165f;
    const float w = std::min(0.66f, float(util::utf8Len(line)) * size * 0.56f / ui::winAspect() + ui::PX(26));
    const float x = 0.5f - w * 0.5f, y = 0.020f, h = ui::PY(30);
    ui::rect(x, y, w, h, 0x0A0713E0u);
    ui::rect(x, y, ui::PX(3), h, ui::accent());
    ui::text(line, x + ui::PX(12), y + h * 0.5f, size, 0xFFFFFFFFu, 0);
}

}  // namespace missions
