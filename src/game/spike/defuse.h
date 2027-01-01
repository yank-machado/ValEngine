// The player over the spike: how long it has been defusing and how long since it let go. Only the time; who can defuse, and what the hands
// do before and after, is decided by whoever plays.
#pragma once
#include "game/player/movement.h"
#include <utility>

class Defuse {
public:
    static constexpr float kLeaves = .2f;  // seconds for the device to go down, before the weapon comes back

    bool busy() const { return since_ >= 0; }  // the hands are not free
    bool leaving() const { return leaves_ >= 0; }
    bool holds() const { return busy() && !leaving(); }
    float since() const { return since_; }  // seconds since it began, and since it was let go; below 0: no
    float leaves() const { return leaves_; }

    // One step with the key down. True in the first one.
    bool hold(float step) {
        const bool begins = !busy();
        since_ = (begins ? 0 : since_) + step;
        return begins;
    }

    // One step without it. True when the device is down: then it is time to drop.
    bool letGo(float step) {
        if (!busy()) return false;
        if (leaving()) return (leaves_ += step) >= kLeaves;
        leaves_ = 0;
        return false;
    }

    bool drop() { return std::exchange(*this, {}).busy(); }  // false: there was nothing to drop

    // Whoever is defusing stays crouched where it is.
    static void still(Command& c) {
        c.forward = c.side = 0;
        c.jump = false;
        c.crouch = true;
    }
private:
    float since_ = -1, leaves_ = -1;
};
