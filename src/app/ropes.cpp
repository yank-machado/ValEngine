// The ropes of the map, and the wind of who falls into the void: the keys, and what is seen and heard of them.
#include "app/app.h"
#include <algorithm>
#include <cmath>

namespace {
    constexpr const char *kHold = "Play_MVT_Ascender_Attach", *kLetGo = "Play_MVT_Ascender_Detach", *kGoesUp = "Play_MVT_Ascender_Loop_Up",
        *kGoesDown = "Play_MVT_Ascender_Loop_Down", *kWind = "Play_Char_Global_KillPlaneFalling_Lp", *kDies = "Play_Char_Global_KillPlaneFalling_Death";
    constexpr float kLoopGoes = .2f, kWindComes = 1, kWindGoes = 2;  // seconds, of the events
    // FXC_Ascender_OnRope: what is near the eyes leaves the front of them in this time, and comes back in the same
    constexpr float kAhead = 20, kLeft = -18, kAsideTime = .3f;
}

SoundEvent* App::ropeSound(const std::string& name) {
    if (hasSound)
        for (SoundEvent& e : level.map.ropeSounds)
            if (e.name == name) return &e;
    return nullptr;
}

// The one in the hands, or the nearest that can be held.
const Rope* App::ropeAtHand() const {
    if (!alive || editor || defuse.busy() || (drill && drill->holds())) return nullptr;
    if (player.rope) return mayLetGo(player) ? player.rope : nullptr;
    const Rope* best = nullptr;
    float least = 1e30f;
    for (const Rope& r : level.map.ropes)
        if (const float away = r.nearest(player.pos + Vec3{0, 0, player.height / 2}).away; away < least && reaches(player, r)) {
            least = away;
            best = &r;
        }
    return best;
}

// Before the steps.
void App::ropeKey() {
    if (!clicked[ActUse] || ownMovement() || (parts.rules().count() && parts.rules().atHand(camera.eye).part >= 0)) return;
    const Rope* r = ropeAtHand();
    if (!r) return;
    if (player.rope) letGo(player);
    else holdRope(player, *r);
}

// After the steps, whatever made it leave.
void App::stepRopes() {
    if (level.map.ropes.empty() && level.map.winds.empty()) return;
    const auto play = [&](const char* name, bool repeats) {
        if (test.on) surfaceSounds.played += std::string("rope ") + name + '\n';
        if (SoundEvent* e = ropeSound(name)) sound.play(*e, 0, repeats);
    };
    const auto stop = [&](const char* name, float goes) {
        if (SoundEvent* e = ropeSound(name)) {
            e->goes = goes;
            sound.stop(*e);
        }
    };
    if (player.rope != ropeHeld) {
        if (!slowly) play(player.rope ? kHold : kLetGo, false);
        ropeHeld = player.rope;
    }
    // the ropes go from the top down: forward along one is down, as the game itself counts it
    const char* goes = !player.rope || slowly || std::fabs(player.ropeSpeed) <= player.rope->walk ? nullptr : player.ropeSpeed > 0 ? kGoesDown : kGoesUp;
    if (goes != ropeLoop) {
        if (ropeLoop) stop(ropeLoop, kLoopGoes);
        if (goes) play(goes, true);
        ropeLoop = goes;
    }
    if (ropeHeld) scene.bend.piece = ropeHeld->piece, scene.bend.up = ropeHeld->up;
    const float s = std::sin(yaw), k = std::cos(yaw), part = std::clamp(ropeHeld ? shown.tRope / kAsideTime : 1 - shown.tOffRope / kAsideTime, 0.f, 1.f);
    scene.bend.by = Vec3{k * kAhead - s * kLeft, s * kAhead + k * kLeft, 0} * part;
    const WindCpu* wind = nullptr;
    for (const WindCpu& q : level.map.winds)
        if (life > 0 && !editor && q.zone.holds(player.pos + Vec3{0, 0, player.height / 2})) wind = &q;
    if ((wind != nullptr) != (windSince >= 0)) {
        wind ? play(kWind, true) : stop(kWind, kWindGoes);
        windSince = wind ? 0.f : -1.f;
    }
    if (!wind) return;
    // Aud_Velocity and DistanceToKillPlane: louder and sharper with the speed, and deeper on the way down
    constexpr float kMost = 5000, kCents = 600;
    windSince += dt;
    const float fast = std::clamp(-player.vel.z / kMost, 0.f, 1.f), high = std::clamp((player.pos.z - wind->floor) / kMost, 0.f, 1.f);
    if (SoundEvent* e = ropeSound(kWind)) sound.shape(*e, {fast * std::min(windSince / kWindComes, 1.f)}, {kCents * (fast - high)});
}

// The end of the fall.
void App::endFall() {
    if (windSince < 0) return;
    if (test.on) surfaceSounds.played += std::string("rope ") + kDies + '\n';
    windSince = -1;
    if (SoundEvent* e = ropeSound(kWind)) {
        e->goes = 0;
        sound.stop(*e);
    }
    if (SoundEvent* e = ropeSound(kDies)) sound.play(*e);
}

void App::resetPlace() {
    portals.reset();
    mapUse.reset();
    ambience.startRound(time);
    parts.reset();
}

void App::stepParts() {
    std::vector<MapParts::Body> there;
    const float radius = settings.mov.radius;
    if (alive) there.push_back({player.pos, radius, player.height, !player.onGround});
    for (const Bot& b : bots.list)
        if (b.alive) there.push_back({b.j.pos, radius, b.j.height, !b.j.onGround});
    const MapPartsPlay::Who who{player, camera.eye, radius, alive, clicked[ActUse], [this](const Vec3& from) { return sideOf(from, camera.eye); },
        [this](const std::string& name, const Vec3& at) {
            if (test.on) surfaceSounds.played += "part " + name + " at " + std::to_string(at.x) + ' ' + std::to_string(at.y) + ' ' + std::to_string(at.z) + '\n';
        }};
    const MapPartsPlay::Outcome r = parts.step(who, there, dt);
    for (const size_t w : r.crushed)
        if (!(alive && w == 0)) bots.blast(there[w].feet + Vec3{0, 0, there[w].height / 2}, 5);
        else if (life > 0) dieOfMap("Crush");  // Comp_Actor_CrushBox
    // the bots hear what the player does to it, and not what one of them does
    constexpr float kOwn = 400;
    for (const Vec3& at : r.noises)
        if (alive && bots.pilot && botsActive()
            && std::none_of(bots.list.begin(), bots.list.end(), [&](const Bot& b) { return b.alive && dot(b.j.pos - at, b.j.pos - at) < kOwn * kOwn; }))
            bots.pilot->noise(at);
}

int App::useKey() const {
    const auto& keys = settings.keys.t[ActUse];
    return keys[0] ? keys[0] : keys[1];
}

// A switch has its words next to it, in the world; a rope has the panel of the screen (UsablesHUDElement).
void App::hudUse() {
    if (alive && parts.draw(gameHud, player, camera.eye, viewCamera(), useKey())) return;
    if (ropeAtHand()) gameHud.drawUse(useKey(), player.rope ? "DETACH" : "ATTACH");
}
