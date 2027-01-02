// The menu over the match, which is also the main menu: the bar with its pages, and the page of the match itself. Each other page has
// a file of its own.
#include "app/app.h"
#include "game/settings/valorant_config.h"
#include "game/ui/language.h"
#include <algorithm>
#include <cctype>
#include <cstdio>
#include <iterator>

void App::say(MenuKit::Cue cue) {
    if (test.on) cuesSaid += std::to_string(int(cue)) + ' ';
    if (const size_t k = size_t(cue - HudArt::MenuHover); cue >= HudArt::MenuHover && k < program.menuSounds.size()) program.menuSound.play(program.menuSounds[k]);
}

void App::menuSounds() {
    if (!program.menuSounds.empty()) program.menuSound.update(test.on ? test.volume : settings.volume);
    if (!level.isMenu && ui.menuOpen != menuWasOpen) say(ui.menuOpen ? HudArt::PanelOpen : HudArt::PanelClose);
    const bool shops = ui.shopOpen && !ui.menuOpen;
    if (shops != shopWasOpen) say(shops ? HudArt::ShopOpen : HudArt::ShopClose);
    menuWasOpen = ui.menuOpen;
    shopWasOpen = shops;
}

void App::drawMenu() {
    struct Entry {
        const char* name;
        int page;
        void (*draw)(App&);
    };
    static constexpr Entry kEntries[]{{"MATCH", MatchPage, [](App& a) { a.level.isMenu ? a.playPage() : a.matchPage(); }},
        {"COLLECTION", CollectionPage, [](App& a) { a.collectionPage(); }},
        {"GENERAL", GeneralPage, [](App& a) { a.generalPage(); }},
        {"CONTROLS", ControlsPage, [](App& a) { a.settingsTabs.controls(a.subpage[ControlsPage]); }},
        {"CROSSHAIR", CrosshairPage, [](App& a) { a.crosshairTab.draw(a.subpage[CrosshairPage]); }},
        {"VIDEO", VideoPage, [](App& a) { a.settingsTabs.video(); }},
        {"AUDIO", AudioPage, [](App& a) { a.settingsTabs.audio(a.hasSound, a.soundError, [&a] { a.hitSound(Judgement::Perfect); }); }},
        {"PROGRESS", TrainingTab, [](App& a) { a.trainingPage(); }},
        {"MODS", ModsPage, [](App& a) { a.modsPage(); }}};
    const bool playing = level.isMenu && page == MatchPage;
    kit.begin("menu", 0);  // the room is behind it; over a match, some of the match is still seen
    showcase.empty();
    std::vector<const char*> names;
    // The room used to preview the interface has no collection or game assets.
    std::vector<int> pages;
    int selected = 0;
    for (const Entry& e : kEntries) {
        if (options.preview && e.page == CollectionPage) continue;
        if (page == e.page) selected = int(names.size());
        pages.push_back(e.page);
        names.push_back(e.page == MatchPage && level.isMenu ? tr("PLAY") : tr(e.name));
    }
    if (kit.tabs(names, selected)) {
        page = pages[size_t(selected)];
        ui.captureAction = -1;
    }
    std::string where = tr("BACK");  // in the Collection, it says what is open
    if (page == CollectionPage) where = shelf.agents ? tr("AGENT") : shelf.weapon.empty() ? tr("COLLECTION") : shelf.weapon == kKnife ? tr("MELEE") : tr(shelf.weapon);
    where = upperCase(where);
    const bool inside = page == CollectionPage && (!shelf.weapon.empty() || shelf.agents);
    if (!playing && kit.back(where.c_str())) {
        if (inside) {
            shelf.weapon.clear();
            shelf.agents = false;
        } else if (level.isMenu) page = MatchPage;
        else ui.menuOpen = false;
    }
    const auto closes = [&] {
        if (level.isMenu) page = MatchPage;
        else ui.menuOpen = false;
    };
    // apart from the page: it stays where it is when the page changes
    if (!playing && !inside
        && kit.bottom(level.isMenu ? tr("BACK TO PLAY") : page == MatchPage ? tr("RESUME") : page == CollectionPage ? tr("CLOSE COLLECTION") : page == TrainingTab ? "CLOSE PROGRESS" : tr("CLOSE SETTINGS"), 0, MenuKit::Look::Main)) closes();

    // what was seen goes away before what was chosen comes
    constexpr double kLeaves = .07;
    const View wanted{page, subpage, shelf};
    if (time - seenAt > .1 || wanted.key() == seen.key() || (leftAt >= 0 && time - leftAt >= kLeaves)) {
        if (wanted.key() == seen.key() && leftAt >= 0) keepsSubtabs = false;
        seen = wanted;
        leftAt = -1;
    } else if (leftAt < 0) {
        leftAt = time;
        keepsSubtabs = wanted.whole() == seen.whole();
    }
    seenAt = time;
    const bool leaves = leftAt >= 0;
    if (leaves) {
        page = seen.page;
        subpage = seen.subpage;
        shelf = seen.shelf;
    }
    const int current = page;
    if (page != CollectionPage || (shelf.weapon.empty() && !shelf.agents)) showcase.leaveSkin();
    kit.body(seen.key(), false, leaves ? float((time - leftAt) / kLeaves) : 0, keepsSubtabs);
    if (leaves) ImGui::BeginDisabled();
    kEntries[current].draw(*this);
    if (leaves) {
        ImGui::EndDisabled();
        page = wanted.page;
        subpage = wanted.subpage;
        shelf = wanted.shelf;
    } else if (kit.picked() >= 0) subpage[size_t(current)] = kit.picked();
    if (const std::string now = readingLine(); !now.empty())
        kit.art.text(HudArt::Regular, 9, {24, 1050}, now, MenuKit::cream(.5f));
    kit.end();
}

void App::go(const std::wstring& map, const std::filesystem::path& toPlay, bool toDeathmatch, bool toHorde) {
    if (editor) editor->save();
    if (map != L"Menu") say(HudArt::MapEntered);  // it goes on while the place opens
    program.next = Program::Next{.map = map, .drill = toPlay, .horde = toHorde, .deathmatch = toDeathmatch};
    ui.quit = true;
}

void App::restartMatch() {
    backToStart();
    stepTime = 0;
    ui.menuOpen = false;
    if (weapon.ready()) weapon.reset();
    if (rhythm) rhythm->restart();
    weapon.clearKills();
    restartBots();
}

// The column on the left: what is being played and the ways out of it.
void App::matchSide() {
    const std::string title = upperCase(drill || editor ? drillTitle : levelTitle());
    kit.sideTitle(editor ? tr("EDITING") : tr("PLAYING"), title);
    if (!editor && kit.side(tr("RESTART"))) restartMatch();
    if (!options.preview && kit.side(tr("CHANGE MODE"))) go(L"Menu");
    if (kit.side(tr("QUIT GAME"))) kit.ask("quit");
    if (!options.preview) updateButton(true);
    kit.sideGap(18);
    if (kit.confirm("quit", tr("QUIT GAME"), tr("Close ValEngine? Your settings and your weapons are saved."), tr("QUIT"))) ui.quit = true;
}

void App::matchPage() {
    matchSide();
    if (!hasWeapons) return;
    const char* own = rhythm ? tr("SONGS") : editor ? tr("DRILL") : takesDrills() ? tr("ATTACK") : level.isSkinsRange ? tr("BOTS") : nullptr;
    std::vector<const char*> names;
    if (own) names.push_back(own);
    const bool hasOptions = takesDrills() && !editor;
    if (hasOptions) names.insert(names.end(), {tr("DEFENSE"), "HORDE", tr("DEATHMATCH"), tr("OPTIONS")});
    names.push_back(tr("SKIN TEST"));
    int& sub = subpage[MatchPage];
    sub = std::clamp(sub, 0, int(names.size()) - 1);
    kit.subtabs(names, sub);
    if (sub == int(names.size()) - 1) return skinTestRows();
    if (hasOptions && sub == kHordeTab) return hordePage();
    if (hasOptions && sub == kHordeTab + 1) return deathmatchPage();
    if (hasOptions && sub == kHordeTab + 2) {
        kit.beginList("options", MenuKit::kUnderSubtabs);
        kit.section(tr("DRILLS"));
        drillRows();
        trainingRows();
        return kit.endList();
    }
    if (rhythm) {
        if (rhythm->drawSongs(kit, settings)) ui.menuOpen = false;
        return;
    }
    if (takesDrills()) return drillsPage();
    kit.beginList("match", MenuKit::kUnderSubtabs);
    rangeRows();
    trainingRows();
    kit.endList();
}

void App::abilityRow() {
    kit.onOff(tr("Infinite Abilities"), settings.endlessAbilities,
        tr("Off, abilities are spent and recharge as they do in a match. On, they never run out."));
}

void App::rangeRows() {
    kit.section(tr("BOTS"));
    std::vector<std::string> guns{tr("Random")};
    for (int g = 0; g < kBotGuns; g++) guns.push_back(tr(gunName(BotGun(g))));
    int gun = int(settings.botsGun) + 1;
    if (kit.dropdown(tr("Weapon"), gun, guns)) {
        settings.botsGun = float(gun - 1);
        restartBots();
    }
    kit.onOff(tr("Armor"), settings.botsArmor);
    kit.onOff(tr("Show Hitboxes"), settings.botsHitboxes);
    abilityRow();
}

// What some skins react to, without playing a whole match.
void App::skinTestRows() {
    auto& q = Weapon::match;
    Weapon& inHand = hand == 2 ? knife : weapon;
    kit.beginList("skin test", MenuKit::kUnderSubtabs);
    kit.section(tr("KILLS"));
    kit.onOff(tr("Loop Kills From 1 to 5"), settings.loopKills, tr("After the ace, the next kill is the first again. Off: the kills keep counting up."));
    if (inHand.ready())
        if (const int which = kit.actions(tr("Simulate a kill with what is in the hand"), "", {tr("KILL"), tr("HEADSHOT"), tr("RESET")}); which == 2) weapon.clearKills();
        else if (which >= 0) {
            ui.menuOpen = false;
            q.victim = botRenderer.agents.anyPortrait();
            celebrateKill(inHand, which == 1);
        }
    kit.section(tr("MATCH STATE THAT SOME SKINS REACT TO"));
    kit.onOff(tr("MVP: Leading in Kills"), q.mvp);
    kit.onOff(tr("Round Has Started"), q.started);
    kit.onOff(tr("Next Kill Is the Last of the Round"), q.last);
    kit.slider(tr("Kills in the Match"), q.total, 0, 40);
    kit.slider(tr("Kills This Round"), q.inRound, 0, 10);
    kit.endList();
}

void App::generalPage() {
    settingsTabs.general([this] { banner.skull(settings.skull > 0); }, [this] { importValorantSettings(); },
        time - settingsNoticeAt < 10 ? settingsNotice : "");
}

void App::importValorantSettings() {
    ValorantImport imported;
    std::string error;
    if (!importLatestValorantConfig(settings, imported, error)) {
        settingsNotice = tr(error);
        settingsNoticeAt = time;
        return;
    }
    if (!test.on && !settingsFile.empty()) saveSettings(settings, settingsFile);
    char sensBuf[32];
    std::snprintf(sensBuf, sizeof sensBuf, "%.3g", double(settings.sens));
    std::string summary = tr("Imported from VALORANT: ");
    if (imported.sens) summary += tr("sens ") + std::string(sensBuf);
    if (imported.crosshairs > 0)
        summary += (imported.sens ? ", " : "") + std::to_string(imported.crosshairs)
            + (imported.crosshairs == 1 ? tr(" crosshair") : tr(" crosshairs"));
    if (imported.keys > 0)
        summary += (imported.sens || imported.crosshairs > 0 ? ", " : "") + std::to_string(imported.keys)
            + (imported.keys == 1 ? tr(" custom key") : tr(" custom keys"));
    if (!imported.sens && imported.crosshairs == 0 && imported.keys == 0) summary += tr("settings updated");
    summary += ".";
    settingsNotice = std::move(summary);
    settingsNoticeAt = time;
}
