#include "game/drills/horde_drill.h"
#include <algorithm>
#include <bitset>
#include <cmath>
#include <utility>

namespace {
    constexpr float kTurn = 6.2831853f, kEyes = 165;
    constexpr float kNearest = 1600, kFarthest = 4200;  // cm of walking from the player to where they appear
    constexpr float kFar = 1300;  // from here on the runs to the side are longer
    constexpr float kGap = .35f;  // seconds between two that appear, so they do not come as a wall
    constexpr float kReaction = .66f, kHead = .25f;  // in Gold, as in the defense drills

    float flat(const Vec3& a, const Vec3& b) { return std::hypot(a.x - b.x, a.y - b.y); }
    float sideOf(const Vec3& from, const Vec3& to) { return std::atan2(to.y - from.y, to.x - from.x); }
    float turned(float from, float to) { return std::remainder(to - from, kTurn); }
}

WaysIn::WaysIn(const Ways& ways) : ways_(&ways), start_(ways.size() + 1), far_(ways.size(), kNone), next_(ways.size(), -1), gate_(ways.size(), -1) {
    const int n = int(ways.size());
    for (int i = 0; i < n; i++)
        for (int k : ways.around(i)) start_[size_t(k) + 1]++;
    for (size_t i = 1; i < start_.size(); i++) start_[i] += start_[i - 1];
    from_.resize(size_t(start_.back()));
    std::vector<int> put(start_.begin(), start_.end() - 1);
    for (int i = 0; i < n; i++)
        for (int k : ways.around(i)) from_[size_t(put[size_t(k)]++)] = i;
}

void WaysIn::find(int to, float most) {
    for (int i : all_) far_[size_t(i)] = kNone;
    all_.clear();
    if (to < 0) return;
    const size_t buckets = size_t(most / kBucket) + 1;
    if (open_.size() < buckets) open_.resize(buckets);
    far_[size_t(to)] = 0;
    next_[size_t(to)] = -1;
    gate_[size_t(to)] = to;
    all_.push_back(to);
    open_[0].push_back(to);
    for (size_t b = 0; b < buckets; b++) {
        // it may grow while it is read, with points that are hardly any farther
        for (size_t k = 0; k < open_[b].size(); k++) {
            const int i = open_[b][k];
            const float here = far_[size_t(i)];
            if (size_t(here / kBucket) != b) continue;  // it was found closer
            for (int q = start_[size_t(i)]; q < start_[size_t(i) + 1]; q++) {
                const int j = from_[size_t(q)];
                const Vec3 d = ways_->at(i) - ways_->at(j);
                const float far = here + std::sqrt(dot(d, d));
                if (far >= far_[size_t(j)] - .01f || far >= most) continue;
                if (far_[size_t(j)] == kNone) all_.push_back(j);
                far_[size_t(j)] = far;
                next_[size_t(j)] = i;
                gate_[size_t(j)] = here < kGate ? j : gate_[size_t(i)];
                open_[size_t(far / kBucket)].push_back(j);
            }
        }
        open_[b].clear();
    }
}

HordeDrill::HordeDrill(const Vec3& start, const World& world, std::shared_ptr<const Ways> ways)
    : world_(&world), ways_(std::move(ways)), in_(*ways_), home_(start), player_(start) {}

DrillPlace HordeDrill::place(const Vec3& start, float yaw) {
    DrillPlace p;
    p.start = start;
    p.yaw = yaw;
    p.horde = true;
    p.bots.living = kMostAtOnce + kBodies;
    p.bots.respawn = 0;  // the drill itself says when
    p.bots.hears = false;
    p.bots.knowsPlayer = true;
    p.bots.lifelike = true;
    p.bots.reaction = kReaction;
    p.bots.head = kHead;
    return p;
}

std::optional<HordeDrill::Start> HordeDrill::open(const World& world, const Ways& ways) {
    constexpr size_t kTries = 240;
    constexpr int kRays = 16;
    constexpr float kSight = 2200, kLeast = 130;  // cm; kLeast: not against a wall
    WaysIn in(ways);
    std::optional<Start> best;
    float most = -1;
    const size_t each = std::max<size_t>(1, ways.size() / kTries);
    for (size_t i = 0; i < ways.size(); i += each) {
        const Vec3 &at = ways.at(int(i)), eyes = at + Vec3{0, 0, kEyes};
        float room = 0, longest = 0, yaw = 0;
        bool tight = false;
        for (int k = 0; k < kRays; k++) {
            const float g = float(k) * kTurn / kRays;
            const float far = kSight * world.raycast(eyes, eyes + Vec3{std::cos(g), std::sin(g), 0} * kSight, true).t;
            tight |= far < kLeast;
            room += far / kSight / kRays;
            if (far > longest) longest = far, yaw = g;
        }
        if (tight) continue;
        in.find(int(i), kNearest + 600);
        std::bitset<12> sides;
        for (int p : in.all())
            if (in.away(p) > kNearest) sides.set(size_t((sideOf(at, ways.at(in.gate(p))) / kTurn + .5f) * 11.99f));
        const float worth = float(sides.count()) / 12 + room;
        if (!sides.any() || worth <= most) continue;
        most = worth;
        best = {at, yaw};
    }
    return best;
}

int HordeDrill::living() const {
    return int(std::count_if(runners_.begin(), runners_.end(), [](const Runner& r) { return r.alive; }));
}

void HordeDrill::reset(unsigned seed) {
    rng_.seed(seed);
    bag_.clear();
    kills_ = reached_ = best_ = 0;
    begin();
}

void HordeDrill::begin() {
    wait_ = kCountdown;
    runners_.clear();
    player_ = home_;
    goal_ = lastGate_ = -1;
    follows_ = gap_ = sinceEnd_ = 0;
    ended_ = false;
    streak_ = 0;
}

void HordeDrill::playerDied() {
    if (std::exchange(ended_, true)) return;
    sinceEnd_ = 0;
}

Command HordeDrill::steer(Command c) const {
    if (!holds()) return c;
    c.forward = c.side = 0;
    c.jump = false;
    return c;
}

std::vector<std::pair<const char*, std::string>> HordeDrill::columns() const {
    return {{"STREAK", std::to_string(streak_)}, {"BEST", std::to_string(best_)}, {"REACHED", std::to_string(reached_)}};
}

Drill::News HordeDrill::news() const {
    if (!ended_) return {};
    return {"YOU DIED", std::to_string(streak_) + (streak_ == 1 ? " KILL" : " KILLS"), false, sinceEnd_, kDead - sinceEnd_};
}

void HordeDrill::tick(float dt) {
    if (wait_ > 0) {
        wait_ = std::max(0.f, wait_ - dt);
        return;
    }
    if (ended_) {
        sinceEnd_ += dt;
        return;
    }
    gap_ -= dt;
    follow(dt);
}

// The ways are to where the player is now. Where there is no floor to walk on, as high up in the air, they go to the last place.
void HordeDrill::follow(float dt) {
    constexpr float kEach = .25f;
    if ((follows_ -= dt) > 0) return;
    follows_ = kEach;
    const int now = ways_->nearest(player_);
    if (now < 0 || now == goal_) return;
    goal_ = now;
    in_.find(goal_, kFarthest + 1000);
    for (Runner& r : runners_) r.nearest = 1e9f;
}

// Each way once, in an order of its own, before any of them comes again.
Approach HordeDrill::next() {
    if (bag_.empty()) {
        for (int k = 1; k < kApproaches; k++) bag_.push_back(Approach(k));
        std::shuffle(bag_.begin(), bag_.end(), rng_);
    }
    const Approach a = bag_.back();
    bag_.pop_back();
    return a;
}

// Of some places out of sight, the one on the emptiest side: they surround the player instead of coming one behind the other.
std::optional<Vec3> HordeDrill::appear(size_t which, const std::vector<Bot>& list, const Vec3& eye) {
    constexpr int kTries = 24;
    constexpr float kRoom = 150, kAway = 1000, kSeen = 2600;  // cm; kSeen: from here on it may appear in sight, if there is nowhere else
    if (which >= runners_.size()) runners_.resize(which + 1);
    runners_[which].alive = false;  // one that fell out of the map
    if (holds() || ended_ || gap_ > 0 || living() >= atOnce || goal_ < 0) return {};
    const std::vector<int>& all = in_.all();
    // they are nearly in order of distance; on a small map the farthest half is all there is
    const float least = std::min(kNearest, in_.away(all.back()) * .5f);
    const size_t first = size_t(std::partition_point(all.begin(), all.end(), [&](int i) { return in_.away(i) < least; }) - all.begin());
    if (first >= all.size()) return {};
    int place = -1;
    float best = -1;
    for (int k = 0; k < kTries; k++) {
        const int i = all[first + rng_() % (all.size() - first)];
        const Vec3& at = ways_->at(i);
        if (in_.away(i) < least || in_.away(i) > kFarthest || flat(at, player_) < std::min(kAway, least)) continue;
        if (std::any_of(list.begin(), list.end(), [&](const Bot& b) { return b.exists && flat(b.j.pos, at) < kRoom; })) continue;
        const bool seen = world_->sees(at + Vec3{0, 0, kEyes}, eye);
        if (seen && flat(at, player_) < kSeen) continue;
        const float side = sideOf(player_, ways_->at(in_.gate(i)));
        float empty = kTurn / 2;
        const auto taken = [&](int gate) {
            if (gate >= 0) empty = std::min(empty, std::fabs(turned(side, sideOf(player_, ways_->at(gate)))));
        };
        taken(lastGate_);
        for (const Runner& r : runners_)
            if (r.alive && in_.reaches(r.at)) taken(in_.gate(r.at));
        if (const float worth = empty + between(0, .3f) + (seen ? 0.f : kTurn); worth > best) best = worth, place = i;
    }
    if (place < 0) return {};
    Runner r;
    r.alive = true;
    lastGate_ = in_.gate(place);
    r.at = place;
    r.target = ways_->at(place);
    start(r, approach == Approach::Mixed ? next() : approach);
    if (approach == Approach::Mixed && rng_() % 100 < 40) r.changes = between(1.5f, 3);
    r.phase = between(.4f, 1.4f);
    runners_[which] = r;
    gap_ = kGap;
    return ways_->at(place);
}

void HordeDrill::start(Runner& r, Approach way) {
    r.way = way;
    r.side = way == Approach::Straight ? 0 : anySide();
    r.resting = r.crouched = false;
    r.left = way == Approach::Circling ? between(1.2f, 2.4f) : between(.3f, .8f);
}

// What comes after the time of each decision runs out.
void HordeDrill::decide(Runner& r) {
    switch (r.way) {
    case Approach::Strafing:  // sometimes only a feint, too short to follow
        r.side = -r.side;
        r.left = rng_() % 4 ? between(.28f, .65f) : between(.12f, .2f);
        break;
    case Approach::Jumping:
        r.side = float(int(rng_() % 3)) - 1;
        r.left = between(.05f, .55f);  // running, until the next jump
        break;
    case Approach::Crouching:
        r.resting = r.crouched = !r.resting;
        if (!r.resting) r.side = float(int(rng_() % 3)) - 1;
        r.left = r.resting ? between(.25f, .6f) : between(.4f, .95f);
        break;
    case Approach::StopAndGo:
        r.resting = !r.resting;
        r.crouched = r.resting && rng_() % 3 == 0;
        if (!r.resting && rng_() % 4) r.side = -r.side;
        r.left = r.resting ? between(.18f, .42f) : between(.35f, .8f);
        break;
    case Approach::Circling:
        r.side = -r.side;
        r.left = between(1.2f, 2.4f);
        break;
    default: r.left = 9;
    }
}

// The farthest point of its way that it walks to without going around anything.
Vec3 HordeDrill::ahead(Runner& r, const Vec3& feet) const {
    constexpr int kAhead = 8;
    if (const int now = ways_->nearest(feet); in_.reaches(now)) r.at = now;
    if (!in_.reaches(r.at)) return player_;
    int i = in_.next(r.at);
    if (i < 0) return player_;
    for (int k = 0; k < kAhead; k++) {
        const int n = in_.next(i);
        if (n < 0 || !Ways::straight(*world_, feet, ways_->at(n))) break;
        i = n;
    }
    return ways_->at(i);
}

// Nothing in the way, and a floor to step on.
bool HordeDrill::room(const Vec3& feet, const Vec3& way) const {
    const Vec3 p = feet + way * 110, chest{0, 0, 100}, low{0, 0, 50};
    return !world_->raycast(feet + chest, p + chest, true).found && !world_->raycast(feet + low, p + low, true).found
        && world_->raycast(p + low, p - Vec3{0, 0, 60}, true).found;
}

// It looks where it goes, and at the player as soon as they see each other.
void HordeDrill::prepare(size_t which, Bot& b, float dt) {
    constexpr float kTurns = 540 * .0174532925f, kSoon = .25f;  // radians per second; seconds more in sight before the next stop
    Runner* r = runner(which);
    if (!r) return;
    const Vec3 eyes = b.j.pos + Vec3{0, 0, kEyes}, d = player_ + Vec3{0, 0, kEyes} - eyes;
    const bool sees = b.seesPlayer && !ended_;
    const float yaw = sees || flat(r->target, b.j.pos) < 20 ? std::atan2(d.y, d.x) : sideOf(b.j.pos, r->target),
        pitch = sees ? std::atan2(d.z, std::max(60.f, std::hypot(d.x, d.y))) : 0;
    if (!std::exchange(r->placed, true)) {
        r->turn = yaw;
        b.yaw = b.gaze = b.motion.look = b.motion.feet = yaw;
        b.before = b.motion;
    }
    const float k = 1 - std::exp(-dt * 14), most = kTurns * dt;
    r->turn = std::remainder(r->turn + std::clamp(turned(r->turn, yaw) * k, -most, most), kTurn);
    r->nod += (pitch - r->nod) * k;
    b.faces = r->turn;
    b.nods = r->nod;
    b.dozes = ended_;
    if (!shoots || !sees) {
        r->fires = false;
        r->phase = std::max(r->phase, kSoon);
    } else if ((r->phase -= dt) <= 0 && b.j.onGround) {
        r->fires = !r->fires;
        r->phase = r->fires ? between(.9f, 1.7f) : between(.5f, 1.3f);
    }
    b.holdsFire = !r->fires || ended_ || horizontalSpeed(b.j) > 60 || !b.j.onGround;
}

// The command is relative to where it looks; the way it goes is another thing.
Command HordeDrill::drive(size_t which, const Bot& b, float dt) {
    constexpr float kTries = .5f, kAgain = .9f, kStairs = 45;  // seconds without getting closer before it jumps; cm that it climbs without jumping
    Command c;
    c.yaw = b.yaw;
    Runner* r = runner(which);
    if (!r || ended_ || r->fires) return c;
    const Vec3& p = b.j.pos;
    if (r->changes > 0 && (r->changes -= dt) <= 0 && b.j.onGround) {
        const Approach before = r->way;
        for (int k = 0; k < 2 && r->way == before; k++) start(*r, next());
        r->changes = between(1.5f, 3);
    }
    // in the air nothing is decided: the jump goes where it started
    if (b.j.onGround && (r->left -= dt) <= 0) {
        c.jump = r->way == Approach::Jumping;
        decide(*r);
        // far away the runs to the side are longer
        if (!r->resting && r->way != Approach::Straight && flat(p, player_) > kFar) r->left += between(.1f, .4f);
    }
    if ((r->looks -= dt) <= 0) {
        r->target = ahead(*r, p);
        r->looks = .08f;
    }
    c.crouch = r->crouched;
    if (r->resting && r->way == Approach::StopAndGo) return c;

    // no closer than before: something is in the way
    const int after = in_.reaches(r->at) ? in_.next(r->at) : -1;
    const float left = after < 0 ? flat(p, player_) : in_.away(after) + flat(p, ways_->at(after));
    r->rest = std::max(0.f, r->rest - dt);
    if (left < r->nearest - 3) r->nearest = left, r->stuck = 0;
    else r->stuck += dt;
    const bool climbs = r->target.z - p.z > kStairs && flat(p, r->target) < 120;
    if ((climbs || r->stuck > kTries) && r->rest <= 0 && b.j.onGround) c.jump = true, r->rest = kAgain;

    const float to = sideOf(p, r->target);
    float way = to;
    // to the side only where there is room; if there is not, the other side; if neither, straight on
    if (r->side != 0 && r->stuck < kTries && !climbs) {
        const float aside = r->way == Approach::Circling ? .95f : r->way == Approach::Strafing ? .92f : .65f;  // radians off the way
        for (int k = 0; k < 2; k++) {
            const float g = to + r->side * aside;
            if (room(p, {std::cos(g), std::sin(g), 0})) {
                way = g;
                break;
            }
            r->side = -r->side;
        }
    }
    c.forward = std::cos(way - b.yaw);
    c.side = std::sin(way - b.yaw);
    return c;
}

// True when it is where the player is, or has no way to get there: that one does not count, and another one comes.
bool HordeDrill::arrived(size_t which, const Bot& b) {
    constexpr float kBeside = 130, kHigh = 260, kGivesUp = 3, kLast = 7;  // cm; seconds stuck, out of sight and in sight
    Runner* r = runner(which);
    if (!r || ended_) return false;
    if (flat(b.j.pos, player_) < kBeside && std::fabs(b.j.pos.z - player_.z) < kHigh) {
        r->alive = false;
        reached_++;
        streak_ = 0;
        return true;
    }
    if (r->stuck < (b.seesPlayer ? kLast : kGivesUp) && in_.reaches(r->at)) return false;
    r->alive = false;
    return true;
}

void HordeDrill::died(size_t which) {
    Runner* r = runner(which);
    if (!r) return;
    r->alive = false;
    kills_++;
    best_ = std::max(best_, ++streak_);
}
