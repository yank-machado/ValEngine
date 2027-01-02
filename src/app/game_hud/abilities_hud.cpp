// The abilities between the life and the ammo: Widget_Abilities, with one Widget_Ability_Standard for each.
#include "app/game_hud/game_hud.h"
#include "game/ui/language.h"
#include "app/game_hud/key_icon.h"
#include "game/settings/keys.h"
#include <algorithm>
#include <cmath>
#include <utility>
#include <windows.h>

namespace {
    constexpr float kCell = 93, kBetween = 20, kEnds = 1077;  // where the cells end
    // centers, over the end
    constexpr float kIcon = 45, kIconUp = 81, kPointsUp = 51, kChargesUp = 37, kKeyUp = 17, kKillsUp = 106, kLineUp = 72.5f;
    constexpr HudColor kCharged{.1144f, .855f, .4793f}, kEmpty{1, 1, 1, .498f}, kPoint{.3712f, .9387f, .7305f}, kTime{.016f, 1, .5583f};
    constexpr ImVec2 kCharges{96, 20};
    constexpr float kFaint = .25f;  // what cannot be used
    constexpr double kFlash = .75;

    // Widget_Ability_Element_InputPrompt: what each button does with what is in the hands. at: its top left corner
    void prompt(HudArt& art, const HudImage* does, int key, ImVec2 at) {
        constexpr float kWide = 36, kHigh = 90, kBacking = 15, kCrown = 21, kSmall = 20;
        art.rect({at.x - kWide * .075f, at.y + kBacking}, {kWide * 1.15f, kHigh - kBacking}, {0, 0, 0, .25f});
        art.image("prompt_crown", {at.x, at.y - .5f}, {kWide, kCrown});
        art.image("prompt_sides", {at.x, at.y + kCrown - 5.5f}, {kWide, kHigh - kCrown + 5.5f});
        art.image(does, {at.x + (kWide - kSmall) / 2, at.y + 26}, {kSmall, kSmall});
        keyIcon::draw(art, key, {at.x + (kWide - keyIcon::width(art, key)) / 2, at.y + kHigh - 3 - keyIcon::kHeight});
    }
}

void GameHud::drawAbilities(const Abilities& a) {
    const float from = art.width() / 2 - (kCell * float(a.slots.size()) + kBetween * float(a.slots.size() - 1)) / 2;
    const auto centered = [&](const char* name, float x, float up, ImVec2 size, const HudColor& tint) {
        art.image(name, {x - size.x / 2, kEnds - up - size.y / 2}, size, tint);
    };
    if (a.kills > abilityKills_ && abilityKills_ >= 0) abilityKillAt_ = now_;
    abilityKills_ = a.kills;
    for (size_t k = 0; k < a.slots.size(); k++) {
        const Slot& s = a.slots[k];
        const bool last = k + 1 == a.slots.size();  // the ultimate
        const float left = from + (kCell + kBetween) * float(k), x = left + kCell / 2, whole = last ? kCell : kCell + kBetween;
        // what is taken in the hands lights up from behind, and what is spent also sparks
        AbilityFlash& f = abilityFlash_[k];
        if (s.charges < f.charges) f.front = f.back = now_;
        if (s.held && !f.held) f.back = now_;
        f.charges = s.charges;
        f.held = s.held;
        art.flipbook("ability_back", {left, 913.44f}, {whole, 145.56f}, {.077f, .3125f, .2287f}, 6, 2, float((now_ - f.back) / kFlash));
        if (!last) centered("ability_split", left + kCell + kBetween / 2, kLineUp, {kBetween, 1}, {});
        centered(("ability:" + a.agent + ':' + std::to_string(k)).c_str(), x, kIconUp, {kIcon, kIcon}, HudColor{1, 1, 1, s.ready ? 1 : kFaint});
        centered("charge_base", x, kChargesUp, kCharges, {});
        if (last) {
            constexpr float kStep = 8, kHalf = 4.243f;
            for (int p = 0; p < a.pointsMost; p++)
                art.diamond({x + (float(p) - float(a.pointsMost - 1) / 2) * kStep, kEnds - kPointsUp}, kHalf, p < a.points ? kPoint : kEmpty, true);
        }
        // the pieces of the same drawing, one for each charge
        for (int c = 1; c <= s.most; c++)
            centered(("charge:" + std::to_string(s.most) + '_' + std::to_string(c)).c_str(), x, kChargesUp, kCharges,
                c <= (last && s.ready ? s.most : s.charges) ? kCharged : kEmpty);
        if (s.key == VK_LBUTTON || s.key == VK_RBUTTON || s.key == VK_MBUTTON || s.key >= kWheelUp)
            keyIcon::draw(art, s.key, {x - keyIcon::kHeight / 2, kEnds - kKeyUp - keyIcon::kHeight / 2});
        else art.centered(HudArt::Regular, 10, {x, kEnds - kKeyUp}, tr(keyName(s.key)), {});
        art.flipbook("ability_front", {left - 3.5f, 953.37f}, {whole + 9, 102.63f}, {.1333f, .5412f, .3961f}, 4, 4, float((now_ - f.front) / kFlash));
        if (s.held) {
            const auto does = [&](int n) { return art.find("prompt:" + a.agent + ':' + std::to_string(k) + ':' + std::to_string(n)); };
            constexpr float kPromptTop = 855, kPromptWide = 36;
            if (does(0) && does(1)) {
                for (int n = 0; n < 2; n++) prompt(art, does(n), a.uses[size_t(n)], {x + float(n - 1) * kPromptWide, kPromptTop});
                art.image("prompt_base", {x - 30, kPromptTop + 90}, {60, 12});
            }
        }
        if (int(k) != a.killsOf || a.kills < 0) continue;
        constexpr float kCircle = 12, kApart = 15.6f;
        for (int q = 0; q < a.killsNeeded; q++) {
            const float t = float(now_ - abilityKillAt_);
            const float grown = q == a.kills - 1 && t < .5f ? 1 + .2f * std::sin(t / .5f * 3.14159265f) : 1;
            centered("ability_kill", x + (float(q) - float(a.killsNeeded - 1) / 2) * kApart, kKillsUp, {kCircle * grown, kCircle * grown},
                HudColor{1, 1, 1, q < a.kills ? .8f : .25f});
        }
    }
    if (a.left < 0) {
        if (!a.notice.empty()) art.centered(HudArt::Medium, 12, {art.width() / 2, 832}, a.notice, {});
        return;
    }
    constexpr float kWide = 250, kHigh = 25, kInside = 7;
    const ImVec2 at{art.width() / 2 - kWide / 2, 820};
    art.rect(at, {kWide, kHigh}, {.1128f, .1128f, .1128f, .25f});
    for (const float y : {at.y, at.y + kHigh - 1}) art.rect({at.x, y}, {kWide, 1}, {});
    for (const float x : {at.x, at.x + kWide - 1}) art.rect({x, at.y}, {1, kHigh}, {});
    art.rect({at.x + kInside, at.y + kInside}, {kWide - 2 * kInside, kHigh - 2 * kInside}, {1, 1, 1, .2f});
    art.rect({at.x + kInside, at.y + kInside}, {(kWide - 2 * kInside) * a.left, kHigh - 2 * kInside}, kTime);
    art.centered(HudArt::Regular, 8, {at.x + kWide / 2, at.y + kHigh + 10}, tr(a.leftText), HudColor{1, 1, 1, .5f});
}
