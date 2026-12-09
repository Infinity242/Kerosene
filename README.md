# Kerosene v0.9.2-alpha

<img width="2560" height="1369" alt="darner v2026 12 02 03-test_5KqHjylS3Q" src="https://github.com/user-attachments/assets/b0f86cd1-7500-45b1-8f2f-5f3111240581" />

![Watch the Kerosene 0.9.0 showcase](https://www.youtube.com/watch?v=_8GTZNQ_laI)

A story-mode menu for **GTA VI** (Xbox Series build **1.0.2.1**) running under **VIctory**, **foxhound**,
**darner**, **larp** (listed as CNF, including forks of it such as GIMZZY's build and **larp-amd**) or **Ocean Drive**, built on the **ViceHook** SDK. Offline only.

**[Download the latest release](https://github.com/ACDevkit/Kerosene/releases/latest)** · [kerosene.gg](https://kerosene.gg)

**Community:** [Discord](https://discord.gg/sDN7XhsYy7) · [Fluxer](https://fluxer.gg/FzUNNmdM) · [YouTube](https://www.youtube.com/@GetKerosene) · [X](https://x.com/KEROSENEGG)

## Install

**Easy way:** download the zip for your emulator (below), extract it (right-click, *Extract All*) and double-click
**`install.bat`**. It finds your emulator's folder (VIctory, foxhound, Ocean Drive, darner, or larp and its forks),
copies Kerosene in, moves any second copy of Kerosene or ViceHook out so nothing runs twice, and saves whatever it
replaces in a `Kerosene-backup` folder. Use it again to update. It's a plain batch file (open it in Notepad to read it):
no admin rights, no internet. Or install by hand:

1. Download `Kerosene-<version>-victory-darner.zip` from [Releases](https://github.com/ACDevkit/Kerosene/releases/latest)
   (under larp / CNF, GIMZZY's build or larp-amd: `Kerosene-<version>-larp.zip`, see below).
2. Open your emulator's mods folder (paste the path into Explorer's address bar):
   - VIctory, foxhound or Ocean Drive: `%LOCALAPPDATA%\victory\mods` (Ocean Drive loads mods from there, not from its own folder)
   - darner: `%LOCALAPPDATA%\darner\mods`
3. Copy everything in the zip's `mods` folder into it, replacing files:
   - `ViceHook.dll`: ViceHook (the `larp-support` build, reports 0.3.2), the script hook Kerosene runs on
   - `Kerosene.asi`
   - the folder `Kerosene` (`banner.png`, the `.txt` lists, `pricedown\` and `themes\`)
4. Start the game. A notification says "Kerosene ... ready" and names the menu key: **F7** under VIctory,
   **F6** under darner (darner uses F7 itself), **F5** under larp, GIMZZY's build and larp-amd (larp uses F7 for its own
   first-person view). Change keys in Menu Settings > Hotkeys. Themes: Menu Settings > Accent Color (see `themes\README.txt`).

**larp (CNF)** has no mods folder of its own, so it has its own download, `Kerosene-<version>-larp.zip`, laid out
like larp's folder. The same zip works on **GIMZZY's larp build**, on **larp-amd** (iceboerg00's AMD fork of larp) and on
**larp 1.2.4** (gamingwithhomie's release), tested in game (GIMZZY's: menu, controller and keyboard; larp-amd on an
NVIDIA PC; larp 1.2.4: windowed and Alt+Enter full screen, keyboard and controller):

1. Copy the zip's `bin` and `mods` folders into larp's folder (the one with `series-x.cmd`, or `play.cmd` in GIMZZY's
   build; larp-amd uses `series-x.cmd`), so you get
   `larp\bin\xinput1_4.dll` (a small loader) and `larp\mods\ViceHook.dll`, `Kerosene.asi` and `Kerosene\`.
2. Start the game as usual (`series-x.cmd`, or `play.cmd` in GIMZZY's build) and press **F5** (F7 is larp's own
   first-person view).

Copy only the zip's files into it: copying another larp's `bin` over GIMZZY's build replaces its own `larp.exe` and
scripts (its `play.cmd` then stops with "not an option: recording_threads").

Keep **one** copy of Kerosene in the mods folder. Two copies (an older `.asi`, a renamed or repackaged one, or
ViceHook loaded twice) made every action happen twice before 0.9.1: two cars per spawn, every message twice. From
0.9.1 only one copy runs; an older copy is stopped and a notification names its file, so you can delete it
(*Menu Settings > Diagnostics > One Copy Check* shows the state).

`INSTALL.txt` in each zip has the same steps (and `install.bat` does them for you), plus updating, uninstalling and what to check if the menu doesn't open. To remove Kerosene from larp, delete `bin\xinput1_4.dll` and the `mods` folder.

**Linux:** Kerosene is Windows-only, but a Linux user has run it on **larp** under Wine/Proton. larp's folder sits inside its Wine prefix, so install the larp zip there as usual: `~/.local/share/larp/pfx/drive_c/users/steamuser/AppData/Local/larp` (copy the zip's `bin` and `mods` folders into it). The other launchers are untested on Linux; the same idea should apply, with their `mods` folder inside the launcher's Wine prefix (`%LOCALAPPDATA%\victory\mods` becomes `.../drive_c/users/steamuser/AppData/Local/victory/mods`), but nobody has confirmed it.

## Features

- **Spawning:** all 327 vehicles of the game in its own categories, 22 police, coast guard, military and taxi versions
  (Police Lowline, Stanier, Buffalo, Granger, Lurepredator...), and 2,319 peds, plus a player model changer (become
  any ped and keep control).
  Every vehicle goes to a clear spot (never into another car), one at a time with Despawn Previous, or parked side by
  side up to a limit without it. Spawned vehicles come without a tracker (No Trackers, on by default), and Vehicle
  Options > Remove Tracker takes it off any car you're in
- **Player and weapons:** god mode, invisibility, wanted level, Noclip, First Person (even in vehicles), cash, every weapon by name, infinite ammo, explosive / incendiary rounds, one-hit kills, **Loadouts**
- **Bodyguards:** armed guards that follow you, ride with you and stay and fight, and never turn on you (police outfits can't be guards in this game)
- **Wardrobe:** Jason's and Lucia's 6,311-piece catalog by name; put any piece on or take it off and the character
  changes where they stand (a new piece replaces what covers the same part of the body), saved outfits, Take Off
  Everything (any character you control), Put Clothes Back and Stay Undressed
- **NPC Inspector:** scan nearby peds, then freeze, clone, arm, swap outfits, or make them flee / attack
- **Director tools:** freecam, Ghost Observer, Clean Recording Mode for OBS, slow-mo, time of day, every
  weather type of the game (set at once and kept), rain, wind and snow (EXP), Speedometer, Visuals and Game Minimap Blips
- **World:** Clear Area, freeze traffic, riots, teleport bookmarks, 1,414 named Locations, 1,424 scenario animations.
  Every teleport lands you on the ground (or the water), never under it
- **Mission Selector:** **replay Rockstar's own story missions from a finished save.** Pick a mission, choose Replay,
  and its marker comes back on the map: walk into it and the game plays that mission again, cutscenes and all, because
  the replay puts back the story state the game itself uses to hide a finished mission. Restore undoes it. **All 103
  titles of the game are listed**, with every variant (132 story keys), the character each belongs to, and how each
  one is re-offered: 93 by their story node, 8 by their content alone, and 2 by Jump to Start to where they begin. The
  story table ships with Kerosene (`missions_story.txt`); only five of the game's story natives are needed, and they
  are identified per build (see `docs/KNOWN-LIMITS.md` for where that stands)
- Custom themes (`themes\*.ini`), keyboard and Xbox / PlayStation pads

Every feature, with its status, is in [docs/FEATURES.md](docs/FEATURES.md).

## Controls

| | Keyboard | Pad (Xbox / PlayStation) |
|---|---|---|
| Open / close | F7 (F6 under darner, F5 under larp)* | RB + d-pad left (R1 + left) |
| Move | Up / Down (or Num 8 / 2) | d-pad |
| Change value / page long lists | Left / Right (Num 4 / 6) | d-pad left / right |
| Select | Enter (Num 5) | A (cross) |
| Back | Backspace (Num 0) | B (circle) |
| Ghost Observer on / off | F9 (F4 under larp and its forks)* | |
| Noclip on / off | F11* | |
| First Person on / off | F5 (F12 under larp, which has its own on F7)* | |
| Clean recording mode | F8 (F10 under darner)* | |
| Noclip | WASD (where the camera looks), Space/E up, Ctrl/Q down, Shift fast, Alt slow | left stick, triggers |
| Freecam | WASD, Space/E up, Ctrl/Q down, Shift fast, Alt slow, mouse or arrows look, Z/X zoom | left stick, triggers, right stick look |

\* Hotkeys can be changed in Menu Settings > Hotkeys (press a row, then the new key) or in `Kerosene\settings.ini`
(`menu_key`, `clean_key`, `ghost_key`, `noclip_key`, `first_person_key`: F1-F12, Home, End, Page Up, Page Down, Delete, Num * / - +, Scroll Lock,
Pause, or `auto`). darner uses F1-F3, F7 and F8 for its own menus; larp F6 (lets the mouse go), F7 (its first-person
view), F9 and F10 (GIMZZY's build also F2). Those can't be Kerosene hotkeys there; ViceHook uses ` and Insert.
Pads: Xbox pads (and anything DS4Windows or Steam shows as one) under every layer; under larp, larp-amd and GIMZZY's build
also every pad larp reads itself, PlayStation pads included. **Ocean Drive** doesn't pick up a PlayStation pad by itself:
start DS4Windows (or Steam Input) first, as under VIctory. larp reads PlayStation pads only when `SDL3.dll` is in
its `bin` folder (larp doesn't ship it); without it, use DS4Windows or Steam Input there too.

**Menu not showing in full screen?** ViceHook draws the menu in a see-through window over the game, which exclusive
full screen hides. Use borderless / windowed full screen (Alt+Enter on larp) and leave Windows' full-screen
optimizations on for `larp.exe`. If it still doesn't show, ViceHook.log has a "menu open but ViceHook's overlay isn't
showing" line saying why: send it with your report.

**Pad doesn't open the menu?** Since 0.9.2 Kerosene reads the pad itself as well as through ViceHook, so RB + d-pad
left opens the menu in full screen too (before, a pad could do nothing in full screen on some larp builds). Under larp,
PlayStation pads still need `SDL3.dll` (above).

Text prompts (bookmark names, searches, coordinates): type, Enter saves, Esc cancels.

## Badges

- **(no badge)**: built on natives that were checked in the running game (by ViceMenu, ViceHook or ScriptHook VI).
- **EXP**: built on natives that exist in your build but whose GTA VI arguments haven't been confirmed in game.
  They're on by default; *Menu Settings > Experimental Options* locks them.
- **N/A**: no native for it exists in 1.0.2.1 yet. The row explains why and names the working alternative.

*Menu Settings > Diagnostics* checks every feature's natives live in your game.

## Known limits (alpha)

These need a native function GTA VI 1.0.2.1 doesn't have, or one nobody has found yet. The rows are in the menu,
marked **N/A**, and say what to use instead. The full list, with the reasons, is in [docs/KNOWN-LIMITS.md](docs/KNOWN-LIMITS.md).

- Custom RGB vehicle paint, liveries and part upgrades (engine power and top speed work).
- Clothing for peds other than Jason and Lucia (outfit variants work for any ped; Take Off Everything works on any
  model you control), and playing a single animation clip. Hairstyles, hair colour, makeup and tattoos can be changed
  but not taken off.
- Aborting a mission or skipping a checkpoint directly, hiding the game's own HUD, revealing the map.
- Cash is EXP, for game build 1.0.2.1 only, wallet up to $20,000; Set BuckMe is greyed out. See [research/cash/NOTES.md](research/cash/NOTES.md).
- Vehicle Spawner > Placement > On the Road is EXP (the game's road nodes, not yet checked in game); Beside You is the default.
- Mission Selector: the story natives that re-offer a mission are identified per game build, and on 1.0.2.1 they are
  still candidates (`src/builds/storystate.h`), so the page says "not yet" until `lab storynatives` confirms them. Also:
  replaying changes the story state and saving keeps it, so Restore (or a save from before) is what leaves the story
  alone, and skipping a mission's checkpoints directly is still N/A.
- World: Clear Area works; Spare Story Missions and the game's own `CLEAR_AREA` flags aren't confirmed in game, and densities, Peds Flee, No Random Police and Gravity are EXP.
- Bodyguards: police outfits can't be guards (the game turns them on you when you're wanted). See [research/bodyguards/POLICE.md](research/bodyguards/POLICE.md).
- larp only: larp can stop with "GPU device removed"; the fix is the NVIDIA driver setting 0x001abc0f. larp's own first person (F7) and Kerosene's First Person (F12 there) are two ways to one view: use one. See [research/larp/NOTES.md](research/larp/NOTES.md).

## Building from source

1. Install [Visual Studio](https://visualstudio.microsoft.com) 2022 or newer (Community is free) or the Build
   Tools, with the **Desktop development with C++** workload.
2. Double-click `build.bat`. It finds the compiler, builds against the ViceHook SDK in `sdk\vicehook`, and writes
   `build\Kerosene.asi`.

`release.bat` does the same, then makes the two install zips in `dist\` (`Kerosene-<version>-victory-darner.zip`, and
`Kerosene-<version>-larp.zip` laid out for larp; it prints their SHA-256, which GitHub also lists beside each file) (it expects the `ViceHook.dll` to ship at
`build\ViceHook.dll`, or `VICEHOOK_DLL`, and ViceHook's larp loader at `build\xinput1_4.dll`, or `VICEHOOK_LOADER`). To build against another ViceHook SDK, set `VICEHOOK_SDK` to the folder
with `inc\natives.h`. The version lives in `src\version.h`: bump it and add a `CHANGELOG.md` entry for every build
you hand out.

How the code is organised, the data files and the research notes are in [docs/DEVELOPING.md](docs/DEVELOPING.md).

## Credits

- [ViceHook](https://github.com/0x000NULL/vicehook) (MIT): the script hook Kerosene runs on. Its SDK headers ship in
  `sdk\vicehook` (with its licence and notices). The zip's `ViceHook.dll` and larp loader are built from the
  [`larp-support`](https://github.com/ACDevkit/vicehook/tree/larp-support) branch: upstream 0.3.2 (which merged the
  darner support, [pull request #3](https://github.com/0x000NULL/vicehook/pull/3)) plus larp support and SDL 3 pads,
  offered upstream as a pull request.
- ScriptHook VI's GTA VI NativeDB (CC BY 4.0): native names and signatures, through ViceHook's `natives.h`.
- ViceViewerVI / OpenVI-CE public name list (MIT): model names.
- vicerpf: archive tool used by the data scripts in `tools/`.
- [arcalone](https://github.com/arcalone) ([issue #13](https://github.com/ACDevkit/Kerosene/issues/13)): found why Take
  Off Everything failed and the game's MetaPed removal routine and base-body layers behind the new one, and tested it.
- [GTA VI Landmarks Data](https://map.gtadb.org) (CC BY 4.0) by gtadb.org and contributors: the positions in
  `locations.txt`. Changes: reformatted for Kerosene, regions and categories added, only places with a position kept.
- [KillianG/gta6-mod-sdk](https://github.com/KillianG/gta6-mod-sdk) and [letilav0/VISE](https://github.com/letilav0/VISE)
  (MIT): how to reach the wallet (Add / Set Cash, BuckMe); VISE and KillianG's gta6-cheat-menu: the weapon carry limits
  behind Loadouts; VISE: the vehicle mod component the `vmod` probe reads.
- [ChuangHoward902/first-person-native](https://github.com/ChuangHoward902/first-person-native) (MIT): the camera fields
  and call behind First Person.
- [openrage](https://github.com/ragetools/openrage) (MIT): the blip natives and names behind Game Minimap Blips.
- [oakboat/gta6master](https://github.com/oakboat/gta6master) (MIT): the `CLEAR_AREA` flags and the ambient ped density
  native used by World.

Each finding was checked against the game exe, and Kerosene's code is its own; `release\THIRD-PARTY.txt` has the details.

Not affiliated with Rockstar Games or Take-Two. Story mode only; Kerosene never touches online play. This repository
contains no game files: the scripts in `tools/` read your own copy.

## Licence

Kerosene is MIT-licensed (`LICENSE`), copyright (c) 2026 ACDevkit and the Kerosene contributors. The official source is
[github.com/ACDevkit/Kerosene](https://github.com/ACDevkit/Kerosene) and the official site is [kerosene.gg](https://kerosene.gg).
Forks and rebuilds are welcome under the MIT terms: keep the copyright and permission notice in `LICENSE`, and keep the
third-party credits above and in `release\THIRD-PARTY.txt`, which carry their own terms (the NativeDB and the landmarks
data need attribution under CC BY 4.0). Third-party parts keep their own licences.
