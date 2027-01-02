# Testing

The computer may be in use, and the game may be open, while someone works on the project. So everything goes through
`tools/dev.ps1`, which opens no window, makes no sound, leaves the mouse alone and runs with low priority:

```powershell
powershell -ExecutionPolicy Bypass -File tools/dev.ps1 build
powershell -ExecutionPolicy Bypass -File tools/dev.ps1 test
powershell -ExecutionPolicy Bypass -File tools/dev.ps1 run Ascent <folder for the results>
powershell -ExecutionPolicy Bypass -File tools/dev.ps1 publish
```

## Two copies

| | Played | Worked on |
| --- | --- | --- |
| Application | `play/`, opened by the `ValEngine.exe` outside it | `build/Release/` |
| Data | `data/` | `build/data/` |
| Beatmaps | `beatmaps/` | `build/beatmaps/` |
| Drills | `drills/` | `build/drills/` |

The played copy may live in a folder of its own, with only what the game needs: `local/play-folder.txt` has its path in the first line.
Then the left column is in that folder, `dev.ps1` publishes there, with that `ValEngine.exe`, the key and the mappings, and the one of
the project opens that one. Without the file, everything is in the project. What the person makes (settings, drills, beatmaps, training sessions, skins in
use) only exists there: never delete it. Copies between the two take almost no space, and deleting on one side leaves the other as it is.

- `dev.ps1 data` creates `build/data`, or brings what is new from `data`. It takes almost no space. **Extract to `build/data`, never
  to `data`**; to undo an experiment, delete its file there and run it again.
- `dev.ps1 publish` delivers the build and the data that changed, with a new version, which shows in the corner of the screen. It
  comes from `VERSION`, and the third and the last numbers go up by themselves; a new feature raises the second by hand. The open game shows a notice and an
  update button in the Esc menu, which reopens it on the same map with the new version; opening the game again does the same.
  Until then the person keeps playing the previous version. Publish only when the whole project works.
- Never close a game you did not open, and never open one without `--test`.
- For two tasks at the same time, give each a build folder: `$env:VAL_BUILD = 'build/<task>'`.

## Test mode

`dev.ps1 run <map> <folder> [fps] [menu 0|1]` plays by itself for a few seconds, unseen, and writes images and measurements to the
folder. It is `ValEngine.exe --test <folder> <fps> <menu> [map]` underneath. These variables change what it does:

| Variable | Effect |
| --- | --- |
| `VAL_LANGUAGE` | The language, such as `pt-BR`, `es`, `fr` or `zh-CN`. Unset, `en-US` or unsupported values select English. Tests ignore saved preferences. |
| `VAL_SHOW` | `1` shows the window and lets the sound out, with `VAL_VOLUME`. Only when the person asks to watch |
| `VAL_TIME`, `VAL_DT` | seconds until the capture; fixed step, for runs that repeat exactly |
| `VAL_WEAPON`, `VAL_SKIN`, `VAL_REQUEST`, `VAL_SWAP` | weapon; skin file; skin by name; weapon to change to at 1 s |
| `VAL_PIECES` | `1 2`: the second grip and the third side piece, instead of the roll, in the skins with pieces that vary (Recon, Phaseguard). With `VAL_SKIN`, the file says the grip |
| `VAL_HANDS` | agent of the player: hands and steps |
| `VAL_LEFT` | `1` the left hand holds the weapons, `0` the right one |
| `VAL_ACTION` | `shoot`, `shootaiming`, `shootalt`, `shootrelease`, `shootandequip`, `aim`, `aimshoot`, `shootaim`, `reload`, `reloadempty`, `inspect`, `cutaim`, `cutshot`, `twothenalt` (two quick shots and the alternate fire), `hunt` (aims at the nearest bot) |
| `VAL_THEN` | actions in sequence: `inspect 1.5 reload 6` |
| `VAL_STRIP` | frames of an action at exact instants: `equip 0.1 0.3 0.5`. With `time` in the place of the action, seconds since the start, to use with `VAL_KEYS`. `strip.txt` tells what is alive in each one, of the hands and of the abilities, how many bots see the player and which sounds go on |
| `VAL_SHOT` | instant of the shot of `cutshot` |
| `VAL_KEYS`, `VAL_MOUSE`, `VAL_MOVE` | fake keys (`code from until ...`; 256 and 257, the wheel up and down, jump); mouse counts at 2 s (`across down`); turn and walk |
| `VAL_SETUP` | `1`: reads what is missing before opening the map, as outside the tests; an image every 5 s (`setup0`...). With a `--map` in an empty folder it is the first installation |
| `VAL_BOTS`, `VAL_BOTS_MODE` | how many (on Ascent without a drill they appear around the player, only in tests); letters: `0`-`4` mode, `a` they shoot, `b` kill banner off, `c` hitboxes, `g` crouched, `h` HUD off, `m` chat off, `p` near, `s` no outline, `x` mode 1 |
| `VAL_BOTS_GUN` | weapons of the bots, in order: `Ghost Odin` |
| `VAL_BOTS_RELOAD` | the bots stay at this second of the reload |
| `VAL_AGENT` | every bot is this agent |
| `VAL_EYE` | fixed study camera: `x y z yaw tilt`; or in front of the first bot: `bot <distance> <degrees to its side>` |
| `VAL_TOUR` | how many views of the map to save (`q0`, `q1`…), from places one walks to and always the same ones, with where each was in `tour.txt`. With `VAL_VIEW=12` the scenery is drawn with our own formula instead of the programs of the game: comparing both tours shows what a program changed |
| `VAL_TAB`, `VAL_SUBTAB`, `VAL_COLLECTION` | page of the menu, from 0; tab inside it; weapon, `Knife` or `Agent` to open in the Collection (page 1), or `Vandal/<file of a skin>` |
| `VAL_SKIN_SEARCH` | Search the selected weapon’s locally read skin names. Use a substring from its `.skins` file with `VAL_TAB=1` and `VAL_COLLECTION` set to that weapon. |
| `VAL_RESOLUTION`, `VAL_TRUE_STRETCH`, `VAL_RENDER_SCALE` | `1440 1080`; `1` stretches the world too; in %. With a resolution, `VAL_CLICKS` is in its pixels |
| `VAL_SHOP`, `VAL_FULLSCREEN`, `VAL_CROSSHAIR`, `VAL_TOGGLE`, `VAL_VOLUME`, `VAL_BLOOD`, `VAL_VOICES`, `VAL_TRACERS`, `VAL_BLOOM`, `VAL_NOFX` | interface, sound and image |
| `VAL_SONG`, `VAL_SONG_FROM`, `VAL_EDITOR`, `VAL_NEW_SONG` | rhythm mode: beatmap to open, with its full path; second where it starts; `1` with the menu open shows the editor, and `VAL_NEW_SONG=1` makes it place the first orbs, which are saved in the file. `VAL_ACTION=hunt` plays the song |
| `VAL_DEATHMATCH` | plays the deathmatch of the map, with this number of kills as the goal and, after it, the rank of the bots (`40 8`, from 0 to 8) |
| `VAL_DRILL` | name of a file of `build/drills`, without extension: plays it on the map; with `VAL_EDITOR=1`, opens it in the editor, from `VAL_EYE`. Needs `VAL_BOTS` to show anybody |
| `VAL_HORDE` | `1` plays the horde in the most open place of the map. `VAL_BOTS` says how many come at once, and `VAL_BOTS_MODE` how: `0`-`6`, as in `Approach`, and `a` for them to shoot. The result is in `horde.txt` |
| `VAL_CLIPBOARD` | what the clipboard has when the test starts: a drill code, a crosshair code. The one of the computer is not touched |
| `VAL_SONG_VIDEO` | `1` shows the video of the song, in the game and in the editor; without it, the map |
| `VAL_UPDATE` | `1` with the menu open presses the update button at 2 s. Only in a separate copy of the project |
| `VAL_UPDATE_FROM` | `http://127.0.0.1:<port>` in the place of the releases of GitHub, with `/latest/download/update.txt` and `/download/v<version>/`. Only when the game is in a folder called `play` |
| `VAL_REFRESH` | `1` reads again the old files of `build/data`, which the tests leave alone |
| `VAL_CLICKS` | mouse over the menus: `button from until x0 y0 x1 y1 ...`. Button `2` is the wheel: `2 from until x y notches alt`. `menu.txt` has the sounds asked for, by their number in `HudArt::Sounds`, and how loud they got |
| `VAL_MATCH`, `VAL_KILLS` | match state (`m` MVP, `u` last kill, `l` kills loop from 1 to 5, other: started) and kills, for skins that react |
| `VAL_BULLETS` | bullets in the magazine when `VAL_STRIP` starts |
| `VAL_LIFE` | life of the player, kept the whole time: of 150, with the armor |
| `VAL_DIES` | seconds until the player is killed, to see what goes on after it and how they come back |
| `VAL_VARIANT` | variant the player starts with, for skins that swap it (ORA) |
| `VAL_VIEW`, `VAL_PIECE`, `VAL_ROLL` | study: raw data of the scene, a single piece of the model, fixed roll of the effects |
| `VAL_HIDDEN` | `1` also draws what is behind the walls, to compare the image and the time |
| `VAL_FX_LOG`, `VAL_FX_HIDE` | study: writes to that file which particles are drawn; does not draw the particles whose name (`action|effect|emitter#number|`) contains that text, or draws only those with a `!` before it |
| `VAL_TRACE` | pose of every frame in `trace.txt` |

`chat.txt`, in the folder of the results, has what the chat said. `training.txt` has the training session, and what was
already in it shows in the Progress page (`VAL_TAB=7`).

## Study commands

The extractor also has commands that show what is in the game files, in `tools/extractor/Study/StudyCommands.cs`. `tools/study` makes
what they print easier to read ([how to use them](NEW_AGENT.md)).

## Interface languages

The game starts in English regardless of the Windows display language. Players choose another one
in **General → Language**. Normal exit saves its code, such as `pt-BR`, in `settings.ini`. A missing or
unsupported value selects English. The earlier preview's explicit `language=2` selection still opens in Chinese.

Use `build\Release\ValEngine.exe --preview` for an interactive, windowed preview. It opens General and saves settings
in `preview/settings.ini` beside the executable. Esc returns to the built-in room for movement and crosshair checks.
The preview has no collection, game assets or automatic update checks. To exercise it in an unattended run,
pass `--preview` in the map position of `--test`.

To capture General without reading a game installation, run the game executable with no map in test mode.
Run the following in a new PowerShell session at the repository root after a Release build.

```powershell
$folder = New-Item -ItemType Directory -Force build/language-preview
$exe = (Resolve-Path build/Release/ValEngine.exe).Path
$env:VAL_LANGUAGE = 'zh-CN'
$env:VAL_TAB = '2'
Start-Process -FilePath $exe -ArgumentList '--test . 60 1' -WorkingDirectory $folder.FullName -WindowStyle Hidden -Wait
```

Review `build/language-preview/capture.bmp`. Repeat with `VAL_LANGUAGE` unset and verify the English labels.
Check the door prompt at one and three seconds. English should display “Available in 1 Second” and
“Available in 3 Seconds”. Switch languages and restart after a normal exit to check persistence.
The UI falls back to English if the necessary Simplified Chinese font is missing.

The [Simplified Chinese catalog](../src/game/ui/locales/zh-CN.inc) uses the displayed English text as keys.
[Translating](TRANSLATING.md) explains how to find what is missing, fill it in and add a language.

### Skin names

The base `.skins` files keep the original names and resource paths. The optional `skin-text` reader uses the
installed Simplified Chinese text pack to write local labels under `data/zh-CN/`. It matches a label to the
original colour path, independently of sort order. A file is read again when its base list timestamp changes.
These files belong only on the player's machine. Do not commit or distribute them.

Run the `skin_text` test for synthetic local names, missing or stale translations and search in both languages.
With a configured installation, use `VAL_SKIN_SEARCH` to check a substring of a local name, a variant colour,
pinyin and initials. Allow time for the first background read. Clearing the query should restore the grid and
an empty result should hide the equip action. Switching language should preserve the equipped item.
