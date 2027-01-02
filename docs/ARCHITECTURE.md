# Architecture

```
app  ->  game  ->  engine
```

Each layer only uses the ones to its right. The rules that need neither video nor sound are in a separate library, `val_rules`, so
the tests run without a window.

`src/launcher` is `ValEngine.exe`, which puts an update in its place, opens the game, and goes back to the previous version if the new one does not open. `src/update` is
how a new version is found, downloaded and installed.

`App::frame()` in `src/app/app.cpp` is the place to start reading: it goes through input, simulation, weapons and drawing in order.

## Adding things

- **Map:** write a function that fills a `Level` and add it to `kBuiltIns`, in `src/game/maps/level.cpp`. Maps from files go through
  `loadLevelFile`, in the same place.
- **Game mode:** follow [Adding a game mode](NEW_MODE.md).
- **Agent with abilities:** follow [Adding an agent](NEW_AGENT.md).
- **Object:** `Model` draws and `World` collides; the list of objects belongs in `Level`, which does not have one yet.
- **Rhythm mode:** the rules and the beatmap file are in `src/game/rhythm`; the songs and the editor, in
  `src/app/rhythm`. The editor (`rhythm_editor.cpp`) is a screen of `MenuKit` with a layout of its own. The place and the 3D orbs are formulas in `space_shader.h`; the flat orbs of the editor are in `rhythm_view.cpp`. A new kind of orb starts in `OrbType`; a new hit sound is a line in `hit_sounds.cpp`.
- **Doors, glass and plates of a map:** `Map.Parts.cs` reads them, with their life, times, switch, sounds and particles; a new kind is a
  line in `PartOf`, and its particles one in `Weapon.Impacts.cs`. `MapParts` has the rules, `World::movePart` moves or removes their
  triangles (up and down, or around a vertical hinge: a part that turns is in every cell of the circle it sweeps), `Scene::changePiece` what is drawn (place, turn, glow), and `MapPartsPlay`
  (`src/app/map_parts.h`) ties them. What glows red as it is hit and the lamp of the switch use the `Emissive Mult` the game writes; the words next to a switch hang in
  the world (`MapPartsPlay::draw`). Every prompt to press a key is in `game_hud/prompts.cpp`. Whatever an ability throws opens the doors that
  open by themselves through one place, `MapParts::passes`: a new ability only has to be in `Abilities::thrown`.
  A part can have more than one switch, turn (the doors of Lotus), be closed by another part that breaks, and crush who is under it (Summit).
- **What a part sounds like:** `MapPartsPlay::heardAt` is where the game attaches it, and `follow` keeps it there while it lasts. How far it is heard is the
  attenuation of the sound or of the nearest node above it in Wwise (`Sounds.Distance`): a curve that is 1 all the way means that none was found.
- **Ambience of a map:** `Map.Ambience.cs` writes `<Map>.amb` beside the map: the rooms, what sounds in a place, and the rounds of what only sounds in
  some of them. `Ambience` plays it; `startRound` counts the rounds.
- **Color written in a material:** when the compiled program of an opaque material multiplies its texture by a fixed color, `Paints.WrittenTint`
  reads it (the mud of Split).
- **Bots and the things of a map:** `MapUse` is what a bot does on its way with portals, ropes and doors: it waits for the ones that open
  by themselves, uses the switch at hand or shoots what can break. `Ways` has the portals and the ropes as links (`WayAids`), and is found
  with the doors open. `Awareness::noise` is what they hear of a door or a portal.
- **Where the player starts:** the extractor writes the starts of the defenders first (`TeamRole` of the game), and `startFromMap` takes the first.
- **Ropes and falls of a map:** `Map.Ropes.cs` reads the ascenders and ziplines (`BP_RopeAscender`), with their line, speeds and the box
  where they can be held, and the places that sound like a fall (`Aud_KillPlaneFalling`). `Rope` is the line, `stepRope` in `movement.cpp`
  the movement, and `app/ropes.cpp` has the key, the sounds and the rope that leaves the front of the eyes. A rope goes from the top down.
- **Portals of a map:** `Map.Portals.cs` reads them (`Teleporter_C`): the box that takes who touches it, where one comes out, the times and the
  names of the particles, which are in `Impacts.fx`. `Portals` has the rules and `app/portals.cpp` moves the player and what was thrown.
- **Drill:** every drill is made in the editor and saved as a `DrillPlan` (a text file in `drills`, next to `data`: the side, the start,
  the time, how much of it is filled each round and every place). `Drill` is what the application knows of one, and there is a class for
  each side. `AttackDrill` draws the places of each round (the same share in every part of the map: `spread`), opens who hides and ends
  the round; `Rehearsal` shows all of it in the editor. A new way of coming out is a value of `OpenWay`, its steps in `Opener::move` and
  its name in `DrillEditor::drawCard`. The editor is `src/app/drills/drill_editor.cpp` (keys) and `drill_editor_view.cpp`
  (marks and panels); going in and out of a drill, without reading the map again, is `App::changeMatch`, in `drills_tab.cpp`.
  `regionsOf` says which regions a map has, and a new map goes there. `drill_code.cpp` writes a drill as the text that friends send each
  other: what is added to `DrillPlan` has to go there too, with a new `kVersion` that still reads the previous ones.
- **Horde:** `HordeDrill` is the only drill without a `DrillPlan`. `WaysIn` walks the floor of the map backwards from the player, so every enemy
  knows its next step, and which side it comes from (`gate`). A new way of coming is a value of `Approach`, its decisions in
  `HordeDrill::decide` and its name in `hordePage`. `HordeDrill::open` finds the place where it starts from the main menu.
- **Deathmatch:** `src/game/deathmatch` has the rules (`Deathmatch`, a `Drill` whose bots also fight each other): the goal, the places to come back, the
  ammo of a kill, the packs and what the announcer tells. Kills in a row only last
  the seconds of `windowAfter`; then the bar, the banner and the skins start again from the first one. `senses.{h,cpp}` is what each bot sees and hears, by rank. `deathmatch_view` draws and plays the
  packs from `Deathmatch.dm` (`Weapon.Deathmatch.cs`), which also has the places of every map (`Map.Deathmatch.cs`). `src/app/deathmatch_play.cpp` is the
  player and the page of the menu, and `game_hud/free_for_all_hud.cpp` the top of the screen and the announcement.
- **Text of the interface:** only in English, inside `tr()`. The other languages are in `src/game/ui/locales` ([Translating](TRANSLATING.md)).
- **Landing on an edge:** `detach`, in `movement.cpp`, follows the code of the game: whoever falls onto the edge of a floor that is at most `MaxStepHeight`
  (45) above the feet is taken up to it, standing or crouched (crouched, about 32). So a plain jump gets higher than its 115. Where two pieces of a wall
  meet, nothing holds the body.
- **Abilities:** `src/game/abilities/ability_kit.h` is what the application knows of the abilities of any agent, and `kitOf` gives
  the one of the agent in use (`jett.{h,cpp}`, with the numbers of the game; no video or sound). Before each step of the movement
  `push` puts its forces in the `Command`, and `step` runs after it. It says what happened by the names of its events, and
  `ability_view` plays them from the file of the agent (`Jett.abilities`, `Weapon.Abilities.cs`): clips, effects, sounds and what the agent says,
  which goes through the `Narrator` with its priorities and only with the narration on. Another
  agent is another kit and another `AbilitySet`. `src/app/abilities.cpp` is the player: keys, hands, hits. Smokes are the `veils` of
  `World`: `World::sees` is the sight of the bots, `raycast` still lets bullets through. What is spent comes back
  with the round (`refill`) and with kills, as in the game, unless the player asks for endless ones (`endless_abilities`).
- **Spike:** `src/game/spike/spike.{h,cpp}` has only the rules (fuse, beeps, defuse, half, explosion) and any drill can have one:
  `Drill::spike_`, stepped in its `tick`. Whoever defuses calls `Spike::hold` on every step. `spike_view` draws and plays it from
  `Spike.spike` (`Weapon.Spike.cs`), and `src/app/spike_play.cpp` is the player: the key, the explosion and the prompt (its time is `Defuse`, in `defuse.h`). In the drills of
  the editor it is a line of the file: of the player in attack (`AttackDrill::goDefuse`), of the bots in defense (only defusing wins).
  `SpikeRoutes` finds the way to it from anywhere, for the bots who leave their places, and the `posts` to hold it from: something to
  stand by, the spike in sight, and the place where one of the ways to it comes into view. Only one bot goes to the spike; the others
  that move each take a post, of different ways first, and one of them takes over if it falls.
  After the spike the weapon comes back with the instant equip of the game (`Weapon::Draw::Instant`), and after an ability with the
  quick one, which is the same animation at a slower pace. `App::pickStrongest` says which weapon, by the setting "Auto-Equip
  Prioritizes".
  The editor only plants it inside a `BombSite`, read from the game mode of the map. What its explosion paints on the scene is `BallPaint`,
  for the emitters with `ballEdge`.
- **How the bots of the drills aim and fight:** `Instincts`: the aim waits at the height of a head, what they learn of the player moves it to
  the corner they would come out of, and between bursts they sidestep or crouch. `BotRules::lifelike` is what that is worth in `Bots::aim`: whoever was
  already aiming there shoots sooner and closer.
  `Awareness` is what they know together: who one of them sees, the steps and shots they hear, and from where an ally was killed. From
  there on the player may be as far as they could walk since, less every place that a bot looks at and finds empty; nothing else tells
  where the player is, and `Awareness` must never give that away. `Reaction` is what each one does about it, after a moment and even
  halfway through its path: goes for the player, waits for them there, or goes on with the aim on that side.
  Through walls they only shoot at who they saw go behind one, for a moment and at where it was going (`Bots::suspect`), and only the
  shots that their weapon takes through that wall (`Bots::reaches`, with the same `crossWalls` of the player).
- **Ways of a map:** `Ways` (`src/game/maps/ways.h`) is its whole floor, walked once behind the loading (`App::findWays`). The bots find
  their way with it, and `Ways::detour` says how much longer than straight a sound comes, which is how much the walls muffle it
  (`SurfaceSounds::muffle`, with the curves and the equalizer read from the game).
- **Pixels of a map:** `Openings` (`src/game/maps/openings.h`) looks from the eyes of the player at every point of `Ways` and keeps where a
  head would first come out from the side of something, a few rays in each frame. `PixelMarks` is the file of what the player marked
  (`pixels/<map>.pixels`, next to `data`), `PixelsPlay` (`src/app/pixels.h`) draws both, and `pixels_play.cpp` has the keys and the options.
- **Defense drill:** in the file of the drill, `defense`: each place has a path. `DefenseDrill` sends the bots, `Walker` takes one
  along its path (jumps what is low, gives up on what is not), `watched` says what it aims at on the way,
  and `blockedAt` walks it for the editor, which marks where there is no way.
- **Difficulty:** `kRanks`, in `src/game/modes/ranks.h`. A mode writes its rules for Gold and calls `applyRank`.
- **Weapon for a bot:** `BotGun` has every weapon of the catalog, and `BotRules::guns` what each bot may appear with (a Vandal, when
  nobody says); a `BotPilot` may give another. `Weapon.BotGuns.cs` reads from the game how each one is held, reloaded and fired, and
  `Bots::arm` takes the numbers of the weapons of the player.
- **Skins map:** `skinsRange`, in `level.cpp`. One walks on blocks; the sky around them is `Sky.map`, only what is far away in Ascent
  (`Level::isBackdrop`), read from the game when missing. `Glass` draws the floor and the walls over it, in the order of `Level::glass`.
- **HUD of the game:** `src/app/game_hud` draws life, ammo, weapons, kills and danger, `round_hud.cpp` the end of a round,
  `key_icon.cpp` the icons of keys and of the mouse, and `match_hud.cpp` the top of
  the screen and the scoreboard (Tab); `HudArt` holds the images, sizes and curves of
  `Game.hud`, which `Hud.cs` reads from the widgets of the game. `App` only tells it what happened. Each mode fills the
  scores, the clock and the columns in `hudTop` and `hudBoard` (`hud.cpp`).
- **Progress of the training:** `src/game/modes/training.{h,cpp}` has the rules: `ReactionClock` measures how long the player takes to hit who shows up,
  and `Training` keeps the sessions in `training.txt`, next to `data` (a line for each). `src/app/training_play.cpp` says what is seen on the screen and when a session
  begins, and `menu/training_page.cpp` draws the page. Every mode with bots is kept by itself, under the name `App::trainingPlace` gives it. A new measure is a
  field of `TrainingSession`, at the end of its line, and a line in `kMeasures`.
- **Detailed log of the training:** [what it has](TRAINING_LOG.md). `TrainingLog` (`src/game/modes/training_log.h`) writes the lines and `src/app/training_log_play.cpp`
  says what goes in them. `Recoil::lastRoll` keeps how each shot was decided, and `App::askShot` asks where it would go without the spread and without the recoil, before the
  damage is done and without touching any dice. A new kind of line is a `LogLine` from anywhere in `App`, and its row in that document.
- **Something to tell the player:** `chat.say(channel, text, time)`, from anywhere in `App`, in any mode. `GameChat` (`src/app/chat.h`) has
  the words, and tells each thing once; `ChatLog` has the rules and the file (`data/chat.log`), `chat_hud.cpp` the look of the chat of the
  game, and `src/app/chat_play.cpp` what is told everywhere: readings, errors, rounds, and stops of the image. A background
  reading is told by its line in `game_data.cpp`, and a new error text by a line in `chatErrors`.
- **Something new to read from VALORANT:** a line in `src/app/game_data.cpp` (file, version, command of the extractor, log and the names on
  the screen and in the chat), one in `tools/extractor/DataFiles.cs` (how it is read) and one in `data_versions.txt`. What the game needs to open
  is a `need` in `Setup` (`src/app/setup.cpp`). What can wait is started with `readings.start` and followed with `readings.poll`.
- **Menus:** `src/app/menu`. `MenuKit` draws every control of every screen, with the measures of the settings of the game: a page is a
  list of calls such as `kit.onOff("Name", value)`, and `beginPanel` gives the same rows to a narrow column. Never use the windows,
  buttons or sliders of Dear ImGui: it only says where the mouse is, takes what is typed and sends the triangles to the video card. `pause_menu.cpp` has the bar of pages (`kEntries`) and the page of the match, `main_menu.cpp` the modes to
  choose from, `collection.cpp` the skins and the agent, and `buy_menu.cpp` the weapons. The main menu is the map `Menu`, a sky where
  nobody plays. `SkinPictures` reads `icons/<weapon>.icons` and `icons/Wallpapers.icons`, from `Icons.cs`.
- **Answer of a control:** `MenuKit::zone` is under every one of them: it plays the sound of the mouse arriving and of the click, and keeps
  how much it is lit (`warm`) and pressed (`held`), which the drawing uses. A new sound is a line in `HudArt::Sounds` and in `Hud.cs`, in
  the same order. `MenuKit::body` makes a page arrive.
- **Skin on display:** `Showcase` (`src/app/menu/showcase.h`), which also has the room behind the menu. A skin already read is drawn by `Weapon::display`, which finds its side by itself and frames it
  (`weapon_display.cpp`); until then, there is its picture. `Showcase::swing` is the magnet that brings it back to its pose.
- **Room of the menus:** `Renderer::room` (`psRoom`), drawn over the world and under the skin and the menu. Over a match, a little of it is
  seen through (`kMenuCover`), but not in the Collection. It has the backdrop of the lobby, the picture the game keeps for the line of the skin and, for the ones that have none, the platform.
- **Loading:** `App::whileLoading` (`loading.cpp`) does the jobs in other threads while the window draws the picture and the bar, which goes
  after `loadingDone`. `loadLevel` reads the place and `startGear` the weapons, the hands and the bots: neither may draw or use the
  interface. What needs it (`startRhythm`) comes after. `compileShader` (`engine/render/shader.h`) keeps the compiled shaders in
  `data/shaders`, and `readWhole` reads the big files. A test writes how long it took, `opening_ms`, in `measurement.txt`.
- **Going to another mode:** `App::go`. `main.cpp` ends that `App` and starts another; `Program` has what both share (window, video, the
  drawings of the interface and the reading of all the skins).
- **New map:** a line of `tools/extractor/maps.txt`, which both programs are built with (`findMap`, in `src/game/maps/map_list.h`, and `MapList`): its
  name, its parts and its picture. The main menu offers every one of them (`gameMaps`, in `src/app/map_reads.cpp`). Only Ascent is read by `Setup`; the
  others when the player adds them, one at a time, by `MapReads`, which `Program` keeps from one place to another. A `.map` put in the data folder by
  hand shows up too.
- **Setting:** a field in `Settings`, a line in `fields()` and a row in its page, in `menu/settings_tabs.cpp`.

## Data

The extractor writes `data/` and the application reads it. Each file starts with a tag that says its type and version; when the
format changes, change the tag on both sides. The names stored in the files are in `data_names.h` and `Names.cs`.

Every collision triangle has a surface, the material types of the game (`EAresSurfaceType`), and a `Block` of a built-in map too: it
gives the sound of the steps (`surfaces/`, read by `SurfaceSounds`), the marks of the bullets and how much of them goes through
(`penetration.cpp`, with the numbers of `Impacts.fx`). The corners of the triangles go clockwise seen from outside: `World::through`
needs it to measure how thick a wall is.

The narration (`voices/`) is in two parts: `Narration` decides what the announcer and the agent say, by the rules of the voice components
of the game, and `Narrator` plays it. `App::narrate` tells the rules what happened, in any mode with bots. A mode with rounds only needs
`Drill::remaining`, `clock` and `score`. As in the game, one hears of an enemy only the cry of its death.

The spark that replaces the blood is the only effect outside the tone curve and the bloom: `Renderer::beginScreenColors` draws it in the
colors of the screen, cut at white, as the game shows it. Blood and everything else go through both.

A tracer is a place of the weapon's effects (`tracer`, `tracer2` for the alternate fire), written by `Tracers.cs`. A skin has one only
when it replaces the common one; otherwise the weapon's applies. `Particles::trace` flies it in the world, from the muzzle to where the
bullet stopped.

What a skin adds where its bullets hit (the BlastX dart, the glowing hole of the RGX, the energy of the Phaseguard) is a table of
`Impacts.fx`, by the color file of the skin: `SkinImpacts` writes it and `Impacts::addOfSkin` puts it over the common hole.

What a step sounds like is apart from what stops the body and the bullets, in `MapCpu::steps`: the detailed triangles of what stops a
character, each with its material, which is what the game asks for. Drops, decals and ornaments that stop nobody are not in it.

`Scene` draws only what the camera can see: `Occlusion` paints the big walls on a small depth image, with the camera of the same frame,
and leaves out every piece that is behind them.

Bots wear the agents of `agents/`, one file for each. The movements are in `Bot.bot`: every agent of the game copies one of two hidden
bodies, bone by bone, so the clips are shared. Next to each `.map` there is an `.air` file, with the light the game stored in the air of
the map: it lights weapons and agents. The light is the game's and has no settings.

Everything looks like the low graphics of the game, with no setting for it. The extractor takes the Low version of each material
(`Paints.ForLow`), leaves out of the map what the game hides on low detail (`DetailMode`: grass, papers, flowers, smoke) and keeps the
particles of that level. The scenery is colored by the game's own programs: `Materials/SceneryPrograms.cs` rewrites the pixel program that each
material has on Low as HLSL, with its numbers and textures, and `scene_program.h` gives it what Unreal would (place of the piece, baked
light, air). A material whose program asks for something we do not have (coordinates computed by its vertex program, instances) is left to
the formula below, and the extraction says why. Some numbers change while the game runs: the life of a switch of Summit paints it and its
wires, so the map brings them for 41 steps of life (`OwnPrograms`) and `Scene::paintLife` picks the step. `scene_shader.h` has the formula of the scenery on Low: color, baked light and contact shadow, without relief or
reflection. Textures are read with anisotropy, which the game sets apart from the Low graphics (`texture_filter.h`), and keep
their full size: on Low the game only shrinks them when they do not fit in its memory limit. There is no bloom outside the rhythm mode. On the screen the light comes in a straight line and is cut at white (`tone` in
`renderer_shader.h`), except in the rhythm mode.
Weapons, hands and agents use the game's own Low programs; `PaintFrame::air` gives them the stored light of the place.

The key and the type mappings of the game come from `.env` (see `.env.example`), which stays out of the repository like everything
read from the game. A game update may require new ones. A feature that needs game data reads it from the installed game when it is
missing.

When a skin is wrong, fix the general rule in the extractor instead of that skin.

`data_versions.txt` has the number of each file read from the game, and next to each file in `data/` a `.version` says the number it was read with;
without one, it is 1. A file with a lower number stays in use while `Refresher` reads it again in the background, and is only replaced by a whole
one; a skin nobody has equipped is read again when it is equipped.
The maps do not wait for that line, which stands still while skins are being read: `MapReads::renew` reads the old ones when the game opens,
and the main menu only opens one of them after it is new (or if it could not be read).

So every change in the extractor says what it affects, and GitHub refuses one
that does not:

```powershell
tools/affected.ps1 nothing              # what it reads comes out the same
tools/affected.ps1 Ascent.map           # only this file
tools/affected.ps1 "skins/*.weapon"     # every file of a kind
```

## Updates

`Updater` reads `update.txt` of the latest release, once, when the game opens, and nothing else happens until the player presses the button.
A release has two packages: the whole `.zip`, and a small `.update` without .NET, for who already has the same one (`play/extractor/runtime.txt`).
The package is checked against its SHA-256 and against the places it may write in (`placeOf`), prepared in `play/update`, and only then renamed to
`play/next`. From there on it is the launcher: it moves what it replaces to `play/previous`, opens the game, and brings that back if the game ends
with an error before its first frames.
