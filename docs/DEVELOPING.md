# Developing Kerosene

How Kerosene is built and where its data comes from. For install and use, see the [README](../README.md).

## Data files (`mods\Kerosene\`)

| File | |
|---|---|
| `vehicles.txt`, `peds.txt` | `category|model name` (optional `|0xKEY`). Missing files fall back to a built-in copy. A vehicle's optional 4th column is a version: `name=Police Lowline;presets=0x25A217E7,...` (the game's presets, the next one each spawn; `research/vehicles/NOTES.md`) |
| `vehicles_captured.txt` | vehicles added with Add Current Vehicle to List: `Captured|model|0xKEY|preset=0x...;items=0x...,...;kind=police` (0.9.2; older ones may still be at the end of `vehicles.txt`) |
| `bookmarks.txt` | `name|x|y|z|heading` |
| `missions.txt` | Mission Selector's list: `id|chapter|kind|name|x|y|z|time|weather|vehicle|weapons|flags|note` (`0 0 0` or flags `noposition`: no spot yet; `time` HH:MM; `weather` a type `weather.cpp` knows; `vehicle` a model name; `weapons` Basic / Gunslinger / Heavy / Stealth or 0-3). `tools/extract_missions.py` rebuilds it from your game files, or writes place-anchored rows with `--from-locations data\locations.txt` |
| `missions_fixes.txt` | exact mission spots saved with Mission Selector > Set This Spot From Here: `id|x|y|z` |
| `missions.ini` | Mission Selector's own state: favourites (`fav.<id>`), what's done (`done.<id>`), `recent`, `last`, and the `hud` / `marker` switches |
| `loadouts.txt` | your loadouts: `name|weapon hash,weapon hash,...` (hex), written by Weapons > Loadouts |
| `scenarios.txt` | `Label|0xHASH` for NPC scenarios |
| `settings.ini` | menu position, colours, hotkeys (`menu_key`, `clean_key`, `ghost_key`, `noclip_key`, `first_person_key`), First Person in vehicles (`first_person_vehicles`), Christmas snow on / off (`snow`), noclip speed and transparency, the selected theme (`theme_file`), speedometer (`speedo_*`), Visuals (`vis_*`), experimental lock, and the freecam camera hash once found |
| `banner.png` | header logo; `titles\<menu>.png` (1024x128, transparent) adds per-menu title art. `pricedown\` holds the heading letters |
| `outfits.ini` | saved Wardrobe outfits |
| `locations.txt` | the 1,414 named places of Locations (region, district, category, flags); add your own lines |
| `locations_fixes.txt` | exact spots saved with Locations > Fix Last Location (they also calibrate the rest) |
| `themes\*.ini` | custom themes (colours, sizes, PNG images, frame, effects); see `themes\README.txt` |
| `state.ini` | runtime state used after a hot reload: the freecam camera, noclip and your bodyguards |

### Exact categories from your game files

Needs Python 3 and [vicerpf](https://github.com/0x000NULL/vicerpf):

```
python tools\extract_models.py "D:\path\to\your GTA VI folder" --out "%LOCALAPPDATA%\victory\mods\Kerosene"
```

Then *Menu Settings > Reload Data Files* (or restart).

Mission Selector's list comes the same way, from the mission folders: `python tools\extract_missions.py "D:\path\to\your GTA VI folder" --out data`. Its `--pattern`, `--names` and `--positions` options are described at the top of the script; without positions every row has no spot until you save one in game.

## How it's organised

`src/version.h` (version), `core.h` (the hook-free core: `util` / `jobs` / `models` / `ui`), `engine.h` (what
features need from the game, in Kerosene's own types), `engine_vicehook.cpp` (the only place engine calls become
ViceHook natives), `builds/` (numbers that belong to one game build, picked at runtime), `kerosene.h` (core + the
hook, for files not yet moved), one file per feature area, `main.cpp` (entry, two script fibers). Features on the
engine can't call natives at all; `src/ENGINE.md` explains moving a feature, adding a build or swapping the hook,
and `python tools/check_layers.py` shows how far the move has got. Slow work (spawning, model loading, ground
probing) runs on a second fiber so the menu never freezes. `tests/sim` runs the whole plugin against a
simulated game and checks every native call's cell count against the NativeDB (`tests/sim/run_sim.sh`). It also
plays the game's side of the issues it guards: a second start of the plugin (#9), a sinking spawn and parked cars (#8),
combat, damage and relationship groups for the bodyguards (#10). `KEROSENE_SIM_LAYER=larp` (or `larp-migrate`, with an
old `settings.ini`) runs it as larp, for the hotkeys (#5). `KEROSENE_SIM_TP=1` runs the teleports (`teleport.cpp`) against simulated
terrain (hills, a river, the sea, a place off the map) and collision that only streams in around the player: every
place in `locations.txt` has to land and hold. In game, `tpcheck nature` in `lab.run` does the same for real and logs
each place to ViceHook.log.

## Research notes (what this build relies on)

- Model keys are the low 64 bits of MurmurHash3_x64_128 (seed 0) of the lower-case model name: checked against
  all 327 keys of the game's vehicle model table (ScriptHook VI's list, read from game memory) and the
  player's `0x6B13B6B43F959856` (`player_story000_00`).
- `natives.h` types model parameters as 32-bit; Kerosene calls every model native with the full 64-bit key.
- Entities are 16-byte references; headings are radians; camera rotation units are learned in game.
- While a plugin blocks game input, `GetAsyncKeyState` returns nothing to plugins too; use the keyboard handler.
- Probe before building: `trace count 10` in `ViceConsole.run` counts every native the game's scripts call for
  10 s (cheap, safe). If the game never calls a native, test it with one `lab.run` line before writing a feature
  on it. Most native names are carried over from GTA V and only `verified-*` entries in the NativeDB are proven.
- Research folders: `research\larp` (running ViceHook and Kerosene under larp / CNF), `research\cash` (wallet), `research\map` (fog of war, N/A; `BLIPS.md` and `blip_styles.txt` are the game's blip styles and icons behind Game Minimap Blips, decoded by `tools\re\blips\blip_styles.py`),
  `research\wardrobe` (the game's MetaPed look, its 241 categories, Take Off Everything and how a piece is put on and taken off in place), `research\camera` (the game's first-person view: the camera component, its fields and how Kerosene finds it), `research\weapons` (how a give lands, the carry limits and classes, and how Loadouts swap without drops), `research\wardrobe` (outfit natives, what works and the leads), `research\paint` (vehicle paint and parts, N/A), `research\relationships` (ped attitudes and wanted tuning, untested), `research\visuals` (how the overlay draws
  and captures, what ESP is built on, what's next).
