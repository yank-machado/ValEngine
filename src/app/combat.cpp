// Who hits whom: the player's bullets and knife on the bots, the bots' bullets on the player, death and respawn.
#include "app/app.h"
#include <algorithm>
#include <chrono>
#include <random>
#include <utility>

// What takes time of the bots. It needs nothing of the place: it goes on while the map is read.
void App::readBots() {
    const std::wstring file = options.map.empty() ? L"" : (dataFolder / L"Bot.bot").wstring();
    std::error_code e;
    if (file.empty() || !std::filesystem::exists(file, e)) {
        botsError = "no file";
        return;
    }
    if (!botRenderer.init(renderer, file, botSkeleton, botsError)) message(botsError, "Bots not loaded", MB_ICONWARNING);
}

void App::startBots() {
    if (!botRenderer.isReady()) return;
    const double before = now();
    bots.fixedSpots = level.botSpots;
    bots.fixedYaw = level.botYaw;
    bots.pilot = drill.get();
    auto points = !test.bots.empty() && level.botSpots.empty() && !bots.pilot ? walkablePoints(level.world(), level.start.pos + Vec3{0, 0, 2}) : std::vector<Vec3>{};
    measures.pointsMs = (now() - before) * 1000;
    bots.arm(statsOf);
    bots.init(std::move(botSkeleton), std::move(points));
    AgentPool& pool = botRenderer.agents;
    pool.only = test.agent;
    pool.init(renderer.dev(), dataFolder / L"agents", test.on ? 7u : std::random_device{}());
    pool.step({}, mode->botRules(settings, true).living, test.on);
    // the first time, or after a new agent came to the game
    if (!test.on && pool.known() < std::max<size_t>(1, agents.size())) readings.start(GameData::Agents);
}

// In tests the bots only appear when asked for.
bool App::botsActive() const {
    return botRenderer.isReady() && botRenderer.agents.ready(bots.rules.living) && mode->hasBots(settings) && (!test.on || settings.botsEnabled > 0);
}

void App::restartBots() {
    modEvent("on_restart");
    chatMatch();
    keepTraining();
    life = kFullLife;
    deaths = 0;
    matchTime = 0;
    scoreboard = {};
    beginTraining();
    gameHud.clear();
    narrator.silence(sound);
    narration.reset(test.on ? 7u : std::random_device{}());
    waitsToStart = true;
    resetPlace();
    bots.reset(test.on ? 7u : std::random_device{}());
    deathmatchView.clear(&sound);
    matchMoment = {};
    if (Deathmatch* d = deathmatch()) d->setGoal(int(settings.deathmatchGoal)), d->setRank(int(settings.botsRank));
    if (deathmatch() && test.agent.empty()) {
        // before the first of them appears
        botRenderer.agents.apart = agentInUse;
        bots.agents = botRenderer.agents.bodies();
    }
    if (drill) drill->reset(test.on ? 7u : std::random_device{}());
    if (deathmatch()) standUp();
}

// Its own key: everything from the start, with the 3, 2, 1.
// The music of the end of a round. It goes on into the next one, unless the player started that one right away.
void App::roundSounds() {
    const Drill::News news = drill->news();
    if (std::exchange(roundEnded, !news.text.empty()) || !roundEnded || !gameHud.art.ready()) return;
    sound.play(gameHud.art.sounds[news.good ? HudArt::RoundWon : HudArt::RoundLost]);
}

void App::stopRoundSounds() {
    roundEnded = false;
    if (!gameHud.art.ready()) return;
    sound.stop(gameHud.art.sounds[HudArt::RoundWon]);
    sound.stop(gameHud.art.sounds[HudArt::RoundLost]);
}

void App::restartDrill() {
    stopRoundSounds();
    backToStart();
    restartBots();
    weapon.clearKills();
}

// The skins, the banners and the kills on the corner count the streak: when it is lost, all of them start again from the first kill.
void App::drillKills() {
    if (drill->number() < drillStreak) {
        weapon.clearKills();
        Weapon::match.total = Weapon::match.inRound = drill->number();
    }
    drillStreak = drill->number();
    // the last one of a round, for the skins with a finisher
    if (drill->remaining() >= 0) Weapon::match.last = drill->remaining() == 1;
}

void App::backToStart() {
    mods.rules[RuleOwnMovement] = 0;  // who moved the player only knows in the next frame
    dropDefuse(false);
    player = previousPlayer = shown = level.start;
    yaw = level.startYaw;
    pitch = 0;
    bots.rise();
    refillAbilities();
}

void App::respawn() {
    backToStart();
    life = kFullLife;
    resetPlace();
    bots.list.clear();
    forgetTargets();
    bots.shots.clear();
    bots.steps.clear();
    if (drill) drill->playerBack();
    if (weapon.ready()) weapon.reset();
    modEvent("on_spawn");
}

constexpr int kBones = 1024;  // a rider of Impacts: place of the bot times this, plus the bone

void App::connectCombat() {
    impacts.carrier = [this](int rider, Matrix& m) {
        const size_t who = size_t(rider / kBones);
        if (who >= bots.list.size() || !bots.list[who].alive) return false;
        const auto all = bots.bones(bots.list[who], drawAlpha);
        if (size_t(rider % kBones) >= all.size()) return false;
        m = all[size_t(rider % kBones)];
        return true;
    };
    weapon.onKill = [this](int turn, bool head, int state) {
        return banner.show(sound, turn, head, state, now(), Weapon::match.victim);
    };
    connectMods();
    weapon.onShoot = [this](std::vector<Bullet>& bullets, const Damage& damage, bool isNew) { playerShot(bullets, damage, isNew); };
    knife.onKill = weapon.onKill;
    weapon.onSpeak = knife.onSpeak = [this](std::shared_ptr<SoundEvent> line, int priority) { narrator.speak(sound, std::move(line), priority, priority >= 3); };
    knife.onSwing = [this](const KnifeSwing& swing, int which) { knifeSwing(swing, which); };
}

// The bullets that reach the area of the orbs leave no mark behind it: the canvas shows where they passed.
void App::rhythmShot(std::vector<Bullet>& bullets) {
    hitSound(rhythm->shoot(bullets, 1. / std::max(weapon.num().shot.fireRate, .1f)));
}

void App::hitSound(Judgement judgement) {
    hitSounds.play(sound, int(settings.hitSound), judgement, test.on ? test.volume : settings.hitVolume, botRenderer.sounds);
}

// The kill sound, and what the skin says with it, belong to the banner: with the banner off the kill only counts.
bool App::showsBanner() const { return !(mods.rules[RuleNoBanner] > 0) && (rhythm ? settings.musicBanner : settings.killBanner) > 0; }

void App::celebrateKill(Weapon& by, bool head) {
    Weapon::match.loops = settings.loopKills > 0;
    showsBanner() ? by.killSound(sound, head, abilityKill) : by.silentKill();
    if (abilities && !abilityKill) abilities->killed(false);
}

// Counters and effects of the skins see each perfect as a kill. The kills of a song start from zero.
void App::rhythmKills() {
    const RhythmStage::News news = rhythm->takeNews();
    if (news.started) weapon.clearKills();
    for (int k = 0; k < news.perfects; k++) celebrateKill(weapon);
}

void App::feedKill(const Hit& hit, const std::string& weaponName, bool wall) {
    gameHud.killed({fighter(-1), fighter(hit.agent), weaponName, hit.region == Head, wall, Weapon::match.inRound}, time);
    if (usesAbilities() && hit.who >= 0 && size_t(hit.who) < bots.list.size()) {
        const Player& body = bots.list[size_t(hit.who)].j;
        abilities->fell(body.pos + Vec3{0, 0, body.height / 2});
    }
    modEvent("on_kill", {}, {{"weapon", weaponName}, {"headshot", hit.region == Head}, {"distance", double(hit.dist / 100)}, {"wall", wall}, {"bot", double(hit.who)}, {"streak", double(Weapon::match.inRound)}});
}

void App::hitEffect(const Hit& hit, const Vec3& at, const Vec3& dir, float falloff) {
    impacts.body(at, dir, hit.region == Head ? 1 : hit.region == Leg ? 2 : 0, hit.killed, settings.blood > 0, hit.dist, falloff,
        hit.killed || hit.who < 0 ? -1 : hit.who * kBones + hit.bone);
}

// Where the first bullet landed: on a bot, or on the first wall.
void App::tellShot(const std::vector<Bullet>& bullets) {
    if (bullets.empty()) return;
    const Bullet& b = bullets[0];
    const bool wall = !b.path.touches.empty() && (!b.didHit || b.path.touches[0].dist < b.hitAt), landed = wall || b.didHit;
    const Vec3 at = b.from + b.dir * (wall ? b.path.touches[0].dist : b.didHit ? b.hitAt : b.path.until);
    ModScript::Fields f{{"x", double(at.x)}, {"y", double(at.y)}, {"z", double(at.z)}, {"dx", double(b.dir.x)}, {"dy", double(b.dir.y)}, {"dz", double(b.dir.z)}, {"landed", landed},
        {"weapon", mods.cause}, {"extra", mods.extra}};
    if (wall) {
        const Vec3& n = b.path.touches[0].n;
        f.insert(f.end(), {{"nx", double(n.x)}, {"ny", double(n.y)}, {"nz", double(n.z)}});
    }
    if (b.didHit && !wall) f.emplace_back("bot", double(b.who));
    modEvent("on_shot", {}, std::move(f));
}

void App::playerShot(std::vector<Bullet>& bullets, const Damage& common, bool isNew) {
    Damage damage = common;
    for (float& r : damage.regions) r *= mods.rules[RuleDamage];
    damage.regions[1] *= mods.rules[RuleHeadshot];
    if (!mods.extra) mods.cause = weapon.name();
    if (rhythm) return rhythmShot(bullets);
    const bool fights = botsActive() && !(drill && drill->wait() > 0);
    const ShotStory story = isNew ? askShot(fights) : ShotStory{};
    if (!fights) {
        tellShot(bullets);
        tellShot(story, {});
        return parts.hit(bullets, damage);
    }
    std::vector<LoggedHit> hits;
    bool body = false, head = false;
    int dead = 0;
    std::vector<std::pair<Hit, bool>> kills;  // through a wall or not
    for (Bullet& b : bullets) {
        Damage own = damage;
        for (float& r : own.regions) r *= b.times;
        const Hit c = bots.shoot(b.from, b.dir, b.path.until, own, drawAlpha, &b.path, bullets.size() > 1);
        scoreboard.shot(c, std::exchange(isNew, false));
        b.didHit = c.found;
        b.hitAt = c.dist;
        b.who = c.who;
        if (!c.found) continue;
        struck(c);
        hits.push_back({c, b.path.left(c.dist) < 1});
        hitEffect(c, b.from + b.dir * c.dist, b.dir, damage.falloff(c.dist) * b.path.left(c.dist));
        (c.region == Head ? head : body) = true;
        modEvent("on_hit", {}, {{"damage", double(c.damage)}, {"headshot", c.region == Head}, {"distance", double(c.dist / 100)}, {"bot", double(c.who)}, {"killed", c.killed}});
        dead += c.killed;
        if (!c.killed) continue;
        Weapon::match.victim = botRenderer.agents.portrait(c.agent);
        kills.emplace_back(c, b.path.left(c.dist) < 1);
    }
    tellShot(bullets);
    parts.hit(bullets, damage);
    tellShot(story, hits);
    if (head || body) sound.play(botRenderer.sounds[head ? 1 : 0]);
    if (dead) {
        celebrateKill(weapon, head);
        for (const auto& [hit, wall] : kills) feedKill(hit, mods.cause, wall);
        for (size_t i = 0; i < kills.size(); i++) narrateKill(kills[i].first, false, int(kills.size() - 1 - i));
        life = mode->lifeAfterKill(life);
        rewardKills(dead);
    }
}

void App::knifeSwing(const KnifeSwing& common, int which) {
    KnifeSwing g = common;
    g.damage *= mods.rules[RuleDamage];
    g.backstab *= mods.rules[RuleDamage];
    mods.cause = kKnife;
    Vec3 where;
    const Hit c = botsActive() ? bots.strike(knifeEye, knifeDir, g, level.world(), where, drawAlpha) : Hit{};
    if (!c.found) {
        const RayHit i = level.world().raycast(knifeEye, knifeEye + knifeDir * g.range);
        if (i.found) {
            knife.struck();
            if (i.part >= 0) parts.damage(i.part, g.damage);
            impacts.swing(knifeEye + knifeDir * (g.range * i.t), dot(i.n, knifeDir) > 0 ? i.n * -1 : i.n, knifeDir, which,
                knife.skinColor());
            if (hasSound) surfaceSounds.knife(sound, knife.hitSound(), i.surface, g.range * i.t);
        }
        return;
    }
    knife.struck();
    scoreboard.kill(c);
    logKnife(c);
    hitEffect(c, where, knifeDir, 1);
    sound.play(botRenderer.sounds[0]);
    if (c.killed) {
        Weapon::match.victim = botRenderer.agents.portrait(c.agent);
        celebrateKill(knife);
        feedKill(c, kKnife, false);
        narrateKill(c, true);
        life = mode->lifeAfterKill(life);
    }
}

float App::sideOf(const Vec3& from, const Vec3& ear) const {
    const Vec3 d = from - ear;
    return (-d.x * std::sin(yaw) + d.y * std::cos(yaw)) / std::max(1.f, std::sqrt(dot(d, d)));
}

// Nothing muffles while the ways of the map are still being found.
float App::detourTo(const Vec3& at, const Vec3& ear) const {
    using namespace std::chrono_literals;
    return ways.valid() && ways.wait_for(0s) == std::future_status::ready ? ways.get()->detour(level.world(), ear, at) : 0;
}

void App::hearSteps(const Vec3& ear) {
    if (hasSound)
        for (const BotStep& s : bots.steps)
            if (const AgentBody* a = botRenderer.agents.at(s.agent)) {
                const Vec3 d = s.at - ear;
                surfaceSounds.stepOf(sound, a->file, s.foot, surfaceUnder(s.at, groundSurface), std::sqrt(dot(d, d)), sideOf(s.at, ear), detourTo(s.at + Vec3{0, 0, 60}, ear));
            }
    bots.steps.clear();
}

// What the body of the player falls with: the knife leaves its place to the weapon on the back.
BotGun App::gunInHand() const {
    const std::string& name = hand < 2 ? loadout[size_t(hand)] : loadout[0].empty() ? loadout[1] : loadout[0];
    for (int g = 0; g < kBotGuns; g++)
        if (name == gunName(BotGun(g))) return BotGun(g);
    return BotGun::Classic;
}

void App::die(int region, const Vec3& dir) {
    modEvent("on_death");
    deaths++;
    if (drill) drill->playerDied();
    diedAt = now();
    if (usesAbilities()) abilities->drop();
    const AgentBody* body = botRenderer.agents.at(AgentPool::kPlayer);
    bots.fall(player, yaw, pitch, gunInHand(), region, dir, body ? AgentPool::kPlayer : -1, body ? body->body : 0);
    if (!body) bots.fallen->exists = false;  // still loading: nobody, and not the body of a bot
    Weapon::match.inRound = 0;  // another life, another round
}

void App::suffer(const Vec3& eye) {
    constexpr float kSeen = 6000;  // cm: farther than this, nobody sees the blood of a bot that another one hit
    Deathmatch* match = deathmatch();
    for (BotShot& b : bots.shots) {
        const bool lands = b.damage > 0;  // also on who takes no damage
        b.damage *= mods.rules[RuleInvincible] > 0 ? 0 : mods.rules[RuleHurt];
        const Vec3 d = b.from - eye;
        const float n = std::max(1.f, std::sqrt(dot(d, d)));
        if (hasSound)
            sound.playDistant(botRenderer.shot[size_t(b.gun)], botRenderer.curves[int(b.gun)], n, sideOf(b.from, eye),
                surfaceSounds.shotMuffle(detourTo(b.from, eye)));
        if (b.part >= 0) {
            parts.damage(b.part, b.damage);
            continue;
        }
        if (b.hits >= 0 && dot(b.struck - eye, b.struck - eye) < kSeen * kSeen)
            impacts.body(b.struck, b.dir, b.regionHit == Head ? 1 : b.regionHit == Leg ? 2 : 0, b.kills, settings.blood > 0, b.dist, 1, -1);
        if (b.foe != Bot::kPlayer && b.damage <= 0) continue;  // the fight of two others
        measures.shotsAgainst++;
        ModScript::Question q{{{"damage", double(b.damage)}, {"landed", lands}, {"bot", double(b.who)}, {"weapon", std::string(gunName(b.gun))}, {"headshot", lands && b.region == Head}, {"wall", b.wall},
            {"x", double(b.from.x)}, {"y", double(b.from.y)}, {"z", double(b.from.z)}, {"dx", double(b.dir.x)}, {"dy", double(b.dir.y)}, {"dz", double(b.dir.z)}}};
        if (!askMods("on_shot_at", q)) continue;
        b.damage = std::clamp(float(std::get<double>(q.table[0].second)), 0.f, 100000.f);
        if (!botRenderer.isSilenced(b.gun)) gameHud.danger(b.who, b.from, time);
        // who shoots without seeing leaves its marks on the wall: they say where the shots come through
        if (b.blind && bots.crosses)
            for (const Touch& touch : bots.crosses(level.world(), b.from, b.dir, b.dist + 600, b.gun).touches) {
                impacts.wall(b.from, b.dir, touch, gunName(b.gun), "", nullptr);
                const Vec3 at = b.from + b.dir * touch.dist, off = at - eye;
                if (hasSound) surfaceSounds.impact(sound, touch.kind, touch.surface, std::sqrt(dot(off, off)), sideOf(at, eye));
            }
        const bool hurts = b.damage > 0 && life > 0 && !(usesAbilities() && abilities->untouchable) && !(match && match->isSafe());
        if (hurts && life >= kFullLife) mended = 0;
        const float left = hurts ? life - (usesAbilities() ? abilities->absorb(b.damage) : b.damage) : life;
        logEnemyShot(b, left);
        if (!hurts) continue;
        life = left;
        player.tag(b.wall ? Tag::ThroughWall : Tag::Bullet);
        measures.damageTaken += b.damage;
        modEvent("on_hurt", {double(b.damage)});
        gameHud.hurt(b.from, time);
        if (narrates()) narrator.say(sound, life > 0 ? narration.hurt(b.damage) : narration.died());
        if (life <= 0) {
            logDeath(b);
            if (match) match->killedBy(b.who);
            die(b.region, d * (-1 / n));
            chat.death(fighter(b.agent).name, b, time);
            gameHud.killed({fighter(b.agent), fighter(-1), gunName(b.gun), b.region == Head, b.wall}, time);
        }
    }
    bots.shots.clear();
}
