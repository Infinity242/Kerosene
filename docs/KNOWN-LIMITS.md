# Known limits (alpha)

These need a native function GTA VI 1.0.2.1 doesn't have, or one nobody has found yet. The rows are in the menu,
marked **N/A**, and say what to use instead.

- Custom RGB vehicle paint, liveries and part upgrades (engine power and top speed work). The mod shop's own script
  fits them, and the game ignores the same calls from a plugin outside the shop.
- Ped clothing components (outfit variants work for any ped).
- Playing a single animation clip (1,424 scenario animations work).
- Aborting a mission or skipping a checkpoint directly (Force Mission Fail runs the game's own fail screen).
- Mission Selector's story natives are still candidates on 1.0.2.1. A plugin can't launch a mission's own script (its
  program, its locals, its state), so a replay works the other way round: it puts back the story state the game itself
  uses to hide a finished mission, and the **game** then places the marker and plays the mission. That needs five of
  the game's own story natives, which are the only part of the path that belongs to one build: `src/builds/storystate.h`
  holds candidates translated from the PS5 build, and `lab storynatives`, `storyprobe` and `storycontent` confirm or
  replace them in game. Until they are confirmed the page says **not yet** and changes nothing. `docs\DEVELOPING.md`
  has the five-minute procedure.
- Not every title replays the same way, because the game's story table doesn't hold every mission alike. 93 titles
  are re-offered by their story node, 8 by their content alone (the engine has no node for them, so whether a marker
  appears is the game's to decide), and 2 (Randy's Wish List, Take Out Kitty Litter) have neither a node nor content,
  so their page offers Jump to Start to where the mission begins. 16 missions are Jason-only or Lucia-only. The
  selector states the coverage on its own page, and each title's row says which way it is re-offered.
- Replaying a mission changes the game's story state, and **saving keeps the change**. Use Restore on the mission's
  page before you save, or keep a save from before you replayed. Restore puts the completed bits, the node and the
  content back; the game remembers what it has placed until it reloads, which a reload cleans up.
- Hiding the game's own HUD (Clean Recording Mode hides everything Kerosene draws).
- Wardrobe: since 0.9.2 pieces come off and go on in place (build 1.0.2.1; other builds still respawn the character,
  which can move you to the story character's safe house). A hairstyle, hair colour, tattoo, makeup or nails can't be
  taken off on screen (the game keeps them): the menu says so; put another on instead. Take Off Everything (0.9.2, EXP)
  works on the live character instead, through the game's MetaPed code (build 1.0.2.1 only): everything but the body comes off, and a
  model with no body under its clothes only loses its accessories. Nothing puts a borrowed model's clothes back yet
  (pick it again in Peds); Put Clothes Back dresses Jason or Lucia in their wardrobe outfit in place. Take Off
  Everything is one pass: a safe house, an interior or a respawn dresses the character again. Stay Undressed (0.9.2,
  EXP) checks twice a second and takes the clothes off again; it is session only and switches itself off when you dress.
- Cash is EXP and for game build 1.0.2.1 only: Player > Add Cash / Set Cash change the wallet through the game's own
  inventory code (not a native), so they switch themselves off on any other build. The game's own cash display shows
  the new amount the next time it shows cash (a shop or a purchase); the wallet holds at most $20,000 (the game's own limit, above it the shops reject purchases), and you
  need at least $1 in your wallet first (the game removes an empty cash item). Add BuckMe raises your BuckMe bank account (up to $999,999,999) the same way; Set BuckMe is greyed out because it doesn't work reliably yet. See `research\cash\NOTES.md`.
- larp only: larp itself can stop with "GPU device removed" after a while (its own GPU work fails). The fix is
  the NVIDIA driver setting 0x001abc0f (GIMZZY's play.cmd offers to set it; for plain larp the CNF announcement has the NVIDIA Profile Inspector steps). See `research\larp\NOTES.md`.
- World: Clear Area clears with Kerosene's own deletion and works; its **Spare Story Missions** check (by the game's
  population type) and the game's own `CLEAR_AREA` flags aren't confirmed in game yet, and Traffic / Pedestrian Density,
  Peds Flee, No Random Police and Gravity are EXP (never checked in game). Density changes how many *new* cars and
  people appear; Clear Area removes what's already there.
- Teleports onto water (rivers, canals, the sea) ask the game for the water height (GET_WATER_HEIGHT_NO_WAVES), not
  checked in game yet. Without an answer you land on the river bed (and swim up), or at sea level where the ground is
  below it. Interiors still land on the building (often the roof) until their spot is fixed.
- Revealing the map (World > Reveal Map): the fog reveal native needs a fog-map hash and none tried works; the game
  clears the fog itself, so its scripts don't show the hash. See `research\map\NOTES.md`.
- Full screen: ViceHook draws the menu in its own see-through window over the game. Exclusive full screen hides such
  windows, so use borderless / windowed full screen (Alt+Enter on larp, tested on 1.2.4). Kerosene reads the pad
  directly as well (0.9.2, checked in game), so the pad works the menu even when ViceHook's focus check fails; the
  drawing itself is ViceHook's. ViceHook.log explains a hidden menu ("menu open but ViceHook's overlay isn't showing").
- Weather (0.9.2): set the game's own persistent way (read from its code) and checked in game. Mission weathers
  are made for one mission's scene and can look odd elsewhere. Snow (EXP): GTA VI draws no falling snow of its own,
  so Snow is its hail effect on a rainy sky plus its snow level (snow on cars, specks on grass); the roads don't
  turn white. The snow level is one value in the game's memory, written only on 1.0.2.1 after a check. Falling rain
  doesn't draw under the PC layer we test on (larp):
  the game's own Heavy Rain and Thunderstorm weathers darken the sky and bring wind, thunder and rain sound, but no
  drops, with or without Kerosene. Kerosene sets everything the game uses for rain (the weather and its rain module);
  the drops are the GPU particle pass, which is the layer's to fix. Rain (EXP) uses the script timecycle slot, so a
  mission that sets its own timecycle look takes turns with it.
- Bodyguards: police outfits can't be bodyguards. In this game a police model won't fight police and goes after you
  when the police come for you, whatever Kerosene sets (its group, law flags, combat profile), so the SWAT types are gone
  and a cop can't be recruited (0.9.1). See `research\bodyguards\POLICE.md`.
- No Trackers (0.9.2, checked in game): a tracker is a part from the car's factory preset. Kerosene takes it off with
  the game's own remove-part native. If a build ignores that call from a plugin, a plain spawn is put on a tracker-free preset (its paint and trim can differ from what the game picked), but a police
  version keeps its police preset and so its tracker (you're told), and so do the 16 models whose every preset has one
  (Astron, Cavalcade, Dubsta, Hermes, Spritz, Gresley XT, Ripley, Riot, the military ones, Ambulance, Fire Truck, Dibnah).
- Vehicle Spawner > Placement > On the Road is EXP: the game's road nodes (GET_CLOSEST_VEHICLE_NODE_WITH_HEADING) aren't
  checked in game yet; Beside You is the default. `lab vplace` shows what a spawn would do.
- larp only: larp has its own first-person view (F7, and its F10 menu). While it's on, Kerosene's First Person can't
  turn it off: use one of the two.
- Ped relationship groups (who likes or hates you) and wanted-level tuning: not in the menu yet. Their natives
  aren't verified in GTA VI and the game's own scripts don't call them. See `research\relationships\NOTES.md`.
