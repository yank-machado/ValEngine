# Adding a game mode

A mode is new files plus a few small hooks. Weapons, recoil, movement and the other maps stay as they are. The rhythm mode is the
example to follow.

## Steps

1. **Rules** in `src/game/<mode>/`: no video, sound or window, only times, positions and points. Add them to `val_rules` in
   `CMakeLists.txt` and write `tests/<mode>_tests.cpp`.
2. **Room** in `src/game/maps/level.cpp`: a function in `kBuiltIns`. What only this room has is an optional field of `Level`.
3. **Mode** in `src/game/modes/game_mode.cpp`: a class derived from `GameMode`, chosen in `makeGameMode` by that field. A new rule
   is a virtual function whose default is what the other modes already do.
4. **Screen and menus** in `src/app/<mode>/`: one class that owns everything of the mode, held by `App` in a pointer that is null in
   the other maps (`rhythm` in `app.h`).
5. **Hooks**: each one starts with `if (<mode>)`. The usual places are `loadLevel`, `frame` and `close` in `app.cpp`, `playerShot` in
   `combat.cpp`, `renderWorld` in `drawing.cpp`, `drawHud` in `hud.cpp` and the rows of its page in `menu/pause_menu.cpp`.
   The menus are made only with `MenuKit`.
6. **HUD**: the numbers of the mode go to the top of the screen and to the scoreboard of the game, in `hudTop` and `hudBoard`
   (`hud.cpp`). What is left uses the pieces of `src/app/hud_style.h` (`drawPair`, `drawStats`, `drawRow`, `draw`), without boxes or
   backgrounds. A new look is a change in that file, never in the mode.
7. **Entry**: a line in `modes`, in `menu/main_menu.cpp`, and its image in `tools/extractor/Hud/Hud.cs` (`mode:<map>`).

Something any mode could use, such as the video player or the wall screen, goes in `src/engine` and knows nothing about the mode.

## Watch out

- Write the texts of the interface in English, inside `tr()`, and do not translate them: whoever translates finds them in a list
  ([Translating](TRANSLATING.md)).
- Do not change numbers of the weapon or of the player for a mode. Change what the mode does with the shot, in `playerShot`.
- What uses the interface or the video card must be released in `App::close`, before the interface ends.
- `loadLevel` runs in another thread, without the interface. What needs it, or the video services of Windows, starts after, as in
  `startRhythm`.
- A wait before the start uses `Countdown` (`src/game/ui/countdown.h`): the beeps of the game in the last three seconds.
- Pause everything of the mode when the menu is open. Behind the buy menu a round goes on and the player walks; only a song waits.

## Checking that nothing else changed

Run the automatic tests, as in [Testing](TESTING.md). Then run the previous version and the new one in test mode, on Ascent and on the skins map, with the same
`VAL_DT` and `VAL_TRACE=1`: `trace.txt` has to be identical. Images with shots differ a little even between two runs of the same
version, because the particles are random.
