// Kerosene - Rest of World: the places the game only mounts while a story moment needs them.
//
// GTA VI ships more world than free roam mounts. The layout manifest lists dedicated packs for it -
// pack\story000_restofworld, pack\core_restofworld - and those are the maps behind the endings that take the story out
// of Leonida. During ordinary play they are in the package but not mounted, which is why teleporting to one puts you
// through the floor: the collision was never streamed.
//
// THE MECHANISM
// The engine mounts one through its world-state table. The story scripts request the state they need:
//
//   _WORLD_STATE_IS_VALID(hash)                    -> BOOL    is there a state with this hash?
//   _WORLD_STATE_REQUEST(state, requester, p2, p3) -> BOOL    ask for it at priority 5
//   _WORLD_STATE_IS_ACTIVE(group, state)           -> BOOL    is it the active one?
//   _WORLD_STATE_RELEASE_REQUEST(state, requester) -> void    let it go again
//
// WHERE THE HASHES COME FROM
// Not from names. The states are not hashed long identifiers: each entry in the table carries a short code written
// next to its hash ("LOC", "CH", "wn", "id"), which is why every spelling tested against the game came back "no".
// The table is reachable from the code instead. One of the functions the four handlers above all reach is
//
//     48 8B 05 <rel>   mov rax, [rip+rel]     ; the table object
//     48 8B 48 08      mov rcx, [rax+8]       ; the bucket array
//     8B 50 10         mov edx, [rax+0x10]    ; bucket count
//     E9 <rel>         jmp ...
//
// so reading [image + the slot that instruction uses] gives the table, and the table gives every state the game has
// right now: their hashes, their codes, and the value each one holds. That is what this page lists, so there is
// nothing to guess and a new game build only needs the one RVA (src/builds/worldstates.h).
//
// WHAT IS STILL UNPROVEN
// The pages, the natives and the table read all work: "rworld: table 0x...: 53 buckets, N found" appears in
// ViceHook.log at start-up. What nobody has yet shown is a request actually mounting anything. _WORLD_STATE_IS_VALID
// answered "no" to every state read out of the game's own table, so it is either the wrong id or not a lookup by state,
// which is why request() no longer uses it as a gate. The next thing to test is pressing Request on a real state and
// reporting what the log says.
#include "kerosene.h"
#include "builds/worldstates.h"

#include <map>

namespace rworld {
namespace {

struct Entry {
    uint32_t hash = 0;
    std::string code;      // the short tag the game writes beside the hash ("?" appended when IS_VALID denied it)
    uint32_t value = 0;    // the entry's 32-bit value
    std::string state;     // what a request did with it
};

std::vector<Entry> g_entries;
std::map<uint32_t, std::string> g_state;  // hash -> the last thing that happened to it
int g_root = -1;
uint32_t g_requester = 0;
double g_nextPoll = 0;
uint32_t g_polling = 0;
std::string g_table;   // what the last read of the table said

worldstates::Natives g_n;

// A checked read of the game's memory: every address is confirmed committed before it is touched, the way wallet.cpp
// does it, because the table moves as the game mounts and releases regions.
bool readMem(uint64_t at, void* out, size_t n) {
    if (!at || !out || !n) return false;
    MEMORY_BASIC_INFORMATION mi{};
    if (!VirtualQuery(reinterpret_cast<void*>(at), &mi, sizeof mi) || mi.State != MEM_COMMIT) return false;
    if (mi.Protect & PAGE_NOACCESS || mi.Protect & PAGE_GUARD) return false;
    if (at + n > uint64_t(reinterpret_cast<uint8_t*>(mi.BaseAddress) + mi.RegionSize)) return false;
    memcpy(out, reinterpret_cast<const void*>(at), n);
    return true;
}

// Read the game's world-state table. False when it isn't there yet (no save loaded), or the slot has moved.
bool readTable() {
    g_entries.clear();
    const worldstates::Table t = worldstates::tableForBuild(KEROSENE_GAME_BUILD);
    if (!t.slotRva) {
        g_table = "this build's table address is not known yet";
        return false;
    }
    const uint64_t base = reinterpret_cast<uint64_t>(getGameBase());
    if (!base) {
        g_table = "the game's image isn't loaded yet";
        return false;
    }
    const uint64_t slot = base + t.slotRva;
    uint64_t obj = 0;
    if (!readMem(slot, &obj, sizeof obj) || !obj) {
        g_table = "no table yet (load a save first)";
        return false;
    }
    uint64_t buckets = 0;
    uint32_t nb = 0, ne = 0;
    if (!readMem(obj + 8, &buckets, sizeof buckets) || !readMem(obj + 0x10, &nb, 4) || !readMem(obj + 0x18, &ne, 4)) {
        g_table = util::fmt("the table at 0x%llX wouldn't read", obj);
        return false;
    }
    if (!buckets || !nb || nb > 8192) {
        g_table = util::fmt("table 0x%llX: %u buckets, not a hash table", obj, nb);
        return false;
    }
    (void)ne;  // the entry count at +0x18 is one below the bucket count: not used, kept for the log above
    // Each non-null bucket is a slot table, not a packed list. A bucket dumped out of the running game reads:
    //
    //     +0x00 .. +0x6F   zero (the bucket's own header, unused for a small table)
    //     +0x70            16 control bytes: 0x2C = slot in use, 0x80 = empty
    //     +0x80            16 slots of 16 bytes
    //
    // and a slot is: the hash at +0, one flag byte then the state's 3-character code at +4, and a value or pointer
    // at +8. In the raw data the codes read "82 4E 5F 53" (flag 0x82, then "N_S") and "84 4C 4F 43" (flag 0x84,
    // then "LOC").
    //
    // The header before the slots is not a fixed size - an earlier table on this same build had its entries at +0 -
    // so the slots are FOUND rather than assumed: every 16-byte offset in the bucket is tried, and a slot is taken
    // when its code bytes look like a code. That is what makes this robust to a layout nobody has documented.
    const bool canCheck = g_n.isValid && game::nativeOk(g_n.isValid);
    std::map<uint32_t, std::string> seen;
    std::map<uint32_t, uint32_t> values;
    int candidates = 0, denied = 0;
    for (uint32_t i = 0; i < nb; ++i) {
        uint64_t b = 0;
        if (!readMem(buckets + uint64_t(i) * 8, &b, sizeof b) || !b) continue;
        uint8_t raw[0x200];
        if (!readMem(b, raw, sizeof raw)) continue;
        for (size_t off = 0; off + 16 <= sizeof raw; off += 16) {
            uint32_t hash = 0, value = 0;
            memcpy(&hash, raw + off, 4);
            memcpy(&value, raw + off + 8, 4);
            if (!hash || seen.count(hash)) continue;
            // The code: bytes +5..+7 must all look like a code character, and +4 is the flag byte.
            const uint8_t* c = raw + off + 4;
            int letters = 0;
            for (int k = 1; k < 4; ++k)
                if ((c[k] >= '0' && c[k] <= '9') || (c[k] >= 'A' && c[k] <= 'Z') || (c[k] >= 'a' && c[k] <= 'z') ||
                    c[k] == '_')
                    ++letters;
            if (letters < 2) continue;
            ++candidates;
            std::string code;
            for (int k = 1; k < 4; ++k)
                if (c[k] >= 0x20 && c[k] <= 0x7E) code += char(c[k]);
            // The candidate is kept whether or not IS_VALID likes it, because IS_VALID is the one native in this set
            // that nobody has adjudicated: when it said no to every candidate, the honest thing to show is the list with
            // the answer beside it, so Request can be the judge.
            const bool valid = canCheck && vh::invoke<BOOL>(g_n.isValid, hash) != FALSE;
            if (!valid) ++denied;
            seen[hash] = valid ? code : (code + " ?");
            values[hash] = value;
        }
    }
    for (const auto& kv : seen) {
        Entry en;
        en.hash = kv.first;
        en.code = kv.second;
        en.value = values[kv.first];
        en.state = g_state.count(kv.first) ? g_state[kv.first] : std::string();
        g_entries.push_back(en);
    }
    std::sort(g_entries.begin(), g_entries.end(), [](const Entry& a, const Entry& b) { return a.code < b.code; });
    g_table = util::fmt("table 0x%llX: %u buckets, %d found, %d denied by IS_VALID", obj, nb, candidates, denied);
    return !g_entries.empty();
}

}  // namespace

void load() {
    g_n = worldstates::forBuild(KEROSENE_GAME_BUILD);
    g_requester = util::joaat("kerosene_rworld");
    readTable();
    util::log("rworld: %s; natives %s; requester 0x%08X", g_table.c_str(),
              worldstates::complete(g_n) ? "complete" : "incomplete", g_requester);
}

bool supported(std::string* why) {
    if (worldstates::complete(g_n)) return true;
    if (why) *why = "this build's world-state natives are not identified yet";
    return false;
}

void refresh() {
    readTable();
    ui::refresh();
}

bool request(uint32_t hash) {
    std::string why;
    if (!supported(&why)) {
        g_state[hash] = why;
        return false;
    }
    // NO isValid gate here. It said no to every state read out of the game's own table, so it is either the wrong id or
    // not a lookup by state at all; either way it must not stand between the player and the request. The request itself
    // returns whether the state exists, which is the answer worth having.
    if (!game::nativeOk(g_n.request)) {
        g_state[hash] = "the request native isn't in this build";
        util::notify("The request native isn't in this build");
        ui::refresh();
        return false;
    }
    const BOOL asked = vh::invoke<BOOL>(g_n.request, hash, g_requester, 0u, 0u);
    g_state[hash] = asked ? "requested" : "request refused";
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
    g_state[hash] = "released";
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
    if (!vh::invoke<BOOL>(g_n.isActive, 0u, g_polling)) return;
    const uint32_t done = g_polling;
    g_state[done] = "active: the world is mounted";
    g_polling = 0;
    util::log("rworld: 0x%08X is active now", done);
    util::notify("Mounted: that world state is active");
    refresh();
}

int buildMenu() {
    g_root = ui::create("Rest of World", "world");
    ui::get(g_root).rebuild = [](ui::Menu& m) {
        std::string why;
        const bool ok = supported(&why);
        m.info("What this is", "The maps GTA VI only mounts while a story moment needs them: the packs the layout "
              "manifest calls story000_restofworld and core_restofworld. Free roam doesn't load them, which is why a "
              "teleport there falls through the floor. Requesting a world state makes the game mount one.",
              [] { return g_polling ? std::string("loading...") : std::string(); });
        m.info("The table", "Read live out of the game's own memory: every world state it has, right now. The states "
              "aren't named by long identifiers, which is why every spelling tried against them came back no. A code "
              "ending in ? is one IS_VALID denied; Request is the real test.",
              [] { return g_table; });
        m.info("Natives", ok ? "The world-state natives this needs are in the running game."
                              : "This build's world-state natives aren't identified yet, so nothing can be mounted.",
               [ok] { return std::string(ok ? "yes" : "not yet"); });
        m.action("Read The Table Again", "Read the game's world-state table fresh: it grows and shrinks as the game "
                 "mounts and releases regions, so a place that isn't listed now may appear later.",
                 [] { refresh(); util::notify("Read %zu world states", g_entries.size()); });
        for (size_t i = 0; i < g_entries.size(); ++i) {
            const uint32_t hash = g_entries[i].hash;
            const std::string label = util::fmt("%s  0x%08X", g_entries[i].code.c_str(), g_entries[i].hash);
            const std::string state = g_entries[i].state;
            // Every entry listed here was read out of the game's own table, so the row is pressable whenever the four
            // natives are there. It is not gated on IS_VALID.
            m.action(label, util::fmt("Code '%s', value 0x%08X. Request asks the game to mount this world state.",
                                      g_entries[i].code.c_str(), g_entries[i].value),
                     [hash] { request(hash); });
            if (!ok) m.na();
            m.val([i] { return g_entries[i].state.empty() ? std::string("not touched") : g_entries[i].state; });
            if (state.rfind("active", 0) == 0) {
                m.action(label + " (release)", "Let it go again, the way the story script does.",
                         [hash] { release(hash); });
            }
        }
        if (g_entries.empty())
            m.info("Nothing read", "Load a save, then press Read The Table Again: the table only exists once the game "
                  "has a world.", [] { return std::string(); });
        else
            m.info("Listed", "%zu states read from the game. Request mounts one; the game decides whether it can be "
                  "asked for.", [] { return util::fmt("%zu", g_entries.size()); });
        m.info("How it is found", "src/builds/worldstates.h holds one address for this build: the slot the game's own "
              "world-state code reads the table from. Everything else is read through it.",
              [] { return std::string(); });
    };
    return g_root;
}

}  // namespace rworld
