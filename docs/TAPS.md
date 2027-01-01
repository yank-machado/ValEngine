# Taps: the counter-strafe and the spray

What FUN60 Pro does with the keys of Windows (a key that, when it is let go or pressed, waits and taps another one), inside ValEngine and only there: no key is sent
to Windows or to any other program. It is in Progress > Taps, turned off until someone turns it on. The page measures a weapon, says which wait and which hold are the
best and whether on release or on press, and `USE THE BEST` turns them on.

| FUN60 Pro | Here |
| --- | --- |
| `trigger` `a` or `d`, `actions` the other one | Tap the Opposite Key |
| `trigger` `left` of the mouse, `actions` `ctrl` | Crouch With the Trigger |
| `trigger_event` | On Release, On Press |
| `initial_delay_ms`, `hold_ms` | Wait Before, Hold |

Close FUN60 Pro to use these, or both tap. Its `hold_ms` of 0 presses and lets go at once, and ValEngine reads the keys once per image: it almost never sees that tap.

## How it is measured

`src/game/training/tap_lab.cpp` runs the movement and the recoil of the game with each wait and hold, without an image, in steps of 5 ms (50 ms in the spray) and at the
frame rate of the settings. Nothing is random.

- **Stop:** seconds from letting go of the key until the cone is as in a first bullet standing still (up to 2% more) and does not open again in 0.6 s. The hold is the
  middle of those that are as good as the best in runs of 0.1, 0.15, 0.2, 0.3 and 1 s: one that is too long turns a short run around.
- **Spray:** how many of ten bullets (or of the magazine, if it has fewer) would hit something 40 cm wide at 20 m with the recoil controlled, standing still. Only
  the cone counts: crouching also takes the view 40 cm down, and the crosshair with it.

## With the Vandal, at 240 frames per second

| To stop after a long run | Until the bullet is accurate |
| --- | --- |
| Only letting go | 141 ms |
| Opposite key on release, no wait, 95 ms (80 to 115 are as good) | 128 ms |
| Opposite key on press | 141 ms, and 55 cm of the run are lost |

| Spray of ten | On the chest |
| --- | --- |
| Standing | 71% |
| Crouching on press, no wait, for the whole spray (700 ms) | 78% |
| Crouching on press for 90 ms | 71% |
| Crouching on release | 71%: the burst is already over |

`key_tap.{h,cpp}` is the tap itself, the same one in the measure and in the game.
