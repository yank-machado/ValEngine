// The spike in the hands of whoever plays: defusing it, what its explosion does and what the screen says about it. Its rules are in
// game/spike/spike.h and its looks in game/spike/spike_view.h.
#include "app/app.h"
#include <algorithm>
#include <utility>

Spike* App::spikeHere() { return drill && !editor ? drill->spike() : nullptr; }

SpikeView::Ear App::spikeEar() const {
    return {camera.eye, [this](const Vec3& from) { return sideOf(from, camera.eye); }, dt};
}

// Read from the game once, in the background, and from the disk only when a drill has one.
void App::pollSpike() {
    if (readings.poll(GameData::Spike, time) == 2) spikeError = "could not be read from the game";
    if (spikeView.isReady() || readings.isReading(GameData::Spike) || !spikeError.empty() || !hasWeapons || !(spikeHere() || editor)) return;
    if (!hasCurrent(dataFolder, GameData::Spike)) readings.start(GameData::Spike);
    else if (spikeView.init(renderer, spikeFile, spikeError)) botRenderer.defuser = spikeView.defuser();
}

bool App::canDefuse() {
    const Spike* s = spikeHere();
    return s && !s->ours() && s->state() == Spike::Planted && alive && player.onGround && !drill->holds() && s->reaches(player.pos);
}

// Before each step of the movement: whoever is defusing stays crouched where it is.
void App::holdDefuse(Command& c) {
    if (!valid[ActSpike] || ui.shopOpen || defuse.leaves >= 0 || !canDefuse()) {
        letDefuse();
        return;
    }
    if (defuse.since < 0) {
        defuse.since = 0;
        (hand == 2 ? knife : weapon).store(sound);
        if (settings.autoEquip > 0) pickStrongest();
        if (narrates()) narrator.say(sound, narration.defuse(spikeHere()->left()));
    }
    defuse.since += kStep;
    c.forward = c.side = 0;
    c.jump = false;
    c.crouch = true;
    spikeHere()->hold(Spike::kPlayer);
}

// The defuser goes down before the weapon comes back.
void App::letDefuse() {
    if (defuse.since < 0) return;
    if (defuse.leaves < 0) defuse.leaves = 0;
    else if ((defuse.leaves += kStep) >= SpikeView::kLeaves) dropDefuse();
}

// "Auto-Equip Prioritizes: Strongest": the primary, or else the sidearm, comes back whatever was in the hand, after the spike and
// after an ability. Chosen as the hands are taken, so a weapon that has to be read from the disk is ready by the time they are free.
void App::pickStrongest() {
    const int best = loadout[0].empty() ? 1 : 0;
    if (hand == best || loadout[size_t(best)].empty() || request.reading) return;
    if (slotOf(wantedWeapon) == best) hand = best;
    else use(loadout[size_t(best)], std::string(skinInUse[loadout[size_t(best)]]));
    changeHand();
    weapon.store(sound);
}

// The game draws what comes back with its instant equip: the short animation at double speed, ready in .15 to .25 s (.5 s on the
// Operator).
void App::dropDefuse(bool instant) {
    if (std::exchange(defuse, {}).since < 0) return;
    spikeView.lowerHands();
    triggerReleased = false;
    (hand == 2 ? knife : weapon).unholster(instant ? Weapon::Draw::Instant : Weapon::Draw::Normal);
}

// Nothing stops the explosion, not even walls.
void App::feelExplosion() {
    const Spike* s = spikeHere();
    const float radius = s ? s->blast() : 0;
    if (radius <= 0) return;
    if (botsActive()) spikeView.kills(hasSound ? &sound : nullptr, spikeEar(), bots.blast(s->pos(), radius));
    const Vec3 d = s->pos() - (player.pos + Vec3{0, 0, player.height / 2});
    const float away = std::sqrt(dot(d, d));
    if (life <= 0 || away > radius) return;
    life = 0;
    spikeView.killsPlayer(hasSound ? &sound : nullptr);
    die(Body, d * (-1 / std::max(1.f, away)));
    if (bots.fallen) bots.fallen->exists = false;  // nothing is left of the body
}

void App::seeSpike(bool runs) {
    if (editor && editor->plan.spike) spikeView.show(*editor->plan.spike);
    else spikeView.update(spikeHere(), runs, hasSound ? &sound : nullptr, spikeEar());
}

void App::hudSpike() {
    if (const bool defuses = defuse.since >= 0 && defuse.leaves < 0; defuses || canDefuse()) {
        const auto& keys = settings.keys.t[ActSpike];
        gameHud.drawDefuse(keys[0] ? keys[0] : keys[1], defuses ? spikeHere()->progress() / Spike::kDefuse : -1);
    }
}
