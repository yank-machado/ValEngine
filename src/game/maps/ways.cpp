#include "game/maps/ways.h"
#include "game/maps/portals.h"
#include <algorithm>
#include <cmath>
#include <optional>
#include <queue>

namespace {
    constexpr float kRadius = 42, kTall = 196, kRuns = 500;  // cm, cm per second: of who walks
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

const std::vector<Ways::Link>& Ways::links(int i) const {
    static const std::vector<Link> none;
    const auto l = links_.find(i);
    return l == links_.end() ? none : l->second;
}

const Ways::Link* Ways::between(int from, int to) const {
    if (links_.empty()) return nullptr;
    for (const Link& l : links(from))
        if (l.to == to) return &l;
    return nullptr;
}

float Ways::straightTo(const Vec3& from, const Vec3& end) const {
    float least = away(from, end);
    for (const Shortcut& s : shortcuts_) least = std::min(least, away(from, s.from) + s.cost + away(s.to, end));
    return least;
}

float Ways::length(const std::vector<int>& route, bool* links) const {
    float r = 0;
    if (links) *links = false;
    for (size_t i = 1; i < route.size(); i++) {
        const Link* l = between(route[i - 1], route[i]);
        if (l && links) *links = true;
        r += l ? l->cost : away(at(route[i - 1]), at(route[i]));
    }
    return r;
}

bool Ways::meetsPortal(const Vec3& a, const Vec3& b) const {
    constexpr float kEach = 35;
    const float far = away(a, b);
    for (const Shortcut& s : shortcuts_)
        for (float d = 0; d <= far; d += kEach)
            if (s.zone.touches(a + (b - a) * (d / std::max(1.f, far)), kRadius, kTall)) return true;
    return false;
}

// Whoever steps on one is taken: from there there is no other way on.
void Ways::linkPortals(const World& world, const std::vector<PortalCpu>& portals) {
    for (const PortalCpu& p : portals) {
        const float cost = p.delay * kRuns;
        Vec3 in, out;
        int n = 0;
        for (int i = 0; i < int(points_.size()); i++) {
            const Vec3 feet = at(i);
            if (away(feet, p.from) > 600 || !p.zone.touches(feet, kRadius, kTall)) continue;
            const Vec3 lands = Portals::lands(p, world, feet, kRadius, kTall);
            const int to = nearest(lands);
            if (to < 0) continue;
            points_[size_t(i)].to.clear();
            links_[i].push_back({to, cost});
            in = in + feet, out = out + lands, n++;
        }
        if (n) shortcuts_.push_back({p.zone, in * (1.f / float(n)), out * (1.f / float(n)), cost});
    }
}

// Between the floors a rope passes by, one place for each.
void Ways::linkRopes(const std::vector<Rope>& ropes) {
    constexpr float kReach = 220, kHolds = 150, kApart = 400, kEnd = 400, kMiddle = kTall / 2;  // kHolds: cm, for taking it and leaving it
    for (const Rope& r : ropes) {
        struct Stop {
            int point;
            Rope::Place place;
            bool takes;
        };
        std::vector<Stop> near_, stops;
        for (int i = 0; i < int(points_.size()); i++) {
            const Rope::Place q = r.nearest(at(i) + Vec3{0, 0, kMiddle});
            if (q.away <= kReach) near_.push_back({i, q, r.zone.touches(at(i), kRadius, kTall)});
        }
        std::sort(near_.begin(), near_.end(), [](const Stop& a, const Stop& b) { return a.takes != b.takes ? a.takes : a.place.away < b.place.away; });
        for (const Stop& s : near_)
            if (std::none_of(stops.begin(), stops.end(), [&](const Stop& o) {
                return std::fabs(at(o.point).z - at(s.point).z) < 100 && away(at(o.point), at(s.point)) < kApart; }))
                stops.push_back(s);
        for (const Stop& a : stops)
            for (const Stop& b : stops) {
                const float far = away(a.place.at, b.place.at);
                if (&a == &b || !a.takes || far < 200 || (r.automatic && away(b.place.at, r.points.back()) > kEnd)) continue;
                if (std::fabs(at(a.point).z - at(b.point).z) < 120 && !route(a.point, b.point, far * 1.5f).empty()) continue;  // by foot
                links_[a.point].push_back({b.point, kHolds + far * kRuns / std::max(100.f, r.run * .79f)});
            }
    }
}

void Ways::find(const World& world, const std::vector<Vec3>& given, const WayAids& aids) {
    std::vector<Vec3> starts = given;
    links_.clear();
    shortcuts_.clear();
    for (const PortalCpu& p : aids.portals) starts.push_back(Portals::lands(p, world, p.from - Vec3{0, 0, kTall / 2}, kRadius, kTall));
    for (const Rope& r : aids.ropes)
        for (const Vec3& end : {r.points.front(), r.points.back()})
            for (int k = 0; k < 9; k++) {
                // the floors around its ends
                const Vec3 p = end + Vec3{float(k % 3 - 1) * 120, float(k / 3 - 1) * 120, 0};
                const RayHit floor = world.raycast(p, p - Vec3{0, 0, 400}, true);
                if (floor.found && floor.n.z >= .7f) starts.push_back(p - Vec3{0, 0, 400 * floor.t});
            }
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
    linkRopes(aids.ropes);
    linkPortals(world, aids.portals);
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
    constexpr int kMostTried = 4000;  // points: nothing in the match waits longer than this for a way
    int tried = 0;
    const Vec3& end = at(to);
    far[size_t(from)] = 0;
    before[size_t(from)] = -1;
    touched.push_back(from);
    open.push({straightTo(at(from), end) * kStraight, from});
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
        if (o.all > here + straightTo(at(o.which), end) * kStraight + .1f) continue;
        const auto reach = [&](int k, float d) {
            const float left = straightTo(at(k), end);
            if (d >= far[size_t(k)] - .01f || d + left > most) return;
            if (far[size_t(k)] > 1e8f) touched.push_back(k);
            far[size_t(k)] = d;
            before[size_t(k)] = o.which;
            open.push({d + left * kStraight, k});
        };
        for (int k : sound ? points_[size_t(o.which)].joined : points_[size_t(o.which)].to) reach(k, here + away(at(o.which), at(k)));
        if (!sound && !links_.empty())
            for (const Link& l : links(o.which)) reach(l.to, here + l.cost);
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
        if (!between(all[i], all[next]))
            while (next + 1 < all.size() && next - i < kAhead && !between(all[next], all[next + 1]) && straight(world, at(all[i]), at(all[next + 1]))
                && !meetsPortal(at(all[i]), at(all[next + 1]))) next++;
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
