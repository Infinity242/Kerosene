<a id="top"></a>

# Kerosene changelog

Kerosene was called Vice VI up to 0.4.2-alpha; entries before 0.5.0 use the old names.

Versions follow MAJOR.MINOR.PATCH with a tag while in development (`-alpha`, `-beta`). The version lives in
`src/version.h`; bump it and add an entry here for every build you hand out.

## Unreleased

Added
- **Mission Selector: replay Rockstar's own story missions from a finished save** (main menu, above Mission). Pick a
  mission, choose **Replay**, and its marker comes back on the map; walk into it and the game plays that mission again,
  cutscenes and all. **Restore** puts the story state back. The list is the game's own 103 titles, with every variant
  and the character each one belongs to.

  Why this works when a plugin "can't start a mission": a plugin can't launch a mission's own script, but it doesn't
  have to. A finished mission is hidden by the game's own story state: the mission's content is out of the engine's
  enabled set, its story node loses bit 0, and its completed bits (7 and 10) are set, so the story flow places no
  marker. Putting those back with the game's own story natives makes the engine admit the mission again and place its
  marker, and then the **game** starts the mission when you walk into it. That is what the PS5 mod
  [gta6-mission-replay](https://github.com/PhialsBasement/gta6-mission-replay) established; this is the same path on
  this build, with its published mission table.

  The steps run in the order that matters (content, then the nodes, then the completed bits last, so the node's
  re-queue finds the rest in place), one native every 50 ms so the menu never waits, and each run ends by reading the
  state back and saying what it now is. Only the steps that are needed are run, so a mission that merely lost its
  marker takes one call.

  **The five story natives are the only part that belongs to a game build.** They are in `src/builds/storystate.h`, as
  candidates translated from the PS5 build, and the page reports itself **not ready** (and changes nothing) until they
  are confirmed: `lab storynatives`, `storyprobe`, `storyflag` and `storycontent` do that on a real save in a few
  minutes, and `docs\DEVELOPING.md` has the procedure. Everything else in the path is content, not addresses: story
  keys and 16-byte content ids are the game's own hashes, so `data\missions_story.txt` is the same in every build.

  **All 103 titles are covered**, each by whichever route the game's story table allows: 93 by their story node (and
  the hub node that carries the marker), 8 by their content alone (the engine has no node for them), and 2 (Randy's
  Wish List, Take Out Kitty Litter) by neither, so their page offers Jump to Start to where the mission begins. The
  page states that coverage itself. A title with several variants (up to six) acts on the one your save finished, read
  from the story state and ranked by the table's own save, so a replay never re-offers a branch the save never
  reached. 16 missions are Jason-only or Lucia-only and say so.

  Replaying changes story state and **saving keeps the change**: Restore first, or keep a save from before.

Developers
- `src/missions.cpp` rewritten as the replay; `data\missions_story.txt` (new) is its table and
  `tools\make_missions_story.py` (new) rebuilds it from an updated one. `src/builds/storystate.h` (new) holds the only
  per-build numbers, and `src/lab.cpp` gained the four commands that identify them in game.
- A step is a native call with its arguments, the text it logs as, and whether it belongs to a Restore; the queue
  advances one step every 50 ms from `missions::tick` on the UI fiber, so a whole replay is a handful of frames.

## 0.9.2-alpha (2026-12-07)
