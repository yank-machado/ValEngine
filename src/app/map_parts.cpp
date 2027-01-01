// The doors, the glass and the plates of the map: the key, the bullets, and what is seen and heard of them.
#include "app/map_parts.h"
#include <algorithm>
#include <cmath>

namespace {
    // Switch_BlackMarket: what comes out of the switch of a door that broke, until the next round
    constexpr const char *kDeadSwitch = "Amb_DestroyedSwitch_VFX_Burst", *kDeadSwitchStays = "Amb_DestroyedSwitch_VFX_Loop";

    Matrix matrixOf(const float (&m)[16], float up) {
        Matrix r;
        std::copy(m, m + 16, r.begin());
        r[14] += up;
        return r;
    }
}

void MapPartsPlay::init() {
    rules_.init(map_);
    place();
}

void MapPartsPlay::reset() {
    if (!rules_.count()) return;
    impacts_.endOfPart(kDeadSwitchStays);
    for (PartSound& s : map_.partSounds) sound_.stop(s.event);
    rules_.reset();
    place();
}

void MapPartsPlay::place() {
    for (int k = 0; k < int(rules_.count()); k++) {
        const PartCpu& p = map_.parts[size_t(k)];
        for (const PartCpu::Piece& i : p.pieces) {
            Scene::Change now{.up = rules_.up(k), .gone = rules_.broken(k), .glows = i.showsLife};
            if (i.showsLife) now.glow = rules_.glow(k);
            scene_.changePiece(renderer_, i.index, now);
        }
        if (p.lamp >= 0) scene_.changePiece(renderer_, p.lamp, {.glows = true, .glow = rules_.lamp(k)});
        if (p.lever >= 0) scene_.changePiece(renderer_, p.lever, {.turn = p.leverTurn * rules_.lever(k), .pivot = p.pivot, .axis = p.axis});
    }
}

void MapPartsPlay::step(const Who& who, float dt) {
    if (!rules_.count()) return;
    if (const int at = who.alive ? rules_.atHand(who.eye) : -1; at >= 0 && who.uses) rules_.use(at);
    rules_.step(dt, who.player.pos, who.radius, who.player.height);
    for (const MapParts::News& n : rules_.takeNews()) {
        const PartCpu& p = map_.parts[size_t(n.part)];
        const Box box = rules_.box(n.part);
        const Vec3 middle = (box.min + box.max) * .5f;
        if (n.what != MapParts::Arrives) impacts_.clearInside(box);
        if (n.what != MapParts::Starts) play(p.starts, middle, who, true);
        play(n.what == MapParts::Starts ? p.starts : n.what == MapParts::Arrives ? p.ends : p.breaks, middle, who, false);
        if (n.what != MapParts::Breaks) continue;
        // the glass bursts half its height above its own place
        impacts_.ofPart(p.effect, matrixOf(p.at, p.touch ? (p.box.max.z - p.box.min.z) / 2 : rules_.up(n.part)));
        if (!p.hasSwitch) continue;
        impacts_.ofPart(kDeadSwitch, matrixOf(p.switchAt, 0));
        impacts_.ofPart(kDeadSwitchStays, matrixOf(p.switchAt, 0), true);
    }
    place();
}

void MapPartsPlay::play(const std::string& name, const Vec3& at, const Who& who, bool stops) {
    for (PartSound& s : map_.partSounds) {
        if (s.event.name != name) continue;
        const Vec3 d = at - who.eye;
        if (stops) sound_.stop(s.event);
        else sound_.playDistant(s.event, s.curves, std::sqrt(dot(d, d)), who.side(at));
    }
}

// Each bullet once on each part, with the force it has when it gets there.
void MapPartsPlay::hit(const std::vector<Bullet>& bullets, const Damage& damage) {
    for (const Bullet& b : bullets) {
        int last = -1;
        for (const Touch& t : b.path.touches)
            if (t.part >= 0 && t.part != last && t.dist <= (b.didHit ? b.hitAt : b.path.until) + 1)
                rules_.damage(last = t.part, damage.at(t.dist, 0) * b.path.left(t.dist - 1));
    }
}

// The words of the switches (Interactable_Strings), on a panel that hangs in the world next to the switch and faces the camera. The
// numbers are of InWorldUsableWidgetZOffsetCurve and InWorldUsableWidgetScalingCurve, by the distance to the player.
void MapPartsPlay::draw(GameHud& hud, const Player& player, const Vec3& eye, bool alive, const Camera& view, int key) const {
    const int part = alive ? rules_.atHand(eye) : -1;
    if (part < 0) return;
    const int seconds = int(std::ceil(rules_.wait(part)));
    const float (&m)[16] = map_.parts[size_t(part)].switchAt;
    const Vec3 d = player.pos + Vec3{0, 0, player.height / 2} - Vec3{m[12], m[13], m[14]};
    const float away = std::sqrt(dot(d, d)) / 12000, up = -30 - 320 * away, size = std::sqrt(m[0] * m[0] + m[1] * m[1] + m[2] * m[2]);
    const Vec3 center{m[12] + m[8] * up, m[13] + m[9] * up, m[14] + m[10] * up};
    const float unit = (.2f + 9.1f * away) * size;
    Vec3 ahead = center - view.eye;
    ahead = ahead * (1 / std::max(1.f, std::sqrt(dot(ahead, ahead))));
    const Vec3 flat{-ahead.y, ahead.x, 0}, right = flat * (1 / std::max(1e-3f, std::sqrt(dot(flat, flat)))), down = cross(right, ahead);
    float vp[16];
    cameraMatrix(view, renderer_.aspect(), vp);
    const ImVec2 screen = ImGui::GetIO().DisplaySize;
    const auto place = [&](ImVec2 at) {
        const Vec3 p = center + right * (at.x * unit) + down * (at.y * unit);
        const float w = std::max(1.f, vp[12] * p.x + vp[13] * p.y + vp[14] * p.z + vp[15]);
        return ImVec2{(1 + (vp[0] * p.x + vp[1] * p.y + vp[2] * p.z + vp[3]) / w) * screen.x / 2,
            (1 - (vp[4] * p.x + vp[5] * p.y + vp[6] * p.z + vp[7]) / w) * screen.y / 2};
    };
    if (vp[12] * center.x + vp[13] * center.y + vp[14] * center.z + vp[15] < 5) return;  // behind
    hud.drawUse(key, seconds ? "Available in " + std::to_string(seconds) + (seconds == 1 ? " Second" : " Seconds") : "TOGGLE DOOR", !seconds, place);
}
