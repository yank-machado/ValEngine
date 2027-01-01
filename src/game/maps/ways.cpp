#include "game/maps/ways.h"
#include <algorithm>
#include <cmath>
#include <optional>
#include <queue>

namespace {
    constexpr float kFloor = 70, kClimbs = 60, kDrops = 450, kChest = 100, kHead = 150;  // cm; kFloor: closer than this in height, it is the same
    float away(const Vec3& a, const Vec3& b) { return std::sqrt(dot(a - b, a - b)); }
    bool stands(const World& world, const Vec3& feet) { return world.deeper(feet + Vec3{0, 0, 46}, 42, 150).background <= 1; }
}

bool Ways::straight(const World& world, const Vec3& a, const Vec3& b) {
    constexpr float kStep = 35;
    const float far = std::hypot(a.x - b.x, a.y - b.y);
    float z = a.z;
    for (float d = kStep; d < far; d += kStep) {
        const Vec3 p = a + (b - a) * (d / far);
        const RayHit c = world.raycast({p.x, p.y, z + 40}, {p.x, p.y, z - 40}, true);
        if (!c.found || c.n.z < .7f) return false;
        z += 40 - 80 * c.t;
        if (!stands(world, {p.x, p.y, z})) return false;
    }
    return std::fabs(z - b.z) < 40;
}

int Ways::known(int x, int y, float z) const {
    const auto c = cells_.find(cell(x, y));
    if (c != cells_.end())
        for (int i : c->second)
            if (std::fabs(points_[size_t(i)].at.z - z) < kFloor) return i;
    return -1;
}

int Ways::nearest(const Vec3& feet) const {
    const int x = int(std::lround(feet.x / kEach)), y = int(std::lround(feet.y / kEach));
    int best = -1;
    float least = 1e9f;
    for (int dx = -2; dx <= 2; dx++)
        for (int dy = -2; dy <= 2; dy++) {
            const auto c = cells_.find(cell(x + dx, y + dy));
            if (c == cells_.end()) continue;
            for (int i : c->second) {
                // one in the air, over it, is still there
                const Vec3 d = points_[size_t(i)].at - feet;
                if (d.z > kFloor || d.z < -200) continue;
                if (const float far = std::hypot(d.x, d.y) + std::fabs(d.z); far < least) least = far, best = i;
            }
        }
    return best;
}

void Ways::find(const World& world, const std::vector<Vec3>& starts) {
    constexpr size_t kMost = 60000;
    points_.clear();
    cells_.clear();
    std::vector<std::pair<int, int>> cellOf;
    const auto add = [&](int x, int y, const Vec3& at) {
        points_.push_back({at, {}, {}});
        cellOf.emplace_back(x, y);
        cells_[cell(x, y)].push_back(int(points_.size()) - 1);
        return int(points_.size()) - 1;
    };
    const auto ground = [&](int x, int y, float high, float low) -> std::optional<Vec3> {
        const Vec3 p{float(x) * kEach, float(y) * kEach, 0};
        const RayHit c = world.raycast(p + Vec3{0, 0, high}, p + Vec3{0, 0, low}, true);
        if (!c.found || c.n.z < .7f) return {};
        return p + Vec3{0, 0, high + (low - high) * c.t};
    };
    for (const Vec3& s : starts) {
        // next to a wall the closest point may have no room
        const int x = int(std::lround(s.x / kEach)), y = int(std::lround(s.y / kEach));
        bool done = false;
        for (int r = 0; r <= 1 && !done; r++)
            for (int dx = -r; dx <= r && !done; dx++)
                for (int dy = -r; dy <= r && !done; dy++)
                    if (const auto at = ground(x + dx, y + dy, s.z + kClimbs, s.z - kFloor)) {
                        done = known(x + dx, y + dy, at->z) >= 0;
                        if (!done && stands(world, *at)) add(x + dx, y + dy, *at), done = true;
                    }
    }
    for (size_t i = 0; i < points_.size(); i++)
        for (int dx = -2; dx <= 2; dx++)
            for (int dy = -2; dy <= 2; dy++) {
                const int most = std::max(std::abs(dx), std::abs(dy)), x = cellOf[i].first + dx, y = cellOf[i].second + dy;
                // two steps away only to come down: next to something high there is no room to stand
                if (!most || (most == 2 && dx && dy)) continue;
                const Vec3 p = points_[i].at;
                const auto at = ground(x, y, p.z + kClimbs, p.z - kDrops);
                if (!at || (most == 2 && at->z > p.z - kClimbs)) continue;
                const Vec3 over{p.x, p.y, std::max(at->z, p.z) + kChest}, chest{at->x, at->y, over.z};
                if (world.raycast(over, chest, true).found) continue;
                int k = known(x, y, at->z);
                if (k < 0) {
                    if (points_.size() >= kMost || !stands(world, *at)) continue;
                    k = add(x, y, *at);
                }
                points_[i].to.push_back(k);
                for (const auto& [a, b] : {std::pair{i, size_t(k)}, std::pair{size_t(k), i}})
                    if (auto& all = points_[a].joined; std::find(all.begin(), all.end(), int(b)) == all.end()) all.push_back(int(b));
            }
}

std::vector<int> Ways::route(int from, int to, float most) const { return route(from, to, most, false); }

std::vector<int> Ways::route(int from, int to, float most, bool sound) const {
    if (from < 0 || to < 0) return {};
    struct Open {
        float all;
        int which;
        bool operator<(const Open& o) const { return all > o.all; }
    };
    // of the last search, to not fill them again for each one
    static thread_local std::vector<float> far;
    static thread_local std::vector<int> before, touched;
    if (far.size() < points_.size()) far.resize(points_.size(), 1e9f), before.resize(points_.size(), -1);
    std::priority_queue<Open> open;
    // Trusting the straight line a bit too much costs a slightly longer way, and saves most of the search.
    constexpr float kStraight = 1.3f;
    constexpr int kMostTried = 2500;  // points: nothing in the match waits longer than this for a way
    int tried = 0;
    const Vec3& end = at(to);
    far[size_t(from)] = 0;
    before[size_t(from)] = -1;
    touched.push_back(from);
    open.push({away(at(from), end) * kStraight, from});
    std::vector<int> r;
    while (!open.empty() && tried++ < kMostTried) {
        const Open o = open.top();
        open.pop();
        if (o.which == to) {
            for (int i = to; i >= 0; i = before[size_t(i)]) r.push_back(i);
            std::reverse(r.begin(), r.end());
            break;
        }
        const float here = far[size_t(o.which)];
        if (o.all > here + away(at(o.which), end) * kStraight + .1f) continue;
        for (int k : sound ? points_[size_t(o.which)].joined : points_[size_t(o.which)].to) {
            const float d = here + away(at(o.which), at(k));
            if (d >= far[size_t(k)] - .01f || d + away(at(k), end) > most) continue;
            if (far[size_t(k)] > 1e8f) touched.push_back(k);
            far[size_t(k)] = d;
            before[size_t(k)] = o.which;
            open.push({d + away(at(k), end) * kStraight, k});
        }
    }
    for (int i : touched) far[size_t(i)] = 1e9f;
    touched.clear();
    return r;
}

std::vector<Vec3> Ways::walk(const World& world, const Vec3& from, const Vec3& to, float most) const {
    constexpr size_t kAhead = 14;
    const std::vector<int> all = route(nearest(from), nearest(to), most);
    std::vector<Vec3> r;
    if (all.empty()) return r;
    r.push_back(at(all[0]));
    for (size_t i = 0; i + 1 < all.size();) {
        size_t next = i + 1;
        while (next + 1 < all.size() && next - i < kAhead && straight(world, at(all[i]), at(all[next + 1]))) next++;
        r.push_back(at(all[i = next]));
    }
    return r;
}

float Ways::detour(const World& world, const Vec3& ear, const Vec3& sound) const {
    constexpr float kAround = 2500, kNone = 6000;  // cm longer: from the first on it hardly gets duller, so farther is not looked for
    constexpr size_t kAhead = 40;
    if (points_.empty() || !world.raycast(ear, sound).found) return 0;
    const float direct = away(ear, sound);
    const std::vector<int> all = route(nearest(ear - Vec3{0, 0, kHead}), nearest(sound - Vec3{0, 0, kChest}), direct + kAround, true);
    if (all.empty()) return kNone;
    std::vector<Vec3> p{ear};
    for (int i : all) p.push_back(at(i) + Vec3{0, 0, kHead});
    p.push_back(sound);
    // the air goes straight from corner to corner, not from point to point
    float length = 0;
    for (size_t i = 0; i + 1 < p.size();) {
        // farther each time while it is seen, and then back by halves
        size_t next = i + 1;
        for (size_t step = 1; step;) {
            const size_t to = std::min(p.size() - 1, next + step);
            if (to == next) break;
            const bool seen = !world.raycast(p[i], p[to]).found;
            if (seen) next = to;
            step = seen && step * 2 <= kAhead ? step * 2 : step / 2;
            if (seen && step * 2 > kAhead) break;
        }
        length += away(p[i], p[next]);
        i = next;
    }
    return std::max(0.f, length - direct);
}
