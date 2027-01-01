// Which wait and which hold are the best for the two taps of key_tap.h, and whether on press or on release, measured by playing them with
// the movement and the spread of the game. Nothing is random: what is compared is the cone, and not where one bullet went.
#pragma once
#include "game/training/key_tap.h"
#include "game/weapons/weapon_stats.h"
#include <vector>

// One way to stop after running sideways.
struct StopResult {
    Tap tap;
    float accurate = 0;  // seconds from letting go of the key until the first bullet is as good as one standing still, and stays so
    float lost = 0;  // cm of the run that the tap took away
};

// One way to spray.
struct SprayResult {
    Tap tap;
    float onTarget = 0;  // 0 to 1: of the bullets, with the recoil controlled, in something 40 cm wide at 20 m
    float cone = 0, climb = 0;  // degrees: the average opening, and how far up the recoil goes
};

struct TapReport {
    StopResult letGo, stopRelease, stopPress;  // the best of each
    float leastHold = 0, mostHold = 0;  // with the release: every hold between the two is as good as the best, in short and in long runs
    SprayResult standing, sprayPress, sprayRelease;
    TapOn stop() const;  // Off: letting go is as good
    TapOn spray() const;
    ShotTaps best() const;
};

// strafe: how long the run was. fps: of the game, which reads the keys once per image.
StopResult measureStop(const WeaponStats& weapon, const Tap& tap, float strafe = 1, float fps = 240);
SprayResult measureSpray(const WeaponStats& weapon, const Tap& tap, int bullets, float fps = 240);
int sprayOf(const WeaponStats& weapon);  // how many bullets are measured: ten, or the whole magazine when it has fewer
TapReport measureTaps(const WeaponStats& weapon, float fps = 240);
