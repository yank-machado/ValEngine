// The buy menu, with the sizes, the places and the colors of the one of the game (WBP_Panel_PreRoundShop, WBP_Panel_ShopItems and
// WBP_WeaponStatsPanel): a column for each kind of weapon and, on the right, the numbers of the one under the mouse. It only changes the
// weapon: the skins are in the Collection.
#include "app/app.h"
#include "game/ui/language.h"
#include <algorithm>
#include <cctype>
#include <cstdio>
#include <functional>

namespace {
    constexpr float kTopY = 176, kBottomY = 850, kDetails = 380, kLoadout = 354;

    template <class... A> std::string line(const char* how, A... a) {
        char b[128];
        std::snprintf(b, sizeof b, how, a...);
        return b;
    }

    std::string priceOf(const WeaponInfo& w) { return w.price >= 1000 ? line("\xC2\xA4%d,%03d", w.price / 1000, w.price % 1000) : w.price ? line("\xC2\xA4%d", w.price) : tr("FREE"); }

    std::string kindOf(const WeaponInfo& w) {
        const std::string c = upperCase(tr(w.category));
        return inEnglish() && c.ends_with('S') ? c.substr(0, c.size() - 1) : c;
    }

    float spreadOf(const Stability& s) { return s.exists ? curveValue(s.error, 0) : 0; }
    constexpr float kRun = 6.75f;  // meters per second, with the knife
}

void App::buy(const std::string& name) {
    if (request.reading) return;
    const std::string color = skinInUse[name];
    const Skin* skin = findSkin(name, color);
    const bool already = isCurrent(weaponFile(name));
    weapon.refill(name);
    born.erase(name);
    use(name, skin && isCurrent(skinFile(dataFolder, *skin), "TRAt") ? color : "");
    if (already) ui.shopOpen = false;
    else bought = name;
}

void App::drawShop() {
    // it had to be read from the game: closes when it is in the hand
    if (!bought.empty() && !request.reading) {
        if (wantedWeapon == bought) ui.shopOpen = false;
        bought.clear();
        if (!ui.shopOpen) return;
    }
    HudArt& art = kit.art;
    kit.begin("buy", 0);
    art.blur({0, 0}, {kit.width(), 1080}, 6);
    art.rect({0, 0}, {kit.width(), 1080}, {0, 0, 0, .75f});
    kit.body("buy", true);
    const HudImage* corner = art.find("shop_frame");
    for (int k = 0; k < 4; k++) {
        const bool right = k & 1, low = k & 2;
        art.image(corner, {right ? kit.width() - 420 : 0.f, low ? 1001.f : 0.f}, {420, 79}, HudColor{1, 1, 1, .5f}, right, low);
    }

    struct Column {
        float wide, after;
        std::vector<const char*> kinds;
    };
    static const std::vector<Column> kColumns{{150, 30, {"Sidearms"}}, {227, 5, {"SMGs", "Shotguns"}}, {257, 5, {"Rifles"}}, {231, 50, {"Sniper Rifles", "Machine Guns"}}};
    constexpr float kHeader = 26, kGap = 5, kBetween = 10, kAfterLoadout = 40;
    float all = kDetails;
    for (const Column& c : kColumns) all += c.wide + c.after;
    const bool hasLoadout = kit.width() > all + kLoadout + kAfterLoadout + 40;
    if (hasLoadout) all += kLoadout + kAfterLoadout;
    float x = kit.center() - all / 2;
    if (hasLoadout) {
        loadoutCard({x, kTopY + kHeader});
        x += kLoadout + kAfterLoadout;
    }
    std::string viewed = wantedWeapon;
    for (const Column& c : kColumns) {
        std::vector<const WeaponInfo*> tiles;
        for (const char* kind : c.kinds)
            for (const WeaponInfo* w : weaponsOf(kind)) tiles.push_back(w);
        const float kinds = float(c.kinds.size()), gaps = kGap * (float(tiles.size()) - kinds) + kBetween * (kinds - 1);
        const float tall = (kBottomY - kTopY - kHeader * kinds - gaps) / float(tiles.size());
        float y = kTopY;
        const char* kind = "";
        for (const WeaponInfo* w : tiles) {
            if (std::string(kind) != w->category) {
                if (*kind) y += kBetween - kGap;
                kind = w->category;
                kit.middle(HudArt::Medium, 10, {x + c.wide / 2, y + 9}, upperCase(tr(kind)), MenuKit::cream());
                y += kHeader;
            }
            bool over = false;
            if (shopTile(*w, {x, y}, {c.wide, tall}, over)) buy(w->name);
            if (over) viewed = w->name;
            y += tall + kGap;
        }
        x += c.wide + c.after;
    }
    shopStats(viewed, {x, kTopY + kHeader});
    if (request.reading) kit.middle(HudArt::Medium, 12, {kit.center(), 910}, tr("Reading ") + tr(request.weapon) + tr(" from your VALORANT..."), MenuKit::cream());
    const auto& keys = settings.keys.t[ActShop];
    kit.middle(HudArt::Medium, 10, {kit.center(), 1010}, tr(keyName(keys[0] ? keys[0] : keys[1])) + tr(" OR ESC TO CLOSE"), MenuKit::cream(.6f), 1);
    kit.end();
}

// One weapon: the price over the name, in the corner; the ones the player has are green. True when it was chosen.
bool App::shopTile(const WeaponInfo& w, ImVec2 at, ImVec2 size, bool& over) {
    HudArt& art = kit.art;
    const bool chosen = kit.zone(w.name, at, size, &over, HudArt::ShopHover, HudArt::ShopBuy);
    const bool mine = loadout[0] == w.name || loadout[1] == w.name || wantedWeapon == w.name;
    const float lit = kit.warm(), held = kit.held(), right = at.x + size.x;
    const HudColor top = mine ? MenuKit::green(.26f + .1f * lit) : HudColor{1, 1, 1, .05f + .06f * lit};
    const HudColor low = mine ? MenuKit::green(.62f + .1f * lit) : HudColor{1, 1, 1, .1f + .12f * lit};
    kit.skewed(at.x, right, at.y, at.y + size.y, 0, {top, top, low, low});
    if (held > .01f) art.rect(at, size, HudColor{1, 1, 1, .15f * held});
    kit.border(at, size, mine ? MenuKit::green() : MenuKit::cream(.2f + .7f * lit));
    if (mine || lit > .5f) kit.border({at.x + 1, at.y + 1}, {size.x - 2, size.y - 2}, mine ? MenuKit::green(.9f) : MenuKit::cream(.9f * lit));
    if (const HudImage* gun = art.find("gun:" + std::string(w.name))) {
        const float k = std::min(size.x * .7f / gun->w, size.y * .5f / gun->h) * (1 + .15f * lit - .06f * held), wide = gun->w * k, tall = gun->h * k;
        art.image(gun, {at.x + (size.x - wide) / 2, at.y + size.y * .4f - tall / 2}, {wide, tall}, HudColor{1, 1, 1, .85f + .15f * lit}, true);
    }
    const std::string name = upperCase(tr(w.name)), price = mine ? tr("OWNED") : priceOf(w);
    art.text(HudArt::Medium, 11, {right - 12 - art.measure(HudArt::Medium, 11, name).x, at.y + size.y - 24}, name, HudColor{1, 1, 1, .75f});
    art.text(HudArt::Bold, 11, {right - 12 - art.measure(HudArt::Bold, 11, price).x, at.y + size.y - 41}, price, HudColor{1, 1, 1, 1});
    return chosen;
}

// Who the player is and what is in the hands, as the game shows each one of the team.
void App::loadoutCard(ImVec2 at) {
    HudArt& art = kit.art;
    constexpr float kTall = 84;
    art.rect(at, {kLoadout, kTall}, HudColor{1, 1, 1, .1f});
    kit.skewed(at.x, at.x + kLoadout, at.y, at.y + kTall, 0, {HudColor{1, 1, 1, .05f}, HudColor{1, 1, 1, .05f}, HudColor{1, 1, 1, 0}, HudColor{1, 1, 1, 0}});
    art.rect(at, {kLoadout, 1}, MenuKit::cream(.6f));
    art.rect({at.x, at.y + kTall}, {kLoadout, 1}, MenuKit::cream(.3f));
    art.cover(art.find("face:" + agentInUse), at, {kTall, kTall});
    art.text(HudArt::Medium, 12, {at.x + kTall + 14, at.y + 8}, upperCase(agentName()), HudColor{.93f, .8f, .45f, 1});
    // the secondary one and then the primary
    float x = at.x + kTall + 14;
    for (const int k : {1, 0}) {
        const HudImage* gun = loadout[size_t(k)].empty() ? nullptr : art.find("gun:" + loadout[size_t(k)]);
        const float room = k ? 72.f : 150.f;
        if (gun) {
            const float s = std::min(room / gun->w, 34 / gun->h);
            art.image(gun, {x, at.y + 56 - gun->h * s / 2}, {gun->w * s, gun->h * s}, HudColor{1, 1, 1, .9f}, true);
        }
        x += room + 14;
    }
}

// The numbers of the weapon under the mouse, or of the one in hand.
void App::shopStats(const std::string& viewed, ImVec2 at) {
    HudArt& art = kit.art;
    const WeaponInfo* w = findWeapon(viewed);
    if (!w) return;
    const float right = at.x + kDetails;
    art.rect(at, {kDetails, 76}, MenuKit::cream(.15f));
    art.rect(at, {kDetails, 1}, MenuKit::cream(.6f));
    float x = at.x + 15;
    const auto word = [&](HudArt::Face face, float points, float y, const std::string& t, const HudColor& c) {
        art.text(face, points, {x, y}, t, c);
        x += art.measure(face, points, t).x + 7;
    };
    word(HudArt::Bold, 13, at.y + 13, upperCase(tr(viewed)), MenuKit::cream());
    word(HudArt::Bold, 13, at.y + 13, "|", MenuKit::cream(.6f));
    word(HudArt::Bold, 13, at.y + 13, kindOf(*w), MenuKit::cream(.6f));
    art.text(HudArt::Medium, 12, {at.x + 15, at.y + 43}, tr("PRIMARY FIRE"), MenuKit::cream(.6f));

    const auto found = statsOf.find(viewed);
    if (found == statsOf.end()) {
        kit.paragraph(HudArt::Regular, 10, {at.x + 15, at.y + 96}, kDetails - 30, readings.isReading(GameData::Stats) ? tr("Reading the damage table from your VALORANT.")
            : tr("The damage table could not be read. See stats.log in the data folder."), MenuKit::cream(.7f));
        return;
    }
    const WeaponStats& n = found->second;
    const std::string fires = n.automatic ? tr("Auto") : tr("Semi");
    const float from = right - 15 - art.measure(HudArt::Regular, 11, fires).x;
    art.text(HudArt::Regular, 11, {from, at.y + 44}, fires, MenuKit::cream(.8f));
    kit.fit(art.find("ammo"), {from - 26, at.y + 42}, {20, 20}, MenuKit::cream());

    // Six numbers. The bar compares the weapon with all the others; in some of them, less is better.
    struct Fact {
        const char *name, *unit;
        std::function<float(const WeaponStats&)> of;
        bool lessIsBetter;
        std::string value;
    };
    const float hip = spreadOf(n.released), sight = n.zoom.empty() ? 0 : std::max(0.f, hip * n.released.aError.sight[0] + n.released.aError.sightSum[0]);
    const Fact facts[]{{tr("RUN SPEED"), tr("M/SEC"), [](const WeaponStats& s) { return s.speed; }, false, line("%.3g", n.speed * kRun)},
        {tr("EQUIP SPEED"), tr("SEC"), [](const WeaponStats& s) { return s.equip; }, true, line("%.3g", n.equip)},
        {tr("RELOAD SPEED"), tr("SEC"), [](const WeaponStats& s) { return s.reload.duration; }, true, line("%.3g", n.reload.duration)},
        {tr("MAGAZINE"), tr("RDS"), [](const WeaponStats& s) { return float(s.magazine); }, false, line("%d", n.magazine)},
        {tr("FIRE RATE"), tr("RDS/SEC"), [](const WeaponStats& s) { return s.shot.fireRate; }, false, line("%.4g", n.shot.fireRate)},
        {tr("1ST SHOT SPREAD"), sight > 0 ? tr("HIP/ADS") : tr("DEG"), [](const WeaponStats& s) { return spreadOf(s.released); }, true,
            sight > 0 ? line("%.3g / %.3g", hip, sight) : line("%.3g", hip)}};
    float y = at.y + 81;
    constexpr float kFactWide = 160, kFactTall = 50, kPitch = 80;
    const float block = 3 * kPitch + 200;
    kit.skewed(at.x, right, y, y + block, 0, {HudColor{1, 1, 1, .13f}, HudColor{1, 1, 1, .13f}, HudColor{1, 1, 1, .07f}, HudColor{1, 1, 1, .07f}});
    for (int k = 0; k < 6; k++) {
        const Fact& f = facts[k];
        const ImVec2 p{at.x + 20 + float(k % 2) * (kFactWide + 20), y + 30 + kPitch * float(k / 2)};
        kit.middle(HudArt::Medium, 10, {p.x + kFactWide / 2, p.y - 11}, f.name, MenuKit::cream(.6f));
        art.rect(p, {kFactWide, kFactTall}, HudColor{1, 1, 1, .08f});
        kit.border(p, {kFactWide, kFactTall}, MenuKit::cream(.3f));
        art.rect({p.x + kFactWide * .2f, p.y}, {kFactWide * .6f, 1}, MenuKit::cream());
        art.diamond({p.x + kFactWide / 2, p.y}, 3, MenuKit::cream(), true);
        // A pair of spread values and its localized unit can be wider than the cell.
        const float width = art.measure(HudArt::Medium, 16, f.value).x + 8 + art.measure(HudArt::Regular, 9, f.unit).x;
        const float scale = std::min(1.f, (kFactWide - 12) / width);
        const ImVec2 v = art.measure(HudArt::Medium, 16 * scale, f.value), u = art.measure(HudArt::Regular, 9 * scale, f.unit);
        const float start = p.x + (kFactWide - v.x - 8 * scale - u.x) / 2;
        art.text(HudArt::Medium, 16 * scale, {start, p.y + 22 - v.y / 2}, f.value, MenuKit::cream());
        art.text(HudArt::Regular, 9 * scale, {start + v.x + 8 * scale, p.y + 23 - u.y / 2}, f.unit, HudColor{1, 1, 1, .4f});
        float least = 1e9f, most = -1e9f;
        for (const auto& [name, s] : statsOf) {
            if (!findWeapon(name)) continue;
            least = std::min(least, f.of(s));
            most = std::max(most, f.of(s));
        }
        float part = most > least ? (f.of(n) - least) / (most - least) : 1;
        if (f.lessIsBetter) part = 1 - part;
        art.rect({p.x + 1, p.y + kFactTall - 6}, {kFactWide - 2, 5}, MenuKit::cream(.4f));
        art.rect({p.x + 1, p.y + kFactTall - 6}, {(kFactWide - 2) * kit.glide(f.name, .08f + .92f * part, 14), 5}, MenuKit::green());
    }
    y += 3 * kPitch + 14;
    shopDamage(n.shot, {at.x, y}, tr("DAMAGE"));
    y = at.y + 81 + block + 5;

    // the other way of firing it
    const bool alternates = n.alt.exists && (n.alt.pellets != n.shot.pellets || n.alt.range != n.shot.range || n.alt.damage.distance != n.shot.damage.distance
        || n.alt.damage.regions != n.shot.damage.regions);
    if (n.zoom.empty() && !alternates) return;
    const float tall = alternates ? 222.f : 126.f;
    art.rect({at.x, y}, {kDetails, tall}, MenuKit::cream(.1f));
    x = at.x + 15;
    word(HudArt::Bold, 12, y + 12, tr("ALT FIRE"), MenuKit::cream(.6f));
    word(HudArt::Bold, 12, y + 12, "|", MenuKit::cream(.6f));
    word(HudArt::Bold, 12, y + 12, alternates ? n.alt.pellets > 1 ? tr("BURST") : tr("SHOT") : tr("AIM DOWN SIGHTS"), MenuKit::cream());
    if (alternates) return shopDamage(n.alt, {at.x, y + 38}, n.altExplodes ? tr("AIR BURST") : tr("DAMAGE"));
    float down = y + 44;
    const auto entry = [&](const char* name, const std::string& value) {
        art.text(HudArt::Medium, 11.5f, {at.x + 15, down}, name, MenuKit::cream(.6f));
        art.text(HudArt::Bold, 11.5f, {right - 15 - art.measure(HudArt::Bold, 11.5f, value).x, down}, value, MenuKit::cream());
        down += 24;
    };
    std::string zooms;
    for (const ZoomLevel& z : n.zoom) zooms += (zooms.empty() ? "" : " / ") + line("%.3gx", z.magnification);
    entry(tr("ZOOM"), zooms);
    entry(tr("FIRE RATE"), line(tr("%.3g%% (%.4g RDS/SEC)"), n.zoomFireRate * 100, n.shot.fireRate * n.zoomFireRate));
    entry(tr("MOVE SPEED"), line(tr("%.3g%% (%.4g M/SEC)"), n.zoomSpeed * 100, n.speed * n.zoomSpeed * kRun));
}

// What a shot takes from the head, the body and the legs, with a column for each distance.
void App::shopDamage(const Shot& s, ImVec2 at, const std::string& title) {
    HudArt& art = kit.art;
    art.text(HudArt::Bold, 11, {at.x + 15, at.y}, title + (s.pellets > 1 ? line(" x%d", s.pellets) : ""), MenuKit::cream(.8f));
    const float x = at.x + 15, middle = at.y + 100;
    kit.fit(art.find("shop_doll"), {x + 53, middle - 47}, {50, 95}, MenuKit::cream());
    art.tilted(art.find("shop_doll_ring"), {x + 78, middle}, {125, 125}, -1.5708f, MenuKit::cream(.6f));
    const auto steps = s.damage.steps();
    std::vector<size_t> bands;
    for (size_t i = 0; i < steps.size() && steps[i] < std::min(s.range, 5000.f); i++) bands.push_back(i);
    const float right = at.x + kDetails - 15, wide = bands.size() > 1 ? 62.f : 120.f, from = right - wide * float(bands.size());
    const float rows[]{middle - 32, middle, middle + 32}, starts[]{x + 88, x + 92, x + 90};
    const int regions[]{int(Head), int(Body), int(Leg)};
    for (int k = 0; k < 3; k++) art.rect({starts[k], rows[k]}, {from - 10 - starts[k], 1.5f}, MenuKit::cream(.4f));
    for (size_t c = 0; c < bands.size(); c++) {
        const size_t i = bands[c];
        const float end = std::min({i + 1 < steps.size() ? steps[i + 1] : 5000.f, s.range, 5000.f}), left = from + wide * float(c);
        kit.middle(HudArt::Regular, 9, {left + wide / 2, middle - 64}, line("%.3g-%.3gm", steps[i] / 100, end / 100), MenuKit::cream(.7f));
        art.rect({left + 1, middle - 52}, {wide - 2, 104}, HudColor{1, 1, 1, .07f});
        art.rect({left + 1, middle - 52}, {wide - 2, 1}, MenuKit::cream(.6f));
        for (int k = 0; k < 3; k++) kit.middle(HudArt::Medium, 14, {left + wide / 2, rows[k]}, line("%.0f", s.damage.at(steps[i] + 1, regions[k])), MenuKit::cream());
    }
}
