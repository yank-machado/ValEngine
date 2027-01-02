// Weapons, skins and everything that is read from the game in the background.
#include "app/app.h"
#include "game/ui/language.h"
#include "engine/core/data_versions.h"
#include "engine/core/safe_file.h"
#include <random>
#include <utility>

namespace {
    // True once every interval seconds.
    bool isTime(double& last, double time, double interval = .5) {
        if (time - last <= interval) return false;
        last = time;
        return true;
    }

    // A line for the tests: which face, its surface, where, and the part of the damage left behind it.
    std::string describe(const Bullet& b, const Touch& t) {
        static constexpr const char* kKinds[] = {"first", "first_stops", "next", "next_stops", "exit"};
        char line[96];
        std::snprintf(line, sizeof line, "%s surface %d at %.1f left %.3f\n", kKinds[t.kind], t.surface, t.dist, b.path.left(t.dist));
        return line;
    }
}

int App::slotOf(const std::string& n) {
    const WeaponInfo* i = findWeapon(n);
    return i && std::string(i->category) == "Sidearms" ? 1 : 0;
}

bool App::isCurrent(const std::filesystem::path& p, const char* version) {
    return hasVersion(p, version);
}

std::vector<Skin>& App::skinsOf(const std::string& n) {
    auto i = skins.find(n);
    if (i == skins.end()) i = skins.emplace(n, loadSkins(dataFolder / (n + ".skins"))).first;
    return i->second;
}

const Skin* App::findSkin(const std::string& n, const std::string& color) {
    for (const Skin& k : skinsOf(n))
        if (k.color == color) return &k;
    return nullptr;
}

void App::saveLoadout() {
    if (test.on) return;
    const std::filesystem::path fresh = dataFolder / L"loadout.txt.tmp";
    std::ofstream f(fresh);
    f << "weapon\t" << wantedWeapon << "\nother\t" << loadout[size_t(1 - slotOf(wantedWeapon))] << '\n';
    f << "hands\t" << agentInUse << '\n';
    for (const auto& [n, c] : skinInUse)
        if (!c.empty()) f << n << '\t' << c << '\n';
    f.close();
    if (f) settleFile(fresh, dataFolder / L"loadout.txt");
}

// A skin whose file was deleted, or is of another version, goes back to the common look: opening the game never reads skins, only
// choosing one does.
void App::readSavedLoadout() {
    std::ifstream f(dataFolder / L"loadout.txt");
    for (std::string l; std::getline(f, l);) {
        const size_t t = l.find('\t');
        if (t == l.npos) continue;
        const std::string n = l.substr(0, t), c = l.substr(t + 1);
        if (n == "weapon" || n == "other") {
            if (findWeapon(c)) {
                loadout[size_t(slotOf(c))] = c;
                if (n == "weapon") wantedWeapon = c;
            }
        } else if (n == "hands") agentInUse = c;
        else if (findWeapon(n) || n == kKnife)
            if (const Skin* k = findSkin(n, c); k && isCurrent(skinFile(dataFolder, *k), "TRAt")) skinInUse[n] = c;
    }
}

void App::use(const std::string& n, const std::string& color, bool take) {
    const Skin* k = color.empty() ? nullptr : findSkin(n, color);
    weaponNotice.clear();
    request = {n, k ? color : "", false, take};
    std::vector<std::string> args;
    if (!isCurrent(weaponFile(n))) args = {"weapons", textOf(dataFolder), n};
    else if (k && (!isCurrent(skinFile(dataFolder, *k), "TRAt")
        // chosen in the Collection, a skin that an update changed is read again first
        || (!take && refreshes() && !refresher.wasTried(skinName(*k)) && DataVersions::current().isOld(dataFolder, skinName(*k)))))
        args = {"skin", textOf(skinFile(dataFolder, *k)), k->color, k->level};
    if (!args.empty()) {
        if (reader.init(args)) request.reading = true;
        else {
            weaponNotice = reader.available() ? tr("Wait for the current read to finish.")
                : tr("The game file reader was not found.");
            request = {};
        }
        return;
    }
    if (!take && n != kKnife && n != wantedWeapon) {
        // it wears it when it comes to the hand
        skinInUse[n] = request.color;
        saveLoadout();
        request = {};
        return;
    }
    // Phaseguard and Recon: the pieces are rolled when the weapon is born (on purchase), not on each equip. Each grip has its own
    // file, name.weapon, name~1.weapon..., and the side piece is another roll, among the ones inside it.
    std::filesystem::path skinPath;
    unsigned side = 0;
    if (k) {
        std::vector<std::filesystem::path> op{skinFile(dataFolder, *k)};
        for (int i = 1; i < 8; i++) {
            auto q = op[0];
            q.replace_extension();
            q += L"~" + std::to_wstring(i) + L".weapon";
            if (!isCurrent(q, "TRAt")) break;
            op.push_back(q);
        }
        static std::mt19937 dice{std::random_device{}()};
        auto& mine = born[n];
        if (mine.color != k->color) mine = {k->color, unsigned(dice()), unsigned(dice())};
        if (test.hasPieces) mine.grip = test.grip, mine.side = test.side;
        skinPath = op[mine.grip % op.size()];
        side = mine.side;
    }
    if (n == kKnife) {
        knife.ask(renderer, n, weaponFile(n).wstring(), skinPath.wstring());
        if (take) hand = 2;
        skinInUse[n] = request.color;
        saveLoadout();
        request = {};
        return;
    }
    weapon.ask(renderer, n, weaponFile(n).wstring(), skinPath.wstring(), side);
    wantedWeapon = n;
    if (take) hand = slotOf(n);
    loadout[size_t(slotOf(n))] = n;
    skinInUse[n] = request.color;
    saveLoadout();
    request = {};
}

void App::startWeapons() {
    hasWeapons = !options.map.empty() && weapon.init(renderer, weaponError);
    if (!hasWeapons) return;
    // the tests need the same bullets every time
    if (!test.on) weapon.seed(std::random_device{}());
    if (!test.on) readSavedLoadout();
    else if (findWeapon(test.weapon))
        wantedWeapon = test.weapon;
    if (test.on && !test.trace.empty()) {
        traceFile.open(test.folder / L"trace.txt");
        weapon.traceOut = &traceFile;
        weapon.shortTrace = test.trace[0] == '2';
    }
    if (test.on && !test.skin.empty() && test.weapon != kKnife)
        weapon.ask(renderer, wantedWeapon, weaponFile(wantedWeapon).wstring(), std::filesystem::path(test.skin).wstring(), test.side);
    else use(wantedWeapon, std::string(skinInUse[wantedWeapon]));
    if (!request.reading && weapon.receive(sound, weaponError, true) != 1) {
        if (test.on) weaponNotice = "ERROR " + weaponError;
        message(weaponError, "Weapon not loaded", MB_ICONWARNING);
    }
    if (test.on && !test.request.empty() && test.weapon != kKnife)
        for (const Skin& k : skinsOf(wantedWeapon))
            if (k.name == test.request) {
                use(wantedWeapon, k.color);
                break;
            }
}

// The knife comes with the skin chosen before.
void App::requestKnife() {
    std::string c = test.on ? "" : skinInUse[kKnife];
    if (test.on && test.weapon == kKnife && !test.request.empty())
        for (const Skin& s : skinsOf(kKnife))
            if (s.name == test.request) c = s.color;
    const Skin* k = c.empty() ? nullptr : findSkin(kKnife, c);
    std::wstring skin = test.on && test.weapon == kKnife ? std::filesystem::path(test.skin).wstring() : L"";
    if (k && isCurrent(skinFile(dataFolder, *k), "TRAt")) skin = skinFile(dataFolder, *k).wstring();
    knife.ask(renderer, kKnife, weaponFile(kKnife).wstring(), skin);
}

void App::startKnife() {
    if (hasWeapons && knife.init(renderer, knifeError)) {
        knife.traceOut = weapon.traceOut;
        knife.shortTrace = weapon.shortTrace;
        const bool current = isCurrent(weaponFile(kKnife));
        if (current) requestKnife();
        std::error_code e;
        if (!readings.isReading(GameData::Knife) && (!current || !std::filesystem::exists(dataFolder / L"Knife.skins", e)))
            readings.start(GameData::Knife, {kKnife});
    }
    if (test.on && test.weapon == kKnife) {
        knife.receive(sound, knifeError, true);
        hand = 2;
        weapon.store(sound);
    }
}

// The hands come with the first image. Without their files, those of the weapon file stay until the reading ends.
void App::startHands() {
    if (!hasWeapons) return;
    agents = loadAgents(handsFolder);
    if (test.on)
        for (const Agent& a : agents)
            if (a.name == test.hands || a.file == test.hands) agentInUse = a.file;
    if (agents.empty() || !isCurrent(handsFile(handsFolder, agentInUse), kHandsVersion)) {
        readings.start(GameData::Hands);
        return;
    }
    useHands(agentInUse);
    handsLoad.wait();
    pollHands();
}

const char* App::agentName() const {
    for (const Agent& a : agents)
        if (a.file == agentInUse) return tr(a.name.c_str());
    return tr("Jett");
}

void App::useHands(const std::string& agent) {
    if (handsLoad.valid()) return;
    agentLoading = agent;
    handsLoad = std::async(std::launch::async, [d = renderer.dev(), file = handsFile(handsFolder, agent)] { return readHands(d, file); });
}

void App::pollHands() {
    if (readings.poll(GameData::Hands, time) == 1) {
        agents = loadAgents(handsFolder);
        useHands(agentInUse);
    }
    if (!handsLoad.valid() || handsLoad.wait_for(std::chrono::seconds(0)) != std::future_status::ready) return;
    try {
        weapon.hands = knife.hands = handsLoad.get();
        if (std::exchange(agentInUse, agentLoading) != agentLoading) saveLoadout();
        if (!gameHud.art.ready() && !readings.isReading(GameData::Hud)) {
            if (hasCurrent(dataFolder, GameData::Hud)) loadHud();
            else readings.start(GameData::Hud);
        }
        surfaceSounds.use(agentInUse);
    } catch (const std::exception& e) {
        weaponNotice = std::string(tr("Could not use these hands: ")) + e.what();
    }
}

void App::loadHud() {
    if (!program.hud) program.hud = HudArt::read(renderer.dev(), hudFile, hudError);
    if (!program.hud) return;
    gameHud.art.use(program.hud);
    countdown.load(gameHud.art.sounds[HudArt::CountdownSound]);
    if (std::string e; program.menuSounds.empty() && program.menuSound.init(e))
        program.menuSounds.assign(gameHud.art.sounds.begin() + HudArt::MenuHover, gameHud.art.sounds.end());
}

// Agents come one by one, from the first extraction and from the disk.
void App::pollAgents() {
    if (!botRenderer.isReady()) return;
    AgentPool& pool = botRenderer.agents;
    if (readings.poll(GameData::Agents, time)) pool.refresh();
    pool.wear(agentInUse);  // the body of the player is seen when it falls, with bots or without them
    pool.apart = deathmatch() && test.agent.empty() ? agentInUse : "";
    if (!mode->hasBots(settings)) return;
    std::vector<int> used;
    for (const Bot& b : bots.list)
        if (b.exists || (bots.rules.everyone && b.agent >= 0)) used.push_back(b.agent);
    pool.step(used, bots.rules.living, test.on && elapsed() < 1);  // a test starts with every agent ready
    bots.agents = pool.bodies();
    for (int i = 0; i < int(bots.agents.size()); i++)
        if (const AgentBody* a = pool.at(i)) {
            surfaceSounds.expect(a->file);
            if (narrates()) narrator.expect(a->file);
        }
}

void App::readStatsFile() {
    try { statsOf = readStats(statsFile); } catch (const std::exception&) { statsOf.clear(); }
    bots.arm(statsOf);
}

void App::connectImpacts() {
    if (!impactsRead && !impacts.init(renderer, impactsFile.wstring(), impactsError)) return;
    weapon.crosses = [this](const World& world, const Vec3& from, const Vec3& dir, float range) {
        return crossWalls(world, from, dir, range, impacts.walls(), impacts.force(weapon.name()));
    };
    bots.crosses = [this](const World& world, const Vec3& from, const Vec3& dir, float range, BotGun gun) {
        return crossWalls(world, from, dir, range, impacts.walls(), impacts.force(gunName(gun)));
    };
    weapon.onImpact = [this](const Bullet& b, const Touch& touch) {
        impacts.wall(b.from, b.dir, touch, weapon.name(), weapon.skinColor(), weapon.skinEffects());
        if (hasSound) surfaceSounds.impact(sound, touch.kind, touch.surface, touch.dist, 0);
        if (test.on) bulletLog += describe(b, touch);
    };
}

void App::connectSurfaces() {
    if (!surfaceSounds.init(surfacesFolder)) return;
    footsteps.pace = bots.pace = surfaceSounds.pace;
    footsteps.landing = bots.landing = surfaceSounds.landing;
    surfaceSounds.keepsList = test.on;
}

void App::startReaders() {
    std::error_code e;
    if (hasWeapons) {
        readStatsFile();
        if (statsOf.size() != catalog().size()) readings.start(GameData::Stats);
        if (hasCurrent(dataFolder, GameData::Impacts)) connectImpacts();
        else readings.start(GameData::Impacts);
        surfaceSounds.use(agentInUse);
        if (SurfaceSounds::isCurrent(surfacesFolder)) connectSurfaces();
        else readings.start(GameData::Surfaces);
        if (std::filesystem::exists(bannersFolder / L"list.txt", e)) banner.init(renderer.dev(), bannersFolder, bannerError);
        else readings.start(GameData::Banners);
    }
    banner.skull(settings.skull > 0);
    // the banners are there but the skull is not: reads only it
    if (hasWeapons && !readings.isReading(GameData::Banners) && !std::filesystem::exists(bannersFolder / L"tex" / L"Base_Emblem.mature.tex", e)) {
        readings.startWith(GameData::Banners, {"skull", textOf(dataFolder)});
        readingSkull = readings.isReading(GameData::Banners);
    }
}

// Existing installations already have the base .skins lists. Read optional text on demand,
// prioritizing the open weapon, and pick up each new local file without restarting the game.
void App::pollSkinText() {
    if (!hasWeapons || !isTime(checkedSkinText, time, .25)) return;
    if (skinTextReader.running()) {
        const int result = skinTextReader.check();
        const auto& log = skinTextReader.log();
        constexpr std::string_view ready = "Skin text ready: ";
        for (; skinTextLines < log.size(); ++skinTextLines) {
            const auto& line = log[skinTextLines];
            const auto at = line.find(ready);
            if (at == line.npos) continue;
            const auto name = line.substr(at + ready.size());
            skins.erase(name);
            if (shelf.weapon == name) previousFilter.clear();
        }
        if (result != 0) skins.clear();  // also pick up files if a log line was missed
        return;
    }
    if (triedSkinText || extracting == 0) return;
    const bool collection = ui.menuOpen && page == CollectionPage && !shelf.weapon.empty();
    if (!collection && !inChinese()) return;
    const auto& first = collection ? shelf.weapon : wantedWeapon;
    if (!needsSkinText(dataFolder / (first + ".skins"))) return;
    triedSkinText = true;  // missing language packs must not start a reader every frame
    skinTextLines = 0;
    skinTextReader.init({"skin-text", textOf(dataFolder), first});
}

void App::pollReaders() {
    pollSkinText();
    if (extracting == 0 && isTime(extractionChecked, time)) {
        extracting = extractor.check();
        progress(extractor.log(), extraction);
        if (extracting == 1) {
            skins.clear();
            triedSkinText = false;
        }
    }
    if (request.reading && isTime(readChecked, time, .1)) {
        const int r = reader.check();
        if (r == 1) {
            skins.erase(request.weapon);
            // it was read now, whatever its version says: a reader older than this program would make it be read forever
            if (const Skin* k = findSkin(request.weapon, request.color); k && isCurrent(skinFile(dataFolder, *k), "TRAt")) refresher.tried(skinName(*k));
            use(request.weapon, request.color, request.take);
            if (request.reading) {
                weaponNotice = tr("The read finished without creating the file.");
                request = {};
            }
        } else if (const Skin* k = r == 2 ? findSkin(request.weapon, request.color) : nullptr; k && isCurrent(weaponFile(request.weapon)) && isCurrent(skinFile(dataFolder, *k), "TRAt")) {
            refresher.tried(skinName(*k));
            use(request.weapon, std::string(request.color), request.take);
            weaponNotice = tr("This skin could not be updated, and stays as it was.");
        } else if (r == 2) {
            weaponNotice = tr("The read failed. See the log below.");
            request = {};
        }
    }
    // a collection that fails does not take down the others
    if (readings.poll(GameData::Banners, time).value_or(0)) {
        std::error_code eA;
        if (std::exchange(readingSkull, false)) {
            banner.skull(false);
            banner.skull(settings.skull > 0);
        } else if (std::filesystem::exists(bannersFolder / L"list.txt", eA))
            banner.init(renderer.dev(), bannersFolder, bannerError);
    }
    if (banner.isReady() && weapon.ready()) {
        const std::string color = hand == 2 || abilityInHand() ? "" : weapon.skinColor();
        if (!readings.isReading(GameData::Banners)) {
            if (banner.knows(color)) banner.prepare(color);
            else if (!listRebuilt) {
                listRebuilt = true;
                readings.startWith(GameData::Banners, {"banner-list", textOf(dataFolder)});
            } else banner.prepare("");
        }
    }
    if (readings.poll(GameData::Stats, time) == 1) readStatsFile();
    if (readings.poll(GameData::Impacts, time) == 1) connectImpacts();
    if (readings.poll(GameData::Hud, time) == 1) loadHud();
    if (readings.poll(GameData::Sky, time) == 1) {
        skyRead = true;
        openBackdrop();
    }
    if (readings.poll(GameData::Surfaces, time).value_or(0)) connectSurfaces();
    if (knife.ready()) surfaceSounds.expectKnife(knife.hitSound());
    surfaceSounds.update();
    readings.poll(GameData::Voices, time);
    pollVoices();
    if (readings.poll(GameData::Knife, time) == 1) {
        skins.erase(kKnife);
        if (isCurrent(weaponFile(kKnife))) requestKnife();
    }
    if (static double mapsChecked = 0; isTime(mapsChecked, time, .2)) {
        // an old map opens wrong, and they are few: they do not wait for the skins
        if (refreshes()) mapReads.renew();
        mapReads.step();
    }
    pollRefresher();
}

void App::pollRefresher() {
    if (!refreshes() || !hasWeapons) return;
    if (static double checked = 0; elapsed() < 2 || !isTime(checked, time)) return;
    const auto fileOf = [](const std::string& n) { return n + ".weapon"; };
    std::vector<std::string> first{fileOf(wantedWeapon)};
    const auto addSkin = [&](const std::string& n) {
        const auto worn = skinInUse.find(n);
        if (const Skin* k = worn == skinInUse.end() || worn->second.empty() ? nullptr : findSkin(n, worn->second)) first.push_back(skinName(*k));
    };
    addSkin(wantedWeapon);
    for (const std::string& n : {loadout[0], loadout[1], std::string(kKnife)}) {
        first.push_back(fileOf(n));
        addSkin(n);
    }
    first.push_back("hands/" + agentInUse + ".hands");
    for (const auto& w : catalog()) addSkin(w.name);
    refresher.step(first, request.reading || extracting == 0 || mapReads.isReading() || readings.isReading(GameData::Spike) || readings.isReading(GameData::Abilities) || !readings.names().empty());

    // in the hand, they change while the menu is open, never in the middle of a fight; the rest, when the next place opens
    if (playing() || request.reading || refresher.fresh.empty()) return;
    const auto changes = [&](const std::string& n) {
        const auto worn = skinInUse.find(n);
        const Skin* k = worn == skinInUse.end() || worn->second.empty() ? nullptr : findSkin(n, worn->second);
        const std::string skin = k ? skinName(*k) : "";
        if (refresher.waitsFor(fileOf(n)) || refresher.waitsFor(skin)) return;
        if (!(refresher.fresh.erase(fileOf(n)) + refresher.fresh.erase(skin))) return;
        skins.erase(n);
        triedSkinText = false;
        for (Weapon* w : {&weapon, &knife}) w->forget(n);
        showcase.forget(n);
        if (n == kKnife || n == wantedWeapon) use(n, std::string(skinInUse[n]), false);
    };
    for (const auto& w : catalog()) changes(w.name);
    changes(kKnife);
    if (refresher.fresh.erase("hands/" + agentInUse + ".hands")) useHands(agentInUse);
}

// What leaves the hand goes quiet and what comes in starts its equip, before either of them acts.
void App::changeHand() {
    if (previousHand == hand) return;
    lastHand = previousHand;
    if (hand == 2) {
        weapon.store(sound);
        knife.unholster();
    } else if (previousHand == 2)
        knife.store(sound);
    previousHand = hand;
}

void App::pollWeapons() {
    if (!hasWeapons) return;
    pollHands();
    pollAgents();
    const int k = knife.receive(sound, knifeError);
    if (k == 1 && hand != 2) knife.store(sound);
    if (k == 2) weaponNotice = tr("Could not use it: ") + knifeError;
    changeHand();
    std::string e;
    const int r = weapon.receive(sound, e);
    if (r == 1) {
        measures.swaps++;
        listRebuilt = false;
    }
    if (r == 2) weaponNotice = tr("Could not use it: ") + e;
    if (test.on && findWeapon(test.swapTo) && elapsed() > 1 && wantedWeapon != test.swapTo) use(test.swapTo, "");
}
