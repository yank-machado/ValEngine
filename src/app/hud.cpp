// What is drawn over the image while playing: crosshair, HUD of the game, bots' hitboxes and scoreboard. The look is in hud_style.h.
#include "app/app.h"
#include "game/ui/language.h"
#include "app/crosshair_view.h"
#include "app/hud_style.h"
#include <algorithm>
#include <cmath>
#include <cstdio>

namespace {
    ImVec2 screenSize() { return ImGui::GetIO().DisplaySize; }
}

void App::drawHud() {
    weapon.tracers = settings.tracers > 0;
    weapon.leftHanded = knife.leftHanded = settings.leftHanded > 0;
    weapon.noScopeDot = weapon.ready() && slotOf(weapon.name()) == 0
        && std::string(findWeapon(weapon.name())->category) == "Sniper Rifles";
    if (editor) {
        if (!ui.menuOpen && gameHud.art.ready()) {
            gameHud.begin(screenSize(), time);
            const auto key = [&](Action a) { return settings.keys.t[a][0] ? settings.keys.t[a][0] : settings.keys.t[a][1]; };
            editor->draw(gameHud, viewCamera(), renderer.aspect(), {key(ActRestart), key(ActWalk), key(ActJump), key(ActCrouch)});
        }
        return;
    }
    if (settings.showCrosshair > 0 && !bots.fallen && !mods.grabs && !mods.view && !(mods.rules[RuleNoCrosshair] > 0)) hudCrosshair();
    if (settings.showHud <= 0 || mods.rules[RuleNoHud] > 0) {
        if (gameHud.art.ready()) {
            gameHud.begin(screenSize(), time);
            if (settings.showHud > 0) drawMods();
            hudChat();
        }
        return;
    }
    if (rhythm) rhythm->drawHud(dpi);
    if (gameHud.art.ready()) {
        gameHud.begin(screenSize(), time);
        if (const float dark = darkness(); dark > 0) gameHud.art.rect({0, 0}, {gameHud.art.width(), 1080}, {0, 0, 0, dark});
        hudPixels();
        if (!rhythm) hudGame();
        hudTop();
        hudShots();
        gameHud.drawVersion(options.version);
        hudChat();
        if (valid[ActScoreboard]) hudBoard();
        drawMods();
    }
    if (botsActive() && settings.botsHitboxes > 0) hudHitboxes();
    if (settings.showHud > 0 && settings.showInfo > 0) hudInfo();
}

// How narrow what is drawn on the screen has to be, to have the shape of the world when the window stretches it.
float App::squeeze() const { return renderer.screenWidth() / renderer.screenHeight() / renderer.aspect(); }

void App::hudCrosshair() {
    ImDrawList* dl = ImGui::GetBackgroundDrawList();
    const ImVec2 screen = screenSize();
    const Crosshair& profile = settings.crosshair();
    const float px = screen.y * .5f / (std::tan(camera.fovH * .00872664626f) * 9 / 16);  // as in cameraMatrix
    const auto pixels = [&](float degrees) { return std::tan(degrees * .0174532925f) * px; };
    ImVec2 center{screen.x / 2, screen.y / 2};
    if (!weaponInHand()) {
        drawCrosshair(dl, profile.layerFor(false), center, 0, 0, 0, 1, false);
        return;
    }
    const bool aiming = weapon.aiming() > .5f;
    if (weapon.hasScope() && aiming) {
        const ScopeCrosshair& l = profile.scope;
        // The game's dot material (Sniper_Dot_MAT) is off with any spread at all: it only shows when the shot goes dead straight.
        const Weapon::AimError now = weapon.aimError();
        if (weapon.scope() && weapon.noScopeDot && l.point && l.size > 0 && now.shot + now.movement < 1e-3f) drawScopeDot(dl, l, center, screen.y);
        return;
    }
    const Weapon::AimError e = weapon.aimError();
    const std::string& name = weapon.name();
    const Deviation q = weapon.beyondCamera();
    center.x += pixels(q.lateral) * squeeze();
    center.y -= pixels(q.vertical);
    drawCrosshair(dl, profile.layerFor(aiming), center, pixels(openness(weaponJump(name), e.shot, e.sinceShot, e.fireRate)),
        pixels(e.movement), pixels(e.minimum), profile.fadeOnShot ? weapon.crosshairOpacity() : 1,
        roundCrosshair(name) && !profile.primaryForAll);
}

std::string App::nameOf(const std::string& file) const {
    for (const Agent& a : agents)
        if (a.file == file) return tr(a.name);
    return file;
}

GameHud::Fighter App::fighter(int agent) const {
    if (agent < 0) return {tr("Me"), agentInUse, true};
    const AgentBody* a = botRenderer.agents.at(agent);
    return a ? GameHud::Fighter{nameOf(a->file), a->file} : GameHud::Fighter{tr("Bot"), ""};
}

Vitals App::lifeAndArmor() const { return vitalsOf(life, mended); }

// Where nobody is hurt, the life stays full.
void App::hudGame() {
    const Vec3 eye = camera.eye;
    gameHud.drawDamage(eye, yaw);
    gameHud.drawWeak(alive && lifeAndArmor().health < GameHud::kWeak);
    if (alive) gameHud.drawDanger(eye, yaw, 2 / .0174532925f * std::atan(std::tan(camera.fovH * .00872664626f) * 9 / 16 * renderer.aspect()));
    const auto [health, armor] = lifeAndArmor();
    if (alive) gameHud.drawLife(health + (usesAbilities() ? abilities->extra : 0), armor, 50);
    if (weaponInHand() && alive && !mode->endlessMagazine(settings))
        gameHud.drawAmmo(weapon.name(), weapon.bullets, weapon.num().magazine, weapon.reserve, weapon.reloading());
    if (alive) hudAbilities();
    if (alive && abilityInHand() && abilities->ammo >= 0) gameHud.drawAmmo(abilities->killer(abilities->counts), abilities->ammo, abilities->magazine, -1, false);
    std::array<GameHud::Item, 3> items;
    for (size_t k = 0; k < items.size(); k++) {
        const std::string name = k < 2 ? loadout[k] : kKnife;
        const auto& keys = settings.keys.t[size_t(ActPrimary) + k];
        const Skin* skin = skinInUse[name].empty() ? nullptr : findSkin(name, skinInUse[name]);
        items[k] = {name, k < 2 ? upperCase(tr(name)) : tr("MELEE"), skin ? upperCase(skin->displayName()) : "", tr(keyName(keys[0] ? keys[0] : keys[1]))};
    }
    gameHud.drawInventory(items, hand);
    hudUse();
    hudSpike();
    gameHud.drawKills();
}

void App::hudHitboxes() {
    ImDrawList* dl = ImGui::GetBackgroundDrawList();
    const ImVec2 screen = screenSize();
    float mv[16];
    cameraMatrix(viewCamera(), renderer.aspect(), mv);
    const float narrow = squeeze(), scale = screen.y * .5f / (std::tan(viewCamera().fovH * .00872664626f) * 9 / 16);
    auto onScreen = [&](const Vec3& p, ImVec2& s, float& w) {
        w = mv[12] * p.x + mv[13] * p.y + mv[14] * p.z + mv[15];
        if (w < 10) return false;
        s = {(1 + (mv[0] * p.x + mv[1] * p.y + mv[2] * p.z + mv[3]) / w) * screen.x / 2,
            (1 - (mv[4] * p.x + mv[5] * p.y + mv[6] * p.z + mv[7]) / w) * screen.y / 2};
        return true;
    };
    for (const Bot& b : bots.list)
        if (b.alive) {
            const auto o = bots.bones(b, drawAlpha);
            for (const auto& cx : bots.skeleton.boxes) {
                ImVec2 p, q;
                float w1, w2;
                if (!onScreen(transformPoint(cx.a, o[size_t(cx.bone)]), p, w1)
                    || !onScreen(transformPoint(cx.b, o[size_t(cx.bone)]), q, w2))
                    continue;
                const ImU32 color = cx.region == Head ? IM_COL32(255, 70, 70, 255) : cx.region == Leg
                    ? IM_COL32(90, 170, 255, 255) : IM_COL32(255, 220, 70, 255);
                const float r1 = cx.radius * scale / w1, r2 = cx.radius * scale / w2;
                dl->AddEllipse(p, {r1 * narrow, r1}, color, 0, 24);
                dl->AddEllipse(q, {r2 * narrow, r2}, color, 0, 24);
                const float dx = (q.x - p.x) / narrow, dy = q.y - p.y, n = std::sqrt(dx * dx + dy * dy);
                if (n > 1)
                    for (float s : {-1.f, 1.f})
                        dl->AddLine({p.x - dy / n * r1 * s * narrow, p.y + dx / n * r1 * s},
                            {q.x - dy / n * r2 * s * narrow, q.y + dx / n * r2 * s}, color);
            }
        }
}

// The score of each mode: kills against deaths, kills against who got to the center, or the combo against the misses.
void App::hudTop() {
    if (deathmatch()) return hudDeathmatch();
    GameHud::Top top;
    if (alive) top.mine.alive = {agentInUse};
    top.life = lifeAndArmor().health / 100;
    top.clock = matchTime;
    top.now = time;
    if (usesAbilities() && alive)
        top.ultimate = abilities->ultimate.active ? GameHud::Ultimate::Active
            : abilities->ultimate.now >= abilities->ultimate.most ? GameHud::Ultimate::Ready : GameHud::Ultimate::None;
    if (rhythm) {
        const RhythmStage::Standing s = rhythm->standing();
        top.mine.score = s.combo;
        top.theirs.score = s.misses;
        top.clock = std::ceil(s.left);
    } else {
        top.mine.score = drill ? drill->number() : scoreboard.kills;
        if (drill && drill->wait() > 0) top.clock = std::ceil(drill->wait());
        top.theirs.score = deaths;
        if (botsActive())
            for (const Bot& b : bots.list)
                if (const AgentBody* a = b.alive ? botRenderer.agents.at(b.agent) : nullptr) top.theirs.alive.push_back(a->file);
    }
    if (drill) {
        if (const auto score = drill->score()) std::tie(top.mine.score, top.theirs.score) = *score;
        if (const auto left = drill->clock(); left && drill->wait() <= 0) top.clock = std::ceil(*left);
    }
    if (const Spike* s = spikeHere()) top.spike = s->state() == Spike::Planted && drill->wait() <= 0;
    // the free game of a map starts where the defenders do
    if (drill ? !drill->attacks() : level.hasMap && !level.isBackdrop) top.role = GameHud::Role::Defender;
    else if (drill) top.role = GameHud::Role::Attacker;
    gameHud.drawTop(top);
    if (!drill) return;
    if (const Drill::News news = drill->news(); !news.text.empty())
        gameHud.drawOutcome({tr(news.text), news.with, news.good, news.since, news.left});
}

void App::hudBoard() {
    if (deathmatch()) return boardDeathmatch();
    const auto percent = [](int part, int all) { return std::to_string(all ? 100 * part / all : 0) + "%"; };
    const auto text = [](int n) { return std::to_string(n); };
    GameHud::Board board{agentInUse, nameOf(agentInUse), level.name.empty() ? "" : "[ " + (inEnglish() ? mapName(level.name) : levelTitle()) + " ]", alive, {}};
    const Scoreboard& s = scoreboard;
    if (rhythm) {
        const RhythmStage::Standing r = rhythm->standing();
        char accuracy[16];
        std::snprintf(accuracy, sizeof accuracy, "%.1f%%", r.accuracy * 100);
        if (!r.title.empty()) board.place = r.title;
        board.columns = {{tr("SCORE"), 0, {text(r.score)}}, {tr("ACCURACY"), 0, {accuracy}}, {tr("COMBO"), 0, {text(r.combo)}},
            {tr("BEST"), 0, {text(r.bestCombo)}}, {tr("PERFECT"), 0, {text(r.perfects)}}, {tr("OK"), 0, {text(r.oks)}}, {tr("MISS"), 0, {text(r.misses)}}};
    } else if (drill) {
        board.place = drillTitle;
        board.columns = {{tr("KILLS"), 0, {text(s.kills)}}, {tr("DEATHS"), 0, {text(deaths)}}, {tr("ACCURACY"), 0, {percent(s.hits, s.shots)}},
            {tr("HS %"), 0, {percent(s.head, s.hits)}},
            {"REACTION", 0, {s.reactions.empty() ? "-" : text(int(std::lround(middleOf(s.reactions) * 1000))) + " ms"}}};
        for (const auto& [name, value] : drill->columns()) board.columns.push_back({name, 0, {value}});
    } else {
        // nobody plays from afar: the ping never changes
        board.columns = {{tr("ULTIMATE"), 144, {abilities ? text(abilities->ultimate.now) + " / " + text(abilities->ultimate.most) : "0 / 7"}}, {"KDA", 144, {text(s.kills), text(deaths), "0"}},
            {tr("LOADOUT"), 180, {}, loadout[0].empty() ? loadout[1] : loadout[0]}, {tr("PING"), 66, {"0"}}};
    }
    for (GameHud::Column& c : board.columns)
        if (c.width == 0) c.width = GameHud::Board::kColumns / float(board.columns.size());
    gameHud.drawBoard({board});
}

void App::hudInfo() {
    if (!gameHud.art.ready()) return;
    gameHud.art.begin(screenSize());
    const auto whole = [](float v) { return std::to_string(int(std::lround(v))); };
    const auto ms = [](double v) {
        char b[24];
        std::snprintf(b, sizeof b, "%.1fms", v);
        return std::string(b);
    };
    std::vector<std::pair<std::string, std::string>> stats{{tr("Client FPS"), whole(averageFps)}, {tr("1% Low"), whole(worstFps)},
        {tr("CPU (Game) Time"), ms(cost.game)}, {tr("CPU (Render) Time"), ms(cost.render)}, {tr("GPU Render Time"), ms(cost.gpu)},
        {tr("Used Physical Memory"), whole(memoryMb) + "MB"}, {tr("Speed"), whole(horizontalSpeed(player))}};
    if (updateReady()) stats.push_back({tr("New version"), "Esc"});
    gameHud.drawStats(stats);
}
