// The fire rate that really comes out of each weapon, at several FPS and in long bursts, against the one of its file.
#include "game/weapons/recoil.h"
#include "game/weapons/trigger.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <map>
#include <sstream>
#include <string>

static int failures = 0;

static void verifies(const std::string& name, double value, double lo, double hi) {
    const bool ok = value >= lo && value <= hi;
    std::printf("%s %-52s %.4f (expected %.4f to %.4f)\n", ok ? "ok   " : "FAIL", name.c_str(), value, lo, hi);
    failures += !ok;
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

struct Way { bool alt = false, aiming = false, clicks = false; };  // clicks: the button goes up and down on each frame

// The instant of each shot. uneven: every third frame takes three times as long, as in a game that stutters.
static std::vector<double> shots(const WeaponStats& n, bool heats, Way way, double fps, double lasts, bool uneven = false) {
    std::vector<double> at;
    Trigger t;
    bool down = false;
    double now = 0;
    for (int i = 0; now < lasts; i++) {
        const double dt = (uneven && i % 3 == 0 ? 3 : 1) / fps;
        now += dt;
        const bool before = down;
        down = way.clicks ? !down : true;
        const bool clicked = down && !before;
        t.press(float(dt), clicked && !way.alt, clicked && way.alt, .125f, .125f);
        t.step(float(dt), n, heats, {down && !way.alt, way.aiming}, 1000, [&](const Trigger::Shot& s) {
            at.push_back(now - s.lag);
            return 1000;
        });
    }
    return at;
}

int main() {
    const auto weapons = readWeapons();
    verifies("weapons in the table", double(weapons.size()), 20, 20);
    if (weapons.size() != 20) return 1;
    for (const auto& [name, n] : weapons) {
        const WeaponInfo* info = findWeapon(name);
        const bool scoped = !n.zoom.empty(), burst = n.alt.exists && scoped && n.alt.burst > 1;
        for (int mode = 0; mode < 3; mode++) {
            Way way{mode == 2, mode == 1, false};
            if ((way.aiming && !scoped) || (way.alt && (!n.alt.exists || scoped))) continue;
            const bool bursts = burst && way.aiming;
            way.clicks = way.alt || bursts || !n.automatic;
            const int of = bursts ? n.alt.burst : 1;
            const double rate = way.alt ? n.alt.fireRate : bursts ? of / (of / n.alt.fireRate + n.alt.pause)
                : n.shot.fireRate * (way.aiming ? n.zoomFireRate : 1.);
            double least = 1e9, most = 0;
            for (double fps : {30., 60., 144., 240., 500.})
                for (bool uneven : {false, true}) {
                    const auto at = shots(n, false, way, fps, 30, uneven);
                    const size_t whole = (at.size() - 1) / size_t(of) * size_t(of);  // from a burst to the same place of another
                    const double r = double(whole) / (at[whole] - at[0]);
                    least = std::min(least, r);
                    most = std::max(most, r);
                }
            const std::string what = name + (way.alt ? ", alternate fire" : way.aiming ? ", aiming" : "");
            verifies(what + ": slowest", least, rate * .999, rate * 1.001);
            verifies(what + ": fastest", most, rate * .999, rate * 1.001);
        }
        if (info && info->heats) {
            // the buff goes up with each shot, and is whole on the fourth, whatever the FPS
            for (double fps : {60., 240.}) {
                const auto at = shots(n, true, {}, fps, 5);
                const double gains[] = {1, 1.04398, 1.15463, 1.3, 1.3};
                for (size_t i = 0; i < 5; i++)
                    verifies(name + " at " + std::to_string(int(fps)) + " FPS: after shot " + std::to_string(i + 1), 1 / (at[i + 1] - at[i]),
                        n.shot.fireRate * gains[i] * .999, n.shot.fireRate * gains[i] * 1.001);
                verifies(name + ": hot until the end", double(at.size() - 4) / (at.back() - at[3]), n.shot.fireRate * 1.299,
                    n.shot.fireRate * 1.301);
            }
            // hot, each bullet still counts as a whole one: the recoil ends its climb before the next
            Recoil quick, slow;
            for (Recoil* r : {&quick, &slow}) {
                r->use(&n);
                r->reset(1);
                const float rate = n.shot.fireRate * (r == &quick ? 1.3f : 1);
                for (int i = 0; i < 20; i++) {
                    r->fire({}, false, 0, rate);
                    r->step(1 / rate, {});
                }
            }
            verifies(name + ": the burst counts the same bullets when hot", quick.burst() - slow.burst(), -.01, .01);
        }
    }
    // what the sight and the clicks do, one frame at a time
    const float dt = 1 / 240.f;
    const auto run = [&](Trigger& t, const WeaponStats& n, bool heats, TriggerState s, double lasts) {
        int fired = 0;
        for (int i = 0; i < int(std::lround(lasts / dt)); i++) {
            t.press(dt, false, false, 0, 0);
            t.step(dt, n, heats, s, 1000, [&](const Trigger::Shot&) { return fired++, 1000; });
        }
        return fired;
    };
    {
        const WeaponStats& odin = weapons.at("Odin");
        Trigger t;
        verifies("Odin: does not start with the sight on its way", run(t, odin, true, {true, false, false, true}, 1), 0, 0);
        verifies("Odin: starts when it arrives", run(t, odin, true, {true, true}, .01), 1, 1);
        Trigger hot;
        run(hot, odin, true, {true}, 1);
        verifies("Odin: goes on if it was already firing", run(hot, odin, true, {true, false, false, true}, 1), 15, 16);
        run(hot, odin, true, {}, .1);
        std::vector<float> rates;
        for (int i = 0; i < 24; i++)
            hot.step(dt, odin, true, {true}, 1000, [&](const Trigger::Shot& s) { return rates.push_back(s.rate), 1000; });
        verifies("Odin: cold again once the trigger is released", rates.at(0), 12, 12);
    }
    {
        const WeaponStats& vandal = weapons.at("Vandal");
        float rate = 0;
        Trigger t;
        t.step(dt, vandal, false, {true, false, false, false, true}, 1000, [&](const Trigger::Shot& s) { return rate = s.rate, 1000; });
        verifies("Vandal: slower until the sight has closed whole", rate, 8.774, 8.776);
    }
    {
        // an ability that makes it fire faster, in the middle of a burst too
        const auto count = [&](const char* name, TriggerState s) {
            int fired = 0;
            Trigger t;
            for (int i = 0; i < 2400; i++) {
                t.press(dt, i % 2 == 0, false, .125f, 0);
                t.step(dt, weapons.at(name), false, s, 1000, [&](const Trigger::Shot&) { return fired++, 1000; });
            }
            return fired;
        };
        TriggerState fast{true};
        fast.faster = 1.1f;
        verifies("Vandal: shots in 10 s, 10% faster", count("Vandal", fast), 107, 109);
        fast.aiming = true;
        verifies("Bulldog: shots in 10 s of bursts, 10% faster", count("Bulldog", fast), 69, 72);
        // the burst waits for the sight to open
        TriggerState opening{true};
        opening.moving = true;
        for (const char* name : {"Bulldog", "Stinger"}) verifies(std::string(name) + ": nothing while the sight opens", count(name, opening), 0, 0);
    }
    {
        // a click just before its turn waits for it; one too early is lost
        const WeaponStats& sheriff = weapons.at("Sheriff");
        for (float early : {.1f, .15f}) {
            int fired = 0;
            Trigger t;
            const int second = int(std::lround((1 / sheriff.shot.fireRate - early) / dt));
            for (int i = 0; i < 120; i++) {
                t.press(dt, i == 0 || i == second, false, findWeapon("Sheriff")->queue, 0);
                t.step(dt, sheriff, false, {}, 1000, [&](const Trigger::Shot&) { return fired++, 1000; });
            }
            verifies("Sheriff: shots with the second click " + std::to_string(int(std::lround(early * 1000))) + " ms early", fired,
                early < .125f ? 2 : 1, early < .125f ? 2 : 1);
        }
    }
    std::printf("%d failure(s)\n", failures);
    return failures != 0;
}
