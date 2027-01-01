"""Made-up sessions with one known fault each: the coach has to find that one. Run: python tools/coach/coach_test.py"""
import json
import random
import sys
import tempfile
import unittest
from pathlib import Path

sys.dont_write_bytecode = True
import coach


def session(covers=1.0, moving=0.0, roll_takes=0.0, height=0.0, targets=40, seed=3):
    """covers: how much of the way the first movement covers; moving: opening of the movement; roll_takes: share of the shots
    that only the random part took off the target; height: how much above the crosshair the head is when it is seen."""
    rng = random.Random(seed)
    lines = [{"type": "session", "t": 0, "map": "Ascent", "drill": "made up"}]
    t = 0.0
    for who in range(targets):
        t += 1
        right = rng.choice((-1, 1)) * rng.uniform(4, 8)
        lines.append({"type": "target", "event": "seen", "t": t, "id": who, "right": right, "up": height, "dist": 20})
        for k in range(61):  # waits 0.2 s, turns for 0.15 s, stops
            s = k / 120
            done = covers * (3 * x * x - 2 * x ** 3 if (x := min(1, max(0, (s - .2) / .15))) else 0)
            lines.append({"type": "aim", "t": t + s, "id": who, "yaw": right * done, "pitch": height * done,
                          "right": right * (1 - done), "up": height * (1 - done)})
        t += .5
        taken = rng.random() < roll_takes
        lines.append({"type": "shot", "t": t, "weapon": "Vandal", "burst": 0, "cone": {"shots": .25, "move": moving, "total": .25 + moving},
                      "aim": {"id": who, "right": right * (1 - covers), "up": 0, "dist": 20}, "hit": not taken,
                      "region": None if taken else "head", "hitNoRoll": True, "hitAim": True})
        lines.append({"type": "target", "event": "hidden" if taken else "dead", "t": t + .01, "id": who})
    return lines


class Coach(unittest.TestCase):
    def test_clean(self):
        r = coach.measure(session())
        self.assertEqual(r["targets"]["killed"], 40)
        self.assertEqual(r["shots"]["hit"]["share"], 1)
        self.assertAlmostEqual(r["first movement"]["reaction"], .2, delta=.03)
        self.assertAlmostEqual(r["first movement"]["covered"], 1, delta=.05)
        self.assertAlmostEqual(r["targets"]["seen to first shot"], .5, places=2)
        self.assertEqual(r["few cases"], [])

    def test_short_and_past(self):
        self.assertGreater(coach.measure(session(covers=.7))["first movement"]["stops short"]["low"], .8)
        self.assertGreater(coach.measure(session(covers=1.3))["first movement"]["goes past"]["low"], .8)

    def test_luck_and_movement(self):
        still, moving = (coach.measure(session(roll_takes=.5, moving=m)) for m in (0, 2))
        self.assertEqual(list(still["shots"]["missed because of"]), ["random: bad luck"])
        self.assertEqual(list(moving["shots"]["missed because of"]), ["random: moving"])
        self.assertEqual(moving["first shots"]["moving"]["share"], 1)

    def test_low_crosshair(self):
        self.assertAlmostEqual(coach.measure(session(height=3))["targets"]["of that, head above the crosshair"], 3)

    def test_causes(self):
        aim = {"id": 1}
        self.assertEqual(coach.cause({"hit": True, "hitNoRoll": False, "aim": aim}), "lucky hit")
        self.assertEqual(coach.cause({"hit": False, "hitNoRoll": False, "hitAim": True, "burst": 4, "aim": aim}), "recoil not controlled")
        self.assertEqual(coach.cause({"hit": False, "hitNoRoll": False, "hitAim": False, "burst": 0, "aim": aim}), "aim")
        self.assertEqual(coach.cause({"hit": False}), "no target in sight")

    def test_cut_and_empty(self):
        with tempfile.TemporaryDirectory() as d:
            f = Path(d) / "cut.jsonl"
            f.write_text("\n".join(map(json.dumps, session(targets=2))) + '\n{"type":"shot","t":9', encoding="utf-8")
            r = coach.measure(*coach.read(f))
            self.assertEqual(r["broken lines"], 1)
            self.assertIn("shots", r["few cases"])
        self.assertEqual(coach.measure([])["shots"]["fired"], 0)


if __name__ == "__main__":
    unittest.main()
