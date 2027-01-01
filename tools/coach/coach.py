"""Measures training logs of ValEngine, for Claude (or anyone) to say what to train next.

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
STILL = 1e-3       # opening of the movement, in degrees, that already counts as shooting on the move
LONG_BURST = 6     # from this bullet on, it is a long spray
MOVES = 15         # degrees per second: the crosshair started to move
FAST = 1e-6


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


def cause(s):
    """Why a bullet went where it went. The game fires the same ray again without the random part, and with the crosshair alone."""
    if s.get("hit"):
        return "hit" if s.get("hitNoRoll", True) else "lucky hit"
    if not s.get("aim"):
        return "no target in sight"
    if s.get("hitNoRoll"):
        cone = s.get("cone") or {}
        if cone.get("move", 0) > STILL:
            return "random: moving"
        return "random: long spray" if s.get("burst", 0) >= LONG_BURST - 1 else "random: bad luck"
    if s.get("burst", 0) >= 1:
        return "recoil not controlled" if s.get("hitAim") else "aim or recoil in a spray"
    return "recoil not controlled" if s.get("hitAim") else "aim"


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
        speeds.append(math.hypot(turn * math.cos(math.radians(a[2])), b[2] - a[2]) / dt if dt > FAST else 0)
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


def measure(lines, broken=0):
    kinds = defaultdict(list)
    for line in lines:
        kinds[line["type"]].append(line)
    shots, head = kinds["shot"], (kinds["session"] or [{}])[0]
    length = max((l.get("t", 0) for l in lines), default=0)
    out = {"session": {k: v for k, v in head.items() if k not in ("type", "t")}, "seconds": number(length, 1), "broken lines": broken}

    # --- each target, from the moment it is seen ---
    fights, open_ = [], {}
    for line in sorted(lines, key=lambda l: l.get("t", 0)):
        kind, t = line["type"], line.get("t", 0)
        if kind == "target":
            who = line.get("id")
            if line.get("event") == "seen":
                open_[who] = {"seen": line, "samples": [], "shot": None, "killed": None}
                fights.append(open_[who])
            elif who in open_:
                if line.get("event") == "dead":
                    open_[who]["killed"] = t
                del open_[who]
        elif kind == "aim" and line.get("id") in open_:
            f = open_[line["id"]]
            if f["shot"] is None:
                f["samples"].append((t, line["yaw"], line["pitch"], line["right"], line["up"]))
        elif kind == "shot" and (line.get("aim") or {}).get("id") in open_:
            f = open_[line["aim"]["id"]]
            f["shot"] = f["shot"] or line
    moves = [m for m in (first_movement(f["samples"]) for f in fights) if m]
    covered = [m["covered"] for m in moves if m["covered"] is not None]
    first = [f["shot"] for f in fights if f["shot"]]
    out["targets"] = {
        "seen": len(fights), "killed": sum(f["killed"] is not None for f in fights), "answered with a shot": len(first),
        "crosshair to head when seen": number(median([math.hypot(f["seen"]["right"], f["seen"]["up"]) for f in fights if "right" in f["seen"]]), 2),
        "of that, sideways": number(median([abs(f["seen"]["right"]) for f in fights if "right" in f["seen"]]), 2),
        "of that, head above the crosshair": number(median([f["seen"]["up"] for f in fights if "up" in f["seen"]]), 2),
        "seen to first shot": number(median([f["shot"]["t"] - f["seen"]["t"] for f in fights if f["shot"]])),
        "seen to kill": number(median([f["killed"] - f["seen"]["t"] for f in fights if f["killed"] is not None])),
    }
    out["first movement"] = {
        "n": len(covered), "reaction": number(median([m["reaction"] for m in moves])), "covered": number(median(covered), 2),
        "spread of covered": number(st.pstdev(covered), 2) if len(covered) > 1 else None,
        "stops short": share(sum(c < .9 for c in covered), len(covered)), "goes past": share(sum(c > 1.1 for c in covered), len(covered)),
    }
    out["first shots"] = {
        "hit": share(sum(bool(s.get("hit")) for s in first), len(first)),
        "head": share(sum(s.get("region") == "head" for s in first if s.get("hit")), sum(bool(s.get("hit")) for s in first)),
        "moving": share(sum((s.get("cone") or {}).get("move", 0) > STILL for s in first), len(first)),
        "head above the crosshair": number(median([s["aim"]["up"] for s in first]), 2),
        "head to the right of it": number(median([s["aim"]["right"] for s in first]), 2),
    }

    # --- each bullet ---
    aimed = [s for s in shots if s.get("aim") or s.get("hit")]
    hits = [s for s in aimed if s.get("hit")]
    causes = Counter(cause(s) for s in shots)
    lost = {k: v for k, v in causes.items() if k not in ("hit", "lucky hit", "no target in sight")}
    out["shots"] = {
        "fired": len(shots), "with a target in sight": len(aimed), "hit": share(len(hits), len(aimed)),
        "head": share(sum(s.get("region") == "head" for s in hits), len(hits)),
        "missed because of": dict(sorted(lost.items(), key=lambda x: -x[1])),
        "luck": {"lucky hits": causes["lucky hit"], "hits the random part took": sum(v for k, v in lost.items() if k.startswith("random"))},
        "no target in sight": causes["no target in sight"],
    }

    def table(key):
        groups = defaultdict(list)
        for s in aimed:
            if (k := key(s)) is not None:
                groups[k].append(s)
        return {k: {"hit": share(sum(bool(s.get("hit")) for s in g), len(g)),
                    "head": share(sum(s.get("region") == "head" for s in g), len(g))} for k, g in sorted(groups.items())}

    def metres(s):
        d = (s.get("aim") or {}).get("dist")
        return None if d is None else "1: to 15 m" if d < 15 else "2: 15 to 30 m" if d < 30 else "3: over 30 m"

    out["by bullet of the burst"] = table(lambda s: "1" if s.get("burst", 0) < 1 else "2-3" if s["burst"] < 3 else "4-5" if s["burst"] < LONG_BURST - 1 else "6+")
    out["by distance"] = table(metres)
    out["by weapon"] = table(lambda s: s.get("weapon"))
    out["by third of the session"] = table(lambda s: 1 + min(2, int(3 * s.get("t", 0) / max(length, FAST))))
    out["deaths"] = {"n": len(kinds["death"]), "to someone out of sight": sum(d.get("visible") is False for d in kinds["death"])}
    out["perf"] = [{k: v for k, v in p.items() if k not in ("type", "t")} for p in kinds["perf"]][-1:]
    out["errors"] = dict(Counter(f"{e.get('kind', '?')}: {e.get('text', '')}" for e in kinds["error"]).most_common(20))
    out["few cases"] = [n for n, k in (("first movement", len(covered)), ("first shots", len(first)), ("shots", len(aimed))) if k < FEW]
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


if __name__ == "__main__":
    main()
