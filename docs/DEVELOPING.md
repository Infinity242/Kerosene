# Developing Kerosene

How Kerosene is built and where its data comes from. For install and use, see the [README](../README.md).

## Data files (`mods\Kerosene\`)

| File | |
|---|---|
| `vehicles.txt`, `peds.txt` | `category|model name` (optional `|0xKEY`). Missing files fall back to a built-in copy. A vehicle's optional 4th column is a version: `name=Police Lowline;presets=0x25A217E7,...` (the game's presets, the next one each spawn; `research/vehicles/NOTES.md`) |
| `vehicles_captured.txt` | vehicles added with Add Current Vehicle to List: `Captured|model|0xKEY|preset=0x...;items=0x...,...;kind=police` (0.9.2; older ones may still be at the end of `vehicles.txt`) |
| `bookmarks.txt` | `name|x|y|z|heading` |
| `missions_story.txt` | Mission Selector's table of the game's own story missions: `key|title|key|character|content id|location node|flags`. `key` is the mission's story key, the content id its 16 bytes, the location node the one that carries its marker (its own, or the hub that delegates to it), and the flags are `noengine` (the engine has no node: can't be re-offered) / `hub` / `multi` / `live`. Both the key and the content id are the game's own hashes, so the table is build-independent: `tools\make_missions_story.py` rebuilds it from an updated table. **Replaying changes the game's story state**: Restore puts it back |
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

The story table is not extracted from your files: `missions_story.txt` ships with Kerosene, because a mission's story key and content id are hashes of the game's own content and are the same in every build. `python tools\make_missions_story.py missions.tsv --out data` turns a newer table (the one in [gta6-mission-replay](https://github.com/PhialsBasement/gta6-mission-replay)) into it.

### Mission Replay's story natives

The replay changes the game's story state through five of its own natives: read a mission node's flag bit, switch the
node on, put the mission's content in the enabled set, clear a completed bit, and set it again. **Only these five belong
to one game build**, and they live in `src/builds/storystate.h`. Everything else (the table, the steps, the checks) is
content, not addresses.

To identify them on a build, on a save you can throw away:

1. `storynatives` in `lab.run`: which of the five the running game knows, and what the flag reads say for a mission
   (default `e9816d77`, The Cartel Heist: bits 0, 7 and 10).
2. `storyprobe`: calls each candidate with `(key, 0)` and `(key, 7)` and reads the bits before and after. A bit that
   changes was a setter, not the read; the one that returns 0 or 1 and changes nothing is `flagRead`.
3. `storycontent <16-byte id> 1` to try the content native, and `storyflag <key> <bit>` for a single bit.
4. Put the confirmed ids in `src/builds/storystate.h`, and Mission Selector will say it is ready.

Until then the page says which one is missing and changes nothing.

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
- Mission Replay's path (0.9.3): a finished mission is held off by the game's story state, not a missing native. Its
  content leaves the engine's enabled set, its story node loses bit 0 and gains bit 7 (completed) or 10 (hidden), so
  the story flow places no marker. Putting those back re-places the marker and the game plays the mission itself. The
  PS5 mod [gta6-mission-replay](https://github.com/PhialsBasement/gta6-mission-replay) worked this out and published
  its mission table; `missions_story.txt` and this module's steps follow it. Its `docs/HOW_IT_WORKS.md` is the long
  version, including why only the five natives are build-specific.
- Research folders: `research\larp` (running ViceHook and Kerosene under larp / CNF), `research\cash` (wallet), `research\map` (fog of war, N/A; `BLIPS.md` and `blip_styles.txt` are the game's blip styles and icons behind Game Minimap Blips, decoded by `tools\re\blips\blip_styles.py`),
  `research\wardrobe` (the game's MetaPed look, its 241 categories, Take Off Everything and how a piece is put on and taken off in place), `research\camera` (the game's first-person view: the camera component, its fields and how Kerosene finds it), `research\weapons` (how a give lands, the carry limits and classes, and how Loadouts swap without drops), `research\wardrobe` (outfit natives, what works and the leads), `research\paint` (vehicle paint and parts, N/A), `research\relationships` (ped attitudes and wanted tuning, untested), `research\visuals` (how the overlay draws
  and captures, what ESP is built on, what's next).
