#include "game/weapons/recoil.h"
#include "game/player/movement.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <sstream>

static int failures = 0;

static void verifies(const char* name, float value, float lo, float hi) {
    const bool ok = value >= lo && value <= hi;
    std::printf("%s %-44s %.3f (expected %.3f to %.3f)\n", ok ? "ok   " : "FAIL", name, value, lo, hi);
    failures += !ok;
}

static void waitFor(Recoil& r, float s, const ShotState& e, int fps) {
    const int n = int(std::lround(s * fps));
    for (int i = 0; i < n; i++) r.step(s / n, e);
}

static std::map<std::string, WeaponStats> readWeapons() {
    std::map<std::string, Table> t;
    std::ifstream f(STATS_FILE);
    for (std::string l; std::getline(f, l);) {
        std::istringstream s(l);
        std::string a, n;
        s >> a >> n;
        auto& v = t[a][n];
        for (float x; s >> x;) v.push_back(x);
    }
    std::map<std::string, WeaponStats> r;
    for (const auto& [a, x] : t) r[a] = WeaponStats::assemble(x);
    return r;
}

int main() {
    auto weapons = readWeapons();
    verifies("weapons with complete stats", float(weapons.size()), 20, 20);
    if (weapons.size() != 20) return 1;
    const WeaponStats& vandal = weapons.at("Vandal");
    const ShotState still;
    ShotState ag = still, mi = still, walks = still, runs = still, ar = still, slow = still;
    ag.crouched = mi.aiming = true;
    walks.speed = .6f;
    runs.speed = 1;
    ar.onGround = false;
    slow.speed = .27f;
    Recoil r;
    r.use(&vandal);
    r.reset(1);
    waitFor(r, 1, still, 200);
    verifies("first bullet standing (degrees)", r.error(still), .25f, .25f);
    verifies("first bullet crouched", r.error(ag), .212f, .213f);
    verifies("first bullet aiming", r.error(mi), .157f, .158f);
    verifies("almost still stays accurate", r.error(slow), .25f, .25f);
    verifies("walking slowly", r.error(walks), 3.25f, 3.25f);
    verifies("running", r.error(runs), 6.25f, 6.25f);
    verifies("no ar", r.error(ar), 10.25f, 10.25f);
    {
        // what is told of a shot is what left the barrel
        Recoil a = r;
        float worst = 0, apart = 0;
        for (int i = 0; i < 20; i++) {
            const auto bullets = a.fire(still);
            const Recoil::Roll& told = a.lastRoll();
            apart += std::fabs(told.bullets[0].vertical - bullets[0].vertical) + std::fabs(told.bullets[0].lateral - bullets[0].lateral);
            worst = std::max(worst, std::hypot(bullets[0].vertical - told.base.vertical, bullets[0].lateral - told.base.lateral) / told.cone[2]);
            waitFor(a, .1f, still, 200);
        }
        verifies("bullets told as they were", apart, 0, 0);
        verifies("roll, as a part of the cone", worst, .3f, 1.0001f);
    }
    waitFor(r, .5f, runs, 200);
    int q = 0;
    while (r.error(still) > .3f && q < 2000) {
        r.step(.001f, still);
        q++;
    }
    verifies("time to be accurate again (s)", q / 1000.f, .04f, .10f);
    // A, then D, then shoot: counter-strafing makes the speed cross zero and the shot at that instant is that of someone standing
    // still.
    // Uses the real movement: runs to one side, swaps keys and measures when the error drops to the minimum, and for how long it
    // stays there.
    for (int released = 0; released < 3; released++) {
        MovementSettings a;
        a.weaponFactor = vandal.speed;
        World ground;
        ground.add({{-9000, -9000, -50}, {9000, 9000, 0}});
        ground.prepare();
        Player j;
        j.pos.z = 1;
        Recoil s;
        s.use(&vandal);
        s.reset(2);
        auto walks1 = [&](float side) {
            Command c;
            c.side = side;
            stepMovement(j, c, a, ground);
            ShotState e;
            e.onGround = j.onGround;
            e.speed = horizontalSpeed(j) / (a.maxSpeed * a.weaponFactor);
            s.step(kStep, e);
            return s.error(e);
        };
        for (int i = 0; i < 64; i++) walks1(0);
        for (int i = 0; i < 128; i++) walks1(-1);
        float first = 0, lasts = 0, smallest = 99;
        // 0: only releases A; 1: holds D; 2: short tap of D (90 ms) and release
        for (int i = 1; i < 64; i++) {
            const float x = walks1(released == 0 ? 0.f : released == 1 || i * kStep < .09f ? 1.f : 0.f);
            smallest = std::min(smallest, x);
            if (x < .2501f) {
                if (!first) first = i * kStep;
                lasts += kStep;
            }
        }
        const char* names[] = {"release A", "A then D held", "A then tap D"};
        char n[80];
        std::snprintf(n, sizeof n, "%s: smallest error", names[released]);
        verifies(n, smallest, .25f, .2501f);
        std::snprintf(n, sizeof n, "%s: accurate after (s)", names[released]);
        // Riot measured 0.104 s until the dead zone and 0.16 s until the full stop with a counter-strafe; releasing, 0.11 and 0.17
        verifies(n, first, .10f, released ? .16f : .18f);
        std::snprintf(n, sizeof n, "%s: stays accurate for (s)", names[released]);
        verifies(n, lasts, .02f, .5f);
    }
    {
        Recoil s;
        s.use(&vandal);
        s.reset(2);
        for (int i = 0; i < 8; i++) {
            s.fire(runs);
            waitFor(s, 1 / 9.75f, runs, 240);
        }
        const float full = s.error(runs);
        waitFor(s, .1f, slow, 240);
        verifies("mid burst the running error takes longer to leave", s.error(slow), 2.f, full);
    }
    {
        Recoil s;
        s.use(&vandal);
        s.reset(2);
        waitFor(s, .5f, ar, 200);
        s.step(.001f, still);
        verifies("right after the jump", s.error(still), 5, 17.3f);
        waitFor(s, .3f, still, 200);
        verifies("0.3 s after the jump", s.error(still), .25f, .2501f);
    }
    {
        Recoil s;
        s.use(&vandal);
        s.reset(2);
        s.fire(still);
        s.step(.016f, still);
        verifies("first shot kick (degrees)", s.camera().vertical, .4f, 1.2f);
        const float ci = 1 / (9.75f * vandal.zoomFireRate);
        for (int i = 0; i < 9; i++) {
            waitFor(s, ci, mi, 240);
            s.fire(mi);
        }
        waitFor(s, ci * 1.001f, mi, 240);
        verifies("aiming, camera plus weapon show the bullet", s.camera().vertical + s.weapon(1).vertical - s.recoil(mi).vertical,
            -.001f, .001f);
    }
    // Full burst: the sum cannot depend on the FPS.
    float high[3]{};
    const int fps[] = {60, 240, 600};
    for (int k = 0; k < 3; k++) {
        Recoil s;
        s.use(&vandal);
        s.reset(7);
        for (int i = 0; i < 10; i++) {
            s.fire(still);
            waitFor(s, 1 / 9.75f, still, fps[k]);
        }
        high[k] = s.recoil(still).vertical;
        if (k == 1) verifies("camera follows half of the recoil", s.camera().vertical / high[k], .4f, .75f);
    }
    verifies("vertical recoil after 10 bullets", high[1], 7.9f, 8.2f);
    verifies("difference between 60 and 600 FPS", std::fabs(high[0] - high[2]), 0, .01f);
    Recoil v;
    v.use(&vandal);
    v.reset(3);
    for (int i = 0; i < 10; i++) {
        v.fire(still);
        waitFor(v, 1 / 9.75f, still, 240);
    }
    waitFor(v, .30f, still, 240);
    verifies("still returning at 0.30 s", v.burst(), .5f, 5);
    waitFor(v, .10f, still, 240);
    verifies("burst forgotten at 0.40 s", v.burst(), 0, .001f);
    // Side: never switches in the first 6 bullets; in a burst of 25 it switches some of the times.
    int early = 0, turned = 0;
    float largest = 0;
    for (unsigned i = 0; i < 2000; i++) {
        Recoil s;
        s.use(&vandal);
        s.reset(i);
        float l0 = 0;
        bool vi = false;
        for (int b = 0; b < 25; b++) {
            s.fire(still);
            const float l = s.recoil(still).lateral;
            if (b == 1) l0 = l;
            else if (b > 1 && l * l0 < 0) {
                vi = true;
                early += b < 6;
            }
            waitFor(s, 1 / 9.75f, still, 100);
        }
        turned += vi;
    }
    verifies("switches before bullet 6", float(early), 0, 0);
    verifies("bursts that switch sides (fraction)", turned / 2000.f, .9f, 1);
    for (unsigned i = 0; i < 5000; i++) {
        Recoil s;
        s.use(&vandal);
        s.reset(i);
        const Deviation d = s.fire(still)[0];
        largest = std::max(largest, std::hypot(d.vertical, d.lateral));
    }
    verifies("largest first bullet deviation", largest, .24f, .2501f);
    // All weapons: known damage, number of bullets and recoil that returns to zero.
    auto damage = [&](const char* a, float dist, int r, float wanted) {
        char n[64];
        std::snprintf(n, sizeof n, "damage %s at %.0f m, region %d", a, dist / 100, r);
        verifies(n, weapons.at(a).shot.damage.at(dist, r), wanted, wanted);
    };
    damage("Vandal", 4900, 1, 160);
    damage("Vandal", 4900, 2, 34);
    damage("Phantom", 1000, 1, 156);
    damage("Phantom", 2500, 1, 140);
    damage("Guardian", 0, 2, 48);
    damage("Sheriff", 3500, 1, 145);
    damage("Operator", 0, 2, 120);
    damage("Bucky", 700, 0, 17);
    damage("Bucky", 900, 0, 13);
    damage("Bucky", 2000, 0, 9);
    damage("Marshal", 0, 0, 101);
    for (const auto& [name, a] : weapons) {
        Recoil s;
        s.use(&a);
        s.reset(5);
        const bool m = !a.zoom.empty();
        float worst = 0;
        size_t bullets = 0;
        bool bad = false;
        for (int alt = 0; alt < 2; alt++)
            for (int sight = 0; sight <= int(m); sight++) {
                if (alt && !a.alt.exists) continue;
                ShotState e;
                e.aiming = sight;
                const Shot& t = alt ? a.alt : a.shot;
                for (int i = 0; i < a.magazine; i++) {
                    const auto d = s.fire(e, alt);
                    bullets = d.size();
                    if (bullets != size_t(t.pellets)) bad = true;
                    for (const auto& x : d) {
                        if (!std::isfinite(x.vertical + x.lateral)) bad = true;
                        worst = std::max(worst, std::hypot(x.vertical, x.lateral));
                    }
                    waitFor(s, 1 / t.fireRate, e, 240);
                    const Deviation c = s.camera();
                    if (!std::isfinite(c.vertical + c.lateral)) bad = true;
                }
                waitFor(s, 3, e, 240);
                if (s.burst(0) + s.burst(1) + s.burst(2) > 0 || std::fabs(s.camera().vertical) > .02f) bad = true;
            }
        const std::string n = name + ": finite recoil that returns to zero";
        verifies(n.c_str(), bad ? 1.f : 0.f, 0, 0);
        verifies((name + ": largest deviation (degrees)").c_str(), worst, .001f, 25);
    }
    // Releasing the aim mid shot must not kick: compared with the same shot without releasing, at each release moment, the camera
    // cannot move more than an extra 0.15 degree in a 1/120 s frame.
    for (const auto& [name, n] : weapons) {
        float worst = 0;
        for (int released : {1, 2, 4, 8, 16, 30, 60}) {
            std::array<std::vector<Deviation>, 2> cam;
            for (int k = 0; k < 2; k++) {
                Recoil c;
                c.use(&n);
                c.reset(3);
                waitFor(c, 1, mi, 120);
                c.fire(mi);
                for (int i = 0; i < 120; i++) {
                    c.step(1 / 120.f, k && i >= released ? still : mi);
                    cam[size_t(k)].push_back(c.camera());
                }
            }
            for (size_t i = 1; i < 120; i++) {
                const auto walks = [&](size_t k) {
                    return Deviation{cam[k][i].vertical - cam[k][i - 1].vertical, cam[k][i].lateral - cam[k][i - 1].lateral};
                };
                const Deviation a = walks(0), b = walks(1);
                worst = std::max(worst, std::hypot(a.vertical - b.vertical, a.lateral - b.lateral));
            }
        }
        verifies((name + ": extra kick from releasing the aim").c_str(), worst, 0, .15f);
    }
    // While aiming the view takes the whole kick; AdsCameraPopTuning is only for the weapon. The Outlaw, twice in a row through the scope:
    {
        const WeaponStats& n = weapons.at("Outlaw");
        ShotState scoped = mi;
        scoped.sight = 1;
        Recoil c;
        c.use(&n);
        c.reset(3);
        waitFor(c, 1, scoped, 240);
        const float gap = 1 / (n.shot.fireRate * n.zoomFireRate);
        float top[2]{}, left = 0;
        for (float& t : top) {
            left = c.camera().vertical;
            c.fire(scoped);
            for (int i = 0; i < 100; i++) {
                waitFor(c, gap / 100, scoped, 4000);
                t = std::max(t, c.camera().vertical);
            }
        }
        verifies("Outlaw: the scoped shot jumps the whole kick", top[0], 3.6f, 4.2f);
        verifies("Outlaw: the view comes back before the second", left, 1.5f, 2.2f);
        verifies("Outlaw: the second leaves from there", top[1] - left, 3.6f, 4.2f);
    }
    // Kick of the sight on each aimed shot: only in weapons that aim, as deep as the file says, without a jump when it ends or the next
    // shot comes, and back in place at the end.
    ShotState open = mi;
    open.sight = 1;
    for (const auto& [name, n] : weapons) {
        if (n.zoom.empty()) continue;
        Recoil c;
        c.use(&n);
        c.reset(3);
        float deepest = 0, jump = 0, before = 0;
        const int every = std::max(1, int(std::ceil(1000 / n.shot.fireRate)));
        for (int i = 0; i < 6000; i++) {
            if (i % every == 0 && i < every * 6) c.fire(open);
            c.step(.001f, open);
            const float k = c.sightKick();
            deepest = std::max(deepest, std::fabs(k));
            jump = std::max(jump, std::fabs(k - before));
            before = k;
        }
        const float whole = std::fabs(n.kick.sight);
        verifies((name + ": depth of the aimed kick (cm)").c_str(), deepest, whole * .95f, whole * 1.001f);
        verifies((name + ": largest step of the aimed kick in 1 ms (cm)").c_str(), jump, 0, whole * .3f);
        verifies((name + ": aimed kick left at the end").c_str(), before, 0, .001f);
        c.fire(still);
        waitFor(c, .02f, still, 1000);
        verifies((name + ": no aimed kick from the hip").c_str(), c.sightKick(), 0, 0);
    }
    {
        // the weapon goes to the eye on its curve; a curve without length gives it back at once
        WeaponStats n;
        n.zoomWay = {Curve{0, 0, 0, 0, 0, 0, .2f, 1, 0, 0}, Curve{2, 0, 0, 0, 0, 2, 0, 0, 0, 0}};
        SightWay way;
        for (int i = 0; i < 10; i++) way.step(n, .01f, true);
        verifies("halfway to the eye in half the time", way.at, .499f, .501f);
        SightWay whole = way;
        for (int i = 0; i < 10; i++) whole.step(n, .01f, true);
        verifies("at the eye in the whole time", whole.at, .999f, 1);
        way.step(n, .001f, false);
        verifies("the scope gives the weapon back at once", way.at, 0, 0);
        n.zoomWay[1] = {0, 0, 0, 0, 0, 0, .1f, 1, 0, 0};
        for (int i = 0; i < 5; i++) whole.step(n, .01f, false);
        verifies("halfway back to the hip", whole.at, .499f, .501f);
        for (int i = 0; i < 5; i++) whole.step(n, .01f, true);
        verifies("aiming again leaves from where it was", whole.at, .749f, .751f);
    }
    std::printf("%d failure(s)\n", failures);
    return failures != 0;
}
