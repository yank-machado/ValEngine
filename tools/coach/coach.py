"""Measures the training logs of ValEngine (docs/TRAINING_LOG.md), for Claude or anyone to say what to train next.

    python coach.py <log or folder> [more logs] [--last N] [--json]

It only measures: what each number means, and the drill for it, is in docs/COACH.md. Python 3.9 or later, nothing to install.
Angles in degrees, right and up positive; times in seconds.
"""
import argparse
import json
import math
import statistics as st
import sys
from collections import Counter, defaultdict
from pathlib import Path

FEW = 20           # below this many cases, a number is only a hint
MOVING = .1        # opening of the movement, in degrees, that counts as shooting on the move: a head at 20 m looks about .4 wide each way
LONG_BURST = 6     # from this bullet on, it is a long spray
MOVES = 15         # degrees per second: the crosshair started to move
TINY = 1e-6
STOPPED = .6       # seconds: a first shot later than this after letting go of a key has nothing to do with that stop
WALKED = .1        # seconds a key has to be down to count as walking, and not as the tap that stops
RISES = 30         # cm/s above the slowest moment: the opposite key already moves the player
OPPOSITE = {"left": "right", "right": "left", "forward": "back", "back": "forward"}
CELL = 300         # cm: enemies seen this close to each other are the same place


def number(v, digits=3):
    return None if v is None else round(v, digits)


def median(values):
    values = [v for v in values if v is not None]
    return st.median(values) if values else None


def share(part, whole):
    """A share with the 95% interval of Wilson: with few cases it is wide, and nothing should be concluded from it."""
    if not whole:
        return {"n": 0, "share": None}
    p, z = part / whole, 1.96
    d = 1 + z * z / whole
    c, r = (p + z * z / (2 * whole)) / d, z * math.sqrt(p * (1 - p) / whole + z * z / (4 * whole * whole)) / d
    return {"n": whole, "share": round(p, 3), "low": round(max(0, c - r), 3), "high": round(min(1, c + r), 3)}


def read(path):
    """The lines of a log. One cut by a crash is skipped and counted."""
    lines, broken = [], 0
    with open(path, encoding="utf-8-sig", errors="replace") as f:
        for text in f:
            if not text.strip():
                continue
            try:
                line = json.loads(text)
                lines.append(line) if isinstance(line, dict) and "type" in line else None
            except ValueError:
                broken += 1
    return lines, broken


def cone(s, which):
    return (s.get("cone") or [0, 0, 0])[which]


def cause(s):
    """Why a bullet missed, or None. The game says it in `why`; here the random part is told apart by what opened the cone."""
    why = s.get("why")
    if s.get("hit") or not why:
        return None
    if why == "spread":
        return "random: moving" if cone(s, 1) > MOVING else "random: long spray" if s.get("burst", 0) >= LONG_BURST - 1 else "random: bad luck"
    return "aim or recoil in a spray" if why == "aim" and s.get("burst", 0) >= 1 else {"recoil": "recoil not controlled"}.get(why, why)


def first_movement(samples):
    """Reaction and the first movement towards a target: how much of the way it covers. 1 stops on the head, less stops short of it.
    samples: (t, yaw, pitch, right, up) since the target came into sight."""
    if len(samples) < 6:
        return None
    t0, _, _, x0, y0 = samples[0]
    away = math.hypot(x0, y0)
    if away < 1:  # already on it: nothing to measure
        return None
    speeds = []
    for a, b in zip(samples, samples[1:]):
        dt = b[0] - a[0]
        turn = (b[1] - a[1] + 180) % 360 - 180
        speeds.append(math.hypot(turn * math.cos(math.radians(a[2])), b[2] - a[2]) / dt if dt > TINY else 0)
    start = next((i for i in range(len(speeds) - 1) if speeds[i] > MOVES and speeds[i + 1] > MOVES), None)
    if start is None:
        return None
    peak = start
    for i in range(start, len(speeds)):
        if speeds[i] > speeds[peak]:
            peak = i
        elif speeds[i] < .2 * speeds[peak]:
            break
    else:
        return {"reaction": samples[start][0] - t0, "covered": None, "away": away, "settles": None}
    left = (samples[i][3] * x0 + samples[i][4] * y0) / away
    return {"reaction": samples[start][0] - t0, "covered": 1 - left / away, "away": away, "settles": samples[i][0] - samples[start][0]}


def fights_of(lines):
    """Each time an enemy comes into view. The lines stay in the order of the file: `hidden` carries an earlier time than the lines before it."""
    fights, open_ = [], {}
    for line in lines:
        kind, t = line["type"], line.get("t", 0)
        if kind == "seen":
            f = {"seen": line, "alone": not open_, "samples": [], "shot": None, "killed": None, "until": t, "broken": False}
            open_[line.get("id")] = f
            fights.append(f)
        elif kind == "hidden":
            open_.pop(line.get("id"), None)
        elif kind in ("pause", "restart"):  # the clock went on with the game stopped
            for f in open_.values():
                f["broken"] = True
        elif kind == "aim" and line.get("target") in open_ and line.get("off"):
            f = open_[line["target"]]
            if f["shot"] is None:
                f["samples"].append((t, line["yaw"], line["pitch"], *line["off"]))
        elif kind == "shot":
            f = open_.get((line.get("target") or {}).get("id"))
            if f and f["shot"] is None:
                f["shot"] = line
            hit = line.get("hit") or {}
            if hit.get("killed") and hit.get("id") in open_:
                open_[hit["id"]]["killed"] = t
    return fights


def stops_of(lines):
    """Each first shot after letting go of a movement key: (shot, what went wrong or None).
    Shooting early and holding the opposite key for too long both open the cone: the speed still falling or rising again tells them apart."""
    stops, down, last = [], {}, None
    for line in lines:
        kind, t = line["type"], line.get("t", 0)
        if kind in ("pause", "restart"):  # keys may change with the game stopped
            down, last = {}, None
        elif kind == "input" and line.get("action") in OPPOSITE:
            key = line["action"]
            if line.get("down"):
                down[key] = t
                if last and key != OPPOSITE[last["key"]]:  # walks again, or another way
                    last = None
            elif key in down:
                since = down.pop(key)
                if not (last and key == OPPOSITE[last["key"]]) and t - since >= WALKED:
                    last = {"key": key, "up": t, "speeds": []}
        elif kind == "aim" and last and line.get("speed") is not None:
            last["speeds"].append(line["speed"])
        elif kind == "shot":
            if last and not line.get("burst", 0) >= 1 and line.get("ground") is not False and t - last["up"] <= STOPPED:
                v = last["speeds"]
                rising = len(v) > 1 and v[-1] > min(v) + RISES
                stops.append((line, None if cone(line, 1) <= MOVING else "walking the other way" if rising else "shot too early"))
            last = None  # only the first shot of each stop
    return stops


def places_of(fights):
    """Where the crosshair was farthest from the enemies that showed up, in cm of the map."""
    cells = defaultdict(list)
    for f in fights:
        if f["seen"].get("pos") and f["seen"].get("off"):
            cells[tuple(round(v / CELL) for v in f["seen"]["pos"])].append(f["seen"])
    worst = sorted(((median([math.hypot(*s["off"]) for s in g]), g) for g in cells.values() if len(g) >= 3), key=lambda x: -x[0])[:5]
    return [{"enemy at": [round(st.mean(s["pos"][k] for s in g)) for k in range(3)], "times": len(g), "crosshair to head": round(away, 1)} for away, g in worst]


def measure(lines, broken=0):
    kinds = defaultdict(list)
    for line in lines:
        kinds[line["type"]].append(line)
    shots, head = kinds["shot"], (kinds["session"] or [{}])[0]
    length = max((l.get("t", 0) for l in lines), default=0)
    out = {"session": {k: v for k, v in head.items() if k not in ("type", "t")}, "seconds": number(length, 1),
           "paused": number(sum(p.get("seconds") or 0 for p in kinds["pause"]), 1), "broken lines": broken}

    # --- each target, from the moment it is seen ---
    fights = fights_of(lines)
    timed = [f for f in fights if not f["broken"]]
    moves = [m for m in (first_movement(f["samples"]) for f in timed if f["alone"]) if m]
    covered = [m["covered"] for m in moves if m["covered"] is not None]
    answered = [f for f in fights if f["shot"]]
    first = [f["shot"] for f in answered if f["shot"].get("burst", 0) < 1]  # not the ones in the middle of a spray
    # Whoever comes in by the edge of the screen was brought there by the turn of the player: it says nothing of where the crosshair waited.
    edge = .8 * (head.get("fov") or 103) / 2
    waited = [f for f in fights if f["seen"].get("off") and abs(f["seen"]["off"][0]) < edge]
    offs = [f["seen"]["off"] for f in waited]
    out["targets"] = {
        "seen": len(fights), "killed": sum(f["killed"] is not None for f in fights), "answered with a shot": len(answered),
        "came in by the edge of the screen": len(fights) - len(waited),
        "crosshair to head when seen": number(median([math.hypot(*o) for o in offs]), 2),
        "of that, sideways": number(median([abs(o[0]) for o in offs]), 2),
        "of that, head above the crosshair": number(median([o[1] for o in offs]), 2),
        "seen to first shot": number(median([f["shot"]["t"] - f["seen"]["t"] for f in timed if f["shot"]])),
        "seen to kill": number(median([f["killed"] - f["seen"]["t"] for f in timed if f["killed"] is not None])),
        "farthest places": places_of(waited),
    }
    out["first movement"] = {
        "n": len(covered), "reaction": number(median([m["reaction"] for m in moves])), "covered": number(median(covered), 2),
        "spread of covered": number(st.pstdev(covered), 2) if len(covered) > 1 else None,
        "stops short": share(sum(c < .9 for c in covered), len(covered)), "goes past": share(sum(c > 1.1 for c in covered), len(covered)),
    }

    def region(s):
        return (s.get("hit") or {}).get("region")

    def hit(group):
        return share(sum(bool(s.get("hit")) for s in group), len(group))

    def heads(group):  # of those that hit
        return share(sum(region(s) == "head" for s in group), sum(bool(s.get("hit")) for s in group))

    out["first shots"] = {
        "n": len(first), "hit": hit(first), "head": heads(first), "moving": share(sum(cone(s, 1) > MOVING for s in first), len(first)),
        "head above the crosshair": number(median([s["target"]["off"][1] for s in first]), 2),
        "head to the right of it": number(median([s["target"]["off"][0] for s in first]), 2),
    }

    # --- each bullet ---
    aimed = [s for s in shots if s.get("target") or s.get("hit")]
    lost = Counter(c for c in map(cause, aimed) if c)
    out["shots"] = {
        "fired": len(shots), "no target in sight": len(shots) - len(aimed), "hit": hit(aimed), "head": heads(aimed),
        "missed because of": dict(lost.most_common()),
        "luck": {"hit, or hit better, only by the random part": sum(s.get("why") == "luck" for s in aimed),
                 "missed only by it": sum(v for k, v in lost.items() if k.startswith("random")),
                 "hit worse because of it": sum(s.get("why") == "spread" and bool(s.get("hit")) for s in aimed)},
        "not explained (pellets, or nobody near)": sum(not s.get("why") for s in aimed),
    }

    def table(key):
        groups = defaultdict(list)
        for s in aimed:
            if (k := key(s)) is not None:
                groups[k].append(s)
        return {k: {"hit": hit(g), "head": heads(g)} for k, g in sorted(groups.items())}

    def metres(s):
        d = (s.get("target") or s.get("hit") or {}).get("dist")
        return None if d is None else "1: to 15 m" if d < 1500 else "2: 15 to 30 m" if d < 3000 else "3: over 30 m"

    out["by bullet of the burst"] = table(lambda s: "1" if s.get("burst", 0) < 1 else "2-3" if s["burst"] < 3 else "4-5" if s["burst"] < LONG_BURST - 1 else "6+")
    out["by distance"] = table(metres)
    out["by weapon"] = table(lambda s: s.get("weapon"))
    out["by third of the session"] = table(lambda s: 1 + min(2, int(3 * s.get("t", 0) / max(length, TINY))))

    # --- stopping, and the right button ---
    stops = stops_of(lines)
    out["stopping"] = {"first shots after a stop": len(stops), "still": share(sum(w is None for _, w in stops), len(stops)),
                       "not still because of": dict(Counter(w for _, w in stops if w).most_common())}
    sights, pressed = defaultdict(lambda: defaultdict(list)), False
    for s in lines:
        if s["type"] in ("pause", "restart"):
            pressed = False
        elif s["type"] == "input" and s.get("action") == "aim":
            pressed = bool(s.get("down"))
        elif s["type"] == "shot" and not s.get("alt") and (s.get("target") or s.get("hit")):
            how = "sight open" if s.get("ads") else "sight still opening" if pressed else "hip"
            sights[s.get("weapon") or "?"][how + (", first bullet" if s.get("burst", 0) < 1 else ", spray")].append(s)
    out["right button"] = {gun: {k: {"hit": hit(g), "head": heads(g)} for k, g in sorted(groups.items())}
                           for gun, groups in sorted(sights.items()) if any(k.startswith("sight") for k in groups)}

    # --- what came from the other side, and from the computer ---
    wounds = [e for e in kinds["enemy_shot"] if e.get("damage")]
    out["taken"] = {"deaths": len(kinds["death"]), "deaths to someone out of sight": sum(d.get("visible") is False for d in kinds["death"]),
                    "hits from someone out of sight": share(sum(e.get("visible") is False for e in wounds), len(wounds)),
                    "rounds won": share(sum(bool(r.get("won")) for r in kinds["round"]), len(kinds["round"]))}
    out["computer"] = {
        "fps": number(median([p.get("fps") for p in kinds["perf"]]), 0),
        "frame, 99% below (ms)": number(median([(p.get("frame_ms") or [None] * 4)[2] for p in kinds["perf"]]), 1),
        "input to image (ms)": number(median([(p.get("input_to_present_ms") or [None])[0] for p in kinds["perf"]]), 1),
        "stutters": len(kinds["stutter"]),
        "shots up to 0.2 s after one": sum(any(0 <= s["t"] - h["t"] < .2 for h in kinds["stutter"]) for s in shots),
    }
    out["errors"] = dict(Counter(f"{e.get('of', '?')}: {e.get('text', '')}" for e in kinds["error"]).most_common(20))
    out["marks"] = [{k: m.get(k) for k in ("t", "pos", "image")} for m in kinds["mark"]]
    out["few cases"] = [n for n, k in (("first movement", len(covered)), ("first shots", len(first)), ("shots", len(aimed)), ("stopping", len(stops) or FEW)) if k < FEW]
    return out


def find(paths, last):
    files = [f for p in map(Path, paths) for f in (sorted(p.glob("*.jsonl")) if p.is_dir() else [p])]
    return files[-last:] if last else files


def show(value, depth=0):
    for k, v in value.items():
        pad = "  " * depth
        if isinstance(v, dict) and "share" in v:
            print(f"{pad}{k}: " + ("-" if not v["n"] else f"{v['share']:.0%} of {v['n']} (95%: {v['low']:.0%} to {v['high']:.0%})"))
        elif isinstance(v, dict) and v:
            print(f"{pad}{k}:")
            show(v, depth + 1)
        else:
            print(f"{pad}{k}: {'-' if v in (None, {}, []) else v}")


def compare(results):
    """One line for each session, oldest first. Only the same place, level and weapon can be compared."""
    def percent(v):
        return "-" if v["share"] is None else f"{v['share']:.0%}"
    print("=== one line per session: place | level | shots | hit | head | first shot moving | away when seen | reaction | covered | seen to kill")
    for name, r in results.items():
        s, t, m = r["session"], r["targets"], r["first movement"]
        print(name, s.get("place"), s.get("level"), r["shots"]["hit"]["n"], percent(r["shots"]["hit"]), percent(r["shots"]["head"]),
              percent(r["first shots"]["moving"]), t["crosshair to head when seen"], m["reaction"], m["covered"], t["seen to kill"], sep=" | ")


def main():
    if hasattr(sys.stdout, "reconfigure"):
        sys.stdout.reconfigure(encoding="utf-8")
    a = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    a.add_argument("paths", nargs="+")
    a.add_argument("--last", type=int, default=0, help="only the newest N logs")
    a.add_argument("--json", action="store_true")
    o = a.parse_args()
    files = find(o.paths, o.last)
    if not files:
        sys.exit("No log found.")
    results = {f.name: measure(*read(f)) for f in files}
    if o.json:
        return print(json.dumps(results, indent=1, ensure_ascii=False))
    for name, r in results.items():
        print(f"=== {name}")
        show(r)
        print()
    if len(results) > 1:
        compare(results)


if __name__ == "__main__":
    main()
