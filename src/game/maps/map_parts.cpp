#include "game/maps/map_parts.h"
#include <algorithm>
#include <cmath>

namespace {
    constexpr float kOwnSize = 35;  // of the box of a switch
    constexpr float kRoom = 6;
    bool moves(const PartCpu& p) { return p.turns != 0 || dot(p.opens, p.opens) > 0; }
}

void MapParts::init(MapCpu& map) {
    map_ = &map;
    states_.resize(map.parts.size());
    reset();
}

void MapParts::reset() {
    news_.clear();
    crushed_.clear();
    for (size_t k = 0; k < states_.size(); k++) {
        states_[k] = {};
        states_[k].life = map_->parts[k].life;
        states_[k].turned = -map_->parts[k].turns;  // a turn that is over
        if (map_->parts[k].byItself) states_[k].opening = false, states_[k].open = 0;
        place(k);
    }
}

void MapParts::place(size_t k) { map_->collision.movePart(int(k), moved(int(k)), states_[k].gone, angle(int(k))); }

float MapParts::done(int part) const {
    const std::vector<float>& way = map_->parts[size_t(part)].way;
    const float open = states_[size_t(part)].open;
    if (way.size() < 2) return open;
    const float at = open * float(way.size() - 1);
    const size_t k = std::min(size_t(at), way.size() - 2);
    return way[k] + (way[k + 1] - way[k]) * (at - float(k));
}

// Drawbridge: the turn that closes it goes on the same way as the one that opened it.
float MapParts::angle(int part) const {
    const float turns = map_->parts[size_t(part)].turns;
    return turns ? states_[size_t(part)].turned + turns * done(part) : 0;
}

Vec3 MapParts::moved(int part) const {
    const PartCpu& p = map_->parts[size_t(part)];
    const State& s = states_[size_t(part)];
    if (!p.byItself || p.curve <= 0) return p.opens * done(part);
    const float k = std::min(1.f, s.open * (s.opening ? p.openTime : p.closeTime) / p.curve);  // CurveFloat_TimedDoorEvac
    return p.opens * (k * k * (3 - 2 * k));
}

// TimedDoorEvac
void MapParts::watch(size_t k, float dt, const std::vector<Body>& alive) {
    State& s = states_[k];
    const PartCpu& p = map_->parts[k];
    const auto anyIn = [&](const TurnedZone& z) {
        return std::any_of(alive.begin(), alive.end(), [&](const Body& b) { return z.touches(b.feet, b.radius, b.height); });
    };
    const auto turn = [&](bool opening) {
        s.opening = opening;
        news_.push_back({Starts, int(k), opening});
    };
    s.rest = std::max(0.f, s.rest - dt);
    const bool close = anyIn(p.watched) || std::exchange(s.passed, false);
    s.alone = close ? 0 : s.alone + dt;
    if (!s.opening) {
        if ((close && s.rest <= 0) || (s.open > 0 && anyIn(p.doorway))) turn(true), s.alone = 0;
    } else if (s.alone >= p.stays) {
        if (anyIn(p.doorway)) s.alone = 0;
        else turn(false), s.rest = p.rests;
    }
}

// Emissive Mult, written by WindowShield and RespawningWallPlate at each hit: red as the life ends. A whole door has its own color.
Vec3 MapParts::glow(int part) const {
    const PartCpu& p = map_->parts[size_t(part)];
    const float life = p.life > 0 ? std::clamp(states_[size_t(part)].life / p.life, 0.f, 1.f) : 1;
    if (p.door && life >= 1) return {0, 1, 1};
    const float k = std::pow(life, 5.f);
    return {2 - 2 * k, 2 * k, 1.147283f * k};
}

float MapParts::life(int part) const {
    const float whole = map_->parts[size_t(part)].life;
    return whole > 0 && !states_[size_t(part)].gone ? std::clamp(states_[size_t(part)].life / whole, 0.f, 1.f) : 0;
}

// DescentBox_v5: whoever touches a box as wide as what falls, a little inside its faces, and that starts at its lower side. Whoever is in the air is
// safe until it arrives; then the box is thinner, and nobody is.
void MapParts::crush(size_t k, const std::vector<Body>& alive) {
    const bool arrived = states_[k].open <= 0;
    const PartCpu& p = map_->parts[k];
    const Vec3 by = moved(int(k));
    Box b{p.box.min + by, p.box.max + by};
    const bool thinX = b.max.x - b.min.x < b.max.y - b.min.y;
    const float inside = arrived ? 20.f : 1.f, x = thinX ? inside : -10, y = thinX ? -10 : inside;
    b.min = b.min + Vec3{x, y, 0};
    b.max = b.max - Vec3{x, y, 0};
    for (size_t i = 0; i < alive.size(); i++) {
        const Body& q = alive[i];
        const float dx = q.feet.x - std::clamp(q.feet.x, b.min.x, b.max.x), dy = q.feet.y - std::clamp(q.feet.y, b.min.y, b.max.y);
        if (dx * dx + dy * dy < q.radius * q.radius && q.feet.z < b.max.z && q.feet.z + q.height > b.min.z && (arrived || !q.falls)) crushed_.push_back(i);
    }
}

// Mat_Emissive_GreenGlow and Mat_Emissive_RedGlowB
Vec3 MapParts::lamp(int part) const {
    const State& s = states_[size_t(part)];
    return s.gone || s.wait > 0 ? Vec3{10, .871f, 0} : Vec3{.466f, 10, 1.08f};
}

Box MapParts::box(int part) const {
    const Vec3 room{kRoom, kRoom, kRoom}, by = moved(part);
    const Box& b = map_->parts[size_t(part)].box;
    return {b.min + by - room, b.max + by + room};
}

// Its Trigger counts whatever touches it, not only people: an ability opens it as well. Only people keep it from closing (watch).
void MapParts::passes(const Vec3& thrown) {
    for (size_t k = 0; k < states_.size(); k++)
        if (map_->parts[k].byItself && map_->parts[k].watched.holds(thrown)) states_[k].passed = true;
}

void MapParts::step(float dt, const Vec3& feet, float radius, float height, const std::vector<Body>& alive) {
    crushed_.clear();
    for (size_t k = 0; k < states_.size(); k++) {
        State& s = states_[k];
        const PartCpu& p = map_->parts[k];
        s.wait = std::max(0.f, s.wait - dt);
        if (const float lasts = p.switches.empty() ? 0 : p.switches[0].leverTime; lasts > 0)
            s.lever = s.pulled ? std::min(1.f, s.lever + dt / lasts) : std::max(0.f, s.lever - dt / lasts);
        if (s.gone) continue;
        if (p.touch) {
            const Box b = box(int(k));
            const auto in = [&](const Body& q) {
                return q.feet.x + q.radius > b.min.x && q.feet.x - q.radius < b.max.x && q.feet.y + q.radius > b.min.y && q.feet.y - q.radius < b.max.y
                    && q.feet.z + q.height > b.min.z && q.feet.z < b.max.z;
            };
            if (in({feet, radius, height}) || std::any_of(alive.begin(), alive.end(), in)) damage(int(k), s.life);
            continue;
        }
        if (p.byItself) watch(k, dt, alive);
        const float goal = s.opening ? 1.f : 0.f;
        if (!moves(p) || s.open == goal) continue;
        const float way = dt / std::max(.01f, s.opening ? p.openTime : p.closeTime);
        s.open = s.opening ? std::min(1.f, s.open + way) : std::max(0.f, s.open - way);
        place(k);
        if (p.crushes && !s.opening) crush(k, alive);
        if (s.open == goal) news_.push_back({Arrives, int(k), s.opening});
    }
}

MapParts::Hand MapParts::atHand(const Vec3& eye) const {
    for (size_t k = 0; k < states_.size(); k++) {
        if (states_[k].gone) continue;
        const std::vector<PartCpu::Switch>& all = map_->parts[k].switches;
        for (size_t i = 0; i < all.size(); i++) {
            const Vec3 d = all[i].place - eye;
            if (dot(d, d) >= all[i].reach * all[i].reach) continue;
            // not through a wall; the switch itself may be in the way
            const RayHit wall = map_->collision.raycast(eye, all[i].place);
            if (!wall.found || (1 - wall.t) * std::sqrt(dot(d, d)) < kOwnSize) return {int(k), int(i)};
        }
    }
    return {};
}

void MapParts::use(int part) {
    State& s = states_[size_t(part)];
    if (s.gone || s.wait > 0) return;
    const PartCpu& p = map_->parts[size_t(part)];
    if (p.turns) {
        if (s.open < 1) return;
        s.turned = std::remainder(s.turned + p.turns, 6.28318531f);
        s.open = 0;
    } else s.opening = !s.opening;
    s.pulled = !s.pulled;
    s.wait = p.wait;
    news_.push_back({Starts, part, s.opening});
}

void MapParts::damage(int part, float amount) {
    State& s = states_[size_t(part)];
    if (s.gone || amount <= 0 || map_->parts[size_t(part)].life <= 0) return;
    s.life -= amount;
    if (s.life > 0) return;
    s.gone = true;
    place(size_t(part));
    news_.push_back({Breaks, part});
    for (size_t k = 0; k < states_.size(); k++)
        if (map_->parts[k].closedBy == part && states_[k].opening) close(k);
}

void MapParts::close(size_t k) {
    states_[k].opening = false;
    news_.push_back({Starts, int(k), false});
}
