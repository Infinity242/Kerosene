<a id="top"></a>

# Kerosene changelog

Kerosene was called Vice VI up to 0.4.2-alpha; entries before 0.5.0 use the old names.

Versions follow MAJOR.MINOR.PATCH with a tag while in development (`-alpha`, `-beta`). The version lives in
`src/version.h`; bump it and add an entry here for every build you hand out.

## Unreleased

Added
- **Mission Selector** (main menu, above Mission): the missions in `Kerosene\missions.txt`, by chapter, searchable,
  nearest first, favourites, not done yet and recent, each with its own page. GTA VI 1.0.2.1 has no mission,
  checkpoint or script-flow native (`docs\KNOWN-LIMITS.md`), so nothing here starts a mission; everything around one
  is here, on calls already checked in game:
  - **Jump to Start** goes through the menu's own landing (`teleport.cpp`): you arrive on the ground (or on the water)
    once its collision has loaded, never under it, and the mission becomes the current one;
  - **the current mission on the game's map**: its spot as one of the game's own blips (`engine::blips`, the calls
    behind Visuals > Game Minimap Blips), remade if the game drops it, taken off when the mission changes or the
    marker is switched off (EXP: a plugin-made blip on the map is the same call Game Minimap Blips uses);
  - **Apply The Mission's Scene**: its time of day and weather (`weather.cpp`: set at once and kept), its weapon set
    (the game's own loadouts) and its vehicle, made clear of you on the ground through the Vehicle Spawner's creation
    path (EXP: the scene switches are the ones the menu already uses; that a mission's own scene matches the file is
    the file's business);
  - **the HUD line**: the current mission's name and how far it is, and one "You're at ..." when you get there
    (switched off with Clean Recording Mode like everything else);
  - **Set This Spot From Here**: the spot a community-placed list gets wrong, saved to `missions_fixes.txt` the way
    Locations > Fix Last Location saves a place (no 5 km guard means the spot can be set from anywhere once);
    **Mark Done** and favourites are kept in `missions.ini`.
  No native is called by the list, the page or the HUD: `mission.cpp` is on the hook layer only for the vehicle
  (a job, like the spawner) and the scene switches. The 12 shipped rows are a **starter**: each is a real place in
  `locations.txt` (Jason's house, the casino, the prison, the raceway...), so the page works before anything is
  extracted, but they are not the game's own missions and say so on every page.
- **`tools\extract_missions.py`**: rebuilds `missions.txt` from your own game files (vicerpf `ls` over the archives,
  mission folders by pattern, chapter from the folder above, names from `--names`, spots from `--positions`), or
  writes place-anchored rows with `--from-locations data\locations.txt` when there are no game files to read. GTA VI's
  mission archive layout isn't public yet, so `--pattern` is a documented switch rather than a guess.
- Menu Settings > Reload Data Files reads `missions.txt` too.
- **Missions you can play** (Mission Selector > Start Mission). The game's own story missions still can't be started
  from a plugin in 1.0.2.1, so Kerosene runs its own: the spot, the kind and the clock come from `missions.txt`, and a
  run plays as one of five kinds. **Eliminate** puts down the targets around the spot, **Rampage** more of them against
  a clock, **Survive** holds the spot while they come in waves, **Delivery** takes the mission's car to a drop 350 m out,
  and **Hit** is one hard target that shoots back. Passing pays cash through the game's own wallet code and marks the
  mission done in `missions.ini`; failing (you go down, you leave the area, or the clock runs out) costs nothing. Either
  way the run's own peds and car are taken out of the world, so nothing is left behind. Ten playable missions ship with
  it, on spots that are already checked places (the prison, the casino, the raceway, the airfield, the mountain).
  Built only from calls already in the menu: ped creation through Kerosene's own path, the game's weapon sets, its
  combat tasks, its blips, the landing, the wallet. The objective is read once every 0.25 s on the UI fiber and the
  opposition is created on the worker fiber, so the menu never waits on it.

Developers
- `src/missions.cpp` (new), `data/missions.txt` (new): the module, its data and the three files it writes
  (`missions_fixes.txt`, `missions.ini`). `src/main.cpp` builds the page, loads the list at start, ticks it and draws
  its HUD line; `src/kerosene.h` has the declarations.
- The marker uses `engine::blips::addAt` / `setIcon` / `exists` / `remove` (`src/engine_vicehook.cpp`), the calls the
  blip lab checked in game; nothing new was added to the engine layer for it.
- `src/missionrun.cpp` (new) holds the run: its kinds, its clock, its pass and fail, and the clean-up. `missions.cpp`
  has the Start Mission / Stop Mission rows, `kerosene.h` declares the module and `main.cpp` ticks and draws it beside
  the selector. Targets cross between the fibres in one list under a mutex, so the UI fiber never reads a half-written
  spawn.

## 0.9.2-alpha (2026-12-07)
