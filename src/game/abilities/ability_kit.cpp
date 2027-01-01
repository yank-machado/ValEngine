#include "game/abilities/ability_kit.h"
#include "game/abilities/jett.h"
#include "game/abilities/reyna.h"
#include <algorithm>

namespace {
    // Projectile_Wushu_4_SmokeZone: opens, stays and closes.
    constexpr float kRadius = 335, kLasts = 2.5f, kOpens = .6f, kCloses = .5f;

    // Who has abilities, by the name of the files of the game. The extractor has the same agents (AbilitySets, in Weapon.Abilities.cs).
    template<class Kit> std::unique_ptr<AbilityKit> make() { return std::make_unique<Kit>(); }
    constexpr struct {
        const char* agent;
        std::unique_ptr<AbilityKit> (*make)();
    } kKits[]{{"Wushu", make<Jett>}, {"Vampire", make<Reyna>}};
}

float curvePiece(float t, float t0, float v0, float s0, float t1, float v1, float s1) {
    const float d = t1 - t0, u = std::clamp((t - t0) / d, 0.f, 1.f), u2 = u * u, u3 = u2 * u;
    return (2 * u3 - 3 * u2 + 1) * v0 + (u3 - 2 * u2 + u) * d * s0 + (3 * u2 - 2 * u3) * v1 + (u3 - u2) * d * s1;
}

float SmokeCloud::radius() const {
    if (age >= kLasts) {
        const float t = (age - kLasts) / kCloses;
        return kRadius * (t < .7f ? 1.f : std::clamp((.78f - t) / .08f, 0.f, 1.f));
    }
    const float t = age / kOpens;
    if (t >= 1) return kRadius;
    if (t < .17931f) return kRadius * curvePiece(t, 0, 0, 1.4857f, .17931f, .28f, 0);
    if (t < .35f) return kRadius * curvePiece(t, .17931f, .28f, 0, .35f, .2f, 0);
    return kRadius * (t < .8f ? .2f : curvePiece(t, .8f, .2f, 0, 1, 1, 0));
}

float SmokeCloud::left() const { return std::max(0.f, kLasts - age); }
bool SmokeCloud::gone() const { return age >= kLasts + kCloses; }

std::unique_ptr<AbilityKit> kitOf(const std::string& agent) {
    for (const auto& k : kKits)
        if (agent == k.agent) return k.make();
    return nullptr;
}

std::vector<std::string> agentsWithKit() {
    std::vector<std::string> r;
    for (const auto& k : kKits) r.push_back(k.agent);
    return r;
}
