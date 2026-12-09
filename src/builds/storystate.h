// Kerosene - the game's story-state natives, per build: the only part of Mission Replay that belongs to one build.
//
// Everything else in the replay path is content, not addresses: a mission's story key and its 16-byte content id are
// hashes the game looks up in its own tables, so they are the same in every build; the checks read the story state
// back through these same natives. So a new build needs five ids and nothing else.
//
// What each one does (names are the PS5 mod gta6-mission-replay's, which found them in the game's own scripts):
//   flagRead(key, bit)            reads one bit of the mission node's flag word
//   nodeOn(key, on)               bit 0: the story may offer this mission
//   contentOn(id, on)             puts the mission's content in the game's enabled set (two cells), or takes it out
//   flagClear(key, bit)           clears a completed bit (7 or 10) and RE-QUEUES the node in the story flow
//   flagSet(key, bit)             sets that bit again: Restore of a clear
//
// The five ids are NOT translated from the PS5 build's native ids - those are a build's own and do not carry over.
// They were found by RVA instead: the handlers sit at the SAME relative addresses on this build as on the PS5 build the
// reference mod documents, and OpenRage's native list for this exact build names the function at each RVA. That is
// why the rvas here match the PS5 ones exactly while the ids do not.
//
// HOW FAR IT IS CONFIRMED
//   - the handler at rva 0x03CD4AC0 was read in the running game: its bytes start 56 57 48 83 EC 28 83 79 10 00, a
//     cmp dword [rcx+0x10], 0, so it really is a flag-bit read of a bitset at the record's +0x10;
//   - the five ids are accepted by the running game and `story natives complete` is logged at start-up.
// NOT confirmed: that flagRead reports the COMPLETED bit correctly. In game it answered "bit 7 clear" for The Cartel
// Heist on a 100% save, where that mission is certainly finished. So the replay does not plan from it any more: it is
// advisory, for the log and the page, and the clears are issued unconditionally. See src/missions.cpp.
#pragma once
#include <cstdint>

namespace storystate {

struct Natives {
    const char* build = "";
    uint64_t flagRead = 0;    // (key, bit) -> the bit
    uint64_t nodeOn = 0;      // (key, on)
    uint64_t contentOn = 0;   // (id lo, id hi, on)
    uint64_t flagClear = 0;   // (key, bit)  - clears the bit AND re-queues the node: call it once
    uint64_t flagSet = 0;     // (key, bit)
    const char* source = ""; // where the ids came from, and how far they were confirmed
};

// Xbox Series 1.0.2.1.
inline Natives forBuild(uint32_t stamp) {
    Natives n;
    if (stamp != 1794606036u) return n;  // no table: the page says the build isn't known
    n.build = "Xbox Series 1.0.2.1";
    //   rva          this build  role      its label in OpenRage's list
    //   0x03CD4AC0   0x03CD4AC0  flagRead  MISC::_IS_STATE_FLAG_OF_CONTENT_LOCATION_SET  (Hash, int) -> BOOL
    //   0x03CD6C10   0x03CD6C10  nodeOn    MISC::_SET_DISCOVERY_LOCATION_ENABLED
    //   0x04A918B0   0x04A918B0  contentOn MISC::_SET_UNLOCKED_BY_GUID
    //   0x03CCE580   0x03CCE580  flagClear MISC::_CLEAR_SCRIPT_CONTENT_STATE
    //   0x03CD8A00   0x03CD8A00  flagSet   MISC::_SET_POI_FLAG
    //
    // The reader's own evidence settles the record layout: a bit test against a bitset at the location record's
    // +0x10 (the PS5 notes say +0x18; the handler's own bytes show +0x10, which is what these five read and write).
    // Argument counts line up with what the replay pushes: 2 for read/clear/set, 2 for node on, 3 for content on.
    n.flagRead = 0x1F246A04BDDA99AEull;    // MISC::_IS_STATE_FLAG_OF_CONTENT_LOCATION_SET (rva 0x03CD4AC0)
    n.nodeOn = 0x480014E54CD33903ull;      // MISC::_SET_DISCOVERY_LOCATION_ENABLED        (rva 0x03CD6C10)
    n.contentOn = 0x7467DC6EF5A16C74ull;   // MISC::_SET_UNLOCKED_BY_GUID                  (rva 0x04A918B0)
    n.flagClear = 0xC663AE0D5D968A80ull;   // MISC::_CLEAR_SCRIPT_CONTENT_STATE            (rva 0x03CCE580)
    n.flagSet = 0xF7049FB4CE6EA969ull;     // MISC::_SET_POI_FLAG                          (rva 0x03CD8A00)
    n.source = "same RVAs as PS5 01.002.001, named by OpenRage's GTA VI Xbox 1.0.2.1 native list; handler bytes "
               "read in game at rva 0x03CD4AC0, ids accepted in game (`story natives complete` in ViceHook.log)";
    return n;
}

// True when every id the replay needs is present (0 = still a candidate).
inline bool complete(const Natives& n) {
    return n.flagRead && n.nodeOn && n.contentOn && n.flagClear && n.flagSet;
}

}  // namespace storystate
