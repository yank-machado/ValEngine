// The key to press and what it does, of everything that is used: all of it is here, as the game has it. UsablesHUDElement is what puts it on
// the screen: 134 units from the top and 726 tall, with the spike at its top and the rest 40 units from its bottom.
#include "app/game_hud/game_hud.h"
#include "app/game_hud/key_icon.h"
#include "game/ui/language.h"
#include <algorithm>

namespace {
    constexpr float kFrom = 134, kTo = 860, kPoints = 12;
    constexpr HudColor kBack{.0048f, .0097f, .0168f, .4f}, kWords{.8388f, .807f, .7529f};
}

// DefaultUsableHUDComponent
void GameHud::drawUse(int key, const std::string& what) {
    constexpr float kTop = kTo - 40, kTall = 40, kSides = 15, kBar = 24, kText = 10;
    const ImVec2 words = art.measure(HudArt::Medium, kPoints, what);
    const float wide = 2 * kSides + keyIcon::kHeight + kText + words.x, x = art.width() / 2 - wide / 2;
    art.rect({x, kTop}, {wide, kTall}, kBack);
    for (const float at : {x, x + wide - 2}) art.rect({at, kTop + (kTall - kBar) / 2}, {2, kBar}, kWords.faded(.4f));
    keyIcon::boxed(art, key, {x + kSides, kTop + (kTall - keyIcon::kHeight) / 2}, 1);
    art.text(HudArt::Medium, kPoints, {x + kSides + keyIcon::kHeight + kText, kTop + (kTall - words.y) / 2}, what, kWords);
}

// Widget_InWorldUsable. It is written flat, larger than it will be seen, and then taken to its place.
void GameHud::drawUse(int key, const std::string& what, bool ready, const std::function<ImVec2(ImVec2)>& place) {
    constexpr float k = 3, kTall = 42, kText = 10;
    constexpr HudColor kBars{1, 1, 1, .4f};
    const float before = ready ? 21 + keyIcon::kHeight + kText : 15;
    const ImVec2 words = art.measure(HudArt::Medium, kPoints * k, what);
    const float wide = before + words.x / k + (ready ? kText : 10);
    const ImVec2 from{200, 200};
    const auto at = [&](float x, float y) { return ImVec2{from.x + x * k, from.y + y * k}; };
    const int drawn = art.drawn();
    art.smooth(from, {wide * k, kTall * k}, kBack);
    art.smooth(at(0, (kTall - 24) / 2), {3 * k, 24 * k}, kBars);
    art.smooth(at(wide - 3, (kTall - 24) / 2), {3 * k, 24 * k}, kBars);
    if (ready) keyIcon::boxed(art, key, at(21, 5), k);
    art.text(HudArt::Medium, kPoints * k, at(before, (kTall - 1 - words.y / k) / 2), what, kWords);
    art.take(drawn, [&](ImVec2 p) { return place({(p.x - from.x) / k - wide / 2, (p.y - from.y) / k - kTall / 2}); });
}

// DefusedtUsableHUDComponent
void GameHud::drawDefuse(int key, float progress) {
    constexpr HudColor kWhite{};
    constexpr float kTop = kFrom, kSide = 10, kHeight = 48, kIcon = 64, kGap = 8;
    const float center = art.width() / 2, middle = kTop + kHeight / 2;
    const auto wide = [&](const char* text) { return art.measure(HudArt::Medium, kPoints, text).x; };
    const auto panel = [&](float width) {
        const ImVec2 at{center - width / 2, kTop};
        art.blur(at, {width, kHeight}, 8);
        art.rect(at, {width, kHeight}, kWhite.faded(.2f));
        for (const float y : {kTop, kTop + kHeight - 1}) {
            art.rect({at.x, y}, {width, 1}, kWhite.faded(.5f));
            for (const float x : {at.x, at.x + width - 6}) art.rect({x, y}, {6, 1}, kWhite);
        }
        return at.x;
    };
    if (progress < 0) {
        const float hold = wide(tr("HOLD")) + 2 * kSide, use = wide(tr("TO DEFUSE")) + 2 * kSide, icon = keyIcon::kHeight;
        const float x = panel(hold + icon + use);
        art.centered(HudArt::Medium, kPoints, {x + hold / 2, middle}, tr("HOLD"), kWhite);
        keyIcon::boxed(art, key, {x + hold, middle - keyIcon::kHeight / 2}, 1);
        art.centered(HudArt::Medium, kPoints, {x + hold + icon + use / 2, middle}, tr("TO DEFUSE"), kWhite);
        art.image(art.find("spike"), {center - kIcon / 2, kTop + kHeight + kGap}, {kIcon, kIcon}, kWhite, false, true);
        return;
    }
    panel(wide(tr("DEFUSING")) + 2 * kSide);
    art.centered(HudArt::Medium, kPoints, {center, middle}, tr("DEFUSING"), kWhite);
    constexpr ImVec2 kBar{256, 20}, kTick{2, 20};
    constexpr float kFrame = 6;
    const ImVec2 at{center - kBar.x / 2, kTop + kHeight + kGap + kFrame};
    art.blur({at.x, at.y - kFrame}, {kBar.x, kBar.y + 2 * kFrame}, 8);
    art.rect({at.x, at.y - kFrame}, {kBar.x, kBar.y + 2 * kFrame}, kWhite.faded(.2471f));
    art.rect(at, kBar, {0, 0, 0, .55f});
    art.rect(at, {kBar.x * std::clamp(progress, 0.f, 1.f), kBar.y}, {.8308f, .855f, .4452f});
    // the half that is kept
    art.rect({center - kTick.x / 2, at.y}, kTick, kWhite.faded(.75f));
}
