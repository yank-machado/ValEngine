#include "game/training/key_tap.h"
#include <algorithm>

bool KeyTap::step(const Tap& tap, bool down, float dt) {
    const bool starts = tap.on == TapOn::Press ? down && !was_ : tap.on == TapOn::Release && !down && was_;
    was_ = down;
    if (tap.on == TapOn::Off) since_ = -1;
    else if (starts) since_ = 0;
    if (since_ < 0) return false;
    constexpr float kSlack = 1e-5f;  // of adding up steps
    const float now = since_ + kSlack;
    since_ = now < tap.delay + tap.hold ? since_ + dt : -1;
    return now >= tap.delay && since_ >= 0;
}

void TapKeys::step(const ShotTaps& taps, const Command& c, bool fires, float dt) {
    const bool left = c.side < 0, right = c.side > 0;
    bool byLeft = left_.step(taps.counter, left, dt), byRight = right_.step(taps.counter, right, dt);
    // whoever goes to a side by hand decides: a tap after letting go ends there
    if (taps.counter.on == TapOn::Release && (left || right)) {
        left_.cancel();
        right_.cancel();
        byLeft = byRight = false;
    }
    side_ = float(byLeft) - float(byRight);
    crouches_ = crouch_.step(taps.crouch, fires, dt);
}

void TapKeys::apply(Command& c) const {
    c.side = std::clamp(c.side + side_, -1.f, 1.f);
    c.crouch |= crouches_;
}
