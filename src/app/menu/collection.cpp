// The Collection, as in the main menu of the game: what each weapon wears, and the skins of the one that is open. It is the only place
// where a skin is chosen, and choosing one never changes the weapon in the hand. The hands of the agent are here too.
#include "app/app.h"
#include <algorithm>
#include <cctype>
#include <cmath>
#include <map>

namespace {
    // A skin with its variants: the first is the skin as it comes.
    struct Family {
        std::string name;
        std::vector<const Skin*> looks;  // null: the common look of the weapon
    };

    std::string baseOf(const std::string& name) { return name.substr(0, name.find(" (Variant")); }

    std::vector<Family> familiesOf(const std::vector<Skin>& skins) {
        std::vector<Family> r{{"Standard", {nullptr}}};
        for (const Skin& s : skins) {
            const std::string base = baseOf(s.name);
            const auto same = std::find_if(r.begin() + 1, r.end(), [&](const Family& f) { return f.name == base; });
            if (same == r.end()) r.push_back({base, {&s}});
            else same->looks.push_back(&s);
        }
        return r;
    }

    std::string upper(std::string t) {
        for (char& c : t) c = char(std::toupper(static_cast<unsigned char>(c)));
        return t;
    }

    std::string colorOf(const Skin* s) { return s ? s->color : ""; }

    std::vector<std::string> namesOf(const std::string& category) {
        std::vector<std::string> names;
        for (const WeaponInfo* w : weaponsOf(category)) names.push_back(w->name);
        return names;
    }

    // The list of skins on the left, and the room the one being looked at has.
    constexpr float kListX = 44, kListWide = 388, kListY = 249, kListEnd = 953, kSide = 124, kPitch = 132;
    constexpr float kStageX = 476, kStageEnd = 76;  // from the left and from the right of the screen
    constexpr float kTurned = .392f;                // of the weapons in the squares, in radians

    // Where the grip of each weapon is, to the right of the middle of its picture, as a part of its width (WBP_Button_ContentItem).
    float gripOf(const std::string& weapon) {
        static const std::map<std::string, float> kGrips{{"Vandal", .125f}, {"Phantom", .115f}, {"Bulldog", .09f}, {"Frenzy", .14f}, {"Judge", .1f},
            {"Classic", .125f}, {"Operator", .1325f}, {"Guardian", .11f}, {"Odin", .1f}, {"Marshal", .1f}, {"Ares", .1f}, {"Ghost", .17f},
            {"Spectre", .15f}, {"Bucky", .1f}, {"Sheriff", .215f}, {"Shorty", .18f}, {"Stinger", .1f}, {"Warden", .13f}};
        const auto at = kGrips.find(weapon);
        return at == kGrips.end() ? .1f : at->second;
    }
}

void App::collectionPage() {
    showcase.collection(shelf.agents || !shelf.weapon.empty());
    if (shelf.agents) return collectionAgents();
    if (!shelf.weapon.empty()) return collectionSkins();
    collectionGrid();
}

// The card of a slot: it lights up in the green of the game under the mouse.
void App::collectionCard(ImVec2 at, ImVec2 size, const std::string& name) {
    HudArt& art = kit.art;
    const float w = kit.warm(), h = kit.held();
    const HudColor top = MenuKit::cream(.13f + .05f * w), low = MenuKit::cream(.07f);
    kit.skewed(at.x, at.x + size.x, at.y, at.y + size.y, 0, {top, top, low, low});
    if (w > .01f) art.rect(at, size, MenuKit::green(.13f * w + .16f * h));
    kit.cardEdge(at, size);
    art.text(HudArt::Regular, 9, {at.x + 11, at.y + size.y - 23}, name, MenuKit::cream(.42f + .5f * w));
}

// A slot of the grid: the picture of what it wears.
void App::collectionSlot(const std::string& name, ImVec2 at, ImVec2 size) {
    const Skin* skin = skinInUse[name].empty() ? nullptr : findSkin(name, skinInUse[name]);
    if (kit.zone(name.c_str(), at, size, nullptr, HudArt::GunHover, HudArt::GunSelect)) {
        shelf = {name, skinInUse[name], false, ""};
        filter[0] = 0;
    }
    collectionCard(at, size, name == kKnife ? "MELEE" : upper(name));
    const float grown = kit.warm(1, 1.06f) - .04f * kit.held(), w = (size.x - 64) * grown, h = (size.y - 58) * grown;
    const ImVec2 middle{at.x + size.x / 2, at.y + size.y / 2 - 5};
    const HudImage* picture = pictures.of(name, colorOf(skin));
    if (!picture) picture = kit.art.find("gun:" + name);
    kit.fit(picture, {middle.x - w / 2, middle.y - h / 2 + 6}, {w, h}, {0, 0, 0, .16f});
    kit.fit(picture, {middle.x - w / 2, middle.y - h / 2}, {w, h});
}

void App::collectionGrid() {
    struct Group { const char* category; float y, tall; };
    // as tall as the ones of the game, whose columns end together
    static const std::vector<std::vector<Group>> kColumns{{{"Sidearms", 149, 120}}, {{"SMGs", 149, 122}, {"Shotguns", 489, 122}, {"Melee", 827, 122}},
        {{"Rifles", 149, 147}}, {{"Sniper Rifles", 149, 135}, {"Machine Guns", 664, 135}}};
    // narrower on the screens that are not 16:9
    const float room = kit.width() - 2 * kListX, gap = std::min(40.f, room * .02f), last = std::min(240.f, room * .15f);
    const float wide = std::min(300.f, (room - 4 * gap - last) / 4);
    float x = kit.center() - (4 * wide + 4 * gap + last) / 2;
    const auto title = [&](const char* text, float middle, float y) { kit.middle(HudArt::Title, 25, {middle, y}, upper(text), MenuKit::cream()); };
    for (const auto& column : kColumns) {
        for (const Group& g : column) {
            title(g.category, x + wide / 2, g.y - 33);
            float y = g.y;
            if (std::string(g.category) == "Melee") collectionSlot(kKnife, {x, y}, {wide, g.tall});
            else
                for (const std::string& weaponName : namesOf(g.category)) {
                    collectionSlot(weaponName, {x, y}, {wide, g.tall});
                    y += g.tall + (g.tall > 140 ? 16.5f : 15.f);
                }
        }
        x += wide + gap;
    }
    title("Agent", x + last / 2, 116);
    const ImVec2 at{x, 149}, size{last, 300};
    if (kit.zone("agent", at, size, nullptr, HudArt::GunHover, HudArt::GunSelect)) shelf = {"", "", true, agentInUse};
    collectionCard(at, size, upper(agentName()));
    kit.fit(kit.art.find("face:" + agentInUse), {at.x + 20, at.y + 30}, {size.x - 40, size.y - 70});
    title("Skins", x + last / 2, 497);
    collectionReading({x, 530}, last);
}

// Reading every skin at once, so that changing them is instant, and deleting what was read.
void App::collectionReading(ImVec2 at, float wide) {
    HudArt& art = kit.art;
    const ImVec2 size{wide, 52};
    if (extracting == 0) {
        const float part = extraction.total ? float(extraction.doneCount) / float(extraction.total) : 0;
        std::string now = extraction.total ? std::to_string(extraction.doneCount) + " of " + std::to_string(extraction.total) + " skins" : "Listing the skins";
        if (extraction.seconds > 60) now += ", " + std::to_string(extraction.seconds / 60) + " min left";
        if (kit.button("STOP READING", at, size)) {
            extractor.stop();
            extracting = -1;
        }
        at.y += size.y + 14;
        art.rect(at, {wide, 3}, MenuKit::cream(.2f));
        art.rect(at, {wide * part, 3}, MenuKit::green());
        art.text(HudArt::Regular, 9.75f, {at.x, at.y + 12}, kit.shortened(HudArt::Regular, 9.75f, now, wide), MenuKit::cream(.75f));
        art.text(HudArt::Regular, 9, {at.x, at.y + 36}, kit.shortened(HudArt::Regular, 9, extraction.name, wide), MenuKit::cream(.5f));
    } else {
        if (kit.button("READ ALL SKINS", at, size) || std::exchange(test.download, false)) {
            extraction = {};
            extracting = extractor.init({"all", textOf(dataFolder)}) ? 0 : 2;
        }
        at.y += size.y + 10;
        if (kit.button("DELETE SKINS READ", at, size, MenuKit::Look::Plain, !request.reading)) kit.ask("delete skins");
        const std::string text = !weaponNotice.empty() ? weaponNotice : extracting == 1
            ? std::to_string(extraction.doneCount) + " of " + std::to_string(extraction.total) + " skins are ready." + (extraction.failures ? " Some failed: see extraction.log in the data folder." : "")
            : extracting == 2 ? "The reading stopped. Read again to go on from where it was."
            : "A skin is read from your VALORANT when you equip it. Reading all of them makes it instant, and takes 30 to 40 GB and about one hour.";
        kit.paragraph(HudArt::Regular, 9.75f, {at.x, at.y + size.y + 16}, wide, text, MenuKit::cream(.6f));
    }
    if (kit.confirm("delete skins", "DELETE THE SKINS READ",
        "Deletes the skins of all weapons and of the melee from this PC. Each one is read again when you equip it, and everything goes back to the standard look. Maps, bots, kill banners and your settings stay.", "DELETE"))
        deleteAllSkins();
}

// A square of the list of skins: the weapon close by, tilted, with its grip in the middle.
void App::collectionSquare(ImVec2 at, const std::string& weaponName, const Skin* look, bool isOpen, bool isWorn) {
    HudArt& art = kit.art;
    const float w = kit.warm(), line = isOpen ? 3.f : 2.f;
    const HudColor edge = MenuKit::cream(isOpen ? 1.f : .17f + .45f * w);
    art.rect(at, {kSide, line}, edge);
    art.rect({at.x, at.y + kSide - line}, {kSide, line}, edge);
    art.rect({at.x, at.y + line}, {line, kSide - 2 * line}, edge);
    art.rect({at.x + kSide - line, at.y + line}, {line, kSide - 2 * line}, edge);
    constexpr float kIn = 5, kRoom = kSide - 2 * kIn;
    const ImVec2 in{at.x + kIn, at.y + kIn};
    const HudColor top = MenuKit::cream(isOpen ? .12f : .02f + .08f * w), low = MenuKit::cream(isOpen ? .32f : .06f + .12f * w + .1f * kit.held());
    kit.skewed(in.x, in.x + kRoom, in.y, in.y + kRoom, 0, {top, top, low, low});
    const HudImage* picture = pictures.of(weaponName, colorOf(look));
    if (!picture) picture = art.find("gun:" + weaponName);
    ImDrawList* list = ImGui::GetWindowDrawList();
    const float u = art.unit();
    list->PushClipRect({in.x * u, in.y * u}, {(in.x + kRoom) * u, (in.y + kRoom) * u}, true);
    if (picture && picture->w > 0) {
        const bool isKnife = weaponName == kKnife;
        const float closer = 1 + .05f * w - .03f * kit.held(), own = picture->w / picture->h;
        const float wide = kRoom * std::min(isKnife ? 1.25f : 3.6f, (isKnife ? 1.1f : .85f) * own) * closer, off = isKnife ? 0 : gripOf(weaponName) * wide;
        art.tilted(picture, {in.x + kRoom / 2 - off * std::cos(kTurned), in.y + kRoom / 2 - off * std::sin(kTurned)}, {wide, wide / own}, kTurned);
    }
    if (isWorn) {
        // the corner gets dark, for the mark to be seen over any skin
        const ImU32 dark = IM_COL32(0, 0, 0, 190), clear = IM_COL32(0, 0, 0, 0);
        list->AddRectFilledMultiColor({in.x * u, in.y * u}, {(in.x + 62) * u, (in.y + 40) * u}, dark, clear, clear, clear);
    }
    list->PopClipRect();
    if (isWorn) {
        const ImVec2 mark[3]{{(at.x + 11) * u, (at.y + 22) * u}, {(at.x + 18) * u, (at.y + 29) * u}, {(at.x + 34) * u, (at.y + 13) * u}};
        list->AddPolyline(mark, 3, MenuKit::cream().packed(), 0, 4 * u);
    }
}

void App::deleteAllSkins() {
    if (extracting == 0) extractor.stop();
    const auto [gone, failed] = deleteSkins(dataFolder);
    // what is in hand was read before: back to the common look, or an old skin would go on being shown
    const std::string held = wantedWeapon;
    if (!skinInUse[kKnife].empty()) use(kKnife, "", false);
    if (!skinInUse[held].empty()) use(held, "", false);
    skinInUse.clear();
    saveLoadout();
    weaponNotice = std::to_string(gone) + " skins deleted." + (failed ? " " + std::to_string(failed) + " could not be deleted." : "");
    extracting = -1;
    extraction = {};
}

void App::collectionSkins() {
    HudArt& art = kit.art;
    const std::string weaponName = shelf.weapon;
    const std::vector<Family> families = familiesOf(skinsOf(weaponName));
    const std::string inUse = skinInUse[weaponName];

    kit.typing(filter, sizeof filter, "Search", {kListX, 191}, {kListWide, 50}, 12, true);
    kit.beginArea("skins", {kListX, kListY}, {kListWide, kListEnd - kListY});
    const ImGuiTextFilter wanted(filter);
    int n = 0;
    const Family* open = &families[0];
    for (const Family& f : families) {
        const bool isOpen = std::any_of(f.looks.begin(), f.looks.end(), [&](const Skin* s) { return colorOf(s) == shelf.color; });
        if (isOpen) open = &f;
        const bool passes = std::any_of(f.looks.begin(), f.looks.end(), [&](const Skin* s) { return wanted.PassFilter(s ? s->name.c_str() : "Standard"); });
        if (!passes) continue;
        const ImVec2 at{kListX + float(n % 3) * kPitch, kit.areaTop() + float(n / 3) * kPitch};
        n++;
        if (!kit.shows(at.y, kSide)) continue;
        // the variant in use speaks for its skin
        const auto worn = std::find_if(f.looks.begin(), f.looks.end(), [&](const Skin* s) { return colorOf(s) == inUse; });
        const Skin* look = worn != f.looks.end() ? *worn : f.looks[0];
        ImGui::PushID(f.name.c_str());
        bool over = false;
        if (kit.zone("skin", at, {kSide, kSide}, &over, HudArt::GunHover, HudArt::MenuClick)) shelf.color = colorOf(look);
        if (over && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left) && !request.reading && colorOf(look) != inUse) {
            say(HudArt::SkinEquip);
            use(weaponName, std::string(colorOf(look)), false);
        }
        ImGui::PopID();
        collectionSquare(at, weaponName, look, isOpen, worn != f.looks.end());
    }
    kit.endArea(std::max(1.f, float((n + 2) / 3) * kPitch - (kPitch - kSide)));
    if (!n) art.text(HudArt::Regular, 10.5f, {kListX, kListY + 10}, "No skin with this name.", MenuKit::cream(.6f));

    // the skin being looked at
    const auto looked = std::find_if(open->looks.begin(), open->looks.end(), [&](const Skin* s) { return colorOf(s) == shelf.color; });
    const Skin* skin = looked == open->looks.end() ? open->looks[0] : *looked;
    const std::string color = colorOf(skin);
    const float stage = kit.width() - kStageEnd - kStageX;
    showcase.show({weaponName, color, weaponName == kKnife}, [&]() -> Showcase::Files {
        const Skin* skin = color.empty() ? nullptr : findSkin(weaponName, color);
        const auto file = weaponFile(weaponName), look = skin ? skinFile(dataFolder, *skin) : std::filesystem::path();
        return {file, look, isCurrent(file) && (!skin || isCurrent(look, "TRAt"))};
    }, {kStageX, 262}, {stage, 536}, time, dt);
    art.text(HudArt::Title, 33, {kStageX, 176}, upper(open->name), MenuKit::cream());
    if (skin && skin->name.size() > open->name.size() + 3)
        art.text(HudArt::Medium, 12, {kStageX + 2, 232}, upper(skin->name.substr(open->name.size() + 2, skin->name.size() - open->name.size() - 3)), MenuKit::cream(.6f));

    if (open->looks.size() > 1) {
        constexpr float kSquare = 60, kApart = 10, kTop = 893;
        art.text(HudArt::Medium, 12, {kStageX, 858}, "VARIANTS", MenuKit::cream());
        for (size_t k = 0; k < open->looks.size(); k++) {
            const std::string its = colorOf(open->looks[k]);
            const ImVec2 at{kStageX + float(k) * (kSquare + kApart), kTop};
            ImGui::PushID(int(k));
            if (kit.zone("variant", at, {kSquare, kSquare}, nullptr, HudArt::MenuHover, HudArt::MenuClick)) shelf.color = its;
            ImGui::PopID();
            art.rect(at, {kSquare, kSquare}, MenuKit::cream(.1f));
            const HudImage* square = pictures.square(weaponName, its);
            if (square) art.image(square, {at.x + 4, at.y + 4}, {kSquare - 8, kSquare - 8});
            else kit.fit(pictures.of(weaponName, its), {at.x + 4, at.y + 4}, {kSquare - 8, kSquare - 8});
            kit.border(at, {kSquare, kSquare}, MenuKit::cream(its == color ? 1.f : kit.warm(.2f, .7f)));
            if (its == inUse) art.rect({at.x, at.y + kSquare + 5}, {kSquare, 3}, MenuKit::green());
        }
    }

    const ImVec2 size{220, 52}, at{kit.width() - 126 - size.x, kListEnd - size.y};
    const bool isWorn = color == inUse;
    if (request.reading) {
        kit.button("READING...", at, size, MenuKit::Look::Plain, false);
        std::string step;
        for (const auto& l : reader.log())
            if (const std::string now = screenLogLine(l); !now.empty()) step = now;
        const std::string what = "Reading " + (request.skinName.empty() ? request.weapon : request.skinName) + " from your VALORANT, only the first time.";
        art.text(HudArt::Regular, 9.75f, {kStageX, 978}, what, MenuKit::cream(.8f));
        art.text(HudArt::Regular, 9, {kStageX, 1000}, kit.shortened(HudArt::Regular, 9, step, stage), MenuKit::cream(.5f));
    } else {
        if (kit.button(isWorn ? "EQUIPPED" : "EQUIP", at, size, isWorn ? MenuKit::Look::Plain : MenuKit::Look::Main, !isWorn, HudArt::SkinEquip)) use(weaponName, color, false);
        if (!weaponNotice.empty()) art.text(HudArt::Regular, 9.75f, {kStageX, 978}, weaponNotice, MenuKit::red());
    }
}

// Whose hands hold every weapon and knife, and whose steps are heard.
void App::collectionAgents() {
    HudArt& art = kit.art;
    if (shelf.agent.empty()) shelf.agent = agentInUse;
    showcase.leaveSkin();
    const float stage = kit.width() - kStageEnd - kStageX;
    showcase.aside(kStageX + stage / 2 - kit.center());
    kit.beginArea("agents", {kListX, 191}, {kListWide, kListEnd - 191});
    int n = 0;
    std::string name;
    for (const Agent& a : agents) {
        const bool isOpen = a.file == shelf.agent;
        if (isOpen) name = a.name;
        const ImVec2 at{kListX + float(n % 3) * kPitch, kit.areaTop() + float(n / 3) * kPitch};
        n++;
        if (!kit.shows(at.y, kSide)) continue;
        if (kit.zone(a.file.c_str(), at, {kSide, kSide}, nullptr, HudArt::AgentHover)) shelf.agent = a.file;
        art.rect(at, {kSide, kSide}, MenuKit::cream((isOpen ? .22f : .07f) + .09f * kit.warm() + .1f * kit.held()));
        kit.fit(art.find("face:" + a.file), {at.x + 3, at.y + 3}, {kSide - 6, kSide - 6});
        kit.border(at, {kSide, kSide}, MenuKit::cream(isOpen ? 1.f : kit.warm(.16f, .6f)));
        if (a.file == agentInUse) art.rect(at, {kSide, 3}, MenuKit::green());
    }
    kit.endArea(std::max(1.f, float((n + 2) / 3) * kPitch - (kPitch - kSide)));
    if (agents.empty())
        kit.paragraph(HudArt::Regular, 10.5f, {kListX, 201}, kListWide, readings.isReading(GameData::Hands) ? "Reading the agents from your VALORANT."
            : "The agents could not be read. See hands.log in the data folder.", MenuKit::cream(.7f));
    else {
        art.text(HudArt::Title, 33, {kStageX, 176}, upper(name), MenuKit::cream());
        kit.fit(art.find("face:" + shelf.agent), {kStageX, 280}, {stage, 500});
        art.text(HudArt::Regular, 10.5f, {kStageX, 917}, "The hands that hold your weapons, and the sound of your steps.", MenuKit::cream(.6f));
        const bool isWorn = shelf.agent == agentInUse, waits = handsLoad.valid();
        if (kit.button(isWorn ? "EQUIPPED" : waits ? "LOADING..." : "EQUIP", {kit.width() - 126 - 220, kListEnd - 52}, {220, 52},
            isWorn || waits ? MenuKit::Look::Plain : MenuKit::Look::Main, !isWorn && !waits, HudArt::AgentChoose)) useHands(shelf.agent);
    }
}
