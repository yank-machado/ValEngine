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
    lines = [{"type": "session", "t": 0, "version": 1, "map": "Ascent", "place": "made up", "level": "Gold"}]
    t = 0.0
    for who in range(targets):
        t += 1
        right = rng.choice((-1, 1)) * rng.uniform(4, 8)
        lines.append({"type": "seen", "t": t, "id": who, "off": [right, height], "dist": 2000, "pos": [0, 0, 0], "from": [2000, 0, 160]})
        for k in range(61):  # waits 0.2 s, turns for 0.15 s, stops
            s = k / 120
            x = min(1, max(0, (s - .2) / .15))
            done = covers * (3 * x * x - 2 * x ** 3)
            lines.append({"type": "aim", "t": t + s, "yaw": right * done, "pitch": height * done, "target": who,
                          "off": [right * (1 - done), height * (1 - done)], "dist": 2000})
        t += .5
        taken = rng.random() < roll_takes
        lines.append({"type": "shot", "t": t, "weapon": "Vandal", "burst": 0, "cone": [.25, moving, .25 + moving],
                      "target": {"id": who, "off": [right * (1 - covers), 0], "head_radius": .4, "dist": 2000},
                      "hit": None if taken else {"id": who, "region": "head", "damage": 160, "killed": True, "dist": 2000},
                      "without_roll": "head", "aim_only": "head", "why": "spread" if taken else "hit"})
        # as in the game: the time is the last one in view, before the shot of the line above
        lines.append({"type": "hidden", "t": t - .005, "id": who, "alive": taken})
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

    def test_turning_to_someone_is_not_a_bad_crosshair(self):
        lines = session(height=3)
        for line in lines:
            if line["type"] == "seen" and line["id"] % 2:
                line["off"] = [50, 0]
        targets = coach.measure(lines)["targets"]
        self.assertEqual(targets["came in by the edge of the screen"], 20)
        self.assertEqual(targets["of that, head above the crosshair"], 3)

    def test_causes(self):
        self.assertIsNone(coach.cause({"hit": {"region": "body"}, "why": "spread"}))
        self.assertEqual(coach.cause({"hit": None, "why": "recoil", "burst": 4}), "recoil not controlled")
        self.assertEqual(coach.cause({"hit": None, "why": "aim", "burst": 0}), "aim")
        self.assertEqual(coach.cause({"hit": None, "why": "aim", "burst": 3}), "aim or recoil in a spray")
        self.assertEqual(coach.cause({"hit": None, "why": "spread", "burst": 9, "cone": [1, 0, 1]}), "random: long spray")
        self.assertIsNone(coach.cause({"hit": None, "why": None}))

    def test_a_pause_is_not_a_slow_reaction(self):
        lines = session(targets=2)
        lines.insert(3, {"type": "pause", "t": 1.01, "seconds": 30})
        for line in lines[4:]:
            line["t"] += 30
        self.assertAlmostEqual(coach.measure(lines)["targets"]["seen to first shot"], .5, places=2)

    def stop(self, shot=.2, moving=0.0, speeds=(), then=None, **more):
        """Walks right for a second, lets go and shoots; speeds: what the log saw in between; then: another key that goes down."""
        lines = [{"type": "input", "t": t, "action": "right", "down": t < 1} for t in (0, 1)]
        if then:
            lines.append({"type": "input", "t": 1.01, "action": then, "down": True})
        lines += [{"type": "aim", "t": 1.02 + k / 100, "yaw": 0, "pitch": 0, "speed": v} for k, v in enumerate(speeds)]
        return lines + [{"type": "shot", "t": 1 + shot, "burst": 0, "cone": [.2, moving, .2 + moving], "target": None, "hit": None, **more}]

    def test_why_it_was_not_still(self):
        def why(**k):
            return [w for _, w in coach.stops_of(self.stop(**k))]
        self.assertEqual(why(then="left"), [None])
        self.assertEqual(why(moving=2, speeds=(400, 300)), ["shot too early"])
        self.assertEqual(why(moving=2, speeds=(300, 50, 250), then="left"), ["walking the other way"])
        r = coach.measure(self.stop() + self.stop(moving=2))["stopping"]
        self.assertEqual((r["still"]["share"], r["not still because of"]), (.5, {"shot too early": 1}))

    def test_what_is_not_a_stop(self):
        for k in ({"shot": .9}, {"burst": 3}, {"ground": False}, {"then": "forward"}):
            self.assertEqual(coach.stops_of(self.stop(**k)), [])
        lines = self.stop()
        self.assertEqual(coach.stops_of(lines[:-1] + [{"type": "pause", "t": 1.1, "seconds": 3}] + lines[-1:]), [])

    def test_right_button(self):
        def bullet(t, ads, burst=0):
            return {"type": "shot", "t": t, "weapon": "Vandal", "ads": ads, "burst": burst, "target": {"id": 1, "off": [0, 0]}, "hit": {"region": "head"} if ads else None}
        press = {"type": "input", "t": 1, "action": "aim", "down": True}
        r = coach.measure([press, bullet(1.1, False), bullet(1.2, True), bullet(1.3, True, 6)])["right button"]["Vandal"]
        self.assertEqual(list(r), ["sight open, first bullet", "sight open, spray", "sight still opening, first bullet"])
        self.assertEqual(r["sight still opening, first bullet"]["hit"]["share"], 0)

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
