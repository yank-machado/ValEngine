// The taps of the counter-strafe and of the spray: what each one presses and when, and what the measures say of them.
#include "game/settings/settings.h"
#include "game/training/tap_lab.h"
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <map>
#include <sstream>

static int failures = 0;

static void verifies(const char* name, float value, float lo, float hi) {
    const bool ok = value >= lo && value <= hi;
    std::printf("%s %-62s %.3f (expected %.3f to %.3f)\n", ok ? "ok   " : "FAIL", name, value, lo, hi);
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

static void testKeys() {
    constexpr float kMs = .001f;
    // when it was down, in steps of 1 ms, with the trigger down from 10 to 110
    struct Seen { int first = -1, count = 0; };
    const auto watch = [&](const Tap& tap) {
        KeyTap k;
        Seen s;
        for (int i = 0; i < 400; i++)
            if (k.step(tap, i >= 10 && i < 110, kMs)) {
                if (s.first < 0) s.first = i;
                s.count++;
            }
        return s;
    };
    const Seen release = watch({TapOn::Release, .02f, .09f}), press = watch({TapOn::Press, .02f, .05f});
    verifies("on release: waits from when it comes up", float(release.first), 130, 130);
    verifies("on release: lasts the hold", float(release.count), 90, 90);
    verifies("on press: waits from when it goes down", float(press.first), 30, 30);
    verifies("on press: once, although the key stays down", float(press.count), 50, 50);
    verifies("off: nothing", float(watch({TapOn::Off, 0, .09f}).count), 0, 0);
    verifies("no hold: nothing", float(watch({TapOn::Release, 0, 0}).count), 0, 0);

    const ShotTaps taps{{TapOn::Release, 0, .1f}, {TapOn::Press, 0, .1f}};
    Command left, right, none;
    left.side = -1;
    right.side = 1;
    TapKeys k;
    const auto after = [&](const Command& c, bool fires = false) {
        k.step(taps, c, fires, kStep);
        Command r = c;
        k.apply(r);
        return r;
    };
    after(left);
    verifies("going left: nothing is added", after(left).side, -1, -1);
    verifies("let go of left: right", after(none).side, 1, 1);
    verifies("whoever goes left again is not stopped", after(left).side, -1, -1);
    verifies("and letting go of it starts another tap", after(none).side, 1, 1);
    verifies("by hand to the other side: no more than one key", after(right).side, 1, 1);
    verifies("let go of right: left", after(none).side, -1, -1);
    for (int i = 0; i < 20; i++) after(none);
    verifies("then it stands still", after(none).side, 0, 0);
    verifies("the trigger crouches", after(none, true).crouch, 1, 1);
}

static void testMeasures() {
    const auto weapons = readWeapons();
    verifies("weapons with complete stats", float(weapons.size()), 20, 20);
    if (weapons.size() != 20) return;
    const WeaponStats& vandal = weapons.at("Vandal");
    const float letGo = measureStop(vandal, {}).accurate * 1000;
    // until the dead zone of 27.5% of the speed (0.1 s), and the 40 ms in which one still counts as running
    verifies("letting go (ms)", letGo, 135, 147);
    verifies("opposite key on release (ms)", measureStop(vandal, {TapOn::Release, 0, .095f}).accurate * 1000, 122, 133);
    verifies("a tap without hold is the same as letting go (ms)", measureStop(vandal, {TapOn::Release, 0, 0}).accurate * 1000, letGo, letGo);
    const StopResult press = measureStop(vandal, {TapOn::Press, 0, .095f});
    verifies("on press it does not stop sooner (ms)", press.accurate * 1000, letGo - .1f, letGo + .1f);
    verifies("on press it takes some of the run (cm)", press.lost, 40, 70);
    verifies("too long: runs to the other side (ms)", measureStop(vandal, {TapOn::Release, 0, .28f}).accurate * 1000, 250, 600);
    verifies("too long for a short strafe (ms)", measureStop(vandal, {TapOn::Release, 0, .16f}, .1f).accurate * 1000, 200, 600);

    const SprayResult stands = measureSpray(vandal, {}, 10), crouches = measureSpray(vandal, {TapOn::Press, 0, 1}, 10),
        late = measureSpray(vandal, {TapOn::Release, 0, 1}, 10), few = measureSpray(vandal, {TapOn::Press, 0, .09f}, 10);
    verifies("crouching from the first bullet hits more", crouches.onTarget - stands.onTarget, .05f, .12f);
    verifies("and the recoil goes up less", crouches.climb / stands.climb, .8f, .95f);
    verifies("on release, the burst is over", late.onTarget - stands.onTarget, 0, 0);
    verifies("90 ms end before the spray opens", few.onTarget - stands.onTarget, -.005f, .005f);

    const TapReport r = measureTaps(vandal);
    verifies("best to stop: on release", r.stop() == TapOn::Release, 1, 1);
    verifies("without waiting", r.stopRelease.tap.delay, 0, 0);
    verifies("best hold (ms)", r.stopRelease.tap.hold * 1000, 85, 105);
    verifies("inside its range", r.leastHold < r.stopRelease.tap.hold && r.stopRelease.tap.hold < r.mostHold, 1, 1);
    verifies("best to spray: on press", r.spray() == TapOn::Press, 1, 1);
    const Settings fresh;
    verifies("the taps come turned off", fresh.taps().counter.on == TapOn::Off && fresh.taps().crouch.on == TapOn::Off, 1, 1);
    verifies("and with the best for the Vandal", std::fabs(fresh.taps().counter.hold - r.stopRelease.tap.hold) + std::fabs(fresh.taps().crouch.hold - r.sprayPress.tap.hold), 0, .001f);
}

static void testFile() {
    const std::string file = (std::filesystem::temp_directory_path() / "valengine_tap_tests.ini").string();
    Settings a, b;
    a.counterTap = 1;
    a.counterHold = 88;
    a.crouchTap = 2;
    a.crouchDelay = 15;
    saveSettings(a, file);
    loadSettings(b, file);
    std::filesystem::remove(file);
    const ShotTaps t = b.taps();
    verifies("kept in the settings", t.counter.on == TapOn::Release && std::fabs(t.counter.hold - .088f) < 1e-5f && t.crouch.on == TapOn::Press && std::fabs(t.crouch.delay - .015f) < 1e-5f, 1, 1);
}

int main() {
    testKeys();
    testMeasures();
    testFile();
    std::printf(failures ? "%d failed\n" : "all right\n", failures);
    return failures != 0;
}
