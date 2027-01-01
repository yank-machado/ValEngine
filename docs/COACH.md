# Coach

How a [training log](TRAINING_LOG.md) becomes advice. `tools/coach/coach.py` measures, and this page says what each number means, what to train for it and
where that comes from. Whoever gives the advice, a person or Claude, follows it instead of inventing numbers.

```powershell
python tools/coach/coach.py <folder of the logs> --last 5
python tools/coach/coach_test.py
```

Python 3.9 or later, nothing to install. The logs are of each person and never go into the repository.

## Rules of the advice

1. **One thing at a time.** Take the fault that costs the most bullets or fights, at most two, and say what number has to change.
2. **Few cases are only a hint.** The program lists under `few cases` what has fewer than 20, and each share comes with its 95%
   interval. Two sessions whose intervals overlap did not differ.
3. **Compare like with like**: same drill, same weapon, same sensitivity. A harder drill makes every number worse.
4. **Luck is not a fault.** A bullet that only the random part took off the target asks for no aim training.
5. **No rank, no "professional average".** These numbers come from bots on this engine, and nobody measured players here.
6. **Say what comes from a study and what is a habit of good players.** The table marks each one.

## From the number to the training

| Number | What it says | What to train | Base |
| --- | --- | --- | --- |
| `crosshair to head when seen`, large and sideways | The crosshair was not where the enemy came out | Walk the map without shooting, crosshair on the next corner. Near corner or wide peek: farther from the wall; far corner: closer to it | Practice [1] |
| `head above the crosshair` above zero when seen | The crosshair goes around too low (below zero: too high) | The same walk at head height, also on ramps and stairs, where the height changes | Practice [1] |
| `stops short` high | The first movement ends before the head, and the correction costs time | Flicks on still targets, faster than is comfortable, letting some miss, until the first movement gets there | Study [2] |
| `goes past` high | The first movement goes beyond the head | The same flicks, slower, looking at the head and not at the crosshair; then bring the speed back | Practice [3] |
| `spread of covered` large | Each flick ends in a different place: it weighs more than the speed | Same distance, same target, many times; only then vary | Study [2] |
| `reaction` (here; the one in the log is until the first bullet that hits) | From the target in sight to the crosshair moving. Changes little with training | Look at what comes before: pre-aim and the place to hold | Study [2] |
| `first shots: moving`, `random: moving` | Shot before stopping: the cone opens | Move sideways, tap the opposite key, one bullet, and only then the next. First against a wall, looking at the marks | Practice [4], Riot's times [5] |
| `stopping`: `shot too early` | The first shot after letting go of a key came while the player was still slowing down | Wait for the stop: one bullet at a time, against a wall, slower than is comfortable | Our reading |
| `stopping`: `walking the other way` | The opposite key was held for so long that it already moved the player | A tap, not a hold | Our reading |
| `right button`: `sight still opening` | The shot came before the sight was open, and counts as one from the hip | Right button first, then the shot, and keep it down until the last bullet of the spray. As a toggle, this line means nothing | Our reading |
| `random: long spray` | The burst went on after the cone opened | Bursts of 3 to 5 and stop, at medium range; single bullets when far | Practice [6] |
| `recoil not controlled` | The crosshair was on the target and the recoil took the bullet away | One weapon at a time, against a wall: pull down in the first bullets, and only then the side | Practice [7] |
| `aim or recoil in a spray` | The log cannot tell the two apart | Look at `by bullet of the burst`: if the first bullet hits and the next do not, it is the recoil | Our reading |
| `aim`, on the first bullet | The crosshair was off the target | `right` and `up` of `first shots` say to which side | Our reading |
| `seen to first shot` long, and `reaction` normal | Takes long to confirm or to correct | Trust the first movement: shoot when it arrives, with a limit of time in the drill | Our reading |
| Last `third of the session` worse | Tired, or no longer paying attention | Shorter sessions. Worse only in the first third is lack of warming up | Study [8] |
| `farthest places` | Where on the map the enemy comes out far from the crosshair | Repeat the drill of that place, or make one with few bots there | Practice [1] |
| `deaths to someone out of sight`, `hits from someone out of sight` | Exposed to more than one place at once | Clear one corner at a time; a drill of the editor with fewer bots | Our reading |
| `computer` with many `stutters` or a slow frame, or `errors` | The computer or the map got in the way | Solve this before judging the aim: those moments do not count | Our reading |

## How long

In 7,174 players of an aim trainer, most of the gain of a day came in the first 30 to 50 minutes (the summary of the study says 30, its
results about 50), and beyond an hour there was nothing more. A day off hardly mattered [8]. So: 20 to 45 minutes, a warm-up of three short rounds, one
main drill, and measure again after about five sessions.

## Limits

- It is for hands. Whoever plays with a program that presses keys gets no advice from it, and no number here is meant to set one up.
- "Without the random part" fires the same ray again in this engine. It explains a bullet here, not one of a match of VALORANT.
- `input to image` is the latency of the program. The mouse and the monitor add theirs, which only a camera or a sensor measures.
- The angle to the head changes with the mouse and with the steps of both. The start of the movement is taken from the turn of the view
  alone, but `covered` also has the steps in it: trust it more in drills where nobody runs.
- An enemy that comes in by the edge of the screen is left out of `crosshair to head when seen`: the player turned to it.
- The studies measured still targets on a screen, without recoil or anyone shooting back.

## Sources

1. [How to improve crosshair placement](https://theglobalgaming.com/valorant/how-to-improve-crosshair-placement), The Global Gaming.
2. [Kinematic markers of skill in first-person shooter video games](https://www.biorxiv.org/content/10.1101/2023.02.27.530169.full.pdf), 2023, 86 people
   in the main experiment: who covers more of the way in the first movement, and always the same, is faster; the peak speed did not matter. It is a
   correlation, and most of them did not play shooters.
3. [hnA tacFPS Aim Guide](https://docs.google.com/document/d/1WZbVuSqRiDhY77jsVDOOVaylWtHiKc06S0Xvw2QJveo/mobilebasic), of the community: 60 to 80% of hits when training speed, 90 to 95% when training precision.
4. [A complete guide to counter-strafing](https://dotesports.com/valorant/news/a-complete-guide-to-counter-strafing-in-valorant), Dot Esports.
5. [How to improve your aim, using Riot's own published numbers](https://turbosmurfs.gg/article/how-to-improve-aim-in-valorant): with the Phantom, the speed where
   the error ends comes in 0.104 s with the opposite key and 0.110 s by only letting go. The gain in time is small: what matters is waiting to stop.
   Second hand, without a link to Riot.
6. [Counter-strafing: how to shoot accurately](https://metabot.gg/en/valorant/guides/valorant-counter-strafing-shooting-mechanics), MetaBot.
7. [Spray patterns and recoil control](https://www.pcgamesn.com/valorant/spray-patterns-recoil-control), PCGamesN.
8. [Long-term motor learning in the "wild"](https://www.frontiersin.org/articles/10.3389/fnhum.2021.777779), Frontiers in Human Neuroscience, 2021.
