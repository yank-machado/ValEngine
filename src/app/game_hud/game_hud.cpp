#include "app/game_hud/game_hud.h"
#include "app/game_hud/key_icon.h"
#include <algorithm>
#include <cmath>
#include <utility>

namespace {
    constexpr HudColor kAlly{.1333f, .5412f, .3961f}, kEnemy{.8745f, .1059f, .0941f}, kMine{.7991f, .8388f, .1845f};
    constexpr HudColor kBlood{.5765f, .0431f, 0, .5f};
    constexpr HudColor kLowBack{.8796f, .1046f, .0931f, .498f}, kShade{0, 0, 0, .5f}, kNone{0, 0, 0, 0};
    constexpr HudColor kNumberEdge{1, 1, 1, .15f}, kNameEdge{0, 0, 0, .1f};
    constexpr HudColor kFill{.0024f, .191f, .15f, .67f}, kStroke{.016f, 1, .5583f, 1};
    constexpr HudColor kRefill{.1333f, .5412f, .3961f};
    constexpr float kPi = 3.14159265f, kBottom = 1055;  // where the panel of the life and the ammo ends
    constexpr float kNumberSpacing = -2.5f;
    constexpr float kRowHeight = 34, kRowStep = 39, kRowLife = 5, kRowLeaves = .495f;
    constexpr float kDangerStays = 1;  // seconds after the last shot; ours: in the game the mark comes from the server

    float mix(float a, float b, float t) { return a + (b - a) * std::clamp(t, 0.f, 1.f); }

    // Time and value, in straight lines.
    float along(std::initializer_list<ImVec2> keys, float t) {
        const ImVec2* before = keys.begin();
        if (t <= before->x) return before->y;
        for (const ImVec2& k : keys) {
            if (t < k.x) return mix(before->y, k.y, (t - before->x) / std::max(k.x - before->x, 1e-5f));
            before = &k;
        }
        return before->y;
    }

    // The number loses its green and blue and gets them back, twice a second.
    HudColor blinking(float t) {
        const float v = along({{0, 1}, {.25f, .4f}, {.5f, 1}}, std::fmod(t, .5f));
        return {1, v, v, 1};
    }

    // The tenth kill and all after it are the same.
    const char* roman(int n) {
        constexpr const char* kNumbers[]{"", "I", "II", "III", "IV", "V", "VI", "VII", "VIII", "IX", "X"};
        return kNumbers[std::clamp(n, 0, 10)];
    }

    // From -pi to pi, positive to the right of who looks ahead.
    float angleTo(const Vec3& from, const Vec3& eye, float yaw) {
        return std::remainder(std::atan2(from.y - eye.y, from.x - eye.x) - yaw, 2 * kPi);
    }

    // The icon of a weapon inside a box, never larger than it is.
    ImVec2 fitted(const HudImage* g, float w, float h) {
        if (!g) return {};
        const float s = std::min({1.f, w / g->w, h / g->h});
        return {g->w * s, g->h * s};
    }
}

void GameHud::begin(ImVec2 screen, double now) {
    art.begin(screen);
    now_ = now;
    std::erase_if(rows_, [&](const Row& r) { return now - r.at > kRowLife + kRowLeaves; });
    std::erase_if(hits_, [&](const Mark& m) { return now - m.at > .75; });
    std::erase_if(dangers_, [&](const Mark& m) { return now - m.last > kDangerStays + .25f; });
}

void GameHud::clear() {
    rows_.clear();
    hits_.clear();
    dangers_.clear();
}

void GameHud::killed(const Kill& kill, double now) { rows_.push_back({kill, now}); }

void GameHud::hurt(const Vec3& from, double now) { hits_.push_back({0, from, now, now}); }

void GameHud::danger(int who, const Vec3& from, double now) {
    for (Mark& m : dangers_)
        if (m.who == who) {
            // already on the screen: it follows who shoots, without appearing again
            m.from = from;
            m.last = now;
            return;
        }
    dangers_.push_back({who, from, now, now});
}

// HealthHUDElement_CharacterHUD and ArmorHUDElement_CharacterHUD_Standard
void GameHud::drawLife(float health, float armor, float fullArmor) {
    const float center = art.width() / 2, right = center - 255;
    art.image("outline", {center - 422, kBottom - 56}, {206, 56});
    const int state = health >= 75 ? 0 : health >= kWeak ? 1 : 2;
    if (state != lifeState_) lifeSince_ = now_;
    lifeState_ = state;
    const float t = float(now_ - lifeSince_);
    HudColor number;
    if (state == 2) {
        art.image("low", {right - 192, kBottom - 91}, {245, 91}, kShade);
        art.image("low", {right - 192, kBottom - 91}, {245, 91}, kLowBack.faded(along({{0, 1}, {.25f, .5f}}, t)));
        art.image("backing", {right - 171, kBottom - 53}, {171, 53}, {.013f, .0168f, .0212f});
        number = blinking(t);
    } else if (state == 1 && t < .5f) number = blinking(t);
    const std::string text = std::to_string(int(std::ceil(std::max(health, 0.f))));
    const ImVec2 size = art.measure(HudArt::Medium, 36, text, kNumberSpacing);
    const float box = right - 54;  // right edge of the 70 units of the number
    art.text(HudArt::Medium, 36, {box - 37.5f - size.x / 2, kBottom - 1.5f - size.y}, text, number, kNumberEdge, .5f, kNumberSpacing);

    const ImVec2 shield{box - 95, kBottom - 28};  // center
    const float full = fullArmor > 0 ? armor / fullArmor : 0, alpha = armor > 0 ? 1 : .4f;
    art.shield({shield.x - 19, shield.y - 19}, {38, 38}, std::max(full, .1f), kFill, kStroke, alpha);
    if (armor <= 0) return;  // only the outline of the shield
    const std::string points = std::to_string(int(std::ceil(armor)));
    art.centered(HudArt::Medium, 13, {shield.x - .3f, shield.y - .5f}, points, HudColor{}, kNameEdge);
}

// AmmoHUDElement_CharacterHUD
void GameHud::drawAmmo(const std::string& weapon, int bullets, int magazine, int reserve, bool reloading) {
    const float center = art.width() / 2, line = kBottom - 53;
    art.image("outline", {center + 216, kBottom - 56}, {206, 56}, {}, true);
    if (weapon != std::exchange(lastWeapon_, weapon)) {
        // another magazine, not a refill
        lastBullets_ = -1;
        refilledAt_ = -9;
    }
    if (lastBullets_ >= 0 && bullets > lastBullets_ && !reloading && now_ - refilledAt_ > .5) refilledAt_ = now_;
    lastBullets_ = reloading ? -1 : bullets;
    const bool low = magazine > 0 && float(bullets) / float(magazine) <= .35f;
    if (!low) ammoLowSince_ = -1;
    else if (ammoLowSince_ < 0) ammoLowSince_ = now_;
    HudColor number, rest;
    if (low) {
        const float t = float(now_ - ammoLowSince_), in = along({{0, 0}, {.25f, 1}}, t);
        art.image("low", {center + 204, kBottom - 91}, {245, 91}, kShade.faded(in), true);
        art.image("low", {center + 204, kBottom - 91}, {245, 91}, kLowBack.faded(in), true);
        number = blinking(t);
        rest = {1, .35f, .35f, 1};
    }
    const float t = float(now_ - refilledAt_);
    float large = 1, minor = 1;
    if (t < .5f) {
        const float k = along({{0, 0}, {.075f, 1}, {.5f, 0}}, t);
        number = rest = {mix(1, kRefill.r, k), mix(1, kRefill.g, k), mix(1, kRefill.b, k), 1};
        large = along({{0, 1}, {.075f, 2}, {.159f, 1}}, t);
        minor = along({{0, 1}, {.075f, 1.4f}, {.159f, 1}}, t);
    }
    const auto grown = [&](HudArt::Face face, float points, float scale, ImVec2 at, const std::string& text, const HudColor& color, float spacing = 0) {
        const ImVec2 a = art.measure(face, points, text, spacing), b = art.measure(face, points * scale, text, spacing * scale);
        art.text(face, points * scale, {at.x - (b.x - a.x) / 2, at.y - (b.y - a.y) / 2}, text, color, kNumberEdge, .5f, spacing * scale);
    };
    const float loadedEnd = center + 369;
    const std::string loaded = std::to_string(bullets), kept = std::to_string(reserve);
    grown(HudArt::Medium, 36, large, {loadedEnd - art.measure(HudArt::Medium, 36, loaded, kNumberSpacing).x, line + 5}, loaded, number, kNumberSpacing);
    if (reserve < 0) return;
    art.image("ammo", {loadedEnd, line + 11}, {24, 24}, rest);
    constexpr float kKeptSpacing = -1;
    const ImVec2 size = art.measure(HudArt::Regular, 16, kept, kKeptSpacing);
    grown(HudArt::Regular, 16, minor, {loadedEnd + 25, line + (51 - size.y) / 2}, kept, rest, kKeptSpacing);
}

// WBP_WeaponWheel_PC: comes up on every change of what is in hand or in the inventory, and fades
void GameHud::drawInventory(const std::array<Item, 3>& items, int inHand) {
    bool changed = inHand != handShown_;
    for (size_t k = 0; k < items.size(); k++) changed |= items[k].weapon != shown_[k].weapon || items[k].skin != shown_[k].skin;
    if (changed) {
        inventorySince_ = now_;
        handShown_ = inHand;
        shown_ = items;
    }
    const float t = float(now_ - inventorySince_), alpha = along({{0, 1}, {3.135f, 1}, {4.092f, 0}}, t);
    if (alpha <= 0) return;
    float y = 910 - 3 * 84;
    for (int k = 2; k >= 0; k--, y += 84) {
        // from top to bottom: knife, secondary and primary
        const Item& item = items[size_t(k)];
        if (item.weapon.empty()) continue;
        const bool held = k == inHand;
        const float right = art.width() + (held ? along({{0, 0}, {.05f, -5}, {.1f, 0}}, t) : 0), middle = y + 42;
        const HudColor tint{1, 1, 1, (held ? 1 : .298f) * alpha};
        art.image("ornament", {right - 65, y + 2}, {28, 80}, HudColor{1, 1, 1, alpha});
        art.diamond({right - 57.25f, middle}, 4, HudColor{1, 1, 1, (held ? .85f : .6f) * alpha}, held);
        const ImVec2 key = art.measure(HudArt::Regular, 10, item.key);
        art.text(HudArt::Regular, 10, {right - 35, middle - key.y / 2}, item.key, tint);

        const HudImage* icon = art.find("gun:" + item.weapon);
        const ImVec2 size = fitted(icon, 185, 40), title = art.measure(HudArt::Regular, 10, item.title),
            skin = art.measure(HudArt::Light, 8, item.skin);
        const float edge = right - 80, top = middle - (size.y + 2 + title.y + skin.y) / 2;
        art.image(icon, {edge - size.x, top}, size, tint);
        if (!held) continue;
        const HudColor name{1, 1, 1, .75f * alpha};
        art.text(HudArt::Regular, 10, {edge - title.x, top + size.y + 2}, item.title, name);
        art.text(HudArt::Light, 8, {edge - skin.x, top + size.y + 2 + title.y}, item.skin, name);
    }
}

float GameHud::fighterWidth(const Row& r, bool left) const {
    const Fighter& f = left ? r.killer : r.victim;
    float w = 68 + std::min(art.measure(HudArt::Medium, 12, f.name).x, 160.f) + 5;
    if (!left) return w;
    if (const HudImage* gun = art.find("kill:" + r.weapon)) w += std::min(gun->w * 24 / gun->h, 130.f) + 10;
    return w + (r.wall ? 34 : 0) + (r.head ? 34 : 0);
}

// KillFeed_Participant: the killer from the left to the right, with the weapon; the victim the other way around, alone
float GameHud::drawFighter(const Row& r, bool left, float edge, float y, float alpha) {
    const Fighter& f = left ? r.killer : r.victim;
    const float width = fighterWidth(r, left);
    const HudColor team = f.me ? kAlly : kEnemy;
    const auto at = [&](float x, float w) { return left ? edge + x : edge - x - w; };
    art.gradient({at(0, width), y}, {width, kRowHeight}, team.faded(alpha), !left);
    art.portrait(art.find("agent:" + f.face), {at(0, 68), y}, {68, kRowHeight}, f.me ? kMine : team, alpha, !left);
    std::string name = f.name;
    while (name.size() > 1 && art.measure(HudArt::Medium, 12, name).x > 160) name.pop_back();
    const ImVec2 size = art.measure(HudArt::Medium, 12, name);
    art.text(HudArt::Medium, 12, {at(68, size.x), y + (kRowHeight - size.y) / 2}, name, HudColor{1, 1, 1, alpha}, kNameEdge.faded(alpha));
    if (left) {
        const HudColor white{1, 1, 1, alpha};
        float x = 68 + size.x + 5;
        if (const HudImage* gun = art.find("kill:" + r.weapon)) {
            const float w = std::min(gun->w * 24 / gun->h, 130.f), h = w * gun->h / gun->w;
            art.image(gun, {edge + x + 5, y + (kRowHeight - h) / 2}, {w, h}, white, true);
            x += w + 10;
        }
        if (r.wall) art.image("feed_wall", {edge + x + 5, y + 5}, {24, 24}, white);
        if (r.wall) x += 34;
        if (r.head) art.image("feed_head", {edge + x + 5, y + 5}, {24, 24}, white, true);
    }
    if (f.me) {
        const HudColor mine = kMine.faded(alpha);
        art.image("feed_line", {at(0, width), y}, {width, 2}, mine, !left);
        art.image("feed_line", {at(0, width), y + kRowHeight - 2}, {width, 2}, mine, !left);
        art.rect({at(0, 2), y}, {2, kRowHeight}, mine);
        art.image("feed_me", {at(-23, 24), y + 5}, {24, 24}, mine, !left);
    }
    return width;
}

// KillCalloutHUDElement and KillFeedRow
void GameHud::drawKills() {
    float y = 96;
    const float right = art.width() - 20;
    for (const Row& r : rows_) {
        const float t = float(now_ - r.at), out = t - kRowLife;
        const float alpha = along({{0, 1}, {.098f, 0}}, out), rise = along({{0, 0}, {.098f, -10}}, out), top = y + rise;
        y += kRowStep;
        if (alpha <= 0) continue;
        const HudColor killer = r.killer.me ? kAlly : kEnemy, victim = r.victim.me ? kAlly : kEnemy;
        const float victimWidth = fighterWidth(r, false), arrow = right - victimWidth - 8, start = arrow - fighterWidth(r, true);
        if (r.inRound >= 3) {
            // lights up whole and settles into a flame
            const float strength = 3 + 9 * std::max(0.f, 1 - t / .35f);
            art.flames({start - 48, top + 3}, {64, 42}, killer, float(std::fmod(now_, 600)), strength, alpha, true);
            const std::string number = roman(r.inRound);
            const ImVec2 size = art.measure(HudArt::Regular, 10, number);
            art.text(HudArt::Regular, 10, {start - 5.5f - size.x, top + 26 - size.y / 2}, number, HudColor{1, 1, 1, alpha});
        }
        drawFighter(r, true, start, top, alpha);
        art.rect({arrow, top}, {8, kRowHeight}, victim.faded(alpha));
        art.image("feed_point", {arrow, top}, {8, kRowHeight}, killer.faded(alpha));
        drawFighter(r, false, right, top, alpha);
        // arrives as a full bar of the color of the killer
        if (const float flash = along({{0, 1}, {.05f, 1}, {.077f, 0}}, t); flash > 0)
            art.rect({right - 375, top}, {375, kRowHeight}, killer.faded(flash));
    }
}

// The edges of FirstPersonHUD and DirectionalIndicator: from where the damage came
void GameHud::drawDamage(const Vec3& eye, float yaw) {
    float side[3]{};  // left, right and behind: the last hit of each one
    for (const Mark& m : hits_) {
        const float t = float(now_ - m.at), angle = angleTo(m.from, eye, yaw), degrees = angle * 180 / kPi;
        const bool back = std::abs(degrees) >= 135;
        if (std::abs(degrees) >= 45)
            side[back ? 2 : degrees > 0] = back ? along({{0, 0}, {.01f, 1}, {.5f, 1}, {.75f, 0}}, t)
                : along({{0, 0}, {.01f, 1}, {.5f, .9f}, {.75f, 0}}, t);
    }
    const HudImage* edge = art.find("hit_side");
    art.image(edge, {0, 0}, {154, 1080}, kBlood.faded(side[0]));
    art.image(edge, {art.width() - 154, 0}, {154, 1080}, kBlood.faded(side[1]), true, true);
    art.image("hit_bottom", {art.width() / 2 - 876.5f, 1080 - 200.94f}, {1753, 199}, kBlood.faded(side[2]));
    for (const Mark& m : hits_) art.around("damage", 300, {190, 48}, angleTo(m.from, eye, yaw), {1, .0423f, .0423f, 1});
}

// The four edges the game keeps for all of the screen at once (FullBlur). When they show is ours: the game only warns next to the life.
void GameHud::drawWeak(bool weak) {
    constexpr float kFades = .3f, kStrength = .55f;
    const float d = std::clamp(float(now_ - std::exchange(weakAt_, now_)), 0.f, .1f) / kFades;
    weak_ = std::clamp(weak_ + (weak ? d : -d), 0.f, 1.f);
    if (weak_ <= 0) return;
    const HudColor tint = kBlood.faded(kStrength * weak_);
    const HudImage *side = art.find("hit_side"), *end = art.find("hit_bottom");
    art.image(side, {0, 0}, {154, 1080}, tint);
    art.image(side, {art.width() - 154, 0}, {154, 1080}, tint, true, true);
    art.image(end, {art.width() / 2 - 876.5f, 1080 - 200.94f}, {1753, 199}, tint);
    art.image(end, {art.width() / 2 - 876.5f, 0}, {1753, 284}, tint, true, true);
}

// DirectionalIndicatorThreat: an enemy out of sight, smaller the farther it is
void GameHud::drawDanger(const Vec3& eye, float yaw, float fov) {
    for (const Mark& m : dangers_) {
        const float t = float(now_ - m.at), angle = angleTo(m.from, eye, yaw);
        if (std::abs(angle) * 180 / kPi < fov / 2) continue;
        const Vec3 d{m.from.x - eye.x, m.from.y - eye.y, m.from.z - eye.z};
        const float away = std::sqrt(d.x * d.x + d.y * d.y + d.z * d.z);
        const float scale = along({{500, 1}, {5000, .3f}}, away) * along({{0, 1.2f}, {.5f, 1}}, t);
        const float alpha = along({{3, 1}, {3.5f, .5f}}, t)
            * along({{kDangerStays, 1}, {kDangerStays + .25f, 0}}, float(now_ - m.last));
        art.around("threat", 270, {330 * scale, 65 * scale}, angle, {1, 1, 1, .75f * alpha});
    }
}
