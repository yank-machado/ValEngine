// The top of a deathmatch (FFA_DM and FFA_PlayerCard), its announcements and the kills in a row (FFAKillstreak_Burndown): places, sizes and colors of the panels of the game.
#include "app/game_hud/game_hud.h"
#include <algorithm>

namespace {
    constexpr HudColor kWhite, kYou{.133333f, .541176f, .396078f}, kEnemy{.87451f, .105882f, .094117f}, kBlack{0, 0, 0};
    constexpr HudColor kBorder{.823529f, .854902f, .443138f}, kNone{0, 0, 0, 0};

    // The whole panel is smaller, around the middle of its 147 lines.
    constexpr float kScale = .8f, kPanel = 147.37556f;
    constexpr float down(float y) { return kPanel / 2 + (y - kPanel / 2) * kScale; }
}

void GameHud::drawCards(const std::vector<Card>& cards, int goal, double clock) {
    const float center = art.width() / 2;
    drawClock(clock);

    // the best on the left, and the others on the right; all of them as small as it takes to fit
    constexpr float kWide = 148, kTall = 97, kApart = 20, kGap = 419.67f, kRoom = 1500, kHigh = 51.44f, kBar = 10;
    const int n = int(cards.size()), half = (n + 1) / 2;
    const float s = std::min({1.f, kRoom / (2 * float(half) * (kWide + kApart) + kGap), kHigh / kTall}) * kScale;
    const float top = down(18.98f) + (kHigh * kScale - kTall * s) / 2;
    for (int k = 0; k < n; k++) {
        const Card& c = cards[size_t(k)];
        const float left = k < half ? center - (kGap / 2 + float(half - k) * (kWide + kApart) - kApart / 2) * s
                                    : center + (kGap / 2 + float(k - half) * (kWide + kApart) + kApart / 2) * s;
        const auto at = [&](float x, float y) { return ImVec2{left + x * s, top + y * s}; };
        const auto size = [&](float w, float h) { return ImVec2{w * s, h * s}; };
        const HudColor& color = c.me ? kYou : kEnemy;
        art.image("ffa_card", at(0, 0), size(kWide, kTall), kBlack.faded(.3f));
        art.image("ffa_band", at(0, 0), size(kWide - 25, kTall), color, true);
        art.image(art.find("face:" + c.face), at(0, 0), size(kTall, kTall));
        art.centered(HudArt::Medium, 30 * s, at(kTall + 24, (kTall - kBar) / 2), std::to_string(c.score), kWhite);
        art.rect(at(0, kTall - kBar), size(kWide, kBar), kBlack.faded(.55f));
        art.rect(at(0, kTall - kBar), size(kWide * std::clamp(float(c.score) / float(std::max(goal, 1)), 0.f, 1.f), kBar), color);
        if (c.me) {
            art.rect(at(0, kTall - 3), size(kWide, 3), kWhite);
            for (const float y : {0.f, kTall}) art.rect(at(0, y), {kWide * s, 1}, kBorder);
            for (const float x : {0.f, kWide}) art.rect(at(x, 0), {1, kTall * s}, kBorder);
        }
    }
}

void GameHud::drawAnnouncement(const Announcement& a) {
    constexpr float kComes = .09f, kGrows = .144f, kHolds = 1.9f, kLeaves = .43f;  // seconds
    constexpr float kWide = 641, kTall = 205, kTop = 65.47f;
    if (a.since < 0 || a.since > kHolds + kLeaves) return;
    const float alpha = std::min(1.f, a.since / kGrows) * std::clamp((kHolds + kLeaves - a.since) / kLeaves, 0.f, 1.f);
    const float s = .4f + .25f * std::clamp(a.since / (kComes + kGrows), 0.f, 1.f);
    const ImVec2 middle{art.width() / 2, kTop + kTall / 2};
    const auto at = [&](float x, float y) { return ImVec2{middle.x + (x - kWide / 2) * s, middle.y + (y - kTall / 2) * s}; };
    const ImVec2 size{kWide * s, kTall * s};
    // the two parts of the panel, without the ornaments around it nor its cut corner
    art.blur(at(54, 26), {534 * s, 106 * s}, 6, alpha);
    art.blur(at(54, 132), {490 * s, 41 * s}, 6, alpha);
    art.image("ffa_back", at(0, 0), size, kBlack.faded(.3f * alpha));
    art.image("ffa_color", at(0, 0), size, (a.me ? kYou : kEnemy).faded(alpha));
    art.image("ffa_border", at(0, 0), size, kWhite.faded(alpha));
    constexpr float kFace = 143;
    art.image(art.find("face:" + a.face), at(54, (kTall - kFace) / 2 - 3), {kFace * s, kFace * s}, kWhite.faded(alpha));
    const float x = (54 + kFace + kWide - 60) / 2;
    // a long line gets smaller, as the one of the game
    const auto line = [&](HudArt::Face face, float points, const std::string& text, float y, float seen) {
        const float most = 350 * s, wide = art.measure(face, points * s, text).x;
        art.centered(face, wide > most ? points * s * most / wide : points * s, at(x, y), text, kWhite.faded(seen * alpha));
    };
    line(HudArt::Title, 62, a.title, 79, 1);  // over the line that divides the panel, and the name under it
    line(HudArt::Medium, 22, a.name, 151, .85f);
    const ImVec2 corner = at(kWide - 46, kTall - 33);
    art.diamond(corner, 29.7f * s, kBlack.faded(.6f * alpha), true);
    art.centered(HudArt::Title, 20 * s, corner, std::to_string(a.number), kWhite.faded(alpha), kNone);
}

void GameHud::drawStreak(const Streak& s) {
    constexpr float kWide = 501.36f, kTop = 992, kLine = 28, kUnder = 5, kTall = 25, kEdge = 7, kPoints = 18;
    constexpr HudColor kFill{.118421f, .541176f, .390766f}, kBack{.1128f, .1128f, .1128f, .25f};
    const ImVec2 at{art.width() / 2 - kWide / 2, kTop + kLine + kUnder}, title{art.width() / 2, kTop + kLine / 2};
    art.centered(HudArt::Bold, kPoints, title, s.title, kWhite);
    // the same title grows and goes with each kill
    constexpr float kGoes = .398f;
    if (const float t = s.since / kGoes; t >= 0 && t < 1) art.centered(HudArt::Bold, kPoints * (1 + 2 * t), title, s.title, kYou.faded(1 - t), kNone);
    art.blur(at, {kWide, kTall}, 8);
    art.rect(at, {kWide, kTall}, kBack);
    for (const float y : {0.f, kTall - 1}) art.rect({at.x, at.y + y}, {kWide, 1}, kWhite);
    for (const float x : {0.f, kWide - 1}) art.rect({at.x + x, at.y}, {1, kTall}, kWhite);
    const ImVec2 bar{at.x + kEdge, at.y + kEdge}, size{kWide - 2 * kEdge, kTall - 2 * kEdge};
    art.rect(bar, size, kWhite.faded(.2f));
    art.rect(bar, {size.x * std::clamp(s.left, 0.f, 1.f), size.y}, kFill);
}
