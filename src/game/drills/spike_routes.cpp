#include "game/drills/spike_routes.h"
#include <algorithm>
#include <cmath>
#include <queue>

namespace {
    constexpr float kClimbs = 60, kDrops = 450, kChest = 100;  // cm: what a jump gets up to, and how far down it may let itself fall
    constexpr float kRing = 1600, kEyes = 165;  // cm of walking from the spike, where whoever comes to it is still far
    float flat(const Vec3& a, const Vec3& b) { return std::hypot(a.x - b.x, a.y - b.y); }
}

int SpikeRoutes::known(int x, int y, float z) const {
    const auto c = cells_.find(cell(x, y));
    if (c != cells_.end())
        for (int i : c->second)
            if (std::fabs(points_[size_t(i)].at.z - z) < kFloor) return i;
    return -1;
}

int SpikeRoutes::nearest(const Vec3& feet) const {
    const int x = int(std::lround((feet.x - spike_.x) / kStep)), y = int(std::lround((feet.y - spike_.y) / kStep));
    int best = -1;
    float least = 1e9f;
    for (int dx = -1; dx <= 1; dx++)
        for (int dy = -1; dy <= 1; dy++) {
            const int i = known(x + dx, y + dy, feet.z);
            if (i < 0) continue;
            const Vec3& at = points_[size_t(i)].at;
            const Vec3 up{0, 0, kChest};
            if (const float d = flat(at, feet); d < least && !world_->raycast(feet + up, at + up, true).found) least = d, best = i;
        }
    return best;
}

bool SpikeRoutes::stands(const Vec3& feet) const { return world_->deeper(feet + Vec3{0, 0, 46}, 42, 150).background <= 1; }

void SpikeRoutes::find(const World& world, const Vec3& spike, const std::vector<Vec3>& wanted, const Ways* ways) {
    world_ = &world;
    ways_ = ways && ways->linked() ? ways : nullptr;
    spike_ = spike;
    walk(wanted);
    findPosts();
}

void SpikeRoutes::walk(const std::vector<Vec3>& wanted) {
    constexpr size_t kMost = 20000, kLooks = 200;
    constexpr float kAround = 400;  // cm past the last place: the bots do not stand exactly on them
    float until = 1e9f;
    const World& world = *world_;
    const Vec3& spike = spike_;
    points_.assign(1, {spike, -1, 0});
    cells_.clear();
    cells_[cell(0, 0)] = {0};
    std::vector<Vec3> left = wanted;
    struct Open {
        float far;
        int which, x, y;
        bool operator<(const Open& o) const { return far > o.far; }
    };
    std::priority_queue<Open> open;
    open.push({0, 0, 0, 0});
    for (size_t n = 1; !open.empty() && points_.size() < kMost; n++) {
        const Open o = open.top();
        open.pop();
        if (o.far > until) return;
        if (n % kLooks == 0 && !left.empty()) {
            std::erase_if(left, [&](const Vec3& p) { return nearest(p) >= 0; });
            if (left.empty()) until = std::max(o.far, kRing) + kAround;
        }
        const Vec3 p = points_[size_t(o.which)].at;
        for (int dx = -2; dx <= 2; dx++)
            for (int dy = -2; dy <= 2; dy++) {
                const int most = std::max(std::abs(dx), std::abs(dy));
                // two steps away only to come down: next to something high there is no room to stand
                if (!most || (most == 2 && dx && dy)) continue;
                const int x = o.x + dx, y = o.y + dy;
                const Vec3 q{spike.x + float(x) * kStep, spike.y + float(y) * kStep, p.z};
                const auto add = [&](float high, float low) {
                    const RayHit c = world.raycast(q + Vec3{0, 0, high}, q + Vec3{0, 0, low}, true);
                    if (!c.found || c.n.z < .7f) return;
                    const Vec3 at = q + Vec3{0, 0, high + (low - high) * c.t}, over{p.x, p.y, std::max(at.z, p.z) + kChest}, chest{at.x, at.y, over.z};
                    if (known(x, y, at.z) >= 0 || world.raycast(chest, over, true).found || !stands(at)) return;
                    if (at.z > p.z + kClimbs && world.raycast(over, p + Vec3{0, 0, 20}, true).found) return;
                    const float far = o.far + std::hypot(float(dx), float(dy)) * kStep;
                    points_.push_back({at, o.which, far});
                    cells_[cell(x, y)].push_back(int(points_.size()) - 1);
                    open.push({far, int(points_.size()) - 1, x, y});
                };
                if (most == 1 && known(x, y, p.z) < 0) add(kClimbs, -kClimbs);
                // from something high it only comes down
                if (!dx || !dy) add(kDrops, kClimbs);
            }
    }
}

bool SpikeRoutes::straight(const Vec3& a, const Vec3& b) const {
    constexpr float kEach = 30;
    const float far = flat(a, b);
    float z = a.z;
    for (float d = kEach; d < far; d += kEach) {
        const Vec3 p = a + (b - a) * (d / far);
        const RayHit c = world_->raycast({p.x, p.y, z + 40}, {p.x, p.y, z - 40}, true);
        if (!c.found || c.n.z < .7f) return false;
        z += 40 - 80 * c.t;
        if (!stands({p.x, p.y, z})) return false;
    }
    return std::fabs(z - b.z) < 40;
}

std::vector<int> SpikeRoutes::chain(int i) const {
    std::vector<int> r;
    for (; i >= 0; i = points_[size_t(i)].next) r.push_back(i);
    return r;
}

void SpikeRoutes::findPosts() {
    constexpr float kGate = 900, kApart = 300, kNear = 380, kFar = 1300, kLeast = 300, kIdeal = 700, kBetween = 230, kLean = 80;  // cm
    constexpr size_t kMostWays = 8, kRounds = 3;
    posts_.clear();
    const Vec3 eyes{0, 0, kEyes}, chest{0, 0, kChest};
    const auto at = [&](int i) -> const Vec3& { return points_[size_t(i)].at; };
    // The ways to the spike: those that are still apart when they get near it.
    float farthest = 0;
    for (const Point& p : points_) farthest = std::max(farthest, p.left);
    const float ring = std::min(kRing, farthest - 90);
    std::vector<std::vector<int>> ways;
    std::vector<Vec3> gates;
    for (int i = 0; i < int(points_.size()) && ways.size() < kMostWays; i++) {
        if (points_[size_t(i)].left < ring || points_[size_t(i)].left > ring + 90) continue;
        std::vector<int> way = chain(i);
        Vec3 gate = at(i);
        for (int k : way)
            if (points_[size_t(k)].left <= kGate) {
                gate = at(k);
                break;
            }
        if (std::any_of(gates.begin(), gates.end(), [&](const Vec3& g) { return flat(g, gate) < kApart && std::fabs(g.z - gate.z) < kFloor; })) continue;
        gates.push_back(gate);
        ways.push_back(std::move(way));
    }
    struct Seen {
        int point;
        float worth;
        std::vector<int> first;  // of each way, the first point of it that comes into sight; -1: none does
    };
    std::vector<Seen> seen;
    for (int i = 0; i < int(points_.size()); i++) {
        const Point& p = points_[size_t(i)];
        const int x = int(std::lround((p.at.x - spike_.x) / kStep)), y = int(std::lround((p.at.y - spike_.y) / kStep));
        if (p.left < kNear || p.left > kFar || x % 2 || y % 2 || world_->raycast(p.at + eyes, spike_ + Vec3{0, 0, 60}).found) continue;
        Seen s{i, -std::fabs(p.left - kIdeal) / 500, std::vector<int>(ways.size(), -1)};
        for (int k = 0; k < 8; k++) {
            const float g = float(k) * .7853982f;
            if (!world_->raycast(p.at + chest, p.at + chest + Vec3{std::cos(g) * kLean, std::sin(g) * kLean, 0}, true).found) continue;
            s.worth += 2;  // something to stand by
            break;
        }
        for (size_t w = 0; w < ways.size(); w++)
            for (size_t k = 0; k < ways[w].size(); k += 3) {
                const Vec3& o = at(ways[w][k]);
                if (flat(o, p.at) < kLeast) break;
                if (world_->raycast(p.at + eyes, o + eyes).found) continue;
                s.first[w] = ways[w][k];
                s.worth -= .5f;  // in the open for each way it can be seen from
                break;
            }
        seen.push_back(std::move(s));
    }
    for (size_t round = 0; round < kRounds; round++)
        for (size_t w = 0; w < ways.size(); w++) {
            const Seen* best = nullptr;
            for (const Seen& s : seen)
                if (s.first[w] >= 0 && (!best || s.worth > best->worth)
                    && std::none_of(posts_.begin(), posts_.end(), [&](const Post& q) { return flat(q.at, at(s.point)) < kBetween; }))
                    best = &s;
            if (best) posts_.push_back({at(best->point), at(best->first[w]) + eyes, int(w)});
        }
}

// The floor only knows the way to the spike: this one goes along it until it meets the way of that place, and follows that one back.
std::vector<Vec3> SpikeRoutes::to(const Vec3& feet, const Vec3& place) const {
    if (!world_) return {};
    const std::vector<int> there = chain(nearest(feet)), back = chain(nearest(place));
    if (there.empty() || back.empty()) return shorter(feet, place, -1);
    size_t same = 0;
    while (same < std::min(there.size(), back.size()) && there[there.size() - 1 - same] == back[back.size() - 1 - same]) same++;
    if (!same) return {};
    std::vector<Vec3> all;
    for (size_t i = 0; i <= there.size() - same; i++) all.push_back(points_[size_t(there[i])].at);
    for (size_t i = back.size() - same; i-- > 0;) {
        const Vec3& next = points_[size_t(back[i])].at;
        if (next.z > all.back().z + kClimbs) return {};  // down there one only falls
        all.push_back(next);
    }
    if (ways_) {
        float byFoot = flat(feet, all[0]);
        for (size_t i = 1; i < all.size(); i++) byFoot += flat(all[i - 1], all[i]);
        if (auto other = shorter(feet, place, byFoot); !other.empty()) return other;
    }
    return corners(all);
}

std::vector<Vec3> SpikeRoutes::shorter(const Vec3& feet, const Vec3& place, float byFoot, float* length) const {
    constexpr float kWorth = .85f;  // of the way by foot
    if (!ways_) return {};
    const std::vector<int> route = ways_->route(ways_->nearest(feet), ways_->nearest(place), 12000);
    bool links = false;
    const float far = ways_->length(route, &links);
    if (route.empty() || (byFoot >= 0 && (!links || far > byFoot * kWorth))) return {};
    if (length) {
        *length = far;
        return {place};
    }
    return ways_->walk(*world_, feet, place, 12000);
}

std::vector<Vec3> SpikeRoutes::from(const Vec3& feet) const {
    std::vector<Vec3> all;
    if (!world_) return all;
    if (ways_)
        if (const int i = nearest(feet); true)
            if (auto other = shorter(feet, spike_, i < 0 ? -1 : points_[size_t(i)].left); !other.empty()) {
                const Vec3 before = other.size() > 1 ? other[other.size() - 2] : feet;
                other.back() = spike_ + (before - spike_) * (kBeside / std::max(kBeside, flat(before, spike_)));
                other.back().z = spike_.z;
                return other;
            }
    for (int i : chain(nearest(feet))) all.push_back(points_[size_t(i)].at);
    if (all.empty()) return all;
    std::vector<Vec3> r = corners(all);
    const Vec3 before = r.size() > 1 ? r[r.size() - 2] : feet;
    r.back() = spike_ + (before - spike_) * (kBeside / std::max(kBeside, flat(before, spike_)));
    r.back().z = spike_.z;
    return r;
}

std::vector<Vec3> SpikeRoutes::corners(const std::vector<Vec3>& all) const {
    constexpr size_t kAhead = 14;
    std::vector<Vec3> r{all[0]};
    for (size_t i = 0; i + 1 < all.size();) {
        size_t next = i + 1;
        while (next + 1 < all.size() && next - i < kAhead && straight(all[i], all[next + 1])) next++;
        r.push_back(all[i = next]);
    }
    return r;
}

float SpikeRoutes::length(const Vec3& feet) const {
    const int i = world_ ? nearest(feet) : -1;
    const float byFoot = i < 0 ? -1 : points_[size_t(i)].left;
    if (!ways_) return byFoot;
    float other = 0;
    return shorter(feet, spike_, byFoot, &other).empty() ? byFoot : other;
}
