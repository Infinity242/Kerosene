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
//   flagClear(key, bit)           clears a completed bit (7 or 10) and re-queues the node in the story flow
//   flagSet(key, bit)             sets that bit again: Restore of a clear
//
// The two raw ids below are the PS5 build 01.002.001's, translated from ITS OWN native ids (04a918b0, 03cd6c10,
// 03cce580, 03cd8a00, 03cd4ac0) through ViceHook's crossmap for that build. GTA VI native ids are a build's own, so
// they do not carry over: on this build they are a STARTING POINT that `lab sflag`, `lab scontent` and `lab snode`
// check one at a time, in game, and replace here once they read back what they should. Until then the page says which
// hand is still missing rather than changing story state it can't confirm.
#pragma once
#include <cstdint>

namespace storystate {

struct Natives {
    const char* build = "";
    uint64_t flagRead = 0;    // (key, bit) -> the bit
    uint64_t nodeOn = 0;      // (key, on)
    uint64_t contentOn = 0;   // (id lo, id hi, on)
    uint64_t flagClear = 0;   // (key, bit)
    uint64_t flagSet = 0;     // (key, bit)
    const char* source = ""; // where the ids came from, and how far they were confirmed
};

// Xbox Series 1.0.2.1: translated from the PS5 build's ids, NOT yet checked in game. Everything the replay would call.
inline Natives forBuild(uint32_t stamp) {
    Natives n;
    if (stamp != 1794606036u) return n;  // no table: the page says the build isn't known
    n.build = "Xbox Series 1.0.2.1";
    // ViceHook's crossmap of the PS5 build 01.002.001 -> this build. Verified ones first; the rest are candidates.
    n.flagRead = 0;    // PS5 03cd4ac0
    n.nodeOn = 0;      // PS5 03cd6c10
    n.contentOn = 0;   // PS5 04a918b0
    n.flagClear = 0;   // PS5 03cce580
    n.flagSet = 0;     // PS5 03cd8a00
    n.source = "PS5 01.002.001 ids, crossmap candidates for 1.0.2.1: checked in game with `lab storynatives`, "
               "`lab storyflag`, `lab storyid`, `lab storyprobe`, `lab storycontent`";
    return n;
}

// True when every id the replay needs is present (0 = still a candidate).
inline bool complete(const Natives& n) {
    return n.flagRead && n.nodeOn && n.contentOn && n.flagClear && n.flagSet;
}

}  // namespace storystate
