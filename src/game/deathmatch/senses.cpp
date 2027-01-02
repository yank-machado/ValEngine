#include "game/deathmatch/senses.h"
#include "game/drills/instincts.h"
#include <algorithm>
#include <cmath>

namespace {
    constexpr float kDegrees = .0174532925f;
    float away(const Vec3& a, const Vec3& b) { const Vec3 d = a - b; return std::sqrt(dot(d, d)); }
    float between(std::mt19937& rng, float a, float b) { return std::uniform_real_distribution<float>(a, b)(rng); }
    float yawTo(const Vec3& from, const Vec3& to) { return std::atan2(to.y - from.y, to.x - from.x); }

    // The place itself when it can be seen; otherwise the nearest point of the way from there to here that can.
    Vec3 comingFrom(const World& world, const Ways& ways, const Vec3& eyes, const Vec3& feet) {
        constexpr float kFar = 5000, kTooClose = 200;  // cm
        const Vec3 up{0, 0, Senses::kEyes};
        if (const auto beside = comesOut(world, eyes, feet + up)) return *beside;
        if (const int from = ways.nearest(feet), to = ways.nearest(eyes - up); from >= 0 && to >= 0)
            for (const int i : ways.route(from, to, kFar))
                if (const Vec3 p = ways.at(i) + up; away(p, eyes) > kTooClose && !world.raycast(eyes, p).found) return p;
        return towards(world, eyes, feet + up);
    }
}

SenseSkill senseSkill(int rank) {
    const float t = std::clamp(float(rank) / 8, 0.f, 1.f);
    const auto mix = [&](float iron, float radiant) { return iron + (radiant - iron) * t; };
    return {mix(.5f, 1), mix(.35f, .97f), mix(.9f, .22f), mix(450, 60), mix(3.2f, 1), mix(1.5f, 4.5f), mix(.2f, .5f), mix(0, .45f)};
}

void Senses::begin(std::mt19937& rng) {
    *this = {};
    step_ = rng() % 24;
    next_ = between(rng, .2f, 1.2f);
    side_ = rng() & 1 ? 1.f : -1.f;
}

void Senses::told(int who, const Vec3& at) {
    who_ = pending_ = who;
    at_ = at;
    off_ = {};
    age_ = 0;
    news_ = true;
    open_ = false;
}

void Senses::listen(const Vec3& feet, int self, std::span<const Noise> noises, const SenseSkill& s, float dt, std::mt19937& rng) {
    constexpr float kFloor = 2, kStays = .7f, kClose = 900, kAgain = 1.5f;  // kFloor: each cm up or down counts as this many
    if (knows() && (age_ += dt) > s.remembers) who_ = Bot::kNobody;
    int nearest = Bot::kNobody;
    float least = 1e9f;
    for (int k = 0; k < int(noises.size()); k++) {
        const Noise& n = noises[size_t(k)];
        if (k == self || n.left <= 0) continue;
        const float d = std::hypot(n.at.x - feet.x, n.at.y - feet.y) + kFloor * std::fabs(n.at.z - feet.z);
        if (d > n.reach * s.hears) continue;
        // it stays with the one it was paying attention to, unless another is much closer
        if (const float counts = k == who_ ? d * kStays : d; counts < least) least = counts, nearest = k;
    }
    if (nearest == Bot::kNobody) {
        pending_ = who_;
        return;
    }
    const Vec3& at = noises[size_t(nearest)].at;
    if (nearest == who_) {
        at_ = at + off_;
        age_ = 0;
        return;
    }
    if (nearest != pending_) {
        pending_ = nearest;
        ignores_ = least > kClose && between(rng, 0, 1) > s.heeds;
        noticeIn_ = ignores_ ? kAgain : s.reacts * between(rng, .7f, 1.4f);
    }
    if ((noticeIn_ -= dt) > 0) return;
    if (ignores_) {
        pending_ = who_;  // and it may hear it the next time
        return;
    }
    const float g = between(rng, 0, 6.2831853f), wrong = s.blurs * between(rng, .3f, 1);
    told(nearest, at);
    off_ = {std::cos(g) * wrong, std::sin(g) * wrong, 0};
    at_ = at + off_;
}

// A side that is open, rather the one it did not look to the last time.
void Senses::check(const World& world, const Vec3& eyes, float ahead, bool rests, std::mt19937& rng) {
    constexpr float kOffs[]{35, 60, 90, 120, 165}, kReach = 2500, kOpen = 500;  // degrees; cm
    float best = 0;
    for (const float off : kOffs)
        for (const float side : {side_, -side_}) {
            const float yaw = ahead + side * off * kDegrees;
            const Vec3 to = eyes + Vec3{std::cos(yaw), std::sin(yaw), 0} * kReach;
            const RayHit wall = world.raycast(eyes, to);
            const float open = wall.found ? wall.t * kReach : kReach;
            // behind it less often, and even less as it runs
            const float note = open * between(rng, .3f, 1) * (side == side_ ? 1 : .5f) * (off > 100 ? rests ? .7f : .35f : 1);
            if (open > kOpen && note > best) best = note, yaw_ = yaw;
        }
    side_ = -side_;
    if (best <= 0) return;
    pitch_ = headLevel(world, eyes, yaw_);
    left_ = rests ? between(rng, .45f, 1) : between(rng, .3f, .55f);
}

Senses::Look Senses::look(const World& world, const Ways& ways, const Vec3& feet, float ahead, bool rests, const SenseSkill& s, float dt, std::mt19937& rng) {
    constexpr float kMoved = 120, kGlance = .6f;
    const Vec3 eyes = feet + Vec3{0, 0, kEyes};
    left_ -= dt;
    next_ -= dt;
    if (knows()) {
        const bool first = !open_;
        if (first || (++step_ % 24 == 0 && (away(eyes, openedFrom_) > kMoved || away(at_, openedFor_) > kMoved))) {
            opens_ = comingFrom(world, ways, eyes, at_);
            openedFrom_ = eyes;
            openedFor_ = at_;
            open_ = true;
        }
        const float yaw = yawTo(eyes, opens_), flat = std::hypot(opens_.x - eyes.x, opens_.y - eyes.y), pitch = std::atan2(opens_.z - eyes.z, std::max(60.f, flat));
        if (rests || away(at_, feet) < kNear) return {yaw, pitch};
        // somebody far: a look there, and on
        if (first) yaw_ = yaw, pitch_ = pitch, left_ = kGlance, next_ = left_ + s.every;
    }
    if (left_ <= 0 && next_ <= 0) {
        check(world, eyes, ahead, rests, rng);
        next_ = std::max(left_, 0.f) + s.every * (rests ? between(rng, 0, .3f) : between(rng, .6f, 1.3f));
    }
    if (left_ > 0) return {yaw_, pitch_};
    return {ahead, std::nullopt};
}
