// What the editor of drills shows: the marks on the floor of the map and, over them, the panels, in the look of the HUD of the game.
#include "app/drills/drill_editor.h"
#include "game/ui/language.h"
#include "app/game_hud/key_icon.h"
#include "game/settings/keys.h"
#include <algorithm>
#include <cmath>
#include <windows.h>

namespace {
    constexpr float kTurn = 6.2831853f, kView = .96f;  // kView: half of what a bot sees ahead
    // the colors of the game: enemy, ally, the player on the lists, text, the letters of a key, and the glass of the panels
    constexpr HudColor kEnemy{.8745f, .1059f, .0941f}, kAlly{.1333f, .5412f, .3961f}, kMine{.7991f, .8388f, .1845f}, kText{.8388f, .807f, .7529f};
    constexpr HudColor kOpens{1, .3916f, 0}, kWhite, kGlass{.008f, .0116f, .0168f, .8f}, kNone{0, 0, 0, 0}, kShade{0, 0, 0, .6f};

    Vec3 ahead(float yaw) { return {std::cos(yaw), std::sin(yaw), 0}; }
    ImU32 faded(ImU32 c, float k) {
        return (c & ~IM_COL32_A_MASK) | (ImU32(float(c >> IM_COL32_A_SHIFT) * std::clamp(k, 0.f, 1.f)) << IM_COL32_A_SHIFT);
    }

    // What is on the floor of the map, drawn over the image.
    struct FloorPainter {
        ImDrawList* dl;
        ImVec2 screen;
        float mv[16], dpi;

        bool at(const Vec3& p, ImVec2& s) const {
            const float w = mv[12] * p.x + mv[13] * p.y + mv[14] * p.z + mv[15];
            if (w < 10) return false;
            s = {(1 + (mv[0] * p.x + mv[1] * p.y + mv[2] * p.z + mv[3]) / w) * screen.x / 2,
                (1 - (mv[4] * p.x + mv[5] * p.y + mv[6] * p.z + mv[7]) / w) * screen.y / 2};
            return true;
        }

        void line(const Vec3& a, const Vec3& b, ImU32 color, float width) const {
            if (ImVec2 p, q; at(a, p) && at(b, q)) dl->AddLine(p, q, color, width * dpi);
        }

        // three lines on top of each other, wide and faint to thin and strong: light
        void glow(const Vec3& a, const Vec3& b, ImU32 color, float k, float width) const {
            line(a, b, faded(color, k * .12f), width * 5);
            line(a, b, faded(color, k * .25f), width * 2.6f);
            line(a, b, faded(color, k), width);
        }

        void ring(const Vec3& c, float radius, ImU32 color, float k, float width) const {
            constexpr int kSides = 40;
            for (int i = 0; i < kSides; i++) glow(c + ahead(kTurn * float(i) / kSides) * radius, c + ahead(kTurn * float(i + 1) / kSides) * radius, color, k, width);
        }

        // the light of a lamp on the floor: strong at the feet, nothing at the end
        void fan(const Vec3& c, float yaw, float half, float from, float until, ImU32 color, float k) const {
            constexpr int kSides = 14;
            const ImVec2 white = ImGui::GetFontTexUvWhitePixel();
            const ImU32 strong = faded(color, k * .38f), none = faded(color, 0);
            for (int i = 0; i < kSides; i++) {
                const Vec3 a = ahead(yaw - half + 2 * half * float(i) / kSides), b = ahead(yaw - half + 2 * half * float(i + 1) / kSides);
                ImVec2 p[4];
                if (!at(c + a * from, p[0]) || !at(c + b * from, p[1]) || !at(c + b * until, p[2]) || !at(c + a * until, p[3])) continue;
                dl->PrimReserve(6, 4);
                const ImDrawIdx first = ImDrawIdx(dl->_VtxCurrentIdx);
                for (int q : {0, 1, 2, 0, 2, 3}) dl->PrimWriteIdx(ImDrawIdx(first + q));
                for (int q = 0; q < 4; q++) dl->PrimWriteVtx(p[q], white, q < 2 ? strong : none);
            }
        }

        void arrow(const Vec3& c, float yaw, float from, float until, ImU32 color, float k, float width) const {
            const Vec3 tip = c + ahead(yaw) * until;
            glow(c + ahead(yaw) * from, tip, color, k, width);
            for (float s : {-1.f, 1.f}) glow(tip, tip + ahead(yaw + s * 2.55f) * 26, color, k, width);
        }

        void dashes(const Vec3& a, const Vec3& b, ImU32 color, float k, float width, float moves) const {
            const float all = std::sqrt(dot(b - a, b - a)), each = 34;
            for (float d = std::fmod(moves, each) - each; d < all; d += each) {
                const float p = std::max(0.f, d), q = std::min(all, d + each * .55f);
                if (q > p) glow(a + (b - a) * (p / all), a + (b - a) * (q / all), color, k, width);
            }
        }
    };

    std::string counted(size_t n, const std::string& what) { return std::to_string(n) + " " + what; }
    std::string shortened(const HudArt& art, HudArt::Face face, float points, std::string text, float width) {
        if (art.measure(face, points, text).x <= width) return text;
        while (!text.empty() && art.measure(face, points, text + "...").x > width) {
            while (!text.empty() && (text.back() & 0xC0) == 0x80) text.pop_back();  // whole letters
            if (!text.empty()) text.pop_back();
        }
        return text + "...";
    }
    // text beside an icon: from its left or up to its right, at the height of the digits
    void beside(HudArt& art, HudArt::Face face, float points, ImVec2 at, const std::string& text, const HudColor& color, bool toLeft = false) {
        const float half = art.measure(face, points, text).x / 2;
        art.centered(face, points, {at.x + (toLeft ? -half : half), at.y}, text, color);
    }
}

void DrillEditor::draw(GameHud& hud, const Camera& view, float aspect, const Keys& keys) const {
    drawMarks(hud.art, view, aspect);
    const float x = hud.art.width() / 2;
    hud.art.diamond({x, 540}, 4.5f, kShade, true);
    hud.art.diamond({x, 540}, 3, kWhite, true);
    if (const float k = std::clamp((2.4f - sinceRefused_) / .4f, 0.f, 1.f); k > 0)
        hud.art.centered(HudArt::Title, 26, {x, 600}, refused_, kWhite.faded(k), kEnemy.faded(k));
    drawTitle(hud);
    drawCard(hud);
    drawKeys(hud, keys);
}

void DrillEditor::drawMarks(HudArt& art, const Camera& view, float aspect) const {
    const ImVec2 screen = ImGui::GetIO().DisplaySize;
    const float unit = screen.y / 1080, time = float(ImGui::GetTime());
    FloorPainter p{ImGui::GetBackgroundDrawList(), screen, {}, unit};
    cameraMatrix(view, aspect, p.mv);
    const Vec3 lift{0, 0, 3};
    const auto label = [&](const Vec3& at, const std::string& text, const HudColor& color, float radius) {
        ImVec2 s;
        if (!p.at(at, s)) return;
        s = {s.x / unit, s.y / unit};
        art.diamond(s, radius, kGlass.faded(color.a), true);
        art.diamond(s, radius, color, false);
        art.centered(HudArt::Bold, radius * .62f, s, text, color);
    };
    const auto shown = [&](size_t i) { return i < shown_.size() ? shown_[i] : 1.f; };
    for (size_t i = 0; i < plan.spots.size(); i++) {
        const DrillSpot& s = plan.spots[i];
        const bool chosen = int(i) == selected_, pointed = int(i) == aim_.spot && drag_ == Drag::None;
        const float k = chosen ? std::max(.75f, shown(i)) : shown(i) * (pointed ? 1 : .8f), width = chosen ? 2.6f : 1.6f;
        const HudColor tone = chosen ? kMine : pointed ? kText : kEnemy;
        const ImU32 color = tone.packed(), opens = kOpens.packed();
        const Vec3 looks = s.looksFrom() + lift;
        p.fan(looks, s.yaw, kView, kRing, chosen ? 420.f : 260.f, color, k);
        p.arrow(looks, s.yaw, kRing, kRing + (chosen ? 110.f : 70.f), color, k, width);
        p.ring(s.pos + lift, kRing, color, k, width);
        if (s.opens) {
            p.dashes(s.pos + lift, looks, opens, k, width, rehearsal.playing || chosen ? time * 60 : 0);
            p.ring(looks, kRing * .62f, opens, k, width);
        }
        for (size_t q = 0; q < s.path.size(); q++) {
            const Vec3 a = (q ? s.path[q - 1] : s.pos) + lift, b = s.path[q] + lift;
            const bool blocked = i < paths_.size() && paths_[i].blocked && *paths_[i].blocked <= q;
            p.dashes(a, b, (blocked ? kEnemy : kOpens).packed(), k, width, !blocked && (rehearsal.playing || chosen) ? time * 60 : 0);
            p.ring(b, kRing * (q + 1 == s.path.size() ? .8f : .35f), opens, k, width);
            if (!blocked || *paths_[i].blocked != q || k < .5f) continue;
            if (ImVec2 at; p.at((a + b) * .5f + Vec3{0, 0, 60}, at))
                art.centered(HudArt::Title, 20, {at.x / unit, at.y / unit}, tr("NO WAY THROUGH"), kWhite.faded(k), kEnemy.faded(k));
        }
        // of the one chosen, where it aims on the way
        if (chosen && !s.path.empty() && i < rehearsal.watched.size()) {
            const Watched& w = rehearsal.watched[i];
            float walked = 0;
            for (size_t q = 0; q < s.path.size(); q++) {
                const Vec3 &a = q ? s.path[q - 1] : s.pos, &b = s.path[q];
                const float leg = std::hypot(b.x - a.x, b.y - a.y);
                for (float d = 90; d < leg - 40; d += 180) {
                    const Vec3 at = a + (b - a) * (d / leg);
                    p.arrow(at + lift, walked + d >= w.from ? std::atan2(w.at.y - at.y, w.at.x - at.x) : std::atan2(b.y - a.y, b.x - a.x), 14, 70, color, k * .7f, 1.4f);
                }
                walked += leg;
            }
        }
        const float away = std::sqrt(dot(s.pos - eye, s.pos - eye));
        if (chosen || pointed || (away < 3000 && shown(i) > .6f))
            label(s.pos + Vec3{0, 0, s.crouched ? 185.f : 225.f}, std::to_string(i + 1), tone.faded(k), chosen ? 24.f : 18.f);
    }
    {
        const float k = shown(plan.spots.size());
        const Vec3 at = plan.start + lift;
        const ImU32 color = kAlly.packed();
        p.fan(at, plan.yaw, .5f, kRing, 320, color, k);
        p.arrow(at, plan.yaw, kRing, kRing + 90, color, k, 2.2f);
        p.ring(at, kRing, color, k, 2.2f);
        p.ring(at, kRing * .55f, color, k, 1.4f);
        if (ImVec2 s; p.at(at + Vec3{0, 0, 120}, s))
            art.centered(HudArt::Title, 24, {s.x / unit, s.y / unit}, tr("START"), kWhite.faded(k), kAlly.faded(k));
    }
    if (sites)
        for (const BombSite& s : *sites) {
            const Vec3 middle = (s.from + s.to) * .5f;
            if (std::hypot(middle.x - eye.x, middle.y - eye.y) > 4000) continue;
            const float z = s.from.z + 3;
            const Vec3 c[4] = {{s.from.x, s.from.y, z}, {s.to.x, s.from.y, z}, {s.to.x, s.to.y, z}, {s.from.x, s.to.y, z}};
            for (int k = 0; k < 4; k++) p.dashes(c[k], c[(k + 1) % 4], kMine.packed(), .45f, 1.6f, 0);
            if (ImVec2 at; p.at({middle.x, middle.y, z}, at))
                art.centered(HudArt::Title, 26, {at.x / unit, at.y / unit}, tr("SITE ") + s.name, kMine.faded(.6f));
        }
    if (plan.spike) {
        const bool allowed = !sites || onSite(plan.spike->pos);
        // from where it can be defused
        const Vec3 at = plan.spike->pos + lift;
        p.ring(at, Spike::kReach, (allowed ? kMine : kEnemy).packed(), .8f, 1.6f);
        if (ImVec2 s; p.at(at + Vec3{0, 0, 90}, s)) art.centered(HudArt::Title, 24, {s.x / unit, s.y / unit}, allowed ? tr("SPIKE") : tr("SPIKE, OUT OF THE BOMB SITE"), kWhite,
            (allowed ? kMine : kEnemy).faded(.6f));
    }
    // where a click would put one
    if (drag_ == Drag::None && aim_.found && aim_.spot < 0)
        p.ring(aim_.ground + lift, kRing * (1 + .04f * std::sin(time * 5)), (aim_.fits ? kWhite : kEnemy).packed(), .7f, 1.4f);
}

void DrillEditor::drawTitle(GameHud& hud) const {
    HudArt& art = hud.art;
    constexpr float kTop = 24, kHeight = 92, kTitle = 34, kSmall = 11.5f, kGap = 26;
    const float center = art.width() / 2;
    const std::string title = shortened(art, HudArt::Title, kTitle, upperCase(plan.fullTitle()), 700);
    const auto [least, most] = plan.bots();
    std::vector<std::string> facts{counted(plan.spots.size(), plan.defense ? trPlural("PATH", plan.spots.size()) : trPlural("PLACE", plan.spots.size()))};
    if (plan.defense) facts.push_back(counted(size_t(plan.atOnce), trPlural("BOT", size_t(plan.atOnce))) + tr(" AT ONCE"));
    else if (!plan.spots.empty()) facts.push_back((least == most ? "" : std::to_string(least) + tr(" TO ")) + counted(size_t(most), trPlural("BOT", size_t(most))) + tr(" EACH ROUND"));
    if (plan.spike && plan.defense) facts.push_back(counted(size_t(plan.enemies), trPlural("BOT", size_t(plan.enemies))) + tr(" EACH ROUND"));
    if (plan.spike) facts.push_back(tr("SPIKE, ") + counted(size_t(plan.spike->seconds), trPlural("SECOND", size_t(plan.spike->seconds))));
    else if (plan.defense) facts.push_back(tr("WITHOUT END"));
    else facts.push_back(plan.seconds ? counted(size_t(plan.seconds), trPlural("SECOND", size_t(plan.seconds))) : tr("NO TIME LIMIT"));
    float all = kGap * float(facts.size() - 1);
    for (const std::string& f : facts) all += art.measure(HudArt::Medium, kSmall, f, 1).x;
    const float width = std::max({420.f, art.measure(HudArt::Title, kTitle, title).x + 80, all + 60});
    hud.drawFrame({center - width / 2, kTop}, {width, kHeight}, kGlass);
    art.centered(HudArt::Title, kTitle, {center, kTop + 34}, title, kText);
    art.image("banner", {center - width / 2, kTop + 60}, {width, 24}, kWhite.faded(.08f));
    float x = center - all / 2;
    for (size_t i = 0; i < facts.size(); i++) {
        const float w = art.measure(HudArt::Medium, kSmall, facts[i], 1).x;
        art.centered(HudArt::Medium, kSmall, {x + w / 2, kTop + 72}, facts[i], kText.faded(.85f), kNone, 1);
        x += w + kGap;
        if (i + 1 < facts.size()) art.diamond({x - kGap / 2, kTop + 72}, 3, kEnemy, true);
    }
    if (failed) art.centered(HudArt::Medium, 13, {center, kTop + kHeight + 22}, tr("COULD NOT SAVE THIS DRILL"), kEnemy, kShade, 1);
}

void DrillEditor::drawCard(GameHud& hud) const {
    HudArt& art = hud.art;
    constexpr float kLeft = 40, kSides = 20, kRow = 46, kHead = 62, kGun = 96, kKeys = 58;
    struct Line {
        int key;
        const char* does;
        std::string now;
    };
    std::vector<Line> lines;
    const DrillSpot* s = selected_ >= 0 && size_t(selected_) < plan.spots.size() ? &plan.spots[size_t(selected_)] : nullptr;
    if (s && plan.defense) {
        const char* kWays[] = {tr("RUNNING"), tr("WALKING"), tr("JUMP AT THE END"), tr("RUNNING")};
        lines = {{kWheelUp, tr("Weapon"), s->gun < 0 ? tr("ANY") : upperCase(tr(gunName(BotGun(s->gun))))}, {'E', tr("Path goes on to there"), counted(s->path.size(), trPlural("STEP", s->path.size()))},
            {'E', tr("On a step, to take it out"), ""}, {'Q', tr("Comes"), kWays[int(s->way)]}, {'C', tr("At the end"), s->crouched ? tr("CROUCHED") : tr("STANDING")},
            {VK_RBUTTON, tr("Aims there, on the way too"), ""}, {VK_LBUTTON, tr("Hold on it or a step, to move"), ""}, {'X', tr("Delete"), ""}};
    } else if (s) {
        const char* kWays[] = {tr("RUNNING"), tr("WALKING"), tr("JUMPING"), tr("TO CROUCH")};
        lines = {{kWheelUp, tr("Weapon"), s->gun < 0 ? tr("ANY") : upperCase(tr(gunName(BotGun(s->gun))))}, {'C', tr("Stance"), s->crouched ? tr("CROUCHED") : tr("STANDING")},
            {VK_RBUTTON, tr("Look there"), ""}, {'E', s->opens ? tr("Comes out there, or stays") : tr("Come out there"), s->opens ? "" : tr("STAYS")}};
        if (s->opens) lines.push_back({'Q', tr("Comes out"), kWays[int(s->way)]});
        lines.push_back({VK_LBUTTON, tr("Hold to move"), ""});
        lines.push_back({'X', tr("Delete"), ""});
    } else
        lines = {{VK_LBUTTON, plan.defense ? tr("Place a bot where it comes from") : tr("Place a bot, on the floor or a box"), ""}, {VK_LBUTTON, tr("Hold and drag to turn it"), ""}, {VK_LBUTTON, tr("On a bot, to change it"), ""},
            {'P', tr("You start there, looking this way"), ""}};
    if (!s) lines.push_back({'G', plan.spike ? tr("Spike there; on it, to take it out") : tr("Plant the spike, on a bomb site"), ""});
    float wide = 372;  // more in the languages that write more
    for (const Line& l : lines)
        wide = std::max(wide, 2 * kSides + kKeys + art.measure(HudArt::Regular, 14, l.does).x + (l.now.empty() ? 0 : 16 + art.measure(HudArt::Medium, 13, l.now).x));
    const float height = kHead + (s ? kGun : 0) + kRow * float(lines.size()) + 12, top = 540 - height / 2;
    hud.drawFrame({kLeft, top}, {wide, height}, kGlass);
    float y = top + kHead / 2 + 2;
    beside(art, HudArt::Title, 30, {kLeft + kSides, y}, s ? tr("BOT ") + std::to_string(selected_ + 1) : plan.defense ? tr("DEFENSE EDITOR") : tr("DRILL EDITOR"), s ? kMine : kText);
    if (s && s->opens) beside(art, HudArt::Medium, 11, {kLeft + wide - kSides, y}, tr("COMES OUT"), kOpens, true);
    art.rect({kLeft + kSides, top + kHead - 4}, {wide - 2 * kSides, 1}, kText.faded(.25f));
    y = top + kHead;
    if (s) {
        const HudImage* gun = s->gun < 0 ? nullptr : art.find(std::string("gun:") + gunName(BotGun(s->gun)));
        if (gun) {
            const float k = std::min((wide - 2 * kSides) / gun->w, (kGun - 22) / gun->h);
            art.image(gun, {kLeft + (wide - gun->w * k) / 2, y + (kGun - gun->h * k) / 2}, {gun->w * k, gun->h * k});
        } else
            art.centered(HudArt::Title, 30, {kLeft + wide / 2, y + kGun / 2}, tr("ANY WEAPON"), kText.faded(.6f));
        y += kGun;
    }
    for (const Line& l : lines) {
        const float middle = y + kRow / 2;
        keyIcon::draw(art, l.key, {kLeft + kSides + (kKeys - 16 - keyIcon::width(art, l.key)) / 2, middle - keyIcon::kHeight / 2});
        beside(art, HudArt::Regular, 14, {kLeft + kSides + kKeys, middle}, l.does, kText);
        beside(art, HudArt::Medium, 13, {kLeft + wide - kSides, middle}, l.now, kMine, true);
        y += kRow;
    }
}

void DrillEditor::drawKeys(GameHud& hud, const Keys& keys) const {
    HudArt& art = hud.art;
    struct Item {
        std::vector<int> keys;
        const char* does;
        bool on = false;
    };
    const std::vector<Item> items{{{keys.play}, tr("PLAY")}, {{'F'}, rehearsal.playing ? tr("STOP") : tr("WATCH THEM MOVE"), rehearsal.playing}, {{'Z'}, tr("UNDO")},
        {{keys.up, keys.down}, tr("UP / DOWN")}, {{keys.fast}, tr("FASTER")}, {{VK_ESCAPE}, plan.spike ? tr("NAME, BOTS AND SPIKE") : tr("NAME, BOTS AND TIME")}};
    constexpr float kHeight = 60, kBottom = 1056, kGap = 34, kNear = 6, kText2 = 12, kSides = 28;
    float all = kGap * float(items.size() - 1);
    const auto width = [&](const Item& i) {
        float w = art.measure(HudArt::Medium, kText2, i.does, 1).x + 4;
        for (int k : i.keys) w += keyIcon::width(art, k) + kNear;
        return w;
    };
    for (const Item& i : items) all += width(i);
    float x = art.width() / 2 - all / 2;
    const float middle = kBottom - kHeight / 2;
    hud.drawFrame({x - kSides, kBottom - kHeight}, {all + 2 * kSides, kHeight}, kGlass);
    for (const Item& i : items) {
        const float end = x + width(i);
        for (int k : i.keys) {
            keyIcon::draw(art, k, {x, middle - keyIcon::kHeight / 2});
            x += keyIcon::width(art, k) + kNear;
        }
        const float w = art.measure(HudArt::Medium, kText2, i.does, 1).x;
        art.centered(HudArt::Medium, kText2, {x + 4 + w / 2, middle}, i.does, i.on ? kMine : kText, kNone, 1);
        x = end + kGap;
    }
}
