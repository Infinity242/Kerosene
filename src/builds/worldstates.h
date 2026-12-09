// Kerosene - the game's world-state natives and table address, per build: the only part of Rest of World that
// belongs to one build.
//
// A "world state" is the engine's name for "mount this part of the world". The story scripts request one when a
// mission needs a region that free roam doesn't stream (the packs the layout manifest calls story000_restofworld and
// core_restofworld), and release it afterwards. So mounting one of those places is a request, not an address:
//
//   isValid(state)                        -> BOOL   is there a state with this hash?  (read-only, safe to ask)
//   request(state, requester, p2, p3)     -> BOOL   mount it at priority 5; true when the state exists
//   isActive(group, state)                -> BOOL   is it the active one now?
//   release(state, requester)             -> void   let it go again
//
// The ids below are from OpenRage's native list for this exact build (GTA VI Xbox 1.0.2.1, merged 2026-11-29), which
// records an rva and an argument count for each of its 6,829 natives. Three of the four are marked "adjudicated (A)",
// and the evidence on each describes the same table lookup, the same priority 5, and scripts passing
// GET_HASH_OF_THIS_SCRIPT_NAME as the requester - which is exactly how Kerosene uses them.
//
// isValid is the one that is NOT adjudicated, and in game it answered "no" to every state that was read out of the
// game's own table. So request() no longer uses it as a gate; the request itself reports whether the state exists.
#pragma once
#include <cstdint>

namespace worldstates {

struct Natives {
    const char* build = "";
    uint64_t isValid = 0;    // (state) -> BOOL
    uint64_t request = 0;    // (state, requester, p2, p3) -> BOOL
    uint64_t isActive = 0;   // (group, state) -> BOOL
    uint64_t release = 0;    // (state, requester) -> void
    const char* source = "";
};

// Xbox Series 1.0.2.1.
inline Natives forBuild(uint32_t stamp) {
    Natives n;
    if (stamp != 1794606036u) return n;  // no table: the page says the build isn't known
    n.build = "Xbox Series 1.0.2.1";
    //   id                    rva          role       its label in the list
    //   0xB10C245BE06C34AA    0x03CD9F60   isValid    SCRIPT::_WORLD_STATE_IS_VALID          (Hash) -> BOOL
    //   0xAAFE785D7DF794DE    0x03CDA010   request    SCRIPT::_WORLD_STATE_REQUEST          (Hash, int, Hash, Hash) -> BOOL
    //   0x421665A2B8669A5F    0x03CD9F00   isActive   SCRIPT::_WORLD_STATE_IS_ACTIVE         (Hash, Hash) -> BOOL
    //   0x684AEED2590D8249    0x03CD9FC0   release    SCRIPT::_WORLD_STATE_RELEASE_REQUEST   (Hash, int) -> void
    n.isValid = 0xB10C245BE06C34AAull;
    n.request = 0xAAFE785D7DF794DEull;
    n.isActive = 0x421665A2B8669A5Full;
    n.release = 0x684AEED2590D8249ull;
    n.source = "OpenRage's GTA VI Xbox 1.0.2.1 native list: rva, argument count and the handler's own behaviour "
               "recorded per entry; three of the four are adjudicated.";
    return n;
}

// True when every id Rest of World needs is present.
inline bool complete(const Natives& n) {
    return n.isValid && n.request && n.isActive && n.release;
}

// Where the table lives, per build.
//
// The states' hashes are not hashed names - each entry carries a short code instead ("LOC", "CH", "wn", "id"), which
// is why samples of long spellings all came back "no". So the page reads the table out of the game's memory rather
// than testing names, and the only address it needs is the slot the game's own world-state code reads it from:
//
//   rva 0x03CDA960 (a function all four _WORLD_STATE_* handlers reach):
//       48 8B 05 <rel32>   mov rax, [rip+rel]    ; the table object
//       41 89 D1           mov r9d, edx
//       41 89 C8           mov r8d, ecx
//       48 8B 48 08        mov rcx, [rax+8]      ; the bucket array
//       8B 50 10           mov edx, [rax+0x10]   ; bucket count
//       E9 <rel32>         jmp ...
//
// The rel32 at rva 0x03CDA960 resolves to rva 0x092DF768, and [image + 0x092DF768] is the table object. Confirmed in
// the running game: the object's +8/+0x10/+0x18 read as a bucket array, a bucket count (53, then 103 as the game
// mounted more regions) and an entry count one below it.
//
// WHAT IS NOT KNOWN: the size of a bucket's header. One table on this build had its entries at +0 of the bucket; a
// later one had zero up to +0x6F, 16 control bytes at +0x70 and slots from +0x80. So src/rworld.cpp scans every
// 16-byte offset inside a bucket rather than assuming one.
struct Table {
    uint64_t slotRva = 0;  // rva of the pointer to the world-state table in the game's image
    const char* source = "";
};

inline Table tableForBuild(uint32_t stamp) {
    Table t;
    if (stamp != 1794606036u) return t;
    t.slotRva = 0x092DF768ull;
    t.source = "instruction at rva 0x03CDA960 (48 8B 05 rel32) resolves to rva 0x092DF768; read in game";
    return t;
}

}  // namespace worldstates
