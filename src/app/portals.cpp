// The portals of the map: what they do to the player and to what the player throws, and what is seen and heard of it.
#include "app/app.h"
#include <algorithm>
#include <cmath>

namespace {
    enum { kPlayer, kThrownIn, kThrownOut };  // the sounds, as they are in the file
    constexpr float kUnderMiddle = 100;  // the particles of who comes out

    Matrix standing(const Vec3& at, float yaw = 0) {
        const float s = std::sin(yaw), k = std::cos(yaw);
        return {k, s, 0, 0, -s, k, 0, 0, 0, 0, 1, 0, at.x, at.y, at.z, 1};
    }
}

void App::portalSound(size_t which, const Vec3& at, bool own) {
    if (which >= level.map.portalSounds.size()) return;
    PartSound& s = level.map.portalSounds[which];
    if (test.on) surfaceSounds.played += "portal " + s.event.name + '\n';
    if (!hasSound) return;
    const Vec3 d = at - camera.eye;
    if (own) sound.play(s.event);
    else sound.playDistant(s.event, s.curves, std::sqrt(dot(d, d)), sideOf(at, camera.eye));
}

// In each step of the movement, after it.
void App::stepPortals() {
    if (usesAbilities())
        for (const Thrown& t : abilities->thrown) parts.rules().passes(t.pos);
    if (level.map.portals.empty()) return;
    if (usesAbilities())
        for (Thrown& t : abilities->thrown)
            if (const PortalCpu* p = portals.takes(t.id, t.pos)) {
                impacts.ofPart(p->enters, standing(p->enterAt));
                portalSound(kThrownIn, t.pos, true);
                t.pos = t.before = p->exit(t.pos);
                t.vel = p->turned(t.vel);
                impacts.ofPart(p->throwsOut, standing(t.pos));
                impacts.ofPart(p->arrives, standing(p->arriveAt));
                portalSound(kThrownOut, t.pos, false);
            }
    if (!alive || editor) return;
    const float half = player.height / 2, radius = settings.mov.radius;
    const PortalCpu* p = portals.step(kStep, player.pos, radius, player.height);
    if (!p) return;
    if (player.rope) letGo(player);
    const Vec3 middle = Portals::lands(*p, level.world(), player.pos, radius, player.height) + Vec3{0, 0, half};
    impacts.ofPart(p->enters, standing(p->enterAt));
    impacts.ofPart(p->leaves, standing(middle - Vec3{0, 0, kUnderMiddle}, yaw + p->turn()));
    impacts.ofPart(p->arrives, standing(p->arriveAt));
    portalSound(kPlayer, middle, true);
    if (bots.pilot && botsActive()) bots.pilot->noise(p->to);
    player.pos = middle - Vec3{0, 0, half};
    player.vel = p->turned(player.vel);
    player.output = player.apex = middle.z;  // no fall is counted through it
    player.peakFeet = player.pos.z;
    player.smooth = player.smoothSpeed = 0;
    yaw = std::remainder(yaw + p->turn(), 6.28318531f);
    previousPlayer = player;
}

// What is seen and heard of a bot that goes through one.
void App::showCrossings() {
    for (const Bots::Crossing& c : std::exchange(bots.crossings, {})) {
        impacts.ofPart(c.portal->enters, standing(c.portal->enterAt));
        impacts.ofPart(c.portal->leaves, standing(c.out, c.yaw));
        impacts.ofPart(c.portal->arrives, standing(c.portal->arriveAt));
        portalSound(kPlayer, c.out, false);
    }
}

// The light of each one never goes off; whatever cleared the particles, it comes back.
void App::lightPortals() {
    for (const PortalCpu& p : level.map.portals)
        for (const PortalCpu::Light& q : p.lights)
            if (!impacts.hasOfPart(q.name)) {
                Matrix m;
                std::copy(q.at, q.at + 16, m.begin());
                impacts.ofPart(q.name, m, true);
            }
}
