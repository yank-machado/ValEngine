#include "game/drills/walker.h"
#include "game/maps/map_use.h"
#include <algorithm>
#include <cmath>
#include <utility>

namespace {
    constexpr float kAir = .675f;  // seconds of a jump
    constexpr float kEyes = 165;

    float braking(float speed) { return speed * speed / (2 * (3000 + 2.4f * speed)); }  // cm until it stops
    float flat(const Vec3& a, const Vec3& b) { return std::hypot(a.x - b.x, a.y - b.y); }
}

Watched watched(const DrillSpot& s, const Vec3& start, const World& world) {
    constexpr float kLeast = 300, kSooner = 450, kEach = 40;  // cm; kSooner: how long before coming out it is already aiming
    const Vec3 end = s.looksFrom() + Vec3{0, 0, kEyes}, until = start + Vec3{0, 0, kEyes};
    const float reach = std::max(kLeast, flat(end, until));
    const Vec3 at = end + Vec3{std::cos(s.yaw) * reach, std::sin(s.yaw) * reach, until.z - end.z};
    const RayHit wall = world.raycast(end, at);
    Watched w{wall.found ? end + (at - end) * std::max(0.f, wall.t - 20 / reach) : at, 0};
    // as close as the end itself, the angle would turn too much on the way
    if (flat(w.at, end) < kLeast) w.at = {end.x + std::cos(s.yaw) * kLeast, end.y + std::sin(s.yaw) * kLeast, w.at.z};
    float walked = 0;
    for (size_t i = 0; i < s.path.size(); i++) {
        const Vec3 &a = i ? s.path[i - 1] : s.pos, &b = s.path[i];
        const float leg = flat(a, b);
        for (float d = 0; d < leg; d += kEach)
            if (!world.raycast(a + (b - a) * (d / leg) + Vec3{0, 0, kEyes}, w.at).found) {
                w.from = std::max(0.f, walked + d - kSooner);
                return w;
            }
        walked += leg;
    }
    w.from = std::max(0.f, walked - kSooner);
    return w;
}

bool Walker::aims(const DrillSpot& s, const Watched& watch, const Vec3& pos) const {
    if (there || next >= s.path.size()) return true;
    float walked = -flat(pos, s.path[next]);
    for (size_t i = 0; i <= next; i++) walked += flat(i ? s.path[i - 1] : s.pos, s.path[i]);
    return walked >= watch.from;
}

float Walker::nods(const DrillSpot& s, const Watched& watch, const Vec3& pos) const {
    return aims(s, watch, pos) ? std::atan2(watch.at.z - pos.z - kEyes, std::max(100.f, flat(watch.at, pos))) : 0;
}

float Walker::faces(const DrillSpot& s, const Watched& watch, const Vec3& pos) const {
    if (there || next >= s.path.size()) return s.yaw;
    if (aims(s, watch, pos)) return std::atan2(watch.at.y - pos.y, watch.at.x - pos.x);
    const Vec3& from = next ? s.path[next - 1] : s.pos;
    return std::atan2(s.path[next].y - from.y, s.path[next].x - from.x);
}

Command Walker::move(const DrillSpot& s, const Bot& b, float dt) {
    Command c;
    c.yaw = b.yaw;
    if (next >= s.path.size()) there = true;
    if (there) {
        c.crouch = s.crouched;
        return c;
    }
    // a portal took it: on from there
    constexpr float kTaken = 300;
    if (const std::optional<Vec3> before = std::exchange(seen_, b.j.pos); before && dot(b.j.pos - *before, b.j.pos - *before) > kTaken * kTaken) {
        float least = 1e9f;
        for (size_t i = next, from = next; i < s.path.size() && i < from + 3; i++)
            if (const float d = flat(s.path[i], b.j.pos) + std::fabs(s.path[i].z - b.j.pos.z); d < least) least = d, next = i;
        nearest_ = 1e9f;
        since_ = 0;
    }
    const bool last = next + 1 == s.path.size(), jumps = last && s.way == OpenWay::Jump;
    const Vec3& to = s.path[next];
    const float left = flat(to, b.j.pos), speed = horizontalSpeed(b.j), up = to.z - b.j.pos.z;
    constexpr float kHigher = 150, kLower = 500;  // cm: on another floor, where only a rope takes it
    const bool level = up < kHigher && (up > -kLower || !b.j.onGround) && !b.j.rope;
    constexpr float kPasses = 40;  // cm: around a corner without stopping
    if (jumps && jumped_ && b.j.onGround) there = true;
    else if (!last && left < kPasses && level) {
        next++;
        nearest_ = 1e9f;
        since_ = 0;
        return move(s, b, dt);
    } else if (last && !jumps && left <= braking(speed) + 6 && level) there = true;
    if (there) return c;

    c.to = to;
    const float way = std::atan2(s.path[next].y - b.j.pos.y, s.path[next].x - b.j.pos.x);
    if (!(jumped_ && left < 30)) {
        c.forward = std::cos(way - b.yaw);
        c.side = std::sin(way - b.yaw);
    }
    c.walk = s.way == OpenWay::Walk;
    if (jumps && !b.j.onGround && rest_ <= 0) jumped_ = true;
    if (jumps && b.j.onGround && speed > 100 && left - braking(speed) <= speed * kAir) {
        c.jump = true;
        rest_ = 0;
        return c;
    }
    // no closer than before: something is in the way
    constexpr float kTries = .3f, kGivesUp = 3.5f, kAgain = .9f;
    rest_ = std::max(0.f, rest_ - dt);
    if (left < nearest_ - 3 || b.busy) nearest_ = left, since_ = 0;
    else since_ += dt;
    if (since_ > kTries && rest_ <= 0 && b.j.onGround) c.jump = true, rest_ = kAgain;
    if (since_ > kGivesUp) there = stuck = true;
    return c;
}

std::optional<size_t> blockedAt(const DrillSpot& spot, const World& world, const MapCpu* map) {
    MapUse use;
    use.init(map, nullptr);
    Bot b;
    b.j.pos = spot.pos + Vec3{0, 0, 2};
    Walker w;
    const MovementSettings mov;
    float length = 0;
    for (size_t i = 0; i < spot.path.size(); i++) length += flat(i ? spot.path[i - 1] : spot.pos, spot.path[i]);
    // no slower than this, with everything that can hold it back
    for (float t = 0; t < 8 + length / 100 && !w.there; t += kStep) {
        Command c = w.move(spot, b, kStep);
        const MapUse::Did did = use.step(0, b.j, b.yaw, c, world, true, kStep);
        b.busy = did.busy;
        const float before = b.j.pos.z;
        stepMovement(b.j, c, mov, world, kStep);
        if (b.j.pos.z < before - 200 || b.j.pos.z < spot.pos.z - 5000) return w.next;
    }
    constexpr float kFloor = 120;  // on another floor, over or under it
    if (w.stuck || !w.there || (!spot.path.empty() && std::fabs(b.j.pos.z - spot.path.back().z) > kFloor)) return w.next;
    return {};
}

bool SpikeRun::begin(const SpikeRoutes& routes, const Vec3& from) {
    walker_ = {};
    way_ = {};
    way_.pos = from;
    way_.path = routes.from(from);
    if (way_.path.empty()) return false;
    const Vec3& end = way_.path.back();
    const Vec3& before = way_.path.size() > 1 ? way_.path[way_.path.size() - 2] : from;
    way_.yaw = std::atan2(end.y - before.y, end.x - before.x);
    return true;
}

bool SpikeRun::begin(std::vector<Vec3> path, float yaw) {
    if (path.empty()) return false;
    walker_ = {};
    way_ = {};
    way_.pos = path.front();
    way_.path = std::move(path);
    way_.yaw = yaw;
    return true;
}

float SpikeRun::faces(const Vec3& pos) const {
    if (walker_.there || walker_.next >= way_.path.size()) return way_.yaw;
    const Vec3& to = way_.path[walker_.next];
    return flat(to, pos) < 60 ? way_.yaw : std::atan2(to.y - pos.y, to.x - pos.x);
}
