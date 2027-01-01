# The training log

While one plays, ValEngine writes what happens to `logs/`, next to `data/`: one file for each session, called by when it began
(`2027-01-31_18-05-00.jsonl`). "Record Detailed Log" in the Match page turns it off. It never leaves the computer and never goes into the repository. The newest 60 sessions stay.

A session is the time in one place with one difficulty, as in `training.txt`. Walking a map without bots is one too. A file only appears after the
first shot, mark, or error that has a place in the map.

Each line is a JSON object with `type` and `t`, the seconds since the session began (the time with the menu open counts too: see `pause`). The file is written
about once a second, so the last line may be cut while one plays. Who reads it must ignore fields and types it does not know. `version` goes up only when something that exists changes its meaning.

Units: cm for places and distances, cm/s for speeds, degrees for angles, and the time in the unit that the name of the field says. Angle pairs are `[right, up]`:
positive is to the right and up. `yaw` grows to the right and `pitch` upwards; both are where the mouse aims, without the recoil. A target is a life of an enemy: the
next life in the same place has another `id`. `null` is what does not apply or was not measured.

| `type` | When | Fields |
| --- | --- | --- |
| `session` | first line | `version` (1), `when`, `app`, `map` (its file), `place` (as in `training.txt`), `level` (difficulty), `drill`, `bots_shoot`, `bots_armor`, `ammo` (0 endless magazine, 1 endless reserve, 2 as in a match), `sens`, `ads_sens`, `scope_sens`, `degrees_per_count` (at the hip), `fov` (horizontal, at the hip), `resolution` `[w, h]`, `fps_limit` (0: none), `step_hz` (of the movement), `counter_tap` and `crouch_tap` `[when, wait, hold]` (0 off, 1 on release, 2 on press; ms): sessions with a tap on are not compared with the others |
| `restart` | the drill or the match starts again | |
| `round` | a round ends | `won`, `text` |
| `pause` | the game stopped and came back (menu, another window) | `seconds`; `t` is when it stopped |
| `input` | an action goes down or up, by any of its keys | `action` (`forward`, `back`, `left`, `right`, `jump`, `crouch`, `walk`, `fire`, `aim`, `reload`... as in `settings.ini`), `down` |
| `weapon` | another weapon in hand | `name` |
| `reload` | starts or ends | `start`, `bullets` |
| `aim` | 120 times per second while an enemy is visible, and 10 while none is | `yaw`, `pitch`, `view` (how far the recoil takes the camera from the aim), `mouse` (counts since the last `aim`, `[right, down]`), `pos` (feet), `speed` (horizontal), `ground`, `crouched`, `ads` (0 to 1), `target` (id of the visible enemy nearest to the aim), `off` (from the aim to the center of its head), `dist` |
| `seen` | an enemy comes into view | `id`, `off`, `dist`, `pos` (feet of the enemy), `from` (eye of the player). Who is behind a smoke is not in view |
| `hidden` | it was out of view for 0.1 s, died or vanished | `id`, `alive`; `t` is the last time it was seen |
| `reaction` | the first bullet on it | `id`, `ms`: since `seen`, or since the last hit on another one, which keeps the player busy |
| `shot` | each shot | see below |
| `knife` | a swing that hit | `id`, `region`, `damage`, `killed` |
| `ability` | something of an ability | `name` |
| `enemy_shot` | an enemy fires | `id`, `gun`, `damage` (0: it missed; `life` stays the same where an ability took it), `region`, `wall`, `visible` (whether the player saw who fired), `off`, `dist`, `life` (of 150, with the armor, after it) |
| `death` | the player dies | `id` of who did it, `visible`, `pos` |
| `perf` | every 5 s of play | `fps`, `frame_ms` `[p50, p95, p99, worst]`, `game_ms`, `render_ms`, `gpu_ms`, `input_to_present_ms` `[p50, p99]` |
| `stutter` | a frame took more than 12 ms and 2.5 times the usual | `ms`, `pos` |
| `error` | something failed | `of` and `text`, and `pos` and `surface` when it has a place; see below |
| `mark` | the player pressed F8 | `pos`, `yaw`, `pitch`, `image`: the name of the picture of that frame (`.bmp`), in the same folder |
| `end` | last line; missing if the program was killed | `shots`, `hits`, `head`, `kills`, `deaths`, `reaction_ms`, `seconds` played: of the whole session |

## A shot

- `n`: number in the session. `weapon`, `alt` (alternate fire), `ads`.
- `speed`: part of the top speed with that weapon (0 to 1). `ground`, `crouched`. `burst`: bullets already counted in the recoil (0: the first one).
- `yaw`, `pitch`, `view`, `from` (eye).
- `cone`: `[of the shots, of the movement, total]`, the largest angle the bullet may leave the recoil by. `cone_still`: that of a first shot standing still.
- `recoil`: `[right, up]`, known before the roll. `side_swapped`: in this shot the recoil was rolled to go to the other side.
- `roll`: for each pellet, `[right, up]`: the random part. This is the RNG of the bullet, never longer than `cone[2]`.
  The fragments of the alternate fire of the Bucky are not logged.
- `target`: the visible enemy nearest to the aim, or `null`: `{"id", "off", "head_radius" (how big its head looks), "dist"}`.
- `hit`: `{"id", "region", "damage", "killed", "wall", "dist"}` of the best pellet, or `null`. `pellets_hit`.
- `without_roll` and `aim_only`: the region (`head`, `body`, `leg`, or `null`) that the same bullet would hit without the random part, and without the random part and the recoil.
  They are only asked: they change nothing in the game.
- `why`, with a single bullet: `hit`; `luck` (only the roll made it hit, or hit better); `spread` (the roll took it away, or made it worse); `recoil` (the aim was right and the recoil was not
  controlled); `aim` (none of them would hit); `null` without an enemy in view that explains it, or with pellets.

## Errors

`of` is the part: `Weapon`, `Bots`, `Bullet marks`, `Sound` and the others of the chat, when its file could not be read or used; `surface`, a wall with no material;
`effect`, a material without a mark of its own; `invisible wall`, a bullet that stopped where nothing is drawn, or more than 60 cm before or after what is drawn (an enemy drawn in the way gives this too); `fall`, the player fell
out of the map.

## Latency

`input_to_present_ms` goes from reading the keys and the mouse to handing the image to Windows. Before it there is at most one frame, as the keys are read once in each. The mouse, the keyboard, Windows
and the screen are not measured: no program can do it by itself.
