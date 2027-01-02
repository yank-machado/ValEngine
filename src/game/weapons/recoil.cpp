#include "game/weapons/recoil.h"
#include <algorithm>
#include <cmath>

namespace {
    enum { Walking, Running, InAir, Crouched, OnRope };  // EAresStabilityType: Walking, Running, Jumping, Crouching, OnAscender
    constexpr float kSmooth = .2f;  // our choice: how long it takes to fade what the file says vanishes at once
    constexpr float kRunMemory = .04f;  // whoever stopped running still counts as running for 40 ms

    float way(int type, float x) {
        x = std::clamp(x, 0.f, 1.f);
        return type == 1 ? x * x : type == 2 ? 1 - (1 - x) * (1 - x) : type == 3
            ? (x < .5f ? 2 * x * x : 1 - 2 * (1 - x) * (1 - x)) : x;
    }

    float movementError(const Stability& s, const ShotState& e, size_t i) {
        const size_t own = e.onRope && !s.movement[OnRope].empty() ? size_t(OnRope) : i;
        return curveValue(s.movement[own], e.speed);
    }

    // Crouched and walking, the multiplier goes from the crouched one to the walking one.
    float ofState(const Fit4& a, size_t i, float v) {
        return i == Crouched ? a.state[Crouched] + (a.state[Walking] - a.state[Crouched]) * curveValue(a.blend, v) : a.state[i];
    }

    // Decrease per second of (value * proportional + fixed), solved exactly so it does not depend on the FPS.
    float decay(float v, float proportional, float pinned, float dt) {
        if (proportional < 1e-4f) return v - pinned * dt;
        const float p = pinned / proportional;
        return (v + p) * std::exp(-proportional * dt) - p;
    }
}

size_t Recoil::state(const Stability& s, const ShotState& e) const {
    if (e.onRope && !s.movement[OnRope].empty()) return Walking;  // the multipliers of both are the same
    if (!e.onGround) return InAir;
    if (e.crouched) return Crouched;
    const Curve& c = s.movement[Running];
    return e.speed >= (c.empty() ? .601f : c[1]) || sinceRun_ < kRunMemory ? Running : Walking;
}

void Recoil::reset(unsigned seed) {
    const WeaponStats* n = n_;
    *this = {};
    n_ = n;
    rng_.seed(seed);
    for (auto& m : m_) m.side = m.sideOf = rng_() & 1 ? 1.f : -1.f;
}

// The shot takes the burst from the previous value to the next within the fire interval; the return only starts when it ends.
float Recoil::rises(int k) const {
    const Memory& m = m_[size_t(k)];
    return std::clamp(m.sinceShot / m.interval, 0.f, 1.f);
}

float Recoil::recovery(int k) const {
    const Memory& m = m_[size_t(k)];
    const Stability& s = stabilityOf(k);
    const float t = m.sinceShot - m.interval;
    if (m.n <= 0) return 1;
    if (t <= 0) return 0;
    const float lasts = curveValue(s.recovery, m.n, s.fixedReturn);
    return lasts < 1e-4f ? 1 : std::min(1.f, t / lasts);
}

float Recoil::between(int k, float from, float until, float zero) const {
    const Stability& s = stabilityOf(k);
    const float x = rises(k);
    return x < 1 ? from + (until - from) * way(s.wayUp, x) : until + (zero - until) * way(s.wayDown, recovery(k));
}

float Recoil::index(int k) const {
    const Memory& m = m_[size_t(k)];
    return between(k, m.from[0], m.n, 0);
}

// The side switch takes the file's time, fast at the start.
float Recoil::sideNow(int k) const {
    const Memory& m = m_[size_t(k)];
    return m.sideOf + (m.side - m.sideOf) * way(2, m.sinceSwap / stabilityOf(k).swapTime);
}

Deviation Recoil::recoilOf(int k) const {
    const Stability& s = stabilityOf(k);
    const Memory& m = m_[size_t(k)];
    return {between(k, m.from[2], curveValue(s.vertical, m.n), curveValue(s.vertical, 0)) * m.timesV,
        between(k, m.from[3], curveValue(s.lateral, m.n), curveValue(s.lateral, 0)) * m.timesL * sideNow(k)};
}

Deviation Recoil::recoil(const ShotState& e, bool alt) const { return recoilOf(which(e, alt)); }

// Assumption: the game keeps this number in its code. We take the current opening over the one at the end of a burst.
float Recoil::errorShare(const ShotState& e, bool alt) const {
    const float most = curveValue(stabilityOf(which(e, alt)).error, 100);
    return most > 0 ? std::clamp(error(e, alt) / most, 0.f, 1.f) : 0;
}

std::array<float, 3> Recoil::errors(const ShotState& e, bool alt) const {
    const int k = which(e, alt);
    const Stability& s = stabilityOf(k);
    const float mov = std::max(m_[size_t(k)].moveError, movementError(s, e, state(s, e))), total = error(e, alt);
    return {std::max(0.f, total - mov), mov, total};
}

float Recoil::error(const ShotState& e, bool alt) const {
    const int k = which(e, alt);
    const Stability& s = stabilityOf(k);
    const Memory& m = m_[size_t(k)];
    const size_t i = state(s, e);
    float v = between(k, m.from[1], curveValue(s.error, m.n), curveValue(s.error, 0));
    if (e.aiming) v = std::max(0.f, v * s.aError.sight[i] + s.aError.sightSum[i]);
    // After the jump part of the air error is left, and it fades along the landing curve.
    return v * ofState(s.aError, i, e.speed) + std::max(m.moveError, movementError(s, e, i))
        + (e.onGround ? curveValue(s.falloff, sinceGround_) * curveValue(s.movement[InAir], 0) : 0);
}

float Recoil::stillError(const ShotState& e) const {
    const Stability& s = stabilityOf(which(e, false));
    const size_t i = state(s, e);
    float v = curveValue(s.error, 0);
    if (e.aiming) v = std::max(0.f, v * s.aError.sight[i] + s.aError.sightSum[i]);
    return v * ofState(s.aError, i, e.speed);
}

float Recoil::crosshairOpacity() const { return std::clamp(curveValue(n_->opacity, recoilOf(active_).vertical, 1), 0.f, 1.f); }

// Kick: on each shot the view jumps and returns within the fire interval. Its size follows the recoil already accumulated,
// clamped between the weapon's minimum and maximum.
Deviation Recoil::kick() const {
    const Memory& m = m_[size_t(active_)];
    const float x = m.sinceShot / m.interval;
    if (m.n <= 0 || x >= 1) return {};
    const Stability& s = stabilityOf(active_);
    const auto& t = shown().size;
    const float v = curveValue(s.vertical, m.n) * m.timesV, l = curveValue(s.lateral, m.n) * m.timesL * sideNow(active_);
    auto attached = [](float q, float lo, float hi) { return std::copysign(std::max(lo, std::min(std::fabs(q), hi)), q); };
    return {attached(v, t[0], t[1]) * curveValue(shown().vertical, x),
        attached(l, t[2], t[3]) * curveValue(shown().lateral.empty() ? shown().vertical : shown().lateral, x)};
}

// Read from the code of the game: the view is the aim, the part of the recoil it follows and the whole kick, scoped or not. What
// AdsCameraPopTuning says is how much of that kick the weapon goes along with while aiming, never the view.
Deviation Recoil::rawCamera() const {
    const Deviation r = leftScope_ ? Deviation{} : recoilOf(active_), p = kick();
    return {r.vertical * shown().follows[0] + p.vertical, r.lateral * shown().follows[1] + p.lateral};
}

// Seen from the view: the weapon aims where the bullet goes.
Deviation Recoil::rawWeapon() const {
    const Deviation r = leftScope_ ? Deviation{} : recoilOf(active_), p = kick();
    const auto& t = shown().size;
    return {r.vertical * (1 - shown().follows[0]) + p.vertical * (t[4] - 1),
        r.lateral * (1 - shown().follows[1]) + p.lateral * (t[5] - 1)};
}

Deviation Recoil::Rest::now() const {
    if (t >= kSmooth) return {};
    const float x = t / kSmooth, k = 1 - x * x * x * (10 - 15 * x + 6 * x * x);
    return {v.vertical * k, v.lateral * k};
}

void Recoil::Rest::sum(Deviation before, Deviation after) {
    const Deviation a = now();
    v = {a.vertical + before.vertical - after.vertical, a.lateral + before.lateral - after.lateral};
    t = 0;
}

Deviation Recoil::camera() const {
    const Deviation c = rawCamera(), r = camRest_.now();
    return {c.vertical + r.vertical, c.lateral + r.lateral};
}

Deviation Recoil::weapon(float sight) const {
    const Deviation c = rawWeapon(), r = weaponRest_.now();
    return {sight * (c.vertical + r.vertical), sight * (c.lateral + r.lateral)};
}

// Each shot throws the weapon back from its place and the curve returns it. The curve covers the interval of the shot plus the return of
// the recoil, which grows during the burst: measured on footage of the game (the file only has the curve), to within a pixel or two.
// A shot before the weapon is back starts from where it is: it would jump forward for one frame.
float Recoil::sightKick() const {
    const Memory& m = m_[size_t(active_)];
    if (m.n <= 0 || shotAim_ < 1 || n_->sightKick.empty()) return 0;
    const Stability& s = stabilityOf(active_);
    const float x = m.sinceShot / (m.interval + curveValue(s.recovery, m.n, s.fixedReturn)), k = curveValue(n_->sightKick, x);
    const bool rises = n_->sightKick.size() > 6 && x < n_->sightKick[6];
    return shown().sight * k + (rises ? sightFrom_ * (1 - k) : 0);
}

std::vector<Deviation> Recoil::fire(const ShotState& e, bool alt, float lag, float rate) {
    std::uniform_real_distribution<float> u(0, 1);
    const Deviation previousCam = rawCamera(), previousWeapon = rawWeapon();
    sightFrom_ = sightKick();
    active_ = which(e, alt);
    const Stability& s = stabilityOf(active_);
    Memory& m = m_[size_t(active_)];
    const size_t i = state(s, e);
    m.sinceShot = std::max(0.f, m.sinceShot - lag);
    const float n0 = index(active_);
    // Side switch: after the protected bullets, the chance adds up on each shot until it happens. A switch only starts when the
    // previous one has ended.
    bool swapped = false;
    if (m.sinceSwap >= s.swapTime) {
        if (u(rng_) < m.chance) {
            m.sideOf = m.side;
            m.side = -m.side;
            m.sinceSwap = 0;
            m.chance = 0;
            swapped = true;
        } else if (n0 >= s.bulletSwap)
            m.chance += s.swapChance * s.stateSwap[i];
    }
    const Deviation base = recoil(e, alt);
    const float cone = error(e, alt);
    std::vector<Deviation> bullets(size_t((alt ? n_->alt : n_->shot).pellets), base);
    for (Deviation& d : bullets) {
        const float r = cone * std::pow(u(rng_), s.power[i]), a = u(rng_) * 6.2831853f;
        d.vertical += r * std::sin(a);
        d.lateral += r * std::cos(a);
    }
    roll_ = {base, errors(e, alt), n0, swapped, alt, bullets};
    // Firing again before the full return costs a little more per bullet, and that tally accumulates until the weapon rests.
    if (const float p = recovery(active_); m.sinceShot >= s.fixedReturn) m.bank = 0;
    else if (p > 0) m.bank += p * p / s.tap;
    else m.bank = std::max(0.f, m.bank - s.shotDiscount);
    m.from = {n0, between(active_, m.from[1], curveValue(s.error, m.n), curveValue(s.error, 0)),
        between(active_, m.from[2], curveValue(s.vertical, m.n), curveValue(s.vertical, 0)),
        between(active_, m.from[3], curveValue(s.lateral, m.n), curveValue(s.lateral, 0))};
    m.n = n0 + 1 + m.bank;
    m.sinceShot = lag;
    m.interval = 1 / std::max(.05f, rate > 0 ? rate : active_ == 2 && n_->alt.exists ? n_->alt.fireRate
        : n_->shot.fireRate * (e.aiming ? n_->zoomFireRate : 1));
    shotAim_ = e.sight;
    leftScope_ = false;
    m.sinceShot = 0;
    camRest_.sum(previousCam, rawCamera());
    weaponRest_.sum(previousWeapon, rawWeapon());
    m.sinceShot = lag;
    return bullets;
}

void Recoil::step(float dt, const ShotState& e) {
    sinceGround_ = inAir_ && e.onGround ? 0 : sinceGround_ + dt;
    inAir_ = !e.onGround && !e.onRope;
    const Curve& runs = n_->released.movement[Running];
    sinceRun_ = e.onGround && !e.crouched && e.speed >= (runs.empty() ? .601f : runs[1]) ? 0 : sinceRun_ + dt;
    camRest_.t += dt;
    weaponRest_.t += dt;
    // Out of the scope the camera goes back to showing the recoil of the common stability, which knows nothing of the scoped shot
    // (OnZoomOutCompleted in Gun_Zoomable). Only the kick goes on.
    if (active_ == 1 && !leftScope_ && e.sight <= 0) {
        const Deviation previousCam = rawCamera(), previousWeapon = rawWeapon();
        leftScope_ = true;
        camRest_.sum(previousCam, rawCamera());
        weaponRest_.sum(previousWeapon, rawWeapon());
    }
    for (int k = 0; k < 3; k++) {
        const Stability& s = stabilityOf(k);
        if (!s.exists) continue;
        Memory& m = m_[size_t(k)];
        const bool onShot = m.sinceShot < m.interval, dry = k == active_ && onShot && m.sinceShot + dt >= m.interval
            && curveValue(s.recovery, m.n, s.fixedReturn) < kSmooth / 4;
        const Deviation previousCam = dry ? rawCamera() : Deviation{}, previousWeapon = dry ? rawWeapon() : Deviation{};
        m.sinceShot += dt;
        if (dry) {
            camRest_.sum(previousCam, rawCamera());
            weaponRest_.sum(previousWeapon, rawWeapon());
        }
        m.sinceSwap += dt;
        const size_t i = state(s, e);
        const float n = index(k);
        // Recoil multipliers: they only rise while a shot is in progress and always descend, at the file's rate.
        auto goes = [&](float& v, const Fit4& a) {
            float target = ofState(a, i, e.speed);
            if (e.aiming) target = target * a.sight[i] + a.sightSum[i];
            if (target >= v) {
                if (onShot) v = std::min(target, v + a.climb * dt);
            } else v = std::max(target, decay(v, std::max(0.f, curveValue(a.descent, n)), a.descentSum, dt));
        };
        goes(m.timesV, s.aVertical);
        goes(m.timesL, s.aLateral);
        // Movement error: rises at once; standing still it fades almost at once, and in the middle of a burst it takes longer.
        const float target = movementError(s, e, i);
        m.moveError = target >= m.moveError ? std::min(target, m.moveError + s.climb * dt)
            : std::max(target, decay(m.moveError, std::max(0.f, curveValue(s.descent, n)), s.descentSum, dt));
    }
}
