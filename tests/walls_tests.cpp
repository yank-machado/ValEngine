// Bullets through walls, what moves or breaks in a map, and the noise of the feet.
#include "game/maps/map_parts.h"
#include "game/maps/map_use.h"
#include "game/maps/portals.h"
#include "game/player/footsteps.h"
#include "game/weapons/penetration.h"
#include <array>
#include <cmath>
#include <cstdio>
#include <string>

static int failures = 0;

static void verifies(const char* name, float value, float lo, float hi) {
    const bool ok = value >= lo && value <= hi;
    std::printf("%s %-46s %.3f (expected %.3f to %.3f)\n", ok ? "ok   " : "FAIL", name, value, lo, hi);
    failures += !ok;
}

enum { Hard, Soft, Nothing, Never };  // surfaces of the test
static const WallRules kRules{{1, .25f, 0, 100000}, {{0.f, 1.f}, {1.f, .9f}, {25.f, .6f}, {50.f, .5f}, {99.f, .3f}, {100.f, 0.f}}};

static Box slab(float from, float until) { return {{from, -500, -500}, {until, 500, 500}}; }

static World create(std::initializer_list<std::pair<Box, int>> walls) {
    World m;
    for (const auto& [box, surface] : walls) m.add(box, 0, surface);
    m.prepare();
    return m;
}

static BulletPath shoot(const World& m, const BulletForce& force = {}, const WallRules& rules = kRules) {
    return crossWalls(m, {0, 3, 7}, {1, 0, 0}, 5000, rules, force);
}

static std::string kinds(const BulletPath& p) {
    std::string r;
    for (const Touch& t : p.touches) r += "FfNnE"[t.kind];
    return r;
}

static void same(const char* name, const BulletPath& p, const char* expected) {
    const bool ok = kinds(p) == expected;
    std::printf("%s %-46s %s (expected %s)\n", ok ? "ok   " : "FAIL", name, kinds(p).c_str(), expected);
    failures += !ok;
}

// one face, looking back at the shooter
static void sheet(World& m, float x, int surface, bool turned = false) {
    const Vec3 a{x, -500, -500}, b{x, 500, -500}, c{x, 500, 500}, d{x, -500, 500};
    for (const auto& [p, q, r] : {std::array{a, b, c}, std::array{a, c, d}}) turned ? m.add(p, r, q, 0, surface) : m.add(p, q, r, 0, surface);
}

static void walls() {
    const World none = create({{slab(-900, -800), Hard}});
    verifies("no wall: goes the whole range", shoot(none).until, 5000, 5000);
    const World thin = create({{slab(100, 125), Hard}});
    BulletPath p = shoot(thin);
    same("25 of a hard wall: goes through", p, "FE");
    verifies("  full damage before it", p.left(99), 1, 1);
    verifies("  damage after it", p.left(200), .599f, .601f);
    verifies("  comes out on the other side", p.touches[1].dist, 124.9f, 125.1f);
    verifies("  the way out looks along the bullet", p.touches[1].n.x, 1, 1);
    verifies("  the way in looks at the shooter", p.touches[0].n.x, -1, -1);
    const World thick = create({{slab(100, 220), Hard}});
    p = shoot(thick);
    same("120 of a hard wall: stops", p, "f");
    verifies("  at its face", p.until, 99.9f, 100.1f);
    same("  a weapon that goes farther passes", shoot(thick, {1.5f, 1.2f}), "FE");
    verifies("strong weapon: more damage left", shoot(thin, {1, 1.2f}).left(200), .719f, .721f);
    verifies("never more than the full damage", shoot(create({{slab(100, 100.5f), Hard}}), {1, 1.2f}).left(200), 1, 1);
    verifies("weak weapon", shoot(thin, {.5f, .8f}).left(200), .399f, .401f);
    verifies("soft wall: a quarter of the cost", shoot(create({{slab(100, 200), Soft}})).left(300), .599f, .601f);
    p = shoot(create({{slab(100, 125), Hard}, {slab(300, 325), Hard}, {slab(500, 560), Hard}}));
    same("walls add up until one stops it", p, "FENEn");
    verifies("  damage after two", p.left(400), .499f, .501f);
    verifies("  the third stops it", p.until, 499.9f, 500.1f);
    same("two boxes together are one wall", shoot(create({{slab(100, 125), Hard}, {slab(125, 150), Hard}})), "FE");
    p = shoot(create({{slab(100, 140), Hard}, {slab(110, 130), Soft}}));
    same("a box inside another", p, "FE");
    verifies("  the hardest one counts", p.left(200), .539f, .541f);
    same("impenetrable, however thin", shoot(create({{slab(100, 101), Never}})), "f");
    p = shoot(create({{slab(100, 900), Nothing}}));
    same("what does not hold bullets", p, "FE");
    verifies("  takes nothing from them", p.left(2000), 1, 1);
    p = shoot(thin, {}, {});
    same("without rules the first wall stops it", p, "f");

    World m;
    sheet(m, 100, Hard);
    m.prepare();
    same("lone face of something hard: stops", shoot(m), "f");
    m = {};
    sheet(m, 100, Soft);
    m.prepare();
    same("lone face of something soft: goes through", shoot(m), "F");
    m = {};
    sheet(m, 100, Hard);
    sheet(m, 130, Hard, true);
    m.prepare();
    p = shoot(m);
    same("the two sides of a wall in separate models", p, "FE");
    verifies("  as thick as the space between them", p.left(200), .579f, .581f);
    m = {};
    sheet(m, 98, Hard);
    m.add(slab(100, 125), 0, Hard);
    m.prepare();
    verifies("a covering costs nothing", shoot(m).left(300), .599f, .601f);
    m = {};
    m.add(slab(100, 125), 1, Hard);
    m.prepare();
    same("invisible wall of the player", shoot(m), "");
}

static void feet() {
    const MovementSettings a;
    World ground;
    ground.add(Box{{-9000, -9000, -50}, {9000, 9000, 0}});
    ground.prepare();
    struct Heard { int runs = 0, jumps = 0, lands = 0; };
    const auto listen = [&](Command c, float seconds, float height = 1) {
        Player now;
        now.pos.z = height;
        Footsteps f;
        Heard h;
        if (height < 2)
            for (int i = 0; i < 200; i++) stepMovement(now, c, a, ground);
        for (int i = 0; i < int(seconds / kStep); i++) {
            const Player before = now;
            stepMovement(now, c, a, ground);
            const Foot foot = f.step(before, now, a, kStep);
            h.runs += foot == Foot::Run;
            h.jumps += foot == Foot::Jump;
            h.lands += foot == Foot::Land;
            c.jump = false;
        }
        return h;
    };
    Command c;
    c.forward = 1;
    verifies("steps in 3 s of running", float(listen(c, 3).runs), 9, 10);
    c.walk = true;
    verifies("walking is silent", float(listen(c, 3).runs), 0, 0);
    c.walk = false;
    c.crouch = true;
    verifies("crouching is silent", float(listen(c, 3).runs), 0, 0);
    verifies("standing is silent", float(listen({}, 3).runs), 0, 0);
    verifies("a high fall is heard", float(listen({}, 2, 150).lands), 1, 1);
    verifies("a low one is not", float(listen({}, 2, 60).lands), 0, 0);
    // a jump
    Player now;
    now.pos.z = 1;
    for (int i = 0; i < 64; i++) stepMovement(now, {}, a, ground);
    Footsteps f;
    int jumps = 0, lands = 0, others = 0;
    for (int i = 0; i < 256; i++) {
        const Player before = now;
        Command j;
        j.jump = i == 10;
        stepMovement(now, j, a, ground);
        const Foot foot = f.step(before, now, a, kStep);
        jumps += foot == Foot::Jump;
        lands += foot == Foot::Land;
        others += foot == Foot::Run;
    }
    verifies("a jump is heard once", float(jumps), 1, 1);
    verifies("and its landing", float(lands), 1, 1);
    verifies("with no step in between", float(others), 0, 0);
}

// A door with a switch, 200 thick from x 1000, and behind it a glass that breaks when somebody goes through.
static void doors() {
    MapCpu map;
    const auto put = [&](const Box& b, int part) {
        World alone;
        const Vec3 &p = b.min, &q = b.max;
        const Vec3 v[8]{{p.x, p.y, p.z}, {q.x, p.y, p.z}, {p.x, q.y, p.z}, {q.x, q.y, p.z}, {p.x, p.y, q.z}, {q.x, p.y, q.z}, {p.x, q.y, q.z}, {q.x, q.y, q.z}};
        static const int f[] = {0,1,3,0,3,2, 4,7,5,4,6,7, 0,5,1,0,4,5, 2,3,7,2,7,6, 0,2,6,0,6,4, 1,7,3,1,5,7};
        for (int i = 0; i < 36; i += 3) map.collision.add(v[f[i]], v[f[i + 1]], v[f[i + 2]], 0, Soft, part);
    };
    const Box door{{1000, -100, 0}, {1200, 100, 300}}, glass{{2000, -100, 0}, {2004, 100, 300}};
    put(door, 0);
    put(glass, 1);
    map.collision.add(Box{{3000, -500, -500}, {3100, 500, 500}}, 0, Hard);
    map.collision.prepare();
    map.parts.resize(2);
    map.parts[0].opens = {0, 0, 420};
    map.parts[0].openTime = map.parts[0].closeTime = map.parts[0].wait = 5;
    map.parts[0].life = 500;
    map.parts[0].switches.resize(1);
    map.parts[0].switches[0].place = {900, 150, 150};
    map.parts[0].box = door;
    map.parts[1].life = 1;
    map.parts[1].touch = true;
    map.parts[1].box = glass;
    MapParts parts;
    parts.init(map);
    const auto ahead = [&](float z) { return map.collision.raycast({0, 0, z}, {2900, 0, z}); };
    const Vec3 far{0, 0, 0};
    verifies("doors start open: the glass is the first", ahead(150).t * 2900, 1999, 2001);
    verifies("   and says who it is", float(ahead(150).part), 1, 1);
    verifies("the open door is up there", ahead(500).t * 2900, 999, 1001);
    verifies("the switch is at hand", float(parts.atHand({850, 100, 165}).part), 0, 0);
    verifies("   and not from afar", float(parts.atHand({500, 100, 165}).part), -1, -1);
    parts.use(0);
    for (int i = 0; i < 300; i++) parts.step(.01f, far, 42, 196);
    verifies("it is closing after 3 s", ahead(150).t * 2900, 1999, 2001);
    parts.use(0);  // too soon
    for (int i = 0; i < 210; i++) parts.step(.01f, far, 42, 196);
    verifies("closed after 5 s", ahead(150).t * 2900, 999, 1001);
    verifies("   and stops who walks", map.collision.deeper({970, 0, 0}, 42, 196).background, 11, 13);
    parts.damage(0, 499);
    verifies("499 of damage do not break it", float(ahead(150).part), 0, 0);
    parts.damage(0, 2);
    verifies("2 more do", float(ahead(150).part), 1, 1);
    verifies("   and nobody is stopped", map.collision.deeper({970, 0, 0}, 42, 196).background, 0, 0);
    parts.step(.01f, {1970, 0, 0}, 42, 196);
    verifies("the glass breaks when touched", float(parts.broken(1)), 1, 1);
    verifies("   and lets everything through", float(ahead(150).found), 0, 0);
    int breaks = 0;
    for (const MapParts::News& n : parts.takeNews()) breaks += n.what == MapParts::Breaks;
    verifies("both told", float(breaks), 2, 2);
    parts.reset();
    verifies("another round: all in its place", float(ahead(150).part), 1, 1);
}

// Two places away in the grid of the collision, so that whoever does not warn how far the door goes misses it there.
// A bot in front of a door: it takes the switch when it is at hand, and shoots the door when it is not.
static void botAtDoor() {
    MapCpu map;
    const Box leaf{{1000, 0, 0}, {1010, 200, 300}};
    const auto corner = [&](int i) { return Vec3{i & 1 ? leaf.max.x : leaf.min.x, i & 2 ? leaf.max.y : leaf.min.y, i & 4 ? leaf.max.z : leaf.min.z}; };
    static const int q[] = {0,3,1,0,2,3, 4,5,7,4,7,6, 0,1,5,0,5,4, 2,7,3,2,6,7, 0,6,2,0,4,6, 1,3,7,1,7,5};
    for (int i = 0; i < 36; i += 3) map.collision.add(corner(q[i]), corner(q[i + 2]), corner(q[i + 1]), 0, 5, 0);
    map.parts.resize(1);
    PartCpu& p = map.parts[0];
    p.opens = {0, 700, 0};
    p.openTime = p.closeTime = .3f;
    p.life = 500;
    p.door = true;
    p.switches.resize(1);
    p.switches[0].place = {900, 200, 150};
    p.box = leaf;
    map.collision.partReaches(0, p.opens);
    map.collision.prepare();
    MapParts parts;
    parts.init(map);
    MapUse use;
    use.init(&map, &parts);
    const auto ahead = [&](const Vec3& feet) {
        Player j;
        j.pos = feet;
        float yaw = 0;
        Command c;
        c.forward = 1;
        c.to = Vec3{1500, feet.y, 0};
        MapUse::Did did;
        for (int i = 0; i < 8; i++) did = use.step(0, j, yaw, c, map.collision, true, kStep);
        return did;
    };
    verifies("bot: an open door is no matter", float(ahead({880, 100, 0}).busy), 0, 0);
    parts.use(0);
    for (int i = 0; i < 100; i++) parts.step(.01f, {}, 42, 196);
    verifies("bot: closed, it opens it with the switch", float(ahead({880, 100, 0}).busy && parts.opens(0)), 1, 1);
    for (int i = 0; i < 100; i++) parts.step(.01f, {}, 42, 196);
    parts.use(0);
    for (int i = 0; i < 100; i++) parts.step(.01f, {}, 42, 196);
    p.switches[0].place = {900, 2000, 150};
    verifies("bot: with the switch far away it shoots it", float(ahead({880, 100, 0}).breaks), 0, 0);
    parts.damage(0, 500);
    verifies("   until it breaks", float(ahead({880, 100, 0}).busy), 0, 0);
}

// Lotus: a slab that turns half a lap at each use, with a switch on each side, and Summit: one that falls when its trigger breaks.
static void doorsThatTurnAndFall() {
    MapCpu map;
    static const int q[] = {0,3,1,0,2,3, 4,5,7,4,7,6, 0,1,5,0,5,4, 2,7,3,2,6,7, 0,6,2,0,4,6, 1,3,7,1,7,5};
    const auto put = [&](const Box& b, int part) {
        const auto corner = [&](int i) { return Vec3{i & 1 ? b.max.x : b.min.x, i & 2 ? b.max.y : b.min.y, i & 4 ? b.max.z : b.min.z}; };
        for (int i = 0; i < 36; i += 3) map.collision.add(corner(q[i]), corner(q[i + 2]), corner(q[i + 1]), 0, 5, part);
        map.parts[size_t(part)].box = b;
    };
    map.parts.resize(3);
    PartCpu& p = map.parts[0];
    p.turns = 3.14159265f;
    p.hinge = {1000, 0, 0};
    p.openTime = 10;
    p.wait = 10.1f;
    p.switches.resize(2);
    p.switches[0].place = {900, 450, 150};
    p.switches[1].place = {1100, -450, 150};
    p.switches[0].reach = p.switches[1].reach = 135;
    map.collision.partTurns(0, p.hinge);
    put({{975, -280, 0}, {1025, 280, 300}}, 0);
    put({{5000, 0, 200}, {5010, 50, 250}}, 1);
    map.parts[1].life = 125;
    map.parts[2].opens = {0, 0, 700};
    map.parts[2].closeTime = map.parts[2].openTime = 1.75f;
    map.parts[2].closedBy = 1;
    map.parts[2].crushes = true;
    map.parts[2].way = {0, .8f, 1};
    map.collision.partReaches(2, map.parts[2].opens);
    put({{5980, -300, 0}, {6020, 300, 300}}, 2);
    map.collision.add(Box{{8000, -2000, -500}, {8100, 2000, 1500}}, 0, 1);
    map.collision.prepare();
    MapParts parts;
    parts.init(map);
    const auto at = [&](float y) { return map.collision.raycast({0, y, 150}, {3000, y, 150}); };
    const auto run = [&](float seconds, const std::vector<MapParts::Body>& who = {}) {
        size_t crushed = 0;
        for (int i = 0; i < int(seconds * 100 + .5f); i++) parts.step(.01f, {}, 42, 196, who), crushed += parts.takeCrushed().size();
        return crushed;
    };
    verifies("a door that turns starts closed", at(200).t * 3000, 974, 976);
    verifies("   with a switch on each side", float(parts.atHand({850, 400, 150}).which == 0 && parts.atHand({1150, -400, 150}).which == 1), 1, 1);
    parts.use(0);
    run(5);
    verifies("half way, it lets one pass", float(at(200).found), 0, 0);
    verifies("   and its slab lies along the way", at(0).t * 3000, 719, 721);
    verifies("   and stops who walks there", map.collision.deeper({800, 50, 0}, 42, 196).background, 15, 19);
    verifies("   pushing it aside", map.collision.deeper({800, 50, 0}, 42, 196).n.y, .99f, 1.01f);
    parts.use(0);
    run(5.2f);
    verifies("closed after half a lap", at(200).t * 3000, 974, 976);
    verifies("   the other way around", std::fabs(std::remainder(parts.angle(0) - 3.14159265f, 6.2831853f)), 0, .001f);
    parts.use(0);
    run(2.5f);
    verifies("the next turn goes on the same way", std::remainder(parts.angle(0), 6.2831853f), -2.4f, -2.3f);
    run(8);

    MapUse use;
    use.init(&map, &parts);
    Player j;
    j.pos = {880, 0, 0};
    float yaw = 0;
    bool used = false;
    for (int i = 0; i < 400 && !used; i++) {
        Command c;
        c.forward = 1;
        c.to = Vec3{1500, 0, 0};
        const MapUse::Did did = use.step(0, j, yaw, c, map.collision, true, kStep);
        if (did.walks) j.pos = j.pos + Vec3{std::cos(c.yaw), std::sin(c.yaw), 0} * (400 * kStep);
        used = parts.turning(0);
    }
    verifies("bot: it walks to the switch and turns it", float(used), 1, 1);

    const auto under = [&] { return map.collision.raycast({5500, 0, 150}, {6500, 0, 150}).found; };
    verifies("what falls starts up there", float(under()), 0, 0);
    parts.damage(1, 130);
    verifies("   and crushes who is under it", float(run(2, {{{6000, 0, 0}, 42, 196}}) > 0), 1, 1);
    verifies("   and stays until the next round", float(under()), 1, 1);
    parts.reset();
    verifies("   when it goes up again", float(under()), 0, 0);
}

static void doorsByThemselves() {
    MapCpu map;
    const Box leaf{{1000, 0, 0}, {1010, 200, 300}};
    const auto corner = [&](int i) { return Vec3{i & 1 ? leaf.max.x : leaf.min.x, i & 2 ? leaf.max.y : leaf.min.y, i & 4 ? leaf.max.z : leaf.min.z}; };
    static const int q[] = {0,3,1,0,2,3, 4,5,7,4,7,6, 0,1,5,0,5,4, 2,7,3,2,6,7, 0,6,2,0,4,6, 1,3,7,1,7,5};
    for (int i = 0; i < 36; i += 3) map.collision.add(corner(q[i]), corner(q[i + 2]), corner(q[i + 1]), 0, 5, 0);
    map.collision.add(Box{{3000, -2000, -500}, {3100, 2000, 500}}, 0, 1);
    map.parts.resize(1);
    PartCpu& p = map.parts[0];
    p.opens = {0, 700, 0};
    p.openTime = p.closeTime = .3f;
    p.curve = .1f;
    p.stays = 3;
    p.rests = .5f;
    p.byItself = true;
    p.box = leaf;
    const auto zone = [](const Vec3& c, const Vec3& h) {
        return TurnedZone{{{1 / h.x, 0, 0}, {0, 1 / h.y, 0}, {0, 0, 1 / h.z}}, {-c.x / h.x, -c.y / h.y, -c.z / h.z}};
    };
    p.watched = zone({800, 100, 150}, {100, 200, 150});  // only on one side, as in Bind
    p.doorway = zone({1005, 100, 150}, {5, 100, 150});
    map.collision.partReaches(0, p.opens);
    map.collision.prepare();
    MapParts parts;
    parts.init(map);
    const auto at = [&](float y) { return float(map.collision.raycast({0, y, 150}, {2900, y, 150}).found); };
    const auto run = [&](float seconds, const std::vector<MapParts::Body>& who) {
        for (int i = 0; i < int(seconds * 100 + .5f); i++) parts.step(.01f, {}, 42, 196, who);
    };
    const MapParts::Body close{{800, 100, 0}, 42, 196}, between{{1005, 100, 0}, 42, 196}, away{{0, 0, 0}, 42, 196};
    run(1, {away});
    verifies("a door that opens by itself starts closed", at(100), 1, 1);
    run(.05f, {close});
    verifies("   and is half open after half of its movement", parts.moved(0).y, 340, 360);
    run(.06f, {close});
    verifies("   and open after all of it", at(100), 0, 0);
    verifies("   it is found where it went", at(800), 1, 1);
    run(5, {close});
    verifies("it stays open while somebody is near", at(100), 0, 0);
    run(2.9f, {away});
    verifies("   and a little longer", at(100), 0, 0);
    run(.5f, {away});
    verifies("   and closes", at(100), 1, 1);
    run(.5f, {close});
    run(4, {between});
    verifies("it does not close on somebody", at(100), 0, 0);
    run(4, {});
    verifies("   and closes after", at(100), 1, 1);
    run(1, {});
    parts.passes({800, 100, 900});
    run(.2f, {});
    verifies("an ability over it changes nothing", at(100), 1, 1);
    parts.passes({800, 100, 150});
    run(.2f, {});
    verifies("one that goes by opens it", at(100), 0, 0);
    run(4, {});
    verifies("   and it closes after", at(100), 1, 1);
}

static void portals() {
    MapCpu map;
    PortalCpu p;
    p.zone = TurnedZone{{{.01f, 0, 0}, {0, .01f, 0}, {0, 0, .005f}}, {0, 0, -1}};  // 100 to each side, 400 tall
    p.from = {0, 0, 0};
    p.to = {5000, 1000, 500};
    p.toYaw = 1.57079633f;
    p.delay = .1f;
    p.rests = 1;
    p.nearer = .5f;
    map.portals.push_back(p);
    Portals all;
    all.init(map);
    const Vec3 inside{50, 0, 50}, outside{500, 0, 50};
    const auto first = [&](const Vec3& where, int steps) {
        for (int i = 1; i <= steps; i++)
            if (all.step(.01f, where, 42, 196)) return float(i);
        return 0.f;
    };
    verifies("portal: nobody near it", first(outside, 100), 0, 0);
    all.step(.01f, inside, 42, 196);
    verifies("portal: who touches it stands still", float(all.holds()), 1, 1);
    verifies("   and goes a tenth of a second later, even off it", first(outside, 100), 9, 11);
    verifies("   it lets go", float(all.holds()), 0, 0);
    verifies("   and takes the same one again only after a second", first(inside, 300), 109, 113);
    const Vec3 out = map.portals[0].exit({50, 20, 100}), way = map.portals[0].turned({600, 0, -50});
    verifies("portal: comes out turned, and half as far, x", out.x, 5009.9f, 5010.1f);
    verifies("   y", out.y, 974.9f, 975.1f);
    verifies("   height", out.z, 549.9f, 550.1f);
    verifies("   the speed turns with it", way.y, 599.9f, 600.1f);
    verifies("   and keeps its fall", way.z, -50, -50);
    verifies("portal: what is thrown goes at once", float(all.takes(7, inside) != nullptr), 1, 1);
    verifies("   and not twice", float(all.takes(7, inside) != nullptr), 0, 0);
    verifies("   but another one does", float(all.takes(8, inside) != nullptr), 1, 1);
    all.step(.01f, inside, 42, 196);
    all.reset();
    verifies("portal: another round forgets it", float(all.holds()), 0, 0);
}

static void fallZones() {
    const FallZone axis = FallZone::fromBox({{0, 0, 100}, {100, 200, 300}});
    verifies("fall zone: inside axis box", float(axis.touches({50, 100, 150}, 196)), 1, 1);
    verifies("fall zone: head reaches bottom of box", float(axis.touches({50, 100, 0}, 196)), 1, 1);
    verifies("fall zone: standing on top face is safe", float(axis.touches({50, 100, 300}, 196)), 0, 0);
    verifies("fall zone: outside X is safe", float(axis.touches({101, 100, 150}, 196)), 0, 0);
    verifies("fall zone: degenerate box never triggers", float(FallZone::fromBox({{0, 0, 0}, {0, 100, 100}}).touches({0, 50, 50}, 196)), 0, 0);

    // 45-degree rotated perimeter slab: half-extents (2000, 200, 1000) centered at (1000, 4800, 1500).
    // Its world AABB would cover roughly [-555..2555, 3245..6355], swallowing playable corners far from the slab.
    const float c = .70710678f;
    const Vec3 center{1000, 4800, 1500}, hx{2000, 200, 1000};
    FallZone diag;
    diag.axis[0] = {c / hx.x, c / hx.x, 0};
    diag.axis[1] = {-c / hx.y, c / hx.y, 0};
    diag.axis[2] = {0, 0, 1.f / hx.z};
    diag.offset = {-dot(diag.axis[0], center), -dot(diag.axis[1], center), -dot(diag.axis[2], center)};
    diag.minZ = center.z - hx.z;
    verifies("fall zone: center of 45-deg slab hits", float(diag.touches({1000, 4800, 800}, 196)), 1, 1);
    verifies("fall zone: along 45-deg slab hits", float(diag.touches({1800, 5600, 800}, 196)), 1, 1);
    verifies("fall zone: bloated AABB corner is safe", float(diag.touches({2400, 3400, 800}, 196)), 0, 0);
    verifies("fall zone: opposite AABB corner is safe", float(diag.touches({-400, 6200, 800}, 196)), 0, 0);
}

// Solids put in the map while it is played: one turned by 45 degrees, which comes, moves and goes.
static void loose() {
    const auto box = [](float x, float z = -100) {
        std::array<Vec3, 8> c;
        const float half = 50 * std::sqrt(.5f);
        for (int k = 0; k < 8; k++) {
            const float a = k & 1 ? 1.f : -1.f, b = k & 2 ? 1.f : -1.f;
            c[size_t(k)] = {x + (a - b) * half, (a + b) * half, k & 4 ? z + 200 : z};
        }
        return c;
    };
    const auto at = [](const World& w, bool invisible = false) {
        const RayHit h = w.raycast({0, 1, 0}, {1000, 1, 0}, invisible);
        return h.t < 1 ? h.t * 1000 : -1;
    };
    World w = create({{slab(800, 900), Hard}});
    verifies("nothing loose", at(w), 799, 801);
    w.setLoose(1, box(300), 0);
    verifies("the corner of a turned one", at(w), 229, 232);
    verifies("a body inside it is pushed", w.deeper({235, 0, -50}, 20, 100).background, 5, 60);
    same("a bullet stops in it", shoot(w), "f");
    w.setLoose(1, box(500), 0);
    verifies("it moved", at(w), 429, 432);
    verifies("and left where it was", w.deeper({235, 0, -50}, 20, 100).background, -.01f, .01f);
    w.setLoose(1, box(500), 1);
    verifies("only people: a bullet goes on", at(w), 799, 801);
    verifies("only people: a person does not", at(w, true), 429, 432);
    w.setLoose(1, box(500), 2);
    verifies("only bullets: a person goes on", w.deeper({500, 0, -50}, 20, 100).background, -.01f, .01f);
    verifies("only bullets: a bullet does not", at(w), 429, 432);
    w.dropLoose(1);
    verifies("it went", at(w), 799, 801);
}

int main() {
    loose();
    walls();
    doors();
    doorsByThemselves();
    doorsThatTurnAndFall();
    botAtDoor();
    feet();
    portals();
    fallZones();
    std::printf("%d failures\n", failures);
    return failures != 0;
}
