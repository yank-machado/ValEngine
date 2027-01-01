#include "game/weapons/trigger.h"
#include <algorithm>

float heatGain(int shots) {
    static const Curve kHeat{2, 0, 0, 0, 0, 2, 3, .3f, .15208746f, .15208746f};
    return curveValue(kHeat, float(shots));
}

void Trigger::press(float dt, bool clicked, bool clickedAlt, float queue, float altQueue) {
    request_ = clicked ? queue : std::max(0.f, request_ - dt);
    altRequest_ = clickedAlt ? altQueue : std::max(0.f, altRequest_ - dt);
}

void Trigger::step(float dt, const WeaponStats& n, bool heats, const TriggerState& s, int bullets,
    const std::function<int(const Shot&)>& shoot) {
    const bool levels = !n.zoom.empty(), burst = n.alt.exists && levels && n.alt.burst > 1, altReleased = n.alt.exists && !levels;
    if (burst && s.aiming && remaining_ == 0 && request_ > 0 && !s.busy && !s.moving && wait_ <= dt) {
        remaining_ = n.alt.burst;
        request_ = 0;
    }
    if (!s.aiming) remaining_ = 0;
    const bool normal = !(burst && s.aiming) && (n.automatic ? s.held || request_ > 0 : request_ > 0),
        alternating = altReleased && altRequest_ > 0;
    if (!s.held || s.aiming || s.busy) streak_ = 0;
    const bool waits = s.moving && streak_ == 0;  // whoever was already firing goes on
    const bool active = !s.busy && !waits && (normal || alternating || remaining_ > 0);
    wait_ = std::max(wait_ - dt, active ? -dt : 0.f);  // keeps the leftover of the frame so the fire rate does not depend on the FPS
    while (active && bullets > 0 && wait_ <= 0) {
        const float lag = std::clamp(-wait_, 0.f, dt);
        if (remaining_ > 0) {
            bullets = shoot({true, lag, n.alt.fireRate});
            remaining_--;
            // BurstRecoveryTime starts once the last shot's own interval is over: Bulldog 2.1 bursts per second, Stinger 2.1
            wait_ += (1 / n.alt.fireRate + (remaining_ > 0 && bullets > 0 ? 0 : n.alt.pause)) / s.faster;
            if (remaining_ == 0 || bullets == 0) {
                remaining_ = 0;
                break;
            }
            continue;
        }
        const bool alt = alternating && !normal;
        const float rate = alt ? n.alt.fireRate : n.shot.fireRate * (s.aiming || s.slowed ? n.zoomFireRate : heats ? 1 + heatGain(streak_) : 1);
        if (!alt && s.held && !s.aiming) streak_++;
        wait_ += 1 / (rate * s.faster);
        (alt ? altRequest_ : request_) = 0;
        bullets = shoot({alt, lag, rate});
        if (alt || !n.automatic) break;
    }
}
