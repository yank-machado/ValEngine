# Adding an agent

Jett is the example to follow. An agent is one class of rules, one list of what is seen and heard, and its icons. The keys, the bar of
abilities, the movement, the smokes, the bots and the narration already serve any agent.

**The goal is training, so every number comes from the game.** Nothing is adjusted by feel, and what is
a choice of ours is written down as one, in the code.

## 1. Read everything before writing code

Most of the work is finding out how the game does it. Each ability is a few files, in the folder of the agent, which has an internal
name (Jett is `Wushu`): `extractor find Characters/<name>/S0/` lists them.

| File | What it says | How to read it |
| --- | --- | --- |
| `Ability_<Agent>_<slot>_...` | charges, times of each state, what it takes from the hands, damage, clips | `json`, `logic` |
| the `Comp_`, `Buff` and `Projectile_` it mentions | forces, curves, speed, gravity, size, duration | `json`, `logic` |
| `FXC_...` | which effect and sound starts and ends, when, and what changes the sound | `logic` |
| `EffectAbilityVOComponent` in the `FXC_` | what the agent says, its priority and delay | `json` |
| particle systems in `VFX/` | each emitter, module by module | `json`, then `effect.py` |
| materials | whether it is opaque, two-sided, lit, and its math | `expressions` |
| `FP_<Agent>_...` and the animation program | clips of the hands, and what moves them while they hold something | `nodes`, `curves` |
| widgets in `UI/InGame/HUD` | sizes and states of what is on the screen | `widget` |
| sound events | the voices, volumes, loops and what bends them | `tree`, `listen` |

The slot in a file name is not always the key: the smoke of Jett is `Ability_4` and its effects are in `Ability_C`.

```powershell
$x = 'tools/extractor/bin/Release/net10.0/extractor.exe'
& $x logic /Game/Characters/Wushu/S0/Ability_4/FXC_Wushu_4_SmokeProjectile | python tools/study/logic.py
& $x json /Game/<effect> | Out-File effect.json -Encoding utf8; python tools/study/effect.py effect.json <emitter>
```

Write the answers to these before the first line of code:

- Charges, and what gives each one back: the round, kills, time.
- For each ability: seconds to get ready, until it acts, until the weapon is back, and how long it lasts.
- What can interrupt what. Try every pair in both orders: this is where players combine them.
- What happens when the key is held, pressed too soon, or released.
- What happens to all of it on death, on a new round and on a weapon change in the middle.
- Whether it changes the movement, the sight (and from the inside), the sound, the life, or the accuracy.

## 2. Write it

1. **Rules:** `src/game/abilities/<agent>.{h,cpp}`, a class derived from `AbilityKit`, without video or sound, added to `val_rules` in
   `CMakeLists.txt` and to `kKits`, in `ability_kit.cpp`. `push` only asks for forces; `step` changes things and says what happened with the
   name of an event. The kit also says the damage and the range of its shots (`AbilityShot`), which events the bots hear (`loud`), which
   ability the kills give back (`recharge.key`), and the words under the bar of time (`timer.text`). What changes the life, the weapons or
   the bots is there too, and the application applies it: `mends` and `extra`, `untouchable`, `unseen`, `stim`, `glares`, and `notice` for
   why a key did nothing (see `reyna.cpp`).
   Test it in `tests/abilities_tests.cpp`: distances, heights, times, charges and every pair of abilities.
2. **What is seen and heard:** an `AbilitySet` in `tools/extractor/Weapons/Weapon.Abilities.cs`, with the same names of events, and a line
   in `AbilitySets`. `extractor abilities <name> build/data/<Agent>.abilities` writes the file the kit names in `file()`.
   A change of its format changes the four letters at its start, here and in `AbilityView::kVersion`.
3. **Icons:** lines `ability:<name>:<0-3>` in `tools/extractor/Hud/Hud.cs`, from `Abilities/assets/ShippingIcons`: `NormalNew` has the old
   ones. Also `kill:<Agent>:<key>` for what kills, and `prompt:<name>:<key>:<0|1>` if the mouse buttons do something with it in the hand.
4. **Installation:** nothing to do. `Setup` reads the file of every agent in `kKits`.
5. **Docs:** the agent and its keys in the README.

## Made for Jett so far

These are in shared files but only know her. Make each one general when the next agent needs it, and not before:

| Where | What |
| --- | --- |
| `ability_kit.cpp` | `SmokeCloud` has the size, the times and the curve of her smoke |
| `ability_view.cpp` | `kInSmoke` is the fog inside hers (other smokes are hollow); `holding` knows the clips `held` and `smoke` |
| `src/app/abilities.cpp` | `abilityShot` marks the wall and sounds as the knife does |
| `Weapon.Abilities.cs` | the arms used to read the clips; the sound that depends on how many knives are left |
| `AbilityInput` | there is no second press with a target, such as a place on a map |

An agent who holds no thing of its own has no `Held`, `Alone` nor `Tracer` in its `AbilitySet`, and an effect on the arms has `Hand:` and the
bone or the socket as its point (`Reyna`, in `Weapon.Abilities.cs`). In the world, the point `Viewer` turns the effect to who looks at it, and
`Way` to where it was thrown.

Things that stay in the world and are more than an effect (walls, turrets, traps), that hit an area, or that are aimed on the map do not exist yet. They are new pieces,
and it is worth choosing the next agent knowing that one who smokes or moves costs much less than one who builds.

## What went wrong with Jett

- **Invented or old art.** Icons, sizes and states of the HUD come from the widgets in use, never from memory.
- **A fixed sound where the game has a changing one.** An event is often several voices, with an entrance, a loop and an end, and the
  `FXC_` bends them with speed, turning or what is left. Read the whole tree.
- **Charges that came back by themselves.** Follow the match. Practice without limits is the option "Infinite Abilities".
- **One order worked and the other did not** (updraft then dash, dash then updraft). Each force has its own clock and goes on when
  the hands change.
- **Hands that floated.** With something in the hands they also need the additive clips of running, jumping and landing, and the pull of the camera.
  An additive of type 1 turns in the space of the model (`clip_pose.h`).
- **Artifacts that only last a frame.** They depend on the frame rate: try `VAL_DT` of `.0042`, `.0071` and `.0083`, while moving and looking
  around, and `VAL_FX_HIDE=!<emitter>` to see one emitter at a time. The cause was always in how every effect is drawn, so the fix is general.
- **Options that spoke only of her.** A text in the menu has to serve any agent.
- **Old rules that did not know abilities exist.** Go through the settings (Auto-Equip), the scoreboard, the narration, the kill feed, the drills and
  the bots, and ask of each one what the ability changes there.

## 3. Check it before delivering

Follow [Testing](TESTING.md), with the name of the agent in `VAL_HANDS`. `VAL_KEYS` presses the keys (C 67, Q 81, E 69, X 88) and
`tools/study/sheet.ps1` puts the images of a run on a single page.

- [ ] Each ability alone, every pair in both orders, and in the air
- [ ] With and without "Infinite Abilities", down to zero charges, and the ultimate again after it ends
- [ ] The weapon that comes back: both choices of Auto-Equip, and a weapon asked for in the middle
- [ ] Each effect from the outside, from the inside, at its start and at its end
- [ ] What it says, with the narration on and off
- [ ] Bar of abilities, top bar with the ultimate ready and in use, kill feed
- [ ] Bots: what they see, hear and shoot
- [ ] Another agent, without abilities, still plays as before
