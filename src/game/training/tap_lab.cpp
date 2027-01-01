#include "game/training/tap_lab.h"
#include "game/weapons/recoil.h"
#include <algorithm>
#include <array>
#include <cmath>

namespace {
    constexpr int kPhases = 8;  // where in a step the key is let go: the average of these
    constexpr float kAsStill = 1.02f;  // of the cone standing still
    constexpr float kWatched = .6f;  // after letting go: a tap that lasts too long starts to run the other way
    constexpr float kHalfWide = 20, kFar = 2000;
    constexpr std::array<float, 5> kStrafes{.1f, .15f, .2f, .3f, 1};  // s: a hold that stops a long run turns a short one around
    constexpr float kSame = .0005f, kWorth = .002f;  // s: two times that are the same, and a gain that exists
    constexpr float kWorthHits = .01f;

    const World& floorOnly() {
        static const World world = [] {
            World w;
            w.add(Box{{-9000, -9000, -50}, {9000, 9000, 0}});
            w.prepare();
            return w;
        }();
        return world;
    }

    // The loop of the application without its images: the keys once per frame, and the movement in its own steps.
    struct Run {
        Run(const WeaponStats& weapon, const ShotTaps& t, float fps, float phase) : stats(weapon), taps(t), frame(1 / fps), left(phase) {
            settings.weaponFactor = weapon.speed;
            recoil.use(&weapon);
            recoil.reset(1);
            player.pos.z = 1;
            for (int i = 0; i < 16; i++) stepMovement(player, {}, settings, floorOnly());
        }
        void step(const Command& keys, bool fires) {
            for (left += frame; left >= kStep; left -= kStep) {
                Command c = keys;
                tapped.step(taps, c, fires, kStep);
                tapped.apply(c);
                stepMovement(player, c, settings, floorOnly());
            }
            state = {horizontalSpeed(player) / (settings.maxSpeed * stats.speed), player.onGround, player.height < settings.height - 1};
            recoil.step(frame, state);
        }
        const WeaponStats& stats;
        ShotTaps taps;
        float frame, left;
        MovementSettings settings;
        Player player;
        Recoil recoil;
        TapKeys tapped;
        ShotState state;
    };

    // Of a bullet, by the formula with which Recoil::fire draws it: radius = cone * u^power.
    float chance(float cone, float power) {
        const float target = std::atan(kHalfWide / kFar) * 57.29578f;
        return cone <= target ? 1 : std::pow(target / cone, 1 / power);
    }

    Tap tapOf(TapOn on, int delayMs, int holdMs) { return {on, float(delayMs) / 1000, float(holdMs) / 1000}; }
}

StopResult measureStop(const WeaponStats& weapon, const Tap& tap, float strafe, float fps) {
    StopResult r{tap};
    for (int phase = 0; phase < kPhases; phase++) {
        Run run(weapon, {tap, {}}, fps, kStep * (float(phase) + .5f) / kPhases), plain(weapon, {}, fps, run.left);
        Command side;
        side.side = 1;
        for (float t = 0; t < strafe; t += run.frame) run.step(side, false), plain.step(side, false);
        r.lost += (plain.player.pos.y - run.player.pos.y) / kPhases;
        const float still = run.recoil.stillError({});
        float last = 0;
        for (float t = run.frame; t < kWatched; t += run.frame) {
            run.step({}, false);
            if (run.recoil.error(run.state) > still * kAsStill) last = t + run.frame;
        }
        r.accurate += last / kPhases;
    }
    return r;
}

int sprayOf(const WeaponStats& weapon) { return std::clamp(weapon.magazine / std::max(1, weapon.shot.spends), 1, 10); }

SprayResult measureSpray(const WeaponStats& weapon, const Tap& tap, int bullets, float fps) {
    SprayResult r{tap};
    for (int phase = 0; phase < kPhases; phase++) {
        Run run(weapon, {{}, tap}, fps, kStep * (float(phase) + .5f) / kPhases);
        // A single shot weapon needs the trigger to come up between two bullets, half of the time.
        const float between = 1 / weapon.shot.fireRate;
        float wait = 0, climb = 0;
        for (int fired = 0; fired < bullets; wait -= run.frame) {
            run.step({}, weapon.automatic || wait <= 0 || wait > between / 2);
            if (wait > 0) continue;
            const float cone = run.recoil.error(run.state);
            r.cone += cone / float(bullets * kPhases);
            r.onTarget += chance(cone, weapon.released.power[run.state.crouched ? 3 : 0]) / float(bullets * kPhases);
            climb = std::max(climb, run.recoil.recoil(run.state).vertical);
            run.recoil.fire(run.state);
            wait += between;
            fired++;
        }
        r.climb += climb / kPhases;
    }
    return r;
}

TapReport measureTaps(const WeaponStats& weapon, float fps) {
    TapReport r;
    r.letGo = measureStop(weapon, {}, 1, fps);
    const auto inAll = [&](const Tap& tap) {
        float sum = 0;
        for (float strafe : kStrafes) sum += measureStop(weapon, tap, strafe, fps).accurate / float(kStrafes.size());
        return sum;
    };
    constexpr int kLongest = 200, kApart = 5;  // ms
    std::vector<float> times;
    for (int hold = kApart; hold <= kLongest; hold += kApart) times.push_back(inAll(tapOf(TapOn::Release, 0, hold)));
    // every hold next to the best that is as good, and the middle of them: the farthest from both mistakes
    const size_t top = size_t(std::min_element(times.begin(), times.end()) - times.begin());
    size_t from = top, until = top;
    while (from > 0 && times[from - 1] <= times[top] + kSame) from--;
    while (until + 1 < times.size() && times[until + 1] <= times[top] + kSame) until++;
    const auto ms = [](size_t k) { return int(k + 1) * kApart; };
    r.leastHold = float(ms(from)) / 1000;
    r.mostHold = float(ms(until)) / 1000;
    Tap best = tapOf(TapOn::Release, 0, ms((from + until) / 2));
    float least = inAll(best);
    for (int delay : {5, 10, 20, 30, 50}) {
        Tap later = best;
        later.delay = float(delay) / 1000;
        if (const float t = inAll(later); t < least - kSame) least = t, best = later;
    }
    r.stopRelease = measureStop(weapon, best, 1, fps);
    r.stopPress = measureStop(weapon, {TapOn::Press, 0, r.stopRelease.tap.hold}, 1, fps);

    const int bullets = sprayOf(weapon);
    r.standing = measureSpray(weapon, {}, bullets, fps);
    const auto sprays = [&](TapOn on) {
        SprayResult best;
        best.onTarget = -1;
        const int whole = int(std::ceil(float(bullets) / weapon.shot.fireRate * 20)) * 50;
        for (int delay : {0, 50, 100, 200})
            for (int hold = 50; hold <= whole + 50; hold += 50)
                if (const SprayResult s = measureSpray(weapon, tapOf(on, delay, hold), bullets, fps); s.onTarget > best.onTarget + .0005f) best = s;
        return best;
    };
    r.sprayPress = sprays(TapOn::Press);
    r.sprayRelease = sprays(TapOn::Release);
    return r;
}

TapOn TapReport::stop() const {
    const StopResult& best = stopPress.accurate < stopRelease.accurate - kSame ? stopPress : stopRelease;
    return best.accurate < letGo.accurate - kWorth ? best.tap.on : TapOn::Off;
}

TapOn TapReport::spray() const {
    const SprayResult& best = sprayRelease.onTarget > sprayPress.onTarget ? sprayRelease : sprayPress;
    return best.onTarget > standing.onTarget + kWorthHits ? best.tap.on : TapOn::Off;
}

ShotTaps TapReport::best() const {
    ShotTaps t;
    if (stop() != TapOn::Off) t.counter = stop() == TapOn::Press ? stopPress.tap : stopRelease.tap;
    if (spray() != TapOn::Off) t.crouch = spray() == TapOn::Press ? sprayPress.tap : sprayRelease.tap;
    return t;
}
