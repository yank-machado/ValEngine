#include "game/abilities/jett.h"
#include "game/abilities/reyna.h"
#include "game/player/vitals.h"
#include <cmath>
#include <cstdio>
#include <functional>
#include <utility>

static int failures = 0;

static void verifies(const char* name, float value, float lo, float hi) {
    const bool ok = value >= lo && value <= hi;
    std::printf("%s %-44s %.3f (expected %.3f to %.3f)\n", ok ? "ok   " : "FAIL", name, value, lo, hi);
    failures += !ok;
}

// A player with a kit in a place, moved as the application does.
template<class Kit> struct MatchOf {
    World world;
    MovementSettings a;
    Player p;
    Kit kit;
    AbilityInput in;
    float t = 0;

    explicit MatchOf(std::initializer_list<Box> boxes) {
        for (const Box& b : boxes) world.add(b);
        world.prepare();
        p.pos.z = 1;
        run(.5f);
    }

    void step() {
        Command c = in.moves;
        kit.push(c, p, world, kStep);
        stepMovement(p, c, a, world);
        in.eye = p.pos + Vec3{0, 0, p.eye};
        world.veils.clear();
        kit.step(in, p, world, kStep);
        for (const SmokeCloud& s : kit.clouds) world.veils.push_back({s.center, s.radius()});
        in.clicked = {};
        in.moves.jump = false;
        t += kStep;
    }

    void run(float seconds, const std::function<void()>& each = {}) {
        for (int k = int(std::lround(seconds / kStep)); k > 0; k--) {
            step();
            if (each) each();
        }
    }

    void press(AbilityKey k) { in.clicked[size_t(k)] = true; }
    bool heard(const std::string& name) const {
        for (const AbilityEvent& e : kit.events)
            if (e.name == name) return true;
        return false;
    }
};

using Match = MatchOf<Jett>;
using ReynaMatch = MatchOf<Reyna>;

static const Box kFloor{{-9000, -9000, -50}, {9000, 9000, 0}};

static void updraft() {
    Match m{{kFloor}};
    float top = 0;
    const auto higher = [&] { top = std::fmax(top, m.p.pos.z); };
    m.press(AbilityQ);
    m.run(.09f, higher);
    verifies("updraft waits 0.1 s", top, -1, 1);
    m.run(2, higher);
    verifies("updraft height from the ground (uu)", top, 380, 480);
    verifies("no charge left", float(m.kit.slots[AbilityQ].charges), 0, 0);
    verifies("the weapon came back", float(m.kit.takesHands()), 0, 0);
    Match j{{kFloor}};
    top = 0;
    const auto higher2 = [&] { top = std::fmax(top, j.p.pos.z); };
    j.in.moves.jump = true;
    j.run(.3f, higher2);
    j.press(AbilityQ);
    j.run(2, higher2);
    verifies("jump and updraft (uu)", top, 350, 520);
    // the key held: it falls slowly
    Match g{{kFloor}};
    g.press(AbilityQ);
    g.in.moves.jumpHeld = true;
    float fastest = 0;
    int n = 0;
    g.step();
    while ((!g.p.onGround || g.t < 1) && ++n < 9999) {
        g.step();
        fastest = std::fmin(fastest, g.p.vel.z);
    }
    verifies("glide falls at 210, a bit more by the floor (uu/s)", -fastest, 200, 235);
    verifies("updraft with glide in the air (s)", n * kStep, 2, 4.5f);
    // from a jump on the ground: with the key held the fall has 0.06 of the gravity, and without it, or with the wheel, all of it
    const auto jumpFor = [](bool held) {
        Match m{{kFloor}};
        m.in.moves.jump = true;
        m.in.moves.jumpHeld = held;
        m.step();
        const float from = m.t;
        while (!m.p.onGround && m.t < 9) m.step();
        return m.t - from;
    };
    verifies("jump without holding (s)", jumpFor(false), .65f, .69f);
    verifies("jump held from the ground (s)", jumpFor(true), 1.55f, 1.75f);
}

static float dashFrom(float forward, float side, Vec3* end = nullptr, bool air = false) {
    Match m{{kFloor}};
    m.press(AbilityE);
    m.run(.9f);
    m.press(AbilityE);
    m.run(.05f);
    verifies("not before it is ready", horizontalSpeed(m.p), 0, 1);
    m.run(.1f);
    if (air) {
        m.in.moves.jump = true;
        m.run(.2f);
    }
    m.in.moves.forward = forward;
    m.in.moves.side = side;
    const Vec3 from = m.p.pos;
    m.press(AbilityE);
    m.step();
    m.in.moves.forward = m.in.moves.side = 0;
    m.run(.45f);
    const Vec3 d = m.p.pos - from;
    if (end) *end = d;
    return std::hypot(d.x, d.y);
}

static void dash() {
    Vec3 d;
    verifies("dash distance (uu)", dashFrom(1, 0), 1040, 1055);
    verifies("dash to the right (uu)", dashFrom(0, 1, &d), 1040, 1200);
    verifies("and only to the right", std::fabs(d.x), 0, 1);
    verifies("without keys it goes ahead", dashFrom(0, 0, &d), 1040, 1200);
    verifies("ahead", d.x, 1040, 1200);
    verifies("in the air (uu)", dashFrom(1, 0, nullptr, true), 1115, 1130);
    Match m{{kFloor}};
    m.press(AbilityE);
    m.run(8.4f);
    verifies("still ready after 7.4 s", m.kit.timer.left, .05f, .15f);
    m.run(.4f);
    m.press(AbilityE);
    m.run(.2f);
    verifies("lost when not used", horizontalSpeed(m.p) + float(m.kit.slots[AbilityE].ready), 0, 0);
    m.kit.killed(false);
    verifies("one kill is not enough", float(m.kit.slots[AbilityE].charges), 0, 0);
    m.kit.killed(false);
    verifies("two kills bring it back", float(m.kit.slots[AbilityE].charges), 1, 1);
    Match w{{kFloor, {{300, -900, 0}, {400, 900, 400}}}};
    w.press(AbilityE);
    w.run(1.1f);
    w.press(AbilityE);
    w.run(.3f);
    verifies("a wall stops it", w.p.pos.x, 257, 258.1f);
    verifies("and gives the weapon back sooner", float(w.kit.takesHands()), 0, 0);
}

static void smoke() {
    Match m{{kFloor, {{1500, -3000, 0}, {1600, 3000, 900}}}};
    m.in.down[AbilityC] = true;
    m.press(AbilityC);
    m.run(1);
    verifies("one cloud", float(m.kit.clouds.size()), 1, 1);
    verifies("off the wall", m.kit.clouds[0].center.x, 1430, 1440);
    m.run(.3f);
    verifies("full size (uu)", m.kit.clouds[0].radius(), 335, 335);
    const Vec3 c = m.kit.clouds[0].center;
    verifies("hides what is behind it", float(m.world.sees(c + Vec3{0, -900, 0}, c + Vec3{0, 900, 0})), 0, 0);
    verifies("and not what is beside it", float(m.world.sees(c + Vec3{-500, -900, 0}, c + Vec3{-500, 900, 0})), 1, 1);
    verifies("inside, only close", float(m.world.sees(c, c + Vec3{-200, 0, 0})) - float(m.world.sees(c, c + Vec3{-600, 0, 0})), 1, 1);
    verifies("bullets go through", float(m.world.raycast(c + Vec3{0, -900, 0}, c + Vec3{0, 900, 0}).found), 0, 0);
    m.run(2.4f);
    verifies("it is gone 3 s after it opened", float(m.kit.clouds.size()), 0, 0);
    Match b{{kFloor}};
    b.in.down[AbilityC] = true;
    b.press(AbilityC);
    b.run(.05f);
    b.in.look = {0, 1, 0};
    b.run(.35f);
    verifies("the key held bends it", std::atan2(b.kit.thrown[0].vel.y, b.kit.thrown[0].vel.x) * 57.3f, 88, 92);
    b.in.down[AbilityC] = false;
    b.in.look = {1, 0, 0};
    b.run(.1f);
    verifies("and falls, 1125 uu/s2", b.kit.thrown[0].vel.z, -115, -100);
    verifies("released, it goes on", std::atan2(b.kit.thrown[0].vel.y, b.kit.thrown[0].vel.x) * 57.3f, 88, 92);
}

static void bladeStorm() {
    Match m{{kFloor}};
    m.press(AbilityX);
    m.in.fire = true;
    m.run(1);
    verifies("nothing before it is out", float(m.kit.shots.size()), 0, 0);
    m.run(.05f);
    verifies("the first one", float(m.kit.shots.size()), 1, 1);
    verifies("without any error", m.kit.shots[0].spread, 0, 0);
    m.run(.334f);
    verifies("three in 0.334 s", float(m.kit.shots.size()), 3, 3);
    m.kit.killed(true);
    verifies("a kill brings all back", float(m.kit.ammo), 5, 5);
    m.in.fire = false;
    m.run(.2f);
    m.in.burst = true;
    m.run(.1f);
    m.in.burst = false;
    verifies("and sounds like five", float(m.heard("knives.burst5")), 1, 1);
    verifies("the burst throws what is left", float(m.kit.shots.back().count), 5, 5);
    m.kit.killed(true);
    verifies("and brings nothing back", float(m.kit.ammo), 0, 0);
    m.run(.5f);
    verifies("the weapon comes back", float(m.kit.takesHands()), 0, 0);
    m.press(AbilityX);
    m.run(.1f);
    verifies("no second one without points", float(m.kit.takesHands()), 0, 0);
    for (int n = 0; n < 7; n++) m.kit.killed(false);
    verifies("seven kills are not enough", float(m.heard("ultimate.ready")), 0, 0);
    for (int n = 0; n < 2; n++) m.kit.killed(false);
    verifies("the eighth is", float(m.heard("ultimate.ready")), 1, 1);
    // put away and taken again
    Match k{{kFloor}};
    k.press(AbilityX);
    k.run(1.1f);
    k.in.fire = true;
    k.step();
    k.in.fire = false;
    k.in.leaves = true;
    k.step();
    k.in.leaves = false;
    verifies("another weapon puts it away", float(k.kit.takesHands()), 0, 0);
    k.press(AbilityX);
    k.run(.1f);
    verifies("and it still has the other four", float(k.kit.ammo), 4, 4);
    // all thrown and another weapon at once: it is over, and the next one starts from the beginning
    Match n{{kFloor}};
    n.kit.endless = true;
    n.press(AbilityX);
    n.run(1.1f);
    n.in.fire = true;
    while (n.kit.ammo > 0) n.step();
    n.in.fire = false;
    n.in.leaves = true;
    n.step();
    n.in.leaves = false;
    n.kit.events.clear();
    n.press(AbilityX);
    n.run(.1f);
    verifies("after the last knife it is taken out as new", float(n.heard("knives.first")), 1, 1);
    verifies("with five", float(n.kit.ammo), 5, 5);
    // flying, falling or running, they go where the player looks
    Match f{{kFloor}};
    f.press(AbilityX);
    f.run(1.1f);
    f.press(AbilityQ);
    f.in.moves.forward = f.in.moves.side = 1;
    f.in.fire = true;
    f.in.look = {.6f, 0, .8f};
    f.run(1.2f);
    verifies("knives thrown in the air", float(f.kit.shots.size()), 3, 5);
    for (const AbilityShot& s : f.kit.shots) verifies("without any error", s.spread + std::fabs(s.dir.x - .6f) + std::fabs(s.dir.z - .8f), 0, 0);
    // the updraft gives the knives back, not the weapon
    k.press(AbilityQ);
    k.run(.8f);
    verifies("back to the knives after the updraft", float(k.kit.ammo), 4, 4);
    verifies("with the quick draw", float(k.heard("knives.back")), 1, 1);
    // a throw and a dash right after it
    const auto dashes = [](bool burst, float drawn, bool endless = false) {
        Match d{{kFloor}};
        d.kit.endless = endless;
        d.press(AbilityE);
        d.run(1.1f);
        d.press(AbilityX);
        d.run(drawn);
        (burst ? d.in.burst : d.in.fire) = drawn > 1;
        d.run(.05f);
        d.in.burst = d.in.fire = false;
        d.kit.events.clear();
        d.press(AbilityE);
        d.run(.59f);
        return d;
    };
    Match one = dashes(false, 1.1f);
    verifies("the dash holds the hands to its end", float(one.kit.blocksWeapons()), 1, 1);
    one.run(.03f);
    verifies("and gives back the four that are left", float(one.kit.ammo), 4, 4);
    verifies("at once", float(one.heard("knives.back")), 1, 1);
    one.in.fire = true;
    one.run(.16f);
    verifies("ready in 0.15 s", float(one.kit.shots.size()), 2, 2);
    Match none = dashes(true, 1.1f);
    none.run(.03f);
    verifies("with none left it is the weapon that comes back", float(none.kit.takesHands()), 0, 0);
    verifies("and the ultimate is over", float(none.kit.ultimate.active), 0, 0);
    for (const bool burst : {false, true}) {
        Match same = dashes(burst, 1.1f, true);
        same.run(.03f);
        verifies("the same with endless abilities", float(same.kit.ammo), burst ? -1.f : 4.f, burst ? -1.f : 4.f);
    }
    Match soon = dashes(false, .3f);
    soon.run(.03f);
    verifies("taken out for too short, they start over", float(soon.heard("knives.first")), 1, 1);
    Match late = dashes(false, .6f);
    late.run(.03f);
    verifies("and not after 0.55 s", float(late.heard("knives.back")), 1, 1);
}

// What the sounds are told: how strong they are and how much the player turns.
static void glideSounds() {
    Match m{{kFloor}};
    std::vector<AbilityEvent> all;
    const auto keep = [&] {
        for (AbilityEvent& e : m.kit.events) all.push_back(std::move(e));
        m.kit.events.clear();
    };
    const auto strength = [&](const std::string& name, int which = 0) {
        for (const AbilityEvent& e : all)
            if (e.name == name && which-- == 0) return e.strength;
        return -1.f;
    };
    keep();
    all.clear();
    m.press(AbilityQ);
    m.in.moves.jumpHeld = true;
    m.run(1.5f, keep);
    verifies("the first glide is loud", strength("glide.jump"), 1, 1);
    verifies("straight ahead", m.kit.turning, 0, .01f);
    m.run(.5f, [&] {
        m.in.moves.yaw += 90 * kStep / 57.3f;
        keep();
    });
    verifies("turning", m.kit.turning, .8f, 1);
    m.in.moves.jumpHeld = false;
    m.run(.1f, keep);
    m.in.moves.jumpHeld = true;
    m.run(.1f, keep);
    verifies("the second, 1.2 s later, too", strength("glide.jump", 1), 1, 1);
    m.in.moves.jumpHeld = false;
    m.run(.1f, keep);
    m.in.moves.jumpHeld = true;
    m.run(.1f, keep);
    verifies("and the third, right after it, is not", strength("glide.jump", 2), .2f, .35f);
    verifies("not on the ground yet", strength("glide.land"), -1, -1);
    m.run(4, keep);
    verifies("the landing is heard", strength("glide.land"), 1, 1);
    verifies("once", strength("glide.land", 1), -1, -1);
}

static void charges() {
    Match m{{kFloor}};
    m.press(AbilityQ);
    m.run(30);
    verifies("what is spent does not come back by itself", float(m.kit.slots[AbilityQ].charges), 0, 0);
    m.kit.endless = true;
    for (int k = 0; k < 3; k++) {
        m.press(AbilityQ);
        m.run(1);
        m.press(AbilityC);
        m.run(1);
        m.press(AbilityE);
        m.run(1.1f);
        m.press(AbilityE);
        m.run(1);
    }
    verifies("endless: three of each", float(m.kit.slots[AbilityQ].charges + m.kit.slots[AbilityC].charges + m.kit.slots[AbilityE].charges), 4, 4);
    const auto count = [&](const std::string& name) {
        int n = 0;
        for (const AbilityEvent& e : m.kit.events) n += e.name == name;
        return float(n);
    };
    verifies("all of them happened", count("updraft") + count("smoke.throw") + count("dash.forward"), 10, 10);
    m.kit.endless = false;
    m.press(AbilityQ);
    m.run(1);
    verifies("and off again, they are spent", float(m.kit.slots[AbilityQ].charges), 0, 0);
}

// One ability right after the other, as they are used to enter a site.
static void combos() {
    float alone = 0, both = 0;
    for (float* top : {&alone, &both}) {
        Match m{{kFloor}};
        m.press(AbilityE);
        m.run(1.1f);
        const float from = m.p.pos.x;
        const auto higher = [&] { *top = std::fmax(*top, m.p.pos.z); };
        m.press(AbilityQ);
        m.run(.15f, higher);
        if (top == &both) m.press(AbilityE);
        m.run(.5f, higher);
        if (top == &both) verifies("dash in the middle of the updraft (uu)", m.p.pos.x - from, 1000, 1300);
        m.run(1, higher);
    }
    verifies("and it goes up as much as without it", both / alone, .97f, 1.03f);

    // the other way around it comes out at once, at any moment of the dash, and the dash still ends where it would
    for (const float at : {.05f, .2f, .35f, .5f}) {
        Match d{{kFloor}};
        d.press(AbilityE);
        d.run(1.1f);
        const float from = d.p.pos.x;
        float top = 0;
        d.press(AbilityE);
        d.run(at);
        d.press(AbilityQ);
        d.step();
        verifies("updraft during the dash", float(d.heard("updraft")), 1, 1);
        verifies("without the weapon in between", float(d.heard("down")), 0, 0);
        d.run(.6f - at, [&] { top = std::fmax(top, d.p.pos.z); });
        verifies("the dash goes its whole way (uu)", d.p.pos.x - from, 1040, 1250);
        d.run(1, [&] { top = std::fmax(top, d.p.pos.z); });
        verifies("and the updraft its whole height (uu)", top, 470, 480);
    }

    // a smoke, a jump and a dash into it, with the dash asked while the smoke is still in the hand
    Match s{{kFloor}};
    s.press(AbilityC);
    s.run(.1f);
    s.press(AbilityE);
    s.run(.3f);
    verifies("the dash gets ready with the smoke in the hand", float(s.heard("dash.prime")), 1, 1);
    s.run(.85f);
    s.in.moves.jump = true;
    s.run(.1f);
    s.press(AbilityE);
    s.run(.45f);
    verifies("and goes from the jump", float(s.heard("dash.forward")) * s.p.pos.x, 1000, 1200);
}

// The camera steps the time that is left with the same rules: where it ends has to agree with the whole steps.
static void lookAhead() {
    Match m{{kFloor}};
    m.press(AbilityE);
    m.run(1.1f);
    m.press(AbilityE);
    m.run(.2f);
    Player half = m.p;
    for (int k = 0; k < 2; k++) {
        Command c = m.in.moves;
        m.kit.push(c, half, m.world, kStep / 2);
        stepMovement(half, c, m.a, m.world, kStep / 2);
    }
    m.step();
    verifies("two halves of a step are a step", std::fabs(half.pos.x - m.p.pos.x), 0, .5f);
}

// What the application asks of any agent, without knowing which one it is.
static void everyAgent() {
    for (const std::string& agent : agentsWithKit()) {
        const auto kit = kitOf(agent);
        std::printf("%s\n", kit->name());
        verifies("its file has its name", float(kit->file() == kit->name() + std::string(".abilities")), 1, 1);
        verifies("it starts with the weapon", float(kit->takesHands() || kit->blocksWeapons()), 0, 0);
        verifies("the ultimate costs something", float(kit->ultimate.most), 1, 20);
        for (const AbilitySlot& s : kit->slots) verifies("no more charges than it can have", float(s.charges), 0, float(s.most));
        kit->drop();
        verifies("dead, nothing is in the hands", float(kit->takesHands() || kit->ammo >= 0), 0, 0);
    }
    Jett jett;
    verifies("the icon of what killed", float(jett.killer(AbilityX) == "Jett:X"), 1, 1);
    const auto loud = [](AbilityKey key) {
        Match m{{kFloor}};
        m.press(key);
        m.run(1.1f);
        m.press(key);
        m.run(.1f);
        std::string r;
        for (const AbilityEvent& e : m.kit.events)
            if (e.loud) r += e.name + ' ';
        return r;
    };
    verifies("the bots hear the updraft", float(loud(AbilityQ) == "updraft "), 1, 1);
    verifies("and the dash, not getting ready for it", float(loud(AbilityE) == "dash.forward "), 1, 1);
    verifies("but not the smoke nor the knives", float(loud(AbilityC).empty() && loud(AbilityX).empty()), 1, 1);
}

static void leer() {
    ReynaMatch m{{kFloor}};
    m.press(AbilityC);
    m.in.fire = true;
    m.run(.75f);
    verifies("the eye is not thrown before it is out", float(m.kit.thrown.size()), 0, 0);
    verifies("nor spent", float(m.kit.slots[AbilityC].charges), 2, 2);
    m.run(.05f);
    m.in.fire = false;
    verifies("one is spent", float(m.kit.slots[AbilityC].charges), 1, 1);
    const Vec3 eye = m.in.eye;
    int n = 0;
    while (!m.heard("leer.form") && ++n < 999) m.step();
    verifies("1000 uu in (s)", n * kStep, .55f, .7f);
    verifies("nobody is blind while it forms", float(m.kit.glares.size()), 0, 0);
    m.run(.42f);
    verifies("and then it is there", m.kit.glares.empty() ? 0 : m.kit.glares[0].x - eye.x, 999, 1001);
    m.run(1.5f);
    verifies("still there 1.92 s after it came", float(m.kit.glares.size()), 1, 1);
    m.run(.1f);
    verifies("gone after 2 s", float(m.kit.glares.size()), 0, 0);
    verifies("the weapon came back", float(m.kit.takesHands()), 0, 0);
    // another weapon keeps the charge
    m.press(AbilityC);
    m.run(.3f);
    m.in.leaves = true;
    m.step();
    verifies("another weapon keeps the charge", float(m.kit.slots[AbilityC].charges) + float(m.kit.takesHands()), 1, 1);
    // through a wall, and before one it would be inside of
    const auto reaches = [](float from, float until) {
        ReynaMatch w{{kFloor, {{from, -900, 0}, {until, 900, 600}}}};
        w.press(AbilityC);
        w.in.fire = true;
        w.run(1.3f);
        w.in.fire = false;
        w.run(.7f);
        return w.kit.glares.empty() ? -1 : w.kit.glares[0].x;
    };
    verifies("through a wall", reaches(500, 600), 999, 1001);
    verifies("before the one where it ends", reaches(900, 1300), 889, 891);
}

static void souls() {
    const Vec3 ahead{600, 0, 100};
    ReynaMatch m{{kFloor}};
    m.press(AbilityQ);
    m.step();
    verifies("without an orb nothing is spent", float(m.kit.slots[AbilityQ].charges), 2, 2);
    verifies("and she is told", m.kit.notice.left, .9f, 1);
    m.run(.3f);
    verifies("nor waited for", float(m.kit.takesHands()), 0, 0);
    m.kit.fell(ahead);
    m.run(2.9f);
    verifies("an orb lasts", float(m.kit.orbs().size()), 1, 1);
    m.run(.2f);
    verifies("3 s", float(m.kit.orbs().size()), 0, 0);
    // hurt by 30: 30 go to the life and 20 over it
    m.kit.fell(ahead);
    m.in.missing = 30;
    m.press(AbilityQ);
    const auto takes = [&] { m.in.missing -= std::exchange(m.kit.mends, 0.f); };
    m.run(.45f, takes);
    verifies("the Devour takes the hands", float(m.kit.blocksWeapons()), 1, 1);
    m.run(.1f, takes);
    verifies("for 0.5 s", float(m.kit.takesHands()), 0, 0);
    verifies("healing at 16.7 per second", 30 - m.in.missing, 8.5f, 9.5f);
    m.run(2.6f, takes);
    verifies("the life is full", m.in.missing, -.01f, .01f);
    verifies("and 20 go over it", m.kit.extra, 19.9f, 20.1f);
    verifies("its orb is gone", float(m.kit.orbs().size()), 0, 0);
    m.run(9.8f);
    verifies("they stay", m.kit.extra, 19.9f, 20.1f);
    m.run(.6f);
    verifies("10 s, and then go at 25 per second", m.kit.extra, 5, 12);
    m.run(1);
    verifies("down to nothing", m.kit.extra, 0, 0);
    // a hit ends it
    m.kit.fell(ahead);
    m.press(AbilityQ);
    m.run(1.5f);
    const float had = m.kit.extra;
    verifies("a hit takes from it first", m.kit.absorb(40), 40 - had - .01f, 40 - had + .01f);
    m.run(1);
    verifies("and ends the healing", m.kit.extra, 0, 0);
    verifies("no more charges", float(m.kit.slots[AbilityQ].charges + m.kit.slots[AbilityE].charges), 0, 0);
    m.kit.fell(ahead);
    verifies("nor orbs without them", float(m.kit.orbs().size()), 0, 0);
    // what is behind, and what is behind a wall, cannot be used
    ReynaMatch b{{kFloor, {{300, -900, 0}, {320, 900, 600}}}};
    b.kit.fell({-400, 0, 100});
    b.kit.fell(ahead);
    b.press(AbilityQ);
    b.run(.1f);
    verifies("neither behind nor through a wall", float(b.kit.slots[AbilityQ].charges), 2, 2);
    // losing sight of it for 0.6 s
    ReynaMatch w{{kFloor}};
    w.kit.fell(ahead);
    w.press(AbilityQ);
    w.run(.5f);
    w.world.add({{300, -900, 0}, {320, 900, 600}});
    w.world.prepare();
    w.run(.5f);
    verifies("out of sight it goes on for a while", float(w.kit.orbs().size()), 1, 1);
    w.run(.2f);
    verifies("and then ends", float(w.kit.orbs().size()), 0, 0);
}

static void dismiss() {
    const auto runs = [](bool escapes) {
        ReynaMatch m{{kFloor}};
        m.in.moves.forward = 1;
        m.run(1);
        m.kit.fell(m.p.pos + Vec3{900, 0, 100});
        if (escapes) m.press(AbilityE);
        const float from = m.p.pos.x;
        m.run(1.5f);
        return m.p.pos.x - from;
    };
    const float walked = runs(false), escaped = runs(true);
    verifies("the Dismiss goes farther", escaped / walked, 1.5f, 2.3f);
    ReynaMatch m{{kFloor}};
    m.kit.fell({500, 0, 100});
    m.press(AbilityE);
    m.step();
    verifies("nothing hurts", float(m.kit.untouchable), 1, 1);
    verifies("but it is seen", float(m.kit.unseen), 0, 0);
    verifies("it takes the charge of both", float(m.kit.slots[AbilityQ].charges), 1, 1);
    m.run(.4f);
    m.press(AbilityE);
    m.run(.05f);
    verifies("not stopped before 0.5 s", float(m.kit.untouchable), 1, 1);
    m.run(.1f);
    m.press(AbilityE);
    m.step();
    verifies("stopped after", float(m.kit.untouchable), 0, 0);
    verifies("the glow of the orb goes on", float(m.heard("orb.drained")), 0, 0);
    verifies("the weapon takes a while", float(m.kit.blocksWeapons()), 1, 1);
    m.run(.62f);
    verifies("0.6 s", float(m.kit.takesHands()), 0, 0);
    verifies("and the glow lasts 1 s", float(m.heard("orb.drained")), 1, 1);
}

static void empress() {
    const Vec3 ahead{600, 0, 100};
    ReynaMatch m{{kFloor}};
    m.press(AbilityX);
    m.run(1.05f);
    verifies("the Empress gives the weapon back after 1 s", float(m.kit.takesHands()), 0, 0);
    verifies("faster", m.kit.stim.fires, 1.1f, 1.1f);
    verifies("the points are still there", float(m.kit.ultimate.now), 7, 7);
    m.in.missing = 20;
    m.kit.killed(false);
    m.kit.fell(ahead);
    m.run(2.7f, [&] { m.in.missing -= std::exchange(m.kit.mends, 0.f); });
    verifies("a kill heals by itself", m.in.missing, -.01f, .01f);
    verifies("and is heard until it ends", float(m.heard("empress.heal") && m.heard("empress.healed")), 1, 1);
    verifies("and over the life", m.kit.extra, 29.9f, 30.1f);
    m.run(15);
    verifies("which stays", m.kit.extra, 29.9f, 30.1f);
    m.kit.fell(ahead);
    m.press(AbilityQ);
    m.run(.1f);
    verifies("the Devour does nothing", float(m.kit.takesHands()), 0, 0);
    m.press(AbilityE);
    m.step();
    verifies("the Dismiss hides", float(m.kit.unseen), 1, 1);
    verifies("for free", float(m.kit.slots[AbilityE].charges), 2, 2);
    m.kit.drop();
    verifies("dead, the sound of the healing ends", float(m.kit.events.back().name == "empress.end" && m.heard("dismiss.end")), 1, 1);
    verifies("dead, it is all over", float(m.kit.unseen || m.kit.untouchable || m.kit.extra > 0 || m.kit.stim.fires > 1), 0, 0);
    verifies("and the points are spent", float(m.kit.ultimate.now), 0, 0);
    for (int n = 0; n < 7; n++) m.kit.killed(false);
    verifies("seven kills bring it back", float(m.kit.slots[AbilityX].ready), 1, 1);
    m.press(AbilityX);
    m.run(1.1f);
    m.kit.refill();
    verifies("another round starts without it", float(m.kit.ultimate.active) + m.kit.stim.fires, 1, 1);
}

static void vitals() {
    verifies("a hit of 30 takes from the armor", vitalsOf(120).armor, 30.1f, 30.3f);
    verifies("and from the health", vitalsOf(120).health, 89.7f, 89.9f);
    verifies("healed, the armor stays as it was", vitalsOf(130.2f, 10.2f).armor, 30.1f, 30.3f);
    verifies("and the health is whole", vitalsOf(130.2f, 10.2f).health, 99.9f, 100.1f);
    verifies("full", vitalsOf(150, 25).armor, 50, 50);
}

int main() {
    leer();
    souls();
    dismiss();
    empress();
    vitals();
    everyAgent();
    updraft();
    dash();
    smoke();
    bladeStorm();
    glideSounds();
    charges();
    combos();
    lookAhead();
    std::printf("%d failures\n", failures);
    return failures != 0;
}
