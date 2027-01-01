// The life and the armor of the player are one number, which the damage takes from; this says how much of each is left.
#pragma once
#include <algorithm>

inline constexpr float kFullLife = 150;  // life and armor added

struct Vitals { float health = 100, armor = 50; };

// mended: health that came back since it was last full. The armor never does.
inline Vitals vitalsOf(float life, float mended = 0) {
    // armor absorbs 66% of the damage until its 50 points run out
    const float left = std::max(life, 0.f), suffered = left >= kFullLife ? 0 : kFullLife - left + mended, armor = 50 - std::min(50.f, suffered * .66f);
    return {left - armor, armor};
}
