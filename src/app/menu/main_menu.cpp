// The first page of the main menu: a map and what is trained in it, side by side, and the modes that have a place of their own.
#include "app/app.h"
#include "game/maps/map_list.h"
#include <algorithm>
#include <cctype>

namespace {
    struct Place {
        std::wstring map;
        std::string title, about;
    };

    std::string upper(std::string s) {
        for (char& c : s) c = char(std::toupper(static_cast<unsigned char>(c)));
        return s;
    }

    // One card for each. A new mode is a line here and its image in Hud.cs ("mode:" and the name of its map).
    const std::vector<Place>& modes() {
        static const std::vector<Place> all = [] {
            std::vector<Place> r{{L"Skins", "SKINS RANGE", "Five still targets, to try weapons and skins."},
                {L"Rhythm", "RHYTHM", "Shoot the orbs of a song."}};
            return r;
        }();
        return all;
    }

    // Every map in the data folder shows up by itself.
    std::vector<Place> mapsIn(const std::filesystem::path& data) {
        std::vector<Place> r;
        std::error_code e;
        for (const auto& f : std::filesystem::directory_iterator(data, e)) {
            const std::wstring name = f.path().stem().wstring();
            if (f.path().extension() != L".map" || name == L"Sky") continue;  // the sky is only a backdrop
            r.push_back({name, mapTitle(name), ""});
        }
        std::sort(r.begin(), r.end(), [](const Place& a, const Place& b) { return a.title < b.title; });
        return r;
    }
}

// The files of the game call most of the maps by another name.
std::string mapTitle(const std::wstring& map) {
    if (const MapInfo* m = findMap(textOf(map))) return upper(m->name);
    return upper(textOf(map));
}

// The card of a place, with its picture. True when it was chosen.
bool App::placeCard(const std::wstring& map, ImVec2 at, ImVec2 size, const std::string& title, const std::string& about, bool isChosen) {
    HudArt& art = kit.art;
    ImGui::PushID(title.c_str());
    const bool chosen = kit.zone("place", at, size, nullptr, HudArt::MenuHover, HudArt::MenuClick);
    ImGui::PopID();
    const float w = kit.warm(), light = isChosen ? 1.f : .5f + .4f * w, up = 6 * w, points = about.empty() ? 25.f : 30.f;
    art.rect(at, size, MenuKit::dark());
    art.cover(art.find("mode:" + textOf(map)), at, size, {light, light, light}, 1 + .06f * w - .03f * kit.held());
    const HudColor none = MenuKit::dark(0), full = MenuKit::dark(.95f);
    kit.skewed(at.x, at.x + size.x, at.y + size.y - std::min(size.y, 150.f), at.y + size.y, 0, {none, none, full, full});
    art.text(HudArt::Title, points, {at.x + 18, at.y + size.y - (about.empty() ? 48 : 84) - up}, title, MenuKit::cream());
    if (!about.empty()) art.text(HudArt::Regular, 11, {at.x + 19, at.y + size.y - 38 - up}, kit.shortened(HudArt::Regular, 11, about, size.x - 36), MenuKit::cream(.6f + .3f * w));
    if (w > .01f) art.rect(at, size, MenuKit::green(.05f * w + .1f * kit.held()));
    kit.cardEdge(at, size);
    if (isChosen) {
        kit.border(at, size, MenuKit::cream());
        art.rect(at, {4, size.y}, MenuKit::green());
    }
    return chosen;
}

// One drill, in a line. Its right end, which says how big it is, copies its code: that shows when the mouse comes.
App::CardPress App::drillCard(ImVec2 at, ImVec2 size, const SavedDrill& d) {
    HudArt& art = kit.art;
    const bool on = d.spots > 0, copied = d.file == drillShared && time - drillSharedAt < 2;
    const std::string about = std::to_string(d.spots) + (d.defense ? " path" : " place") + (d.spots == 1 ? "" : "s");
    const ImVec2 a = art.measure(HudArt::Regular, 10, about);
    const float end = std::max({a.x, art.measure(HudArt::Medium, 10, "SHARE").x, art.measure(HudArt::Medium, 10, "COPIED").x}) + 28;
    const float left = size.x - end, middle = at.y + size.y / 2, alpha = on ? 1.f : .4f;
    CardPress press = CardPress::None;
    ImGui::BeginDisabled(!on);
    if (kit.zone("drill", at, {left, size.y}, nullptr, HudArt::MenuHover, HudArt::MenuClick)) press = CardPress::Play;
    const float w = kit.warm(), held = kit.held();
    if (kit.zone("share", {at.x + left, at.y}, {end, size.y}, nullptr, HudArt::MenuHover, HudArt::MenuClick)) press = CardPress::Share;
    const float s = kit.warm(), sHeld = kit.held();
    ImGui::EndDisabled();
    const bool open = on && (std::max(w, s) > .3f || copied);
    art.rect(at, size, MenuKit::cream(.08f + .05f * std::max(w, s)));
    if (w > .01f) art.rect(at, {left, size.y}, MenuKit::green(.16f * w + .16f * held));
    if (s > .01f) art.rect({at.x + left, at.y}, {end, size.y}, MenuKit::green(.16f * s + .16f * sHeld));
    art.rect(at, {3, size.y}, w > .01f ? MenuKit::green(std::max(w, .25f)) : MenuKit::cream(.25f));
    // on a narrow screen the name takes the place of the number
    const bool tight = kit.width() < 1700 && art.measure(HudArt::Medium, 12, d.name).x > size.x - a.x - 46;
    if (open) {
        art.rect({at.x + left, at.y + 10}, {1, size.y - 20}, MenuKit::cream(.25f));
        kit.middle(HudArt::Medium, 10, {at.x + left + end / 2, middle}, copied ? "COPIED" : "SHARE", copied ? MenuKit::green() : MenuKit::cream(.55f + .45f * s));
    } else if (!tight) art.text(HudArt::Regular, 10, {at.x + size.x - 14 - a.x, middle - a.y / 2}, about, MenuKit::cream(.5f * alpha));
    const float points = tight ? 10.f : 12.f;
    const std::string name = kit.shortened(HudArt::Medium, points, d.name, open ? left - 28 : tight ? size.x - 26 : size.x - a.x - 46);
    if (name != d.name && w > .3f) kit.bubble(d.name);
    art.text(HudArt::Medium, points, {at.x + 18, middle - art.measure(HudArt::Medium, points, name).y / 2}, name, MenuKit::cream((.85f + .15f * w) * alpha));
    return press;
}

namespace {
    constexpr float kSide = 76, kGap = 20, kTopY = 172, kBottom = 952;
    constexpr float kListX = kSide, kListWide = 372, kStageX = 476;
}

void App::mapsPage() {
    if (time - mapsRead > 2 || mapsRead == 0) {
        mapsRead = time;
        mapNames.clear();
        for (const Place& p : mapsIn(dataFolder)) mapNames.emplace_back(p.map, p.title);
    }
    if (mapNames.empty()) return;
    std::wstring& chosen = program.map;
    if (std::none_of(mapNames.begin(), mapNames.end(), [&](const auto& m) { return m.first == chosen; })) chosen = mapNames[0].first;
    // all of them at once, with no scrolling
    const int n = int(mapNames.size()), columns = n > 6 ? 2 : 1, rows = (n + columns - 1) / columns;
    constexpr float kApart = 10;
    const float wide = (kListWide - kApart * float(columns - 1)) / float(columns), tall = std::min(120.f, (kBottom - kTopY - kApart * float(rows - 1)) / float(rows));
    for (int k = 0; k < n; k++) {
        const auto& [map, title] = mapNames[size_t(k)];
        if (placeCard(map, {kListX + (wide + kApart) * float(k % columns), kTopY + (tall + kApart) * float(k / columns)}, {wide, tall}, title, "", map == chosen)) chosen = map;
    }
    for (const auto& [map, title] : mapNames)
        if (map == chosen) mapDrills(map, title);
}

// The map chosen: its picture and, under it, its drills: a side at a time, with a column for each site.
void App::mapDrills(const std::wstring& map, const std::string& title) {
    HudArt& art = kit.art;
    const float wide = kit.width() - kSide - kStageX;
    constexpr float kTall = 176;
    const ImVec2 at{kStageX, kTopY}, size{wide, kTall};
    art.cover(art.find("mode:" + textOf(map)), at, size);
    const HudColor none = MenuKit::dark(0), full = MenuKit::dark(.9f);
    kit.skewed(at.x, at.x + size.x, at.y + 20, at.y + size.y, 0, {none, none, full, full});
    kit.border(at, size, MenuKit::cream(.3f));
    art.text(HudArt::Title, 46, {at.x + 26, at.y + size.y - 86}, title, MenuKit::cream());
    constexpr float kButton = 240;
    const ImVec2 button{at.x + size.x - kButton - 20, at.y + size.y - 64};
    if (kit.button("WALK THE MAP", button, {kButton, 46})) go(map);
    const ImVec2 second{button.x - kButton - 12, button.y};
    if (kit.button("PLAY THE HORDE", second, {kButton, 46})) go(map, {}, true);
    const std::string why = "Enemies from every side, or alone to explore";
    const float whyX = second.x - 20 - art.measure(HudArt::Regular, 11, why).x;
    if (whyX > at.x + 26 + art.measure(HudArt::Title, 46, title).x + 24) art.text(HudArt::Regular, 11, {whyX, button.y + 14}, why, MenuKit::cream(.75f));

    std::array<std::vector<const SavedDrill*>, 2> sides;
    for (const SavedDrill& d : drillsOf(textOf(map))) sides[d.defense].push_back(&d);

    ImGui::PushID(title.c_str());
    float y = kTopY + kTall + 18, x = kStageX;
    constexpr float kTab = 220, kTabTall = 52;
    for (const bool defense : {false, true}) {
        const ImVec2 p{x, y}, s{kTab, kTabTall};
        const bool open = program.defense == defense;
        if (kit.zone(defense ? "defense" : "attack", p, s, nullptr, HudArt::SubtabHover, HudArt::MenuClick)) program.defense = defense;
        const float lit = open ? 1.f : .5f + .3f * kit.warm();
        art.rect(p, s, MenuKit::cream(open ? .16f : .05f + .05f * kit.warm()));
        art.rect({p.x, p.y + s.y - 3}, {s.x, 3}, open ? MenuKit::green() : MenuKit::cream(.2f));
        art.image(defense ? "defenders" : "attackers", {p.x + 14, p.y + 11}, {28, 28}, MenuKit::cream(lit));
        art.text(HudArt::Title, 22, {p.x + 54, p.y + 6}, defense ? "DEFENSE" : "ATTACK", MenuKit::cream(lit));
        const std::string many = std::to_string(sides[defense].size());
        art.text(HudArt::Medium, 12, {p.x + s.x - 14 - art.measure(HudArt::Medium, 12, many).x, p.y + 14}, many, MenuKit::cream(.7f * lit));
        x += kTab + 6;
    }
    constexpr float kImport = 240;
    const float importX = kStageX + wide - kImport;
    const bool imports = kit.button("IMPORT DRILL CODE", {importX, y + 3}, {kImport, 46});
    if (drillNoticeShows()) {
        // next to the button, or under the list on a narrow screen
        const bool fits = importX - x > 450;
        kit.paragraph(HudArt::Regular, 11, fits ? ImVec2{x + 14, y + 7} : ImVec2{kStageX, kBottom + 8}, fits ? importX - x - 34 : wide, drillNotice, MenuKit::cream(.75f));
    }
    y += kTabTall + 20;

    std::vector<const SavedDrill*>& lines = sides[program.defense];
    std::stable_sort(lines.begin(), lines.end(), [](const SavedDrill* a, const SavedDrill* b) { return comesBefore(a->site, b->site); });
    std::vector<std::string> sites;
    for (const SavedDrill* d : lines)
        if (sites.empty() || siteTitle(d->site) != sites.back()) sites.push_back(siteTitle(d->site));
    constexpr float kRow = 46, kApart = 6, kHead = 40;
    const int columns = std::max(int(sites.size()), 3);
    const float across = (wide - kGap * float(columns - 1)) / float(columns);
    kit.beginArea(program.defense ? "defense drills" : "attack drills", {kStageX, y}, {wide, kBottom - y});
    float tallest = 0;
    for (size_t c = 0; c < sites.size(); c++) {
        const float left = kStageX + (across + kGap) * float(c);
        art.text(HudArt::Title, 19, {left, kit.areaTop()}, sites[c], MenuKit::cream(.8f));
        float down = kHead;
        for (size_t k = 0; k < lines.size(); k++) {
            const SavedDrill& d = *lines[k];
            if (siteTitle(d.site) != sites[c]) continue;
            const float top = kit.areaTop() + down;
            down += kRow + kApart;
            if (!kit.shows(top, kRow)) continue;
            ImGui::PushID(int(k));
            const CardPress press = drillCard({left, top}, {across, kRow}, d);
            if (press == CardPress::Play) go(map, d.file);
            else if (press == CardPress::Share) shareDrill(d.file);
            ImGui::PopID();
        }
        tallest = std::max(tallest, down);
    }
    if (lines.empty()) kit.paragraph(HudArt::Regular, 11.5f, {kStageX, kit.areaTop() + 4}, wide, "No drills here yet. Walk the map to make the first one.", MenuKit::cream(.65f));
    kit.endArea(tallest);
    ImGui::PopID();
    // at the end: it reads again the lists that were being drawn
    if (!imports) return;
    if (const DrillPlan* fresh = importDrill()) {
        for (const auto& [file, name] : mapNames) {
            if (textOf(file) != fresh->map) continue;
            program.map = file;
            program.defense = fresh->defense;
        }
    }
}

void App::playPage() {
    HudArt& art = kit.art;
    int& sub = subpage[MatchPage];
    sub = std::clamp(sub, 0, 1);
    if (kit.button("QUIT GAME", {kSide, 988}, {220, 52})) kit.ask("quit");
    updateButton(false);
    const std::string version = "ValEngine " + options.version;
    art.text(HudArt::Regular, 9, {kit.width() - kSide - art.measure(HudArt::Regular, 9, version).x, 1010}, version, MenuKit::cream(.5f));
    kit.subtabs({"MAPS", "MODES"}, sub);
    if (sub == 0) mapsPage();
    else {
        const float n = float(modes().size()), wide = (kit.width() - 2 * kSide - kGap * (n - 1)) / n;
        float x = kSide;
        for (const Place& p : modes()) {
            if (placeCard(p.map, {x, kTopY}, {wide, kBottom - kTopY}, p.title, p.about)) go(p.map);
            x += wide + kGap;
        }
    }

    if (kit.confirm("quit", "QUIT GAME", "Close ValEngine? Your settings and your weapons are saved.", "QUIT")) ui.quit = true;
}
