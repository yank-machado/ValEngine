// The top of the screen (GameInfoHUD) and the scoreboard (scoreboardContent) of the game.
#include "app/game_hud/game_hud.h"
#include "game/ui/language.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <utility>

namespace {
    constexpr HudColor kWhite, kAllyBar{.1333f, .5412f, .3961f, .375f}, kEnemyBar{.8745f, .1059f, .0941f, .375f}, kLow{.8745f, .1059f, .0941f};
    constexpr HudColor kBoard{.013f, .0168f, .0212f, .6f}, kRow{.013f, .0168f, .0212f, .4f}, kAllyRow{.0931f, .7305f, .552f, .702f}, kEnemyRow{.8745f, .1059f, .0941f, .55f};
    constexpr HudColor kText{.8469f, .8469f, .8469f}, kMe{.8148f, .8469f, .305f}, kNone{0, 0, 0, 0};
    constexpr float kClockSpacing = -2, kTitleSpacing = 1;
    constexpr size_t kSeats = 5;  // of each team
}

// PlayerParticipantWidget: what is behind the portrait of who has the ultimate ready, or is using it.
void GameHud::drawUltimate(const Top& top, float x) {
    if (std::exchange(ultimate_, top.ultimate) != top.ultimate) ultimateSince_ = top.now;
    if (top.ultimate == Ultimate::None) return;
    const float since = float(top.now - ultimateSince_), time = float(std::fmod(top.now, 600));
    if (top.ultimate == Ultimate::Ready) {
        // the panel of the game has one more layer, of UI_Onfire, that never shows in a match
        constexpr ImVec2 kSize{44, 51.45f};
        const ImVec2 at{x, 18.16f};
        art.image("ultimate", at, kSize, {1, 1, .265f, .5f});
        art.sparks(at, kSize, {.695f, .731f, .263f, .35f}, time);
    } else {
        constexpr ImVec2 kSize{44, 52.5f};
        const ImVec2 at{x, 15.8f};
        art.image("ultimate", at, kSize, {0, .8f, .289f, .25f - .05f * std::min(1.f, since / .25f)});
        art.sparks(at, kSize, {.133f, .54f, .396f, .35f}, time);
    }
    art.rect({x, 16.7f}, {44, 1}, kWhite);
}

void GameHud::drawTop(const Top& top) {
    const float center = art.width() / 2;
    for (const bool enemy : {false, true}) {
        // the right side is the left one in a mirror
        const auto at = [&](float x, float w) { return enemy ? center + x : center - x - w; };
        const Side& team = enemy ? top.theirs : top.mine;
        const HudColor bar = enemy ? kEnemyBar : kAllyBar;
        art.image("top_line", {at(0, 128), 15}, {128, 128}, kWhite, enemy);
        art.rect({at(126, 441), 17.2f}, {441, 1.1f}, kWhite.faded(.5f));
        art.rect({at(123, 6), 17.2f}, {6, 1.1f}, kWhite);
        art.rect({at(561, 6), 17.2f}, {6, 1.1f}, kWhite);
        art.piece("top_end", {at(165, 32), 30}, {32, 40}, bar, !enemy);
        art.rect({at(197, 336), 30}, {336, 40}, bar);
        art.piece("top_end", {at(533, 32), 30}, {32, 40}, bar, enemy);
        art.image("top_score", {at(99, 88), 30}, {88, 40}, kWhite.faded(.25f), enemy);
        art.centered(HudArt::Regular, 22, {center + (enemy ? 138.3f : -137), 50}, std::to_string(team.score), kWhite);
        // the ones alive, from the middle of the screen outwards
        for (size_t k = 0; k < std::min(team.alive.size(), kSeats); k++) {
            const float x = 207 + 67.2f * float(k);
            if (!enemy) drawUltimate(top, at(x + .6f, 44));
            art.image(art.find("face:" + team.alive[k]), {at(x + 2.6f, 40), 29.7f}, {40, 40});
            art.image("top_life", {at(x + .6f, 44), 74}, {44, 10}, kWhite.faded(.25f));
            if (enemy) continue;  // their life is not known
            art.image("top_life", {at(x + .6f, 44), 74}, {44, 10}, kWhite.faded(.5f));
            art.part("top_life", {at(x + 2.6f, 40), 76}, {40, 6}, top.life, top.life < .5f ? kLow : kWhite.faded(.9f));
        }
        if (top.role != Role::None && team.alive.size() <= kSeats)
            art.image((top.role == Role::Attacker) != enemy ? "attackers" : "defenders", {at(533, 20), 40}, {20, 20}, bar.faded(2));
        // the drills have bigger teams than the game: how many more
        if (team.alive.size() > kSeats)
            art.centered(HudArt::Medium, 13, {at(547, 0), 50}, "+" + std::to_string(team.alive.size() - kSeats), kWhite.faded(.9f));
    }
    if (top.spike) {
        constexpr float kSpike = 65;
        art.image("spike_planted", {center - kSpike / 2, 49 - kSpike / 2}, {kSpike, kSpike});
        return;
    }
    drawClock(top.clock);
}

void GameHud::drawClock(double left) {
    const float center = art.width() / 2;
    const HudColor glass = kWhite.faded(.35f);
    art.piece("top_clock", {center - 62, 17}, {32, 64}, glass, false);
    art.rect({center - 30, 26.75f}, {60, 44.5f}, glass);
    art.piece("top_clock", {center + 30, 17}, {32, 64}, glass, true);
    char clock[16];
    const int seconds = int(std::max(left, 0.));
    std::snprintf(clock, sizeof clock, "%d:%02d", seconds / 60, seconds % 60);
    art.centered(HudArt::Regular, 28, {center + 2, 51}, clock, HudColor{0, 0, 0, .2f}, kNone, kClockSpacing);
    art.centered(HudArt::Regular, 28, {center, 49}, clock, kWhite, kNone, kClockSpacing);
}

// scoreboardHeader, scoreboardPlayerCardAllyExtended3 and the line that closes the panel, with a row for each one
void GameHud::drawBoard(const std::vector<Board>& rows) {
    if (rows.empty()) return;
    constexpr float kWidth = 776, kHead = 30, kCard = 34, kFoot = 20, kPortrait = 71, kColumns = 242;
    const float all = kCard * float(rows.size());
    const float left = art.width() / 2 - kWidth / 2, top = 534 - (kHead + all + kFoot) / 2, first = top + kHead, foot = first + all;
    const auto line = [&](float y) {
        art.rect({left, y}, {kWidth, 1}, kWhite.faded(.5f));
        art.rect({left, y}, {4, 1}, kWhite);
        art.rect({left + kWidth - 4, y}, {4, 1}, kWhite);
    };
    art.rect({left, top}, {kWidth, kHead}, kBoard);
    art.rect({left, first}, {kWidth, all}, kRow);
    art.rect({left, foot}, {kWidth, kFoot}, kBoard);
    const ImVec2 title = art.measure(HudArt::Medium, 9, tr("NAME"), kTitleSpacing);
    art.centered(HudArt::Medium, 9, {left + 77 + title.x / 2, top + kHead / 2}, tr("NAME"), kWhite, kNone, kTitleSpacing);
    for (size_t r = 0; r < rows.size(); r++) {
        const Board& board = rows[r];
        const float row = first + kCard * float(r), shown = board.alive ? 1 : .5f, middle = row + kCard / 2;
        const HudColor& team = board.me ? kAllyRow : kEnemyRow;
        const auto band = [&](float x, float width, float alpha) {
            art.rect({x, row}, {width, kCard}, team.faded(board.alive ? alpha : alpha * .35f));
        };
        band(left, kPortrait, .69f);
        band(left + kPortrait, kColumns - kPortrait, .557f);
        const HudColor mine = (board.me ? kMe : kText).faded(shown), text = kText.faded(shown);
        art.image(art.find("face:" + board.face), {left + 1, row}, {kCard, kCard - 1}, kWhite.faded(shown));
        const ImVec2 name = art.measure(HudArt::Medium, 12, board.name);
        art.centered(HudArt::Medium, 12, {left + 75 + name.x / 2, middle}, board.name, mine);
        float x = left + kColumns;
        bool dark = false;
        for (const Column& c : board.columns) {
            band(x, c.width, std::exchange(dark, !dark) ? .3f : .5f);
            if (!r) art.centered(HudArt::Medium, 9, {x + c.width / 2, top + kHead / 2}, c.title, kWhite, kNone, kTitleSpacing);
            const float each = c.width / float(std::max<size_t>(c.values.size(), 1));
            for (size_t k = 0; k < c.values.size(); k++)
                art.centered(HudArt::Medium, 11, {x + each * (float(k) + .5f), middle}, c.values[k], mine);
            if (const HudImage* gun = art.find("gun:" + c.weapon)) {
                // the weapon and, next to it, the shield
                const float s = std::min({1.f, 108.8f / gun->w, 28 / gun->h});
                const ImVec2 size{gun->w * s, gun->h * s};
                art.image(gun, {x + (c.width - 30 - size.x) / 2, middle - size.y / 2}, size, text);
                art.image("armor", {x + c.width - 25, middle - 10}, {20, 20}, text);
            }
            x += c.width;
        }
        if (r) art.rect({left, row}, {kWidth, 1}, kBoard);
    }
    line(first - 1);
    line(foot);
    for (size_t r = 0; r < rows.size(); r++) {
        if (!rows[r].me) continue;
        const float row = first + kCard * float(r);
        for (const float y : {row, row + kCard - 1}) art.rect({left, y}, {kWidth, 1}, kMe);
        for (const float side : {left, left + kWidth - 1}) art.rect({side, row}, {1, kCard}, kMe);
    }
    art.centered(HudArt::Regular, 9, {left + kWidth / 2, foot + kFoot / 2}, rows[0].place, kWhite, kNone, kTitleSpacing);
}

// The version of the client, in the corner of the screen
void GameHud::drawVersion(const std::string& version) {
    constexpr HudColor kVersion{.156f, .156f, .156f};
    if (version.empty()) return;
    const std::string text = tr("Client Version: ") + version;
    const ImVec2 size = art.measure(HudArt::Regular, 10, text);
    art.text(HudArt::Regular, 10, {art.width() - 51 - size.x, 1066 - size.y / 2}, text, kVersion);
}

// PlayerFacingPerf: the line of numbers over everything else
void GameHud::drawStats(const std::vector<std::pair<std::string, std::string>>& stats) {
    constexpr HudColor kBack{.7917f, .7917f, .7917f, .2f}, kName{.8125f, .8125f, .8125f}, kValue{.2396f, .8567f, 1};
    float x = 16;
    for (const auto& [name, value] : stats) {
        const std::string label = name + ": ";
        const ImVec2 a = art.measure(HudArt::Regular, 10, label), b = art.measure(HudArt::Bold, 10, value);
        const float width = a.x + b.x + 6;
        art.rect({x, 0}, {width, 17}, kBack);
        art.text(HudArt::Regular, 10, {x + 2, 8.5f - a.y / 2}, label, kName);
        art.text(HudArt::Bold, 10, {x + 2 + a.x, 8.5f - b.y / 2}, value, kValue);
        x += width + 10.5f;
    }
}
