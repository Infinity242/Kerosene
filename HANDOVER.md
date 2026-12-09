# Handover: Mission Selector fixes + Rest of World

This branch is `otium/mission-selector` rebased onto `main` as one clean handover, with the dead data file
dropped. It contains two pieces of work.

## 1. Mission Selector: fixes after the merge

PR #4 shipped the selector. Testing it on a real 100% save then found three faults, all fixed here.

**The replay was clearing two bits, and the native re-queues once per call.**
`03cce580` (`_CLEAR_SCRIPT_CONTENT_STATE`) clears a flag **and re-queues the node** in the story flow. The
replay called it for bit 7 and again for bit 10, so a mission could be queued twice. The reference mod's own
data settles which bit matters: across all 132 missions on a finished save, bit 7 (completed) is set on nearly
all of them while bit 10 (hidden) is set on a handful, and its recorded step list for The Cartel Heist is a
single `03cce580(e9816d77,7)`. So bit 7 is cleared once and always, and bit 10 only when the read says it is
set.

**A finished mission needs only that one clear.** The replay also turned the content on and the node and hub
node on, every time. On a save that finished the mission those are already on, and
`_SET_DISCOVERY_LOCATION_ENABLED` on a node that is already on resets its location state. A mission the table
marks `live` (finished on the save the table was built from) now gets exactly one step: clear bit 7. A mission
that was never finished still gets content, node and hub, because for it they really are missing.

**The flag reader is advisory only.** `_IS_STATE_FLAG_OF_CONTENT_LOCATION_SET` is the one native in the set
that is not adjudicated, and in game it reported `bit 7 clear` for The Cartel Heist on a 100% save, where the
mission is certainly completed. Planning from that read skipped the only step that mattered. The bits are now
cleared unconditionally (clearing a clear bit costs nothing) and the read is used for the log and the page
only.

**Also**: the jump after a replay is off by default (`Approach Distance`, 0-500 m) because the reference mod
does not move the player at all; the teleport is deferred ~3 s so the story flow can place the marker first;
and the arrival faces the marker.

### Known open fault

The Cartel Heist starts from its restored marker and then fails the player for going the wrong way on a route
it did not give. Single clear, one step, no teleport, matching the reference mod's recorded steps exactly, and
it still fails. **This is not fixed.** The next thing to read is the mission's live flag word out of memory
rather than trusting the reader native: `scan5.exe` finds the story keys, and the record layout is the
remaining puzzle. The reference mod's `payload/core/replay.c` and `engine.c` are the best guide to the shape.

## 2. Rest of World (new)

GTA VI ships more world than free roam mounts. The layout manifest lists packs for it
(`pack\story000_restofworld`, `pack\core_restofworld`) and those are the maps behind the endings that leave
Leonida. Teleporting into one drops you through the floor because the collision was never streamed.

The engine mounts one through its **world-state** table. The four natives are in `src/builds/worldstates.h`,
taken from OpenRage's native list for this build (three adjudicated):

```
_WORLD_STATE_IS_VALID(hash)                    -> BOOL
_WORLD_STATE_REQUEST(state, requester, p2, p3) -> BOOL
_WORLD_STATE_IS_ACTIVE(group, state)           -> BOOL
_WORLD_STATE_RELEASE_REQUEST(state, requester) -> void
```

**The hashes are not hashed names.** Every long spelling tested against the game came back "no" because each
entry carries a short code written beside its hash instead (`LOC`, `CH`, `wn`, `id`). So the page reads the
table out of the game's memory instead of guessing:

- One function all four handlers reach does `mov rax, [rip+rel]` and then reads a bucket array and count off
  it. That rel32 resolves to **rva 0x092DF768**, and `[image + 0x092DF768]` is the table object. Verified in
  game: its `+8`/`+0x10`/`+0x18` read as a bucket array, a bucket count and an entry count.
- A bucket is a **slot table**, not a packed list. A bucket dumped from the running game reads zero up to
  `+0x6F`, then 16 control bytes at `+0x70` (`0x2C` = slot in use, `0x80` = empty), then 16 slots of 16 bytes
  at `+0x80`. A slot is the hash at `+0`, one flag byte then the 3-character code at `+4`, and a value or
  pointer at `+8`.
- **The header before the slots is not a fixed size** (an earlier table on the same build had its entries at
  `+0`), so the page scans every 16-byte offset and takes a slot when its bytes `+5..+7` look like a code. It
  reports what it found.

### Where this stands

Pages, natives and the table read all work; `rworld: table 0x... : 53 buckets, N found` appears in
`ViceHook.log` at start-up. What is **not** proven is that a request mounts anything: `IS_VALID` said no to
every candidate, so it is either the wrong id or not a lookup by state, and the `isValid` gate was removed from
`request()` so a request can be tried directly. Nobody has yet pressed Request on a real state and reported
what the game did. **That is the first thing to test.**

### The helper used to find it

`src/builds/worldstates.h` holds the one RVA. The scans that produced it were built with MSVC and are not in
the repo; they are `scan7.c` (find the call target the four natives share), `scan8.c` (dump the function and
resolve RIP-relative operands), `scan9.c` (read the table object), `scan10.c`/`scan14.c` (dump a bucket) and
`scan13.c` (list entries). Their method is described above well enough to redo it.

## Testing notes

- The plugin only ticks once a save is loaded; before that no `[Kerosene]` lines appear at all.
- `data\missions_story.txt` is still required for the selector. `data\worldstates.txt` is **not** used and
  should not be shipped.
- The game file-locks `Kerosene.asi`: stop the game before copying a new build in.
