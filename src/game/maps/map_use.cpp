#include "game/maps/map_use.h"
#include <algorithm>
#include <cmath>

namespace {
    constexpr float kRadius = 42, kChest = 100;
    float away(const Vec3& a, const Vec3& b) { return std::sqrt(dot(a - b, a - b)); }
    Vec3 middleOf(const Vec3& feet, float height) { return feet + Vec3{0, 0, height / 2}; }
}

void MapUse::appeared(size_t who) {
    if (who >= users_.size()) users_.resize(who + 1);
    users_[who] = {};
    if (map_) users_[who].portals.init(*map_);
}

MapUse::Did MapUse::step(size_t who, Player& j, float& yaw, Command& c, const World& world, bool free, float dt) {
    if (!map_) return {};
    if (who >= users_.size()) appeared(who);
    User& u = users_[who];
    if (!map_->portals.empty()) {
        if (const PortalCpu* p = u.portals.step(dt, j.pos, kRadius, j.height)) {
            if (j.rope) letGo(j);
            j.pos = Portals::lands(*p, world, j.pos, kRadius, j.height);
            j.vel = p->turned(j.vel);
            j.output = j.apex = j.pos.z + j.height / 2;
            j.peakFeet = j.pos.z;
            j.smooth = j.smoothSpeed = 0;
            yaw = std::remainder(yaw + p->turn(), 6.28318531f);
            c = {};
            c.yaw = yaw;
            return {.took = p, .busy = true};
        }
        if (u.portals.holds()) {
            c.forward = c.side = 0;
            c.jump = false;
            return {.busy = true};
        }
    }
    if (!map_->ropes.empty()) climb(j, c, world);
    if (j.rope) return {.busy = true};
    if (!parts_ || !parts_->count() || !free || !c.to) return u.last = {};
    u.sought = u.seeks >= 0 ? u.sought + dt : 0;
    if (u.step++ % 8 == 0) u.last = u.seeks >= 0 ? toSwitch(u, j) : door(u, j, *c.to, world);
    if (u.last.walks) {
        c.yaw = std::atan2(u.last.at.y - j.pos.y, u.last.at.x - j.pos.x);
        c.pitch = 0;
        c.forward = 1;
        c.side = 0;
        c.jump = c.crouch = c.walk = false;
    } else if (u.last.busy) {
        c.forward = c.side = 0;
        c.jump = false;
    }
    return u.last;
}

// On a rope only when the next place is at another of its floors, or across nothing to walk on.
void MapUse::climb(Player& j, Command& c, const World& world) const {
    constexpr float kBeside = 260, kLeast = 200, kHigher = 120, kThere = 25, kDeep = 300, kOver = 40, kEnd = 400;  // cm
    if (!j.rope) {
        if (!c.to) return;
        const Vec3 from = middleOf(j.pos, j.height), to = middleOf(*c.to, j.height);
        for (const Rope& r : map_->ropes) {
            const Rope::Place here = r.nearest(from), there = r.nearest(to);
            if (there.away > kBeside || away(here.at, there.at) < kLeast || (r.automatic && (there.key < here.key || away(there.at, r.points.back()) > kEnd)) || !reaches(j, r)) continue;
            const Vec3 half = (j.pos + *c.to) * .5f;
            if (std::fabs(to.z - from.z) < kHigher && world.raycast(half + Vec3{0, 0, kChest}, half - Vec3{0, 0, kDeep}, true).found) continue;
            holdRope(j, r);
            return;
        }
        return;
    }
    const Rope& r = *j.rope;
    c.jump = c.crouch = c.walk = false;
    if (r.automatic || !c.to) return;
    // the feet go a little over the floor
    const Vec3 middle = middleOf(j.pos, j.height), to = middleOf(*c.to, j.height) + Vec3{0, 0, kOver};
    const Rope::Place here = r.nearest(middle), there = r.nearest(to);
    const bool ahead = there.key > here.key;
    if (away(here.at, there.at) < kThere || std::fabs(there.key - here.key) < 1e-4f) {
        if (!mayLetGo(j)) return;
        c.yaw = std::atan2(to.y - middle.y, to.x - middle.x);
        c.pitch = 0;
        c.forward = 1;
        c.side = 0;
        // off it towards the floor beside it, or straight down when it is right under
        if (std::hypot(to.x - middle.x, to.y - middle.y) > kRadius) c.jump = true;
        else letGo(j);
        return;
    }
    const Vec3 look = r.plane * (ahead ? -1.f : 1.f);
    c.yaw = std::atan2(look.y, look.x);
    c.pitch = std::asin(std::clamp(look.z, -1.f, 1.f));
    c.forward = 1;
    c.side = 0;
}

// A door that turns has a switch on each side, away from it: to the one on this side, a step in front of its wall.
MapUse::Did MapUse::toSwitch(User& u, const Player& j) {
    constexpr float kFar = 900, kInFront = 75, kGivesUp = 5;
    const int part = u.seeks;
    const Vec3 eye = j.pos + Vec3{0, 0, j.eye};
    if (parts_->turning(part)) return u.seeks = -1, Did{.busy = true};
    if (parts_->atHand(eye).part == part) {
        parts_->use(part);
        return Did{.busy = true};
    }
    if (u.sought > kGivesUp) return u.seeks = -1, Did{};
    const Box slab = parts_->box(part);
    const Vec3 middle = (slab.min + slab.max) * .5f, across = slab.max.x - slab.min.x < slab.max.y - slab.min.y ? Vec3{1, 0, 0} : Vec3{0, 1, 0};
    const float side = dot(j.pos - middle, across) < 0 ? -1.f : 1.f;
    float least = kFar;
    Did did{.busy = true};
    for (const PartCpu::Switch& s : parts_->at(part).switches) {
        const float far = away(s.place, eye);
        if (far >= least || dot(s.place - middle, across) * side < 0) continue;
        least = far;
        did.walks = true;
        did.at = s.place + across * (side * kInFront);
    }
    if (!did.walks) return u.seeks = -1, Did{};
    return did;
}

MapUse::Did MapUse::door(User& u, const Player& j, const Vec3& to, const World& world) {
    constexpr float kAhead = 170;
    const Vec3 chest = j.pos + Vec3{0, 0, kChest}, way{to.x - j.pos.x, to.y - j.pos.y, 0};
    const float far = std::hypot(way.x, way.y);
    if (far < 1) return {};
    const Vec3 until = chest + way * (std::min(far, kAhead) / far);
    const RayHit hit = world.raycast(chest, until, true);
    if (!hit.found || hit.part < 0 || parts_->broken(hit.part)) return {};
    const PartCpu& p = parts_->at(hit.part);
    if (p.touch) return {};
    if (p.turns) {
        if (parts_->turning(hit.part)) return {.busy = true};
        u.seeks = hit.part;
        u.sought = 0;
        return toSwitch(u, j);
    }
    if (p.byItself || (!p.switches.empty() && parts_->opens(hit.part))) return {.busy = true};
    if (!p.switches.empty() && parts_->atHand(j.pos + Vec3{0, 0, j.eye}).part == hit.part) {
        parts_->use(hit.part);  // it may still have to wait for it
        return {.busy = true};
    }
    if (p.life <= 0) return {};
    return {.busy = true, .breaks = hit.part, .at = chest + (until - chest) * hit.t};
}
