#include "game/settings/settings.h"
#include <cmath>
#include <cstdio>
#include <filesystem>

static int failures = 0;

static void verifies(const char* name, float value, float lo, float hi) {
    const bool ok = value >= lo && value <= hi;
    std::printf("%s %-38s %.3f (expected %.3f to %.3f)\n", ok ? "ok   " : "FAIL", name, value, lo, hi);
    failures += !ok;
}

static World create(std::initializer_list<Box> cs) {
    World m;
    for (const Box& c : cs) m.add(c);
    m.prepare();
    return m;
}

static Player onGround(const MovementSettings& a, const World& m) {
    Player j;
    j.pos.z = 1;
    for (int i = 0; i < 64; i++) stepMovement(j, {}, a, m);
    return j;
}

// The rope of the middle of Abyss: it starts on top, 0 to 1 curves in over the floor above, and the way down goes past its end.
static void ropes(const MovementSettings& a) {
    Rope r;
    for (int i = 0; i <= 2 * Rope::kSteps; i++) {
        const float t = float(i) / Rope::kSteps;
        r.points.push_back(t < 1 ? Vec3{-77.f * (1 - t), 0, 720 - 150 * t} : Vec3{0, 0, 570 - 460 * (t - 1)});
    }
    r.up = {0, 0, 1};
    r.plane = {-.5f, 0, .8660254f};
    r.run = 675;
    r.walk = 345;
    r.acceleration = r.braking = 3500;
    r.sideways = 10000;
    r.holdsAfter = r.leavesAfter = .6f;
    r.zone.axis[0] = {1 / 128.f, 0, 0};
    r.zone.axis[1] = {0, 1 / 128.f, 0};
    r.zone.axis[2] = {0, 0, 1 / 500.f};
    r.zone.offset = {0, 0, -1};
    const World ground = create({{{-9000, -9000, -50}, {9000, 9000, 0}}, {{-900, -500, 0}, {-60, 500, 600}}});
    Player j;
    j.pos = {100, 0, 1};
    for (int i = 0; i < 64; i++) stepMovement(j, {}, a, ground);
    verifies("the rope is at hand", reaches(j, r) ? 1.f : 0.f, 1, 1);
    Player far = j;
    far.pos.x = 400;
    verifies("and not from four meters", reaches(far, r) ? 1.f : 0.f, 0, 0);
    Command up;
    up.forward = 1;
    up.yaw = 3.14159265f;
    up.pitch = 1.2f;
    holdRope(j, r);
    for (int i = 0; i < 64; i++) stepMovement(j, {}, a, ground);
    verifies("without keys it stays", std::fabs(j.vel.z), 0, 1);
    verifies("and comes to the rope", std::hypot(j.pos.x, j.pos.y), 0, 3);
    for (int i = 0; i < 40; i++) stepMovement(j, up, a, ground);
    verifies("goes up at 0.79 of the speed", j.vel.z, 530, 536);
    // W and S go by where one looks: level to the platform W is up, with the back to it W is down, and S is always the other way
    const auto way = [&](float yaw, float key) {
        Player q = j;
        Command c;
        c.yaw = yaw;
        c.forward = key;
        for (int i = 0; i < 48 && q.rope; i++) stepMovement(q, c, a, ground);
        return q.rope ? q.vel.z : 0;
    };
    verifies("W to the platform goes up", way(3.14159265f, 1), 100, 536);
    verifies("S to the platform goes down", way(3.14159265f, -1), -536, -100);
    verifies("W with the back to it goes down", way(0, 1), -536, -100);
    verifies("S with the back to it goes up", way(0, -1), 100, 536);
    Player hit = j;
    hit.tag(Tag::Bullet);
    stepMovement(hit, up, a, ground);
    verifies("a hit slows it on the rope", hit.ropeSpeed / j.ropeSpeed, .2f, .9f);
    Player jumps = j;
    Command jump = up;
    jump.forward = 0;
    jump.jump = jump.jumpHeld = true;
    stepMovement(jumps, jump, a, ground);
    verifies("the jump lets go", jumps.rope ? 1.f : 0.f, 0, 0);
    verifies("with half of a jump", jumps.vel.z, 2 * a.jumpHeight / a.jumpTime - 20, 2 * a.jumpHeight / a.jumpTime);
    verifies("backwards", jumps.vel.x, 530, 541);
    verifies("and it does not hold again at once", reaches(jumps, r) ? 1.f : 0.f, 0, 0);
    Player down = j;
    for (int i = 0; i < 128 * 3 && j.rope; i++) stepMovement(j, up, a, ground);
    verifies("leaves it at the top", j.rope ? 1.f : 0.f, 0, 0);
    for (int i = 0; i < 128; i++) stepMovement(j, {}, a, ground);
    verifies("and stands on the floor above", j.pos.z, 595, 601);
    up.pitch = -1.2f;
    for (int i = 0; i < 128 * 3 && down.rope; i++) stepMovement(down, up, a, ground);
    verifies("leaves it at the bottom", down.rope ? 1.f : 0.f, 0, 0);
    for (int i = 0; i < 128; i++) stepMovement(down, {}, a, ground);
    verifies("and is on the ground", down.onGround ? 1.f : 0.f, 1, 1);
    Rope line;  // one that goes by itself
    for (int i = 0; i <= Rope::kSteps; i++) line.points.push_back({50.f * float(i), 0, 300});
    line.up = line.plane = {0, 0, 1};
    line.run = 1800;
    line.acceleration = line.braking = 3500;
    line.sideways = 10000;
    line.automatic = true;
    line.leavesAfter = .6f;
    Player rides;
    rides.pos = {0, 0, 202};
    holdRope(rides, line);
    for (int i = 0; i < 64; i++) stepMovement(rides, {}, a, ground);
    verifies("the automatic one goes alone", rides.vel.x, 1790, 1801);
    verifies("and the key does not let go", mayLetGo(rides) ? 1.f : 0.f, 0, 0);
    for (int i = 0; i < 128 && rides.rope; i++) stepMovement(rides, {}, a, ground);
    verifies("until its end", rides.rope ? 1.f : 0.f, 0, 0);
}

int main() {
    const MovementSettings a;
    const Box surface{{-9000, -9000, -50}, {9000, 9000, 0}};
    const World ground = create({surface});
    Command w;
    w.forward = 1;

    Player j = onGround(a, ground);
    verifies("still on the ground", j.onGround ? 1.f : 0.f, 1, 1);
    for (int i = 0; i < 256; i++) stepMovement(j, w, a, ground);
    verifies("speed with Vandal (uu/s)", horizontalSpeed(j), 539, 541);
    int n = 0;
    while (horizontalSpeed(j) > 0 && n < 999) {
        stepMovement(j, {}, a, ground);
        n++;
    }
    verifies("stopping time (s), game formula 0.148", n * kStep, 0.147f, 0.150f);

    Command d = w;
    d.side = 1;
    j = onGround(a, ground);
    for (int i = 0; i < 256; i++) stepMovement(j, d, a, ground);
    verifies("diagonal does not exceed the maximum", horizontalSpeed(j), 539, 541);

    j = onGround(a, ground);
    const float z0 = j.pos.z;
    float top = 0;
    Command p;
    p.jump = true;
    stepMovement(j, p, a, ground);
    n = 1;
    while (!j.onGround && n < 999) {
        top = std::fmax(top, j.pos.z - z0);
        stepMovement(j, {}, a, ground);
        n++;
    }
    verifies("jump height (uu)", top, 114, 116);
    verifies("jump time (s)", n * kStep, 0.665f, 0.695f);

    const World stair = create({surface, {{200, -500, 0}, {1200, 500, 40}}});
    j = onGround(a, stair);
    for (int i = 0; i < 160; i++) stepMovement(j, w, a, stair);
    verifies("climbs a 40 step", j.pos.z, 39.9f, 40.2f);
    verifies("step does not take speed", horizontalSpeed(j), 539, 541);
    const World stairs = create({surface, {{200, -500, 0}, {900, 500, 40}}, {{230, -500, 0}, {900, 500, 80}},
        {{260, -500, 0}, {900, 500, 120}}});
    j = onGround(a, stairs);
    for (int i = 0; i < 160; i++) stepMovement(j, w, a, stairs);
    verifies("climbs steep stairs", j.pos.z, 119.9f, 120.2f);
    const World wall = create({surface, {{200, -500, 0}, {300, 500, 60}}});
    j = onGround(a, wall);
    for (int i = 0; i < 160; i++) stepMovement(j, w, a, wall);
    verifies("60 wall blocks", j.pos.x, 157, 158.1f);

    const World ceiling = create({surface, {{-500, -500, 160}, {500, 500, 300}}});
    j = onGround(a, ground);
    Command c;
    c.crouch = true;
    for (int i = 0; i < 64; i++) stepMovement(j, c, a, ground);
    for (int i = 0; i < 64; i++) stepMovement(j, {}, a, ceiling);
    verifies("does not stand up into the ceiling", j.height, 155, 160);

    // Another character in the way: does not go through, slides around and can be stood on.
    {
        const std::vector<OtherBody> bot{{{300, 0, 0}, 196}};
        j = onGround(a, ground);
        for (int i = 0; i < 256; i++) stepMovement(j, w, a, ground, kStep, &bot);
        verifies("bot in front holds the player", j.pos.x, 214, 217);
        j = onGround(a, ground);
        j.pos.y = 30;
        float nearby = 999;
        for (int i = 0; i < 256; i++) {
            stepMovement(j, w, a, ground, kStep, &bot);
            nearby = std::fmin(nearby, std::hypot(j.pos.x - 300, j.pos.y));
        }
        verifies("never enters the bot", nearby, 83.9f, 90);
        verifies("slides and passes by the side", j.pos.x, 500, 1200);
        j = onGround(a, ground);
        j.pos = {310, 0, 260};
        j.onGround = false;
        for (int i = 0; i < 200; i++) stepMovement(j, {}, a, ground, kStep, &bot);
        verifies("standing on the bot", j.pos.z, 194, 197);
        verifies("standing on the bot: supported", j.onGround, 1, 1);
    }

    // States: speeds, crouching, air, landing, shot and step.
    auto walk = [&](Command q, int n) {
        j = onGround(a, ground);
        for (int i = 0; i < n; i++) stepMovement(j, q, a, ground);
        return horizontalSpeed(j);
    };
    Command slow = w;
    slow.walk = true;
    verifies("walking speed", walk(slow, 256), 323, 325);
    Command ag = w;
    ag.crouch = true;
    verifies("crouched speed", walk(ag, 256), 188, 190);
    j = onGround(a, ground);
    n = 0;
    while (j.height > a.crouchedHeight && n < 999) {
        stepMovement(j, c, a, ground);
        n++;
    }
    verifies("time to crouch (s)", n * kStep, 0.27f, 0.29f);
    verifies("crouched eye height", j.eye, 134.9f, 135.1f);
    Command behind;
    behind.forward = -1;
    walk(w, 256);
    n = 0;
    while (j.vel.x > 0 && n < 999) {
        stepMovement(j, behind, a, ground);
        n++;
    }
    verifies("counter-strafe: full stop (s), game formula 0.133", n * kStep, 0.132f, 0.134f);
    walk(w, 256);
    n = 0;
    while (j.vel.x > 540 * .25f && n < 999) {
        stepMovement(j, behind, a, ground);
        n++;
    }
    verifies("counter-strafe: dead zone (s), game formula 0.094", n * kStep, 0.085f, 0.095f);
    // A and D in turns, each held for "hold" steps: how far the last key takes the body.
    auto spam = [&](int hold) {
        j = onGround(a, ground);
        float from = 0;
        for (int i = 0; i < hold * 24; i++) {
            if (i == hold * 23) from = j.pos.y;
            Command q;
            q.side = i / hold % 2 ? 1.f : -1.f;
            stepMovement(j, q, a, ground);
        }
        return j.pos.y - from;
    };
    verifies("quick A and D, 0.125 s each (uu)", spam(16), 4, 4.5f);
    verifies("quick A and D, 0.2 s each (uu)", spam(26), 11.4f, 12);
    Command duckBack = behind;
    duckBack.crouch = true;
    auto stopsIn = [&](Command q) {
        walk(ag, 256);
        for (n = 0; j.vel.x > 0 && n < 999; n++) stepMovement(j, q, a, ground);
        return float(n);
    };
    verifies("crouched, the opposite key is slower (steps)", stopsIn(duckBack) - stopsIn(c), 2, 4);  // braking 3000, acceleration 1837
    // What the camera shows between two steps, at 165 frames per second: moves evenly, on the floor and at rest.
    auto unevenness = [&](Command q) {
        j = onGround(a, ground);
        for (int i = 0; i < 256; i++) stepMovement(j, q, a, ground);
        float left = 0, worst = 0;
        Vec3 last = j.pos;
        for (int i = 0; i < 165; i++) {
            for (left += 1 / 165.f; left >= kStep; left -= kStep) stepMovement(j, q, a, ground);
            Player shown = j;
            if (left > 0) stepMovement(shown, q, a, ground, left);
            const Vec3 d = shown.pos - last;
            last = shown.pos;
            worst = std::fmax(worst, std::fabs(d.x - horizontalSpeed(j) / 165) + std::fabs(d.z));
        }
        return worst;
    };
    verifies("camera between steps, running (uu)", unevenness(w), 0, 0.06f);
    verifies("camera between steps, standing (uu)", unevenness({}), 0, 0.06f);
    Command pw = w;
    pw.jump = true;
    walk({}, 1);
    stepMovement(j, pw, a, ground);
    float vAr = 0;
    while (!j.onGround) {
        stepMovement(j, w, a, ground);
        if (!j.onGround) vAr = std::fmax(vAr, horizontalSpeed(j));
    }
    verifies("standing jump gains little speed", vAr, 70, 76);
    walk(w, 256);
    stepMovement(j, pw, a, ground);
    vAr = 9999;
    while (!j.onGround) {
        stepMovement(j, w, a, ground);
        if (!j.onGround) vAr = std::fmin(vAr, horizontalSpeed(j));
    }
    verifies("running jump keeps the speed", vAr, 539, 541);
    // Air strafe: a running jump, then only D while the view turns right by "turn" degrees per second. How far the movement turns.
    float airSpeed = 0;
    auto strafes = [&](float forward, float turn) {
        walk(w, 256);
        stepMovement(j, pw, a, ground);
        Command q;
        q.forward = forward;
        q.side = 1;
        for (int i = 0; i < 80; i++) {
            q.yaw += turn * .0174533f * kStep;
            stepMovement(j, q, a, ground);
        }
        airSpeed = horizontalSpeed(j);
        return std::atan2(j.vel.y, j.vel.x) * 57.29578f;
    };
    verifies("air strafe, only D, still view (degrees)", strafes(0, 0), 7, 9);
    verifies("air strafe, only D, view at 90/s (degrees)", strafes(0, 90), 62, 65);
    verifies("air strafe reaches the air limit", airSpeed, 593, 595);
    verifies("air strafe, W and D, view at 90/s (degrees)", strafes(1, 90), 58, 62);
    w.yaw = pw.yaw = .7854f;  // the same whichever way of the map
    walk(w, 256);
    stepMovement(j, pw, a, ground);
    Command onlyD;
    onlyD.side = 1;
    onlyD.yaw = w.yaw;
    for (int i = 0; i < 80; i++) stepMovement(j, onlyD, a, ground);
    verifies("air strafe, another heading (degrees)", std::atan2(j.vel.y, j.vel.x) * 57.29578f - 45, 7, 9);
    w.yaw = pw.yaw = 0;
    walk(w, 256);
    stepMovement(j, pw, a, ground);
    while (!j.onGround) stepMovement(j, w, a, ground);
    float vMin = 9999;
    for (int i = 0; i < 40; i++) {
        stepMovement(j, w, a, ground);
        vMin = std::fmin(vMin, horizontalSpeed(j));
    }
    verifies("drops to half after the jump", vMin, 265, 275);
    for (int i = 0; i < 64; i++) stepMovement(j, w, a, ground);
    verifies("recovers after landing", horizontalSpeed(j), 539, 541);
    walk(w, 256);
    j.tag(Tag::Bullet);
    vMin = 9999;
    for (int i = 0; i < 16; i++) {
        stepMovement(j, w, a, ground);
        vMin = std::fmin(vMin, horizontalSpeed(j));
    }
    verifies("slow when shot", vMin, 148, 175);
    for (int i = 0; i < 128; i++) stepMovement(j, w, a, ground);
    verifies("recovers after the shot", horizontalSpeed(j), 539, 541);
    j.tag(Tag::FarPellet);
    j.tag(Tag::ThroughWall);
    vMin = 9999;
    for (int i = 0; i < 16; i++) {
        stepMovement(j, w, a, ground);
        vMin = std::fmin(vMin, horizontalSpeed(j));
    }
    verifies("a distant pellet slows less", vMin, 375, 400);
    j = onGround(a, stair);
    float largest = 0, za = j.pos.z + j.eye;
    for (int i = 0; i < 160; i++) {
        stepMovement(j, w, a, stair);
        const float zc = j.pos.z + j.eye + j.smooth;
        largest = std::fmax(largest, std::fabs(zc - za));
        za = zc;
    }
    verifies("camera does not jump on the step (uu per step)", largest, 0, 7);
    const World box = create({surface, {{150, -500, 0}, {1200, 500, 130}}});
    auto climb = [&](bool crouches) {
        j = onGround(a, box);
        for (int i = 0; i < 128; i++) stepMovement(j, w, a, box);
        Command q = w;
        q.jump = true;
        stepMovement(j, q, a, box);
        q.jump = false;
        q.crouch = crouches;
        for (int i = 0; i < 128; i++) stepMovement(j, q, a, box);
        return j.pos.z;
    };
    verifies("plain jump climbs a 130 box", climb(false), 129, 131);
    verifies("crouch jump climbs a 130 box", climb(true), 129, 131);
    // the box to the heaven of A, on Ascent: 132.5, standing, or crouching a little before or after the jump
    const auto crouchesAt = [&](const World& w2, int when) {
        j = onGround(a, w2);
        for (int i = 0; i < 128; i++) stepMovement(j, w, a, w2);
        for (int i = -40; i < 160; i++) {
            Command q = w;
            q.jump = i == 0;
            q.crouch = i >= when;
            stepMovement(j, q, a, w2);
        }
        return j.pos.z;
    };
    const World heaven = create({surface, {{150, -500, 0}, {1200, 500, 132.5f}}});
    for (const int when : {-16, -8, 0, 8, 16, 24, 999}) verifies("jump to the heaven of A", crouchesAt(heaven, when), 131.5f, 133.5f);
    const World high = create({surface, {{150, -500, 0}, {1200, 500, 170}}});
    for (const int when : {-16, 0, 16, 999}) verifies("jump does not climb a 170 box", crouchesAt(high, when), -1, 1);
    // a wall of two pieces, one over the other
    const World pieces = create({surface, {{150, -500, 0}, {1200, 500, 100}}, {{150, -500, 100}, {1200, 500, 400}}});
    j = onGround(a, pieces);
    int caught = 0;
    for (int i = 0; i < 228; i++) {
        Command q = w;
        q.jump = i == 128;
        stepMovement(j, q, a, pieces);
        caught += j.onGround && j.pos.z > 5;
    }
    verifies("where two pieces of a wall meet nothing holds the fall (steps)", float(caught), 0, 0);
    // a trim that barely comes out of the wall does not hold who falls along it
    const World trim = create({surface, {{150, -500, 0}, {1200, 500, 400}}, {{149.95f, -500, 80}, {1200, 500, 87}}});
    j = onGround(a, trim);
    for (int i = 0; i < 128; i++) stepMovement(j, w, a, trim);
    int held = 0;
    for (int i = 0; i < 80; i++) {
        Command q = w;
        q.jump = i == 0;
        stepMovement(j, q, a, trim);
        held += j.onGround && j.pos.z > 5;
    }
    verifies("a thin trim does not hold the fall (steps)", float(held), 0, 0);
    const World box2 = create({surface, {{150, -500, 0}, {1200, 500, 105}}});
    j = onGround(a, box2);
    for (int i = 0; i < 128; i++) stepMovement(j, w, a, box2);
    stepMovement(j, pw, a, box2);
    for (int i = 0; i < 128; i++) stepMovement(j, w, a, box2);
    verifies("plain jump climbs a 105 box", j.pos.z, 104, 106);

    World ramp;
    ramp.add(surface);
    ramp.add(Vec3{200, -500, 0}, Vec3{1200, -500, 500}, Vec3{1200, 500, 500});
    ramp.add(Vec3{200, -500, 0}, Vec3{1200, 500, 500}, Vec3{200, 500, 0});
    ramp.prepare();
    j = onGround(a, ramp);
    for (int i = 0; i < 200; i++) stepMovement(j, w, a, ramp);
    verifies("climbs the ramp", j.pos.z, 200, 400);
    const Vec3 r0 = j.pos;
    for (int i = 0; i < 24; i++) stepMovement(j, {}, a, ramp);
    const Vec3 r1 = j.pos;
    for (int i = 0; i < 128; i++) stepMovement(j, {}, a, ramp);
    (void)r0;
    verifies("does not slide standing on the ramp", std::fabs(j.pos.x - r1.x), 0, 0.5f);
    int inAr = 0;
    Command backward;
    backward.forward = -1;
    for (int i = 0; i < 100; i++) {
        stepMovement(j, backward, a, ramp);
        inAr += !j.onGround;
    }
    verifies("goes down the ramp without floating", float(inAr), 0, 0);
    // The rim of a floor that also belongs to its side, with the side first: running over it never leaves the ground, on either way,
    // and the view goes over it without a jolt.
    {
        World seam;
        const auto wide = [&](float x0, float z0, float x1, float z1) {
            seam.add(Vec3{x0, -500, z0}, Vec3{x1, 500, z1}, Vec3{x0, 500, z0});
            seam.add(Vec3{x0, -500, z0}, Vec3{x1, -500, z1}, Vec3{x1, 500, z1});
        };
        wide(601.6f, -90, 601.6f, 2);
        wide(600, 2, 601.6f, 2);
        wide(300, -130, 600, 2);
        wide(601.6f, 0, 2000, 0);
        wide(-2000, -130, 300, -130);
        seam.prepare();
        int inAir = 0;
        float jolt = 0;
        for (const float way : {1.f, -1.f}) {
            j = {};
            j.pos = way > 0 ? Vec3{0, 0, -129} : Vec3{1000, 0, 1};
            for (int i = 0; i < 64; i++) stepMovement(j, {}, a, seam);
            Command run;
            run.forward = way;
            float eye = j.pos.z + j.eye + j.smooth, speed = 0;
            for (int i = 0; i < 220; i++) {
                stepMovement(j, run, a, seam);
                const float z = j.pos.z + j.eye + j.smooth;
                jolt = std::fmax(jolt, std::fabs(z - eye - speed));
                speed = z - eye;
                eye = z;
                inAir += !j.onGround;
            }
            verifies("runs past the rim", std::fabs(j.pos.x - 600), 100, 2000);
        }
        verifies("never in the air at the rim", float(inAir), 0, 0);
        verifies("the view has no jolt there (uu per step)", jolt, 0, 1);
    }
    const RayHit h = wall.raycast({0, 0, 30}, {1000, 0, 30});
    verifies("ray hits the wall", h.t * 1000, 199.9f, 200.1f);

    World invisible;
    invisible.add(surface);
    invisible.add(Vec3{200, -500, 0}, Vec3{200, 500, 0}, Vec3{200, 500, 900}, true);
    invisible.add(Vec3{200, -500, 0}, Vec3{200, 500, 900}, Vec3{200, -500, 900}, true);
    invisible.prepare();
    j = onGround(a, invisible);
    for (int i = 0; i < 160; i++) stepMovement(j, w, a, invisible);
    verifies("invisible wall holds the player", j.pos.x, 157, 158.1f);
    verifies("bullet goes through the invisible wall", invisible.raycast({0, 0, 60}, {1000, 0, 60}).found ? 1.f : 0.f, 0, 0);

    ropes(a);

    Settings s;
    s.volume = 0.25f;
    s.gameFps = 60;
    const std::string file = (std::filesystem::temp_directory_path() / "engine_test.ini").string();
    saveSettings(s, file);
    s.gameFps = 144;
    saveSettings(s, file);  // over the one before
    Settings l;
    loadSettings(l, file);
    std::filesystem::remove(file);
    verifies("saves and loads the volume", l.volume, 0.25f, 0.25f);
    verifies("saves and loads the FPS", l.gameFps, 144, 144);
    std::printf("%d failure(s)\n", failures);
    return failures ? 1 : 0;
}
