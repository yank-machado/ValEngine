// When a weapon fires: fire rate, bursts, the heat of the Odin and the clicks that wait for their turn. Knows nothing of where the
// bullets go. What is left of a frame counts for the next shot, so the fire rate is the one of the file at any FPS.
#pragma once
#include "game/weapons/weapon_stats.h"
#include <functional>

struct TriggerState {
    bool held = false;  // the button of the main fire is down
    bool aiming = false;  // sight fully open
    bool busy = false;  // equipping or reloading: nothing fires
    bool moving = false;  // the sight is on its way, on a weapon that does not start to fire in the meantime
    bool slowed = false;  // the sight still holds the fire rate back, aiming or not
    float faster = 1;  // times the fire rate, from an ability
};

// How much faster the Odin fires after so many shots without releasing the trigger (Buff_MG_FiringRate): the game applies the buff again
// on each shot with the count of the shots as its level, so the time of its curve is shots and not seconds.
float heatGain(int shots);

class Trigger {
public:
    void zero() { *this = {}; }
    void letGo() { remaining_ = streak_ = 0; }  // the weapon leaves the hand: the burst is forgotten
    void rest(float dt) { wait_ = wait_ > dt ? wait_ - dt : 0; }  // out of the hand
    // queue, altQueue: how long a click on each fire waits for its turn
    void press(float dt, bool clicked, bool clickedAlt, float queue, float altQueue);
    bool asked() const { return request_ > 0; }  // a click of the main fire waits for its turn
    bool inBurst() const { return remaining_ > 0; }
    bool free() const { return remaining_ == 0 && wait_ <= 0; }
    void stopBurst() { remaining_ = 0; }
    struct Shot {
        bool alt = false;
        float lag = 0, rate = 0;  // how long ago, within the frame, it left; shots per second until the next, without what an ability gives
    };
    // shoot fires the bullet and returns how many are left in the magazine.
    void step(float dt, const WeaponStats& n, bool heats, const TriggerState& s, int bullets, const std::function<int(const Shot&)>& shoot);
private:
    float wait_ = 0, request_ = 0, altRequest_ = 0;
    int remaining_ = 0;  // of the burst
    int streak_ = 0;  // shots from the hip since the trigger went down
};
