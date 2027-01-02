#include "game/drills/awareness.h"
#include <algorithm>
#include <cmath>
#include <queue>
#include <utility>

namespace {
    constexpr float kEyes = 165, kView = .96f;  // half of what a bot sees ahead, in radians, as in Bots::watch
    float flat(const Vec3& a, const Vec3& b) { return std::hypot(a.x - b.x, a.y - b.y); }
}

std::shared_ptr<const Ways> waysFor(const DrillPlan& plan, const World& world, std::shared_ptr<const Ways> ways) {
    if (ways) return ways;
    std::vector<Vec3> starts{plan.start};
    for (const DrillSpot& s : plan.spots) starts.push_back(s.pos);
    auto r = std::make_shared<Ways>();
    r->find(world, starts);
    return r;
}

void Awareness::clear() {
    news_ = {};
    all_.clear();
    in_.assign(ways_->size(), 0);
    now_ = spreads_ = 0;
    shotAt_ = seenAt_ = -1e9f;
    seen_ = false;
    steps_ = 0;
    near_ = nearest_ = 1e9f;
}

const Awareness::News* Awareness::news() const {
    static constexpr float kForgets[] = {4, 6, 3, 10, 10};  // seconds, by kind
    return news_.number && news_.since < kForgets[news_.kind] ? &news_ : nullptr;
}

void Awareness::add(int point, float from) {
    if (point < 0 || in_[size_t(point)]) return;
    in_[size_t(point)] = 1;
    all_.push_back({point, from});
}

// Every point that is that close by foot.
void Awareness::around(const Vec3& feet, float radius) {
    if (in_.size() != ways_->size()) in_.assign(ways_->size(), 0);
    for (const Place& p : all_) in_[size_t(p.point)] = 0;
    all_.clear();
    add(ways_->nearest(feet), now_);
    for (size_t i = 0; i < all_.size(); i++)
        for (int k : ways_->around(all_[i].point))
            if (flat(ways_->at(k), feet) < radius) add(k, now_);
}

// The same thing going on, as the steps of one run, is not news again.
void Awareness::happened(Kind kind, const Vec3& feet, float reach) {
    constexpr float kSame = 500, kGoesOn = 2;  // cm, seconds
    constexpr float kRadius[] = {250, 200, 100, 100, 250};  // cm around, by kind: how well each one says the place
    const bool goesOn = news_.number && news_.kind >= kind && news_.since < kGoesOn && flat(news_.at, feet) < kSame && kind != Death;
    if (!goesOn) news_.number++, news_.kind = kind, news_.at = feet, news_.reach = reach;
    news_.since = 0;
    around(feet, kRadius[kind]);
}

void Awareness::step(const Player& p, float dt) {
    constexpr float kRuns = 400, kSteps = 2200, kEach = .3f;  // cm per second, walking is slower with any weapon; cm; seconds
    now_ += dt;
    news_.since += dt;
    player_ = p.pos;
    if (std::exchange(seen_, false)) seenAt_ = now_;
    nearest_ = std::exchange(near_, 1e9f);
    steps_ += dt;
    if (p.onGround && horizontalSpeed(p) >= kRuns && steps_ > kEach && nearest_ < kSteps) steps_ = 0, happened(Steps, p.pos, kSteps);
    if ((spreads_ += dt) > .25f) spreads_ = 0, spread();
}

void Awareness::shot(const Vec3& eyes) {
    shotFrom_ = eyes - Vec3{0, 0, kEyes};
    shotAt_ = now_;
    constexpr float kReach = 3500;
    if (nearest_ < kReach) happened(Shot, shotFrom_, kReach);
}

void Awareness::defuse(const Vec3& spike) { happened(Defuse, spike, 6100); }  // FogOfWarAudibleDistance

void Awareness::noise(const Vec3& at) {
    constexpr float kReach = 2200;  // cm, as the steps
    if (nearest_ >= kReach) return;
    happened(Steps, at, kReach);
}

// Whoever killed it had it in sight. The shot says from where; without one, it was a knife.
void Awareness::death(const Vec3& feet) {
    happened(Death, now_ - shotAt_ < .3f ? shotFrom_ : feet, 1e9f);
    news_.ally = feet;
}

void Awareness::look(const Bot& b) {
    constexpr float kLost = .3f;
    constexpr size_t kLooks = 10;
    constexpr float kFloor = 450;
    if (std::fabs(b.j.pos.z - player_.z) < kFloor) near_ = std::min(near_, flat(b.j.pos, player_));
    if (b.aware && b.seesPlayer) {
        const bool first = now_ - seenAt_ > kLost;
        seen_ = true;
        seenAt_ = now_;
        if (first || news_.kind != Seen) {
            if (news_.kind != Death || news_.since > 1) happened(Seen, player_, 1e9f);
        } else if (news_.kind == Seen) {
            news_.at = player_;
            news_.since = 0;
            // the place itself follows, a few times per second
            if (++next_ % 16 == 0) around(player_, 100);
        }
        return;
    }
    if (all_.empty() || ++turn_ % 4) return;
    const Vec3 eyes = b.j.pos + Vec3{0, 0, kEyes};
    for (size_t k = 0; k < kLooks && !all_.empty(); k++) {
        const size_t i = next_++ % all_.size();
        const Vec3 at = ways_->at(all_[i].point) + Vec3{0, 0, kEyes}, d = at - eyes;
        const bool ahead = std::fabs(std::remainder(std::atan2(d.y, d.x) - b.yaw, 6.2831853f)) < kView;
        if ((!ahead && flat(at, eyes) > 150) || !world_->sees(eyes, at)) continue;
        in_[size_t(all_[i].point)] = 0;
        all_[i] = all_.back();
        all_.pop_back();
    }
}

// As far as somebody careful goes: whoever runs is heard.
void Awareness::spread() {
    constexpr float kSpeed = 280;  // cm per second
    constexpr size_t kMost = 1500;
    if (!news()) return;
    const size_t now = all_.size();
    for (size_t i = 0; i < now && all_.size() < kMost; i++)
        for (int k : ways_->around(all_[i].point)) {
            const float then = all_[i].from + flat(ways_->at(k), ways_->at(all_[i].point)) / kSpeed;
            if (then <= now_) add(k, then);
        }
    if (ways_->linked())
        for (size_t i = 0; i < now && all_.size() < kMost; i++)
            for (const Ways::Link& l : ways_->links(all_[i].point))
                if (const float then = all_[i].from + l.cost / kSpeed; then <= now_) add(l.to, then);
}

int Awareness::expected(int before) const {
    if (!news()) return -1;
    if (maybe(before) && flat(ways_->at(before), news_.at) < 900) return before;
    const Place* best = nullptr;
    float least = 1e9f;
    for (const Place& p : all_)
        if (const float worth = p.from * 300 + flat(ways_->at(p.point), news_.at); worth < least) least = worth, best = &p;
    return best ? best->point : -1;
}
