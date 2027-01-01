// A key that taps another one, as FUN60 Pro does outside the game: when the trigger goes down or comes up, it waits, presses and lets go.
// Here it only exists inside the engine: no key is sent to Windows, so nothing of it reaches any other program.
#pragma once
#include "game/player/movement.h"

enum class TapOn { Off, Release, Press };

struct Tap {
    TapOn on = TapOn::Off;
    float delay = 0, hold = 0;  // seconds
};

class KeyTap {
public:
    // Once per step of the movement. down: the trigger. True while the tapped key is down.
    bool step(const Tap& tap, bool down, float dt);
    void cancel() { since_ = -1; }
private:
    bool was_ = false;
    float since_ = -1;  // since the trigger; below zero: nothing going on
};

// The two that help with a shot: the opposite key after going to a side, and crouching with the trigger of the weapon.
struct ShotTaps {
    Tap counter, crouch;
};

class TapKeys {
public:
    // c: what the hands ask, without the taps. fires: the trigger of the weapon is down
    void step(const ShotTaps& taps, const Command& c, bool fires, float dt);
    void apply(Command& c) const;  // what the last step tapped
private:
    KeyTap left_, right_, crouch_;  // by the key that triggers
    float side_ = 0;
    bool crouches_ = false;
};
