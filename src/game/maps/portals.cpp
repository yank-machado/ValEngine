#include "game/maps/portals.h"
#include <algorithm>
#include <cmath>

Vec3 PortalCpu::turned(const Vec3& v) const {
    const float s = std::sin(turn()), k = std::cos(turn());
    return {v.x * k - v.y * s, v.x * s + v.y * k, v.z};
}

Vec3 PortalCpu::exit(const Vec3& middle) const {
    const Vec3 d = (middle - from) * nearer;
    return to + turned({-d.x, -d.y, d.z});
}

void Portals::reset() {
    gone_.clear();
    taking_ = -1;
}

bool Portals::rests(int who, size_t portal) const {
    return std::any_of(gone_.begin(), gone_.end(), [&](const Gone& g) { return g.who == who && g.portal == portal; });
}

const PortalCpu* Portals::step(float dt, const Vec3& feet, float radius, float height) {
    for (Gone& g : gone_) g.left -= dt;
    std::erase_if(gone_, [](const Gone& g) { return g.left <= 0; });
    if (taking_ < 0) {
        for (size_t k = 0; map_ && k < map_->portals.size(); k++)
            if (!rests(0, k) && map_->portals[k].zone.touches(feet, radius, height)) {
                taking_ = int(k);
                wait_ = map_->portals[k].delay;
                break;
            }
        return nullptr;
    }
    // it takes whoever touched it, even if it is no longer there
    if ((wait_ -= dt) > 0) return nullptr;
    const size_t k = size_t(std::exchange(taking_, -1));
    gone_.push_back({0, k, map_->portals[k].rests});
    return &map_->portals[k];
}

Vec3 Portals::lands(const PortalCpu& p, const World& world, const Vec3& feet, float radius, float height) {
    const float half = height / 2;
    Vec3 middle = p.exit(feet + Vec3{0, 0, half});
    const Vec3 way = middle - p.to, flat{way.x, way.y, 0};
    if (const float away = std::sqrt(dot(flat, flat)); away > 1) {
        const Vec3 ahead = flat * (1 / away);
        if (const RayHit wall = world.raycast(p.to, p.to + ahead * (away + radius), true); wall.found) {
            const Vec3 at = p.to + ahead * std::max(0.f, wall.t * (away + radius) - radius - 1);
            middle = {at.x, at.y, middle.z};
        }
    }
    const Vec3 top{middle.x, middle.y, p.to.z};
    const float below = std::max(1.f, top.z - middle.z + half);
    if (const RayHit floor = world.raycast(top, top - Vec3{0, 0, below}, true); floor.found) middle.z = top.z - floor.t * below + half;
    return middle - Vec3{0, 0, half};
}

const PortalCpu* Portals::takes(int thrown, const Vec3& at) {
    for (size_t k = 0; map_ && k < map_->portals.size(); k++)
        if (map_->portals[k].zone.holds(at) && !rests(thrown, k)) {
            gone_.push_back({thrown, k, map_->portals[k].rests});
            return &map_->portals[k];
        }
    return nullptr;
}
