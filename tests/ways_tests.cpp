#include "game/drills/walker.h"
#include "game/maps/ways.h"
#include <cmath>
#include <cstdio>
static int failures = 0;

static void verifies(const char* name, float v, float lo, float hi) {
    const bool ok = v >= lo && v <= hi;
    std::printf("%s %-58s %.3f (expected %.3f to %.3f)\n", ok ? "ok   " : "FAIL", name, v, lo, hi);
    failures += !ok;
}

static TurnedZone zone(const Vec3& c, const Vec3& h) {
    return {{{1 / h.x, 0, 0}, {0, 1 / h.y, 0}, {0, 0, 1 / h.z}}, {-c.x / h.x, -c.y / h.y, -c.z / h.z}};
}

// Two floors that only a portal or a rope joins, and a bot that goes from one to the other on its own feet.
static void links() {
    MapCpu map;
    World& m = map.collision;
    m.add({{-1000, -500, -50}, {1000, 500, 0}});
    m.add({{3000, -500, -50}, {5000, 500, 0}});
    m.add({{1000, -500, 550}, {2000, 500, 600}});
    m.prepare();
    PortalCpu p;
    p.zone = zone({-800, 0, 100}, {60, 100, 100});
    p.from = {-800, 0, 100};
    p.to = {3300, 0, 100};
    p.delay = .1f;
    p.rests = 1;
    map.portals.push_back(p);
    Rope r;
    for (int i = 0; i <= Rope::kSteps; i++) r.points.push_back({930, 0, 750 - 740 * float(i) / Rope::kSteps});
    r.up = {0, 0, 1};
    r.plane = {-1, 0, 0};
    r.run = 600, r.walk = 200, r.acceleration = 5000, r.braking = 10000, r.sideways = 10000;
    r.holdsAfter = r.leavesAfter = .3f;
    r.zone = zone({930, 0, 400}, {120, 120, 450});
    map.ropes.push_back(r);
    const Vec3 from{0, 0, 1}, far{4500, 0, 1}, high{1700, 0, 601};
    Ways none, w;
    none.find(m, {from, far, high});
    verifies("no way to another island", float(none.walk(m, from, far).size()), 0, 0);
    verifies("   nor to a high floor", float(none.walk(m, from, high).size()), 0, 0);
    w.find(m, {from}, {map.portals, map.ropes});
    bool taken = false;
    verifies("by the portal there is one", float(!w.walk(m, from, far).empty()), 1, 1);
    verifies("   that costs what is walked", w.length(w.route(w.nearest(from), w.nearest(far)), &taken), 1800, 2300);
    verifies("   and says it takes it", float(taken), 1, 1);
    verifies("by the rope there is one", float(!w.walk(m, from, high).empty()), 1, 1);
    for (const auto& [name, to] : {std::pair{"a bot goes through the portal", far}, std::pair{"a bot climbs the rope", high}}) {
        DrillSpot s;
        s.pos = from;
        s.path = w.walk(m, from, to);
        verifies(name, float(!s.path.empty() && !blockedAt(s, m, &map)), 1, 1);
        verifies("   and without them it cannot", float(blockedAt(s, m).has_value()), 1, 1);
    }
}

int main() {
    links();
    // a floor, a long wall in the middle with one end open, a closed room and a ledge that one can only fall from
    World m;
    m.add({{-2000, -2000, -50}, {2000, 2000, 0}});
    m.add({{-25, -2000, 0}, {25, 1000, 400}});
    m.add({{1000, -2000, 0}, {1050, -1000, 400}});
    m.add({{1000, -1050, 0}, {2000, -1000, 400}});
    m.add({{-2000, 1500, 0}, {-1500, 2000, 250}});
    m.prepare();
    Ways w;
    w.find(m, {{-500, 0, 1}, {-1750, 1750, 251}});
    verifies("walks the whole floor", float(w.size()), 2000, 3300);
    const Vec3 a{-500, 0, 1}, b{500, 0, 1}, up{0, 0, 165};
    const auto path = w.walk(m, a, b);
    float length = 0, top = 0;
    for (size_t i = 0; i < path.size(); i++) {
        if (i) length += std::hypot(path[i].x - path[i - 1].x, path[i].y - path[i - 1].y);
        top = std::max(top, path[i].y);
    }
    verifies("goes around the end of the wall", top, 1030, 1250);
    verifies("   and not much farther than needed", length, 2200, 2700);
    verifies("no way that short", float(w.route(w.nearest(a), w.nearest(b), 1500).size()), 0, 0);
    verifies("no way into a closed room", float(w.walk(m, a, {1500, -1500, 1}).size()), 0, 0);
    verifies("falls from the ledge", float(!w.walk(m, {-1750, 1750, 251}, a).empty()), 1, 1);
    verifies("   and does not climb it", float(w.walk(m, a, {-1750, 1750, 251}).empty()), 1, 1);
    verifies("in sight, the sound comes straight", w.detour(m, a + up, a + up + Vec3{0, 800, 0}), 0, 0);
    verifies("behind the wall it goes around it", w.detour(m, a + up, b + up), 1100, 1450);
    verifies("   and from beside its end, only a little", w.detour(m, {-300, 1000, 166}, {300, 900, 166}), 1, 150);
    verifies("from a closed room it is as far as it gets", w.detour(m, a + up, {1500, -1500, 166}), 6000, 6000);
    std::printf("%d failed\n", failures);
    return failures;
}
