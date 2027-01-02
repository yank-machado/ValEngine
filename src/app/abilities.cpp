// The abilities in the hands of whoever plays: their keys, what they do to the movement and to the weapon, and who they hit. The rules
// are in game/abilities/ability_kit.h and what is seen and heard in game/abilities/ability_view.h.
#include "app/app.h"
#include <algorithm>
#include <cmath>
#include <utility>

// Not over the music, which has no ground to move on, nor with the editor or the main menu open.
bool App::usesAbilities() const { return abilities && !rhythm && !editor && !level.isMenu && !deathmatch(); }

bool App::abilityInHand() const { return usesAbilities() && abilities->takesHands(); }

// Read from the game once, in the background.
void App::pollAbilities() {
    if (abilitiesOf != agentInUse) {
        abilitiesOf = agentInUse;
        abilityView.quiet(hasSound ? &sound : nullptr);
        abilityView.forget();
        abilities = kitOf(agentInUse);
        abilitiesError.clear();
        weapon.stim = knife.stim = {};
        bots.glares.clear();
        bots.hidden = false;
        if (std::exchange(abilityTook, false)) (hand == 2 ? knife : weapon).unholster();
    }
    if (readings.poll(GameData::Abilities, time) == 2) abilitiesError = "could not be read from the game";
    if (!usesAbilities() || abilityView.isReady() || readings.isReading(GameData::Abilities) || !abilitiesError.empty() || !hasWeapons) return;
    const auto file = dataFolder / abilities->file();
    if (isCurrent(file, AbilityView::kVersion)) abilityView.init(renderer, file, abilitiesError);
    else readings.startWith(GameData::Abilities, {infoOf(GameData::Abilities).command, agentInUse, textOf(file)});
}

void App::refillAbilities() {
    if (!abilities) return;
    abilityClicks = {};
    abilities->refill();
    if (std::exchange(abilityTook, false) && !abilities->takesHands()) (hand == 2 ? knife : weapon).unholster();
}

// Once per frame, before the steps: a click waits for the step that will use it.
void App::abilityKeys() {
    for (size_t k = 0; k < kAbilities; k++) {
        abilityClicks.down[k] = held[ActAbilityC + k];
        abilityClicks.clicked[k] |= clicked[ActAbilityC + k];
    }
    abilityClicks.leaves |= clicked[ActPrimary] || clicked[ActSecondary] || clicked[ActMelee] || clicked[ActLastWeapon];
    // the click that chose something in a menu does not throw a knife
    const bool shoots = triggerReleased && !ui.shopOpen && !(drill && drill->holds());
    abilityClicks.fire = shoots && valid[ActFire];
    abilityClicks.burst = shoots && valid[ActAim];
}

void App::pushAbilities(Command& c, float step) const {
    c.jumpHeld = held[ActJump] && alive;
    if (usesAbilities() && alive) abilities->push(c, player, level.world(), step);
    c.top *= mods.rules[RuleSpeed];
    c.gravity *= mods.rules[RuleGravity];
}

// After each step of the movement.
void App::stepAbilities(const Command& c) {
    if (!usesAbilities()) return;
    level.veils().clear();
    AbilityInput in = std::exchange(abilityClicks, [&] {
        AbilityInput next = abilityClicks;
        next.clicked = {};
        next.leaves = false;
        return next;
    }());
    if (!alive || defuse.busy() || (drill && drill->holds())) in = {};
    if (player.rope) {  // Debuff_RopeAscender: no abilities
        in = {};
        in.leaves = true;
    }
    in.eye = player.pos + Vec3{0, 0, player.eye};
    in.look = {std::cos(yaw) * std::cos(pitch), std::sin(yaw) * std::cos(pitch), std::sin(pitch)};
    in.moves = c;
    abilities->endless = settings.endlessAbilities > 0;
    if (alive) in.missing = std::max(0.f, 100 - lifeAndArmor().health);
    const bool wasQuick = abilities->blocksWeapons();
    abilities->step(in, player, level.world(), kStep);
    for (const SmokeCloud& s : abilities->clouds)
        if (s.left() > 0) level.veils().push_back({s.center, s.radius()});
    applyAbilities();
    const bool takes = abilities->takesHands();
    if (takes == std::exchange(abilityTook, takes)) return;
    if (takes) {
        (hand == 2 ? knife : weapon).store(sound);
        abilityHand = hand;
        if (settings.autoEquip > 0) pickStrongest();
        return;
    }
    (hand == 2 ? knife : weapon).unholster(wasQuick ? Weapon::Draw::Quick : Weapon::Draw::Normal);
}

// What they do to the life, to the weapons and to what the bots see.
void App::applyAbilities() {
    if (life >= kFullLife) mended = 0;
    if (const float mends = std::exchange(abilities->mends, 0.f); alive && mends > 0) {
        life += mends;
        mended += mends;
    }
    const AbilityKit::Stim& s = abilities->stim;
    weapon.stim = knife.stim = {s.fires, s.settles, s.equips, s.reloads};
    bots.glares = abilities->glares;
    bots.hidden = abilities->unseen;
}

// What was thrown in the last steps, and what is seen and heard of everything.
void App::playAbilities() {
    if (!usesAbilities()) return;
    for (const AbilityEvent& e : abilities->events) record.log.add(LogLine("ability").text("name", e.name), time);
    for (const AbilityEvent& e : abilities->events)
        if (e.loud && bots.pilot && botsActive()) bots.pilot->heard(player.pos);
    abilityView.update(*abilities, hasSound ? &sound : nullptr, {camera.eye, [this](const Vec3& from) { return sideOf(from, camera.eye); }, dt},
        drawAlpha);
    for (AbilityView::Line& l : std::exchange(abilityView.said, {}))
        if (narrates()) narrator.speak(sound, std::move(l.sound), l.priority, false, l.delay, l.patience);
    for (const AbilityShot& s : std::exchange(abilities->shots, {})) abilityShot(s);
}

void App::abilityShot(const AbilityShot& s) {
    const Vec3 x = s.dir, y = Vec3{-std::sin(yaw), std::cos(yaw), 0}, z = cross(x, y);
    std::vector<std::pair<Hit, bool>> dead;
    bool head = false, body = false, isNew = true;
    mods.cause = abilities->killer(s.key);
    for (int k = 0; k < s.count; k++) {
        // in a burst, one in the middle and the others around it
        const float turn = s.count > 1 && k > 0 ? 6.2831853f * float(k - 1) / float(s.count - 1) : 0, off = k > 0 ? s.spread * .0174532925f : 0;
        Vec3 dir = x + (y * std::cos(turn) + z * std::sin(turn)) * std::tan(off);
        dir = dir * (1 / std::sqrt(dot(dir, dir)));
        const RayHit wall = level.world().raycast(camera.eye, camera.eye + dir * s.range);
        Bullet b{camera.eye, dir, {}};
        b.path.until = wall.found ? wall.t * s.range : s.range;
        const Hit hit = botsActive() && !(drill && drill->wait() > 0)
            ? bots.shoot(b.from, dir, b.path.until, s.damage, drawAlpha, &b.path, s.count > 1) : Hit{};
        scoreboard.shot(hit, std::exchange(isNew, false));
        if (hit.found) struck(hit);
        const float reach = hit.found ? hit.dist : b.path.until;
        abilityView.flies(s.first + k + 1, b.from + dir * reach, !hit.found && wall.found);
        if (hit.found) {
            hitEffect(hit, b.from + dir * hit.dist, dir, 1);
            (hit.region == Head ? head : body) = true;
            if (hit.killed) dead.emplace_back(hit, false);
        } else if (wall.found) {
            if (wall.part >= 0) parts.damage(wall.part, s.damage.at(b.path.until, 0));
            impacts.swing(b.from + dir * b.path.until, dot(wall.n, dir) > 0 ? wall.n * -1 : wall.n, dir, 0, "");
            if (hasSound) surfaceSounds.knife(sound, "", wall.surface, b.path.until);
        }
    }
    if ((head || body) && hasSound) sound.play(botRenderer.sounds[head ? 1 : 0]);
    if (dead.empty()) return;
    for (size_t i = 0; i < dead.size(); i++) {
        const Hit& hit = dead[i].first;
        Weapon::match.victim = botRenderer.agents.portrait(hit.agent);
        abilityKill = true;
        celebrateKill(weapon, hit.region == Head);
        abilityKill = false;
        feedKill(hit, abilities->killer(s.key), false);
        narrateKill(hit, false, int(dead.size() - 1 - i));
        abilities->killed(true);
    }
    life = mode->lifeAfterKill(life);
}

void App::hudAbilities() {
    if (!usesAbilities()) return;
    const AbilityKit& a = *abilities;
    GameHud::Abilities h;
    h.agent = agentInUse;
    for (size_t k = 0; k < kAbilities; k++) {
        const auto& keys = settings.keys.t[ActAbilityC + k];
        h.slots[k] = {a.slots[k].charges, a.slots[k].most, a.slots[k].ready, a.slots[k].held, keys[0] ? keys[0] : keys[1]};
    }
    for (size_t k = 0; k < h.uses.size(); k++) {
        const auto& keys = settings.keys.t[k ? ActAim : ActFire];
        h.uses[k] = keys[0] ? keys[0] : keys[1];
    }
    h.points = a.ultimate.now;
    h.pointsMost = a.ultimate.most;
    // the kills only count while the ability is spent
    h.killsOf = a.recharge.key;
    h.kills = a.slots[a.recharge.key].ready ? -1 : a.recharge.now;
    h.killsNeeded = a.recharge.needed;
    h.left = a.timer.whole > 0 ? a.timer.left / a.timer.whole : -1;
    h.leftText = a.timer.text;
    if (a.notice.left > 0) h.notice = a.notice.text;
    gameHud.drawAbilities(h);
}
