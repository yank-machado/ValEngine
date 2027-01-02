// The doors, the glass and the plates of the map: the key, the bullets, and what is seen and heard of them.
#include "app/map_parts.h"
#include "game/ui/language.h"
#include <algorithm>
#include <cmath>

namespace {
    // Switch_BlackMarket: what comes out of the switch of a door that broke, until the next round
    constexpr const char *kDeadSwitch = "Amb_DestroyedSwitch_VFX_Burst", *kDeadSwitchStays = "Amb_DestroyedSwitch_VFX_Loop";

    Matrix matrixOf(const float (&m)[16], const Vec3& by = {}) {
        Matrix r;
        std::copy(m, m + 16, r.begin());
        r[12] += by.x;
        r[13] += by.y;
        r[14] += by.z;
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
    heard_.clear();
    rules_.reset();
    place();
}

void MapPartsPlay::place() {
    for (int k = 0; k < int(rules_.count()); k++) {
        const PartCpu& p = map_.parts[size_t(k)];
        for (const PartCpu::Piece& i : p.pieces) {
            Scene::Change now{.by = rules_.moved(k), .gone = rules_.broken(k) && !i.stays, .glows = i.showsLife};
            if (i.showsLife) now.glow = rules_.glow(k);
            if (p.turns) now.turn = rules_.angle(k), now.pivot = p.hinge, now.axis = {0, 0, 1};
            scene_.changePiece(renderer_, i.index, now);
            if (i.paints) scene_.paintLife(renderer_, i.index, rules_.life(k));
        }
        for (const PartCpu::Switch& s : p.switches) {
            if (s.lamp >= 0) scene_.changePiece(renderer_, s.lamp, {.glows = !s.gem || rules_.wait(k) > 0, .glow = rules_.lamp(k)});
            if (s.lever >= 0) scene_.changePiece(renderer_, s.lever, {.turn = s.leverTurn * rules_.lever(k), .pivot = s.pivot, .axis = s.axis});
        }
    }
}

MapPartsPlay::Outcome MapPartsPlay::step(const Who& who, const std::vector<MapParts::Body>& there, float dt) {
    Outcome r;
    if (!rules_.count()) return r;
    if (const int at = who.alive ? rules_.atHand(who.eye).part : -1; at >= 0 && who.uses) rules_.use(at);
    rules_.step(dt, who.player.pos, who.radius, who.player.height, there);
    r.crushed = rules_.takeCrushed();
    for (const MapParts::News& n : rules_.takeNews()) {
        const PartCpu& p = map_.parts[size_t(n.part)];
        const Box box = rules_.box(n.part);
        const Vec3 middle = p.byItself ? Vec3{p.at[12], p.at[13], p.at[14]} : (box.min + box.max) * .5f;
        if (n.what != MapParts::Arrives) {
            impacts_.clearInside(box);
            r.noises.push_back(middle);
        }
        const std::string &starts = n.opening ? p.starts : p.closes, &ends = n.opening ? p.ends : p.closed;
        if (!p.byItself) play(starts, n.part, who, true);
        play(n.what == MapParts::Starts ? starts : n.what == MapParts::Arrives ? ends : p.breaks, n.part, who, false);
        if (n.what != MapParts::Breaks) continue;
        // the glass bursts half its height above its own place
        impacts_.ofPart(p.effect, matrixOf(p.at, p.touch ? Vec3{0, 0, (p.box.max.z - p.box.min.z) / 2} : rules_.moved(n.part)));
        for (const PartCpu::Switch& s : p.switches) {
            impacts_.ofPart(kDeadSwitch, matrixOf(s.at));
            impacts_.ofPart(kDeadSwitchStays, matrixOf(s.at), true);
        }
    }
    place();
    return r;
}

// Where the game attaches the sound of a part. The slab of Lotus turns around the actor, which has it (PlayContinuousEffect); the one of Summit has it
// on a line as wide as the door, DoorWidthSpline, at the point nearest to who hears.
Vec3 MapPartsPlay::heardAt(int part, const Vec3& eye) const {
    const PartCpu& p = map_.parts[size_t(part)];
    const Vec3 at{p.at[12], p.at[13], p.at[14]};
    if (p.turns != 0) return p.hinge;
    if (p.byItself) return at;
    if (p.crushes) {
        constexpr float kHalf = 300;
        const Vec3 along{p.at[0], p.at[1], p.at[2]};
        return at + along * std::clamp(dot(eye - at, along), -kHalf, kHalf);
    }
    const Box box = rules_.box(part);
    return (box.min + box.max) * .5f;
}

void MapPartsPlay::play(const std::string& name, int part, const Who& who, bool stops) {
    for (size_t i = 0; i < map_.partSounds.size(); i++) {
        PartSound& s = map_.partSounds[i];
        if (s.event.name != name) continue;
        if (stops) {
            sound_.stop(s.event, part);
            continue;
        }
        const Vec3 at = heardAt(part, who.eye), d = at - who.eye;
        sound_.playFollowed(s.event, s.curves, std::sqrt(dot(d, d)), who.side(at), 0, part);
        if (std::find(heard_.begin(), heard_.end(), std::pair{part, i}) == heard_.end()) heard_.push_back({part, i});
        if (who.onSound) who.onSound(s.event.name, at);
    }
}

// A door takes seconds to move, and who hears it walks and turns meanwhile.
void MapPartsPlay::follow(const Vec3& eye, const std::function<float(const Vec3& from)>& side) {
    for (const auto& [part, i] : heard_) {
        const Vec3 at = heardAt(part, eye), d = at - eye;
        sound_.follow(map_.partSounds[i].event, map_.partSounds[i].curves, std::sqrt(dot(d, d)), side(at), part);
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

// The words of the switch at hand (Interactable_Strings), on a panel that hangs in the world next to it and faces the camera. The
// numbers are of InWorldUsableWidgetZOffsetCurve and InWorldUsableWidgetScalingCurve, by the distance to the player.
bool MapPartsPlay::draw(GameHud& hud, const Player& player, const Vec3& eye, const Camera& view, int key) const {
    const auto [part, which] = rules_.count() ? rules_.atHand(eye) : MapParts::Hand{};
    if (part < 0) return false;
    const int seconds = int(std::ceil(rules_.wait(part)));
    const PartCpu::Switch& s = map_.parts[size_t(part)].switches[size_t(which)];
    if (seconds && !s.counts) return true;
    const float (&m)[16] = s.at;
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
    if (vp[12] * center.x + vp[13] * center.y + vp[14] * center.z + vp[15] < 5) return true;  // behind
    hud.drawUse(key, doorPrompt(seconds), !seconds, place);
    return true;
}
