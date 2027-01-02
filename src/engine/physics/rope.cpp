#include "engine/physics/rope.h"
#include <algorithm>
#include <cmath>

namespace {
    float along(const TurnedZone& z, int k, const Vec3& p) { return dot(z.axis[k], p) + (&z.offset.x)[k]; }
}

bool TurnedZone::holds(const Vec3& p) const {
    for (int k = 0; k < 3; k++)
        if (std::fabs(along(*this, k, p)) > 1) return false;
    return true;
}

// The body as a stack of balls.
bool TurnedZone::touches(const Vec3& feet, float radius, float height) const {
    for (float z = radius;; z += radius) {
        const Vec3 p = feet + Vec3{0, 0, std::min(z, height - radius)};
        bool in = true;
        for (int k = 0; k < 3 && in; k++) in = std::fabs(along(*this, k, p)) <= 1 + radius * std::sqrt(dot(axis[k], axis[k]));
        if (in) return true;
        if (z >= height - radius) return false;
    }
}

Rope::Place Rope::nearest(const Vec3& p) const {
    Place best;
    float least = 1e30f;
    for (size_t k = 0; k + 1 < points.size(); k++) {
        const Vec3 way = points[k + 1] - points[k], d = p - points[k];
        const float size = dot(way, way), t = size > 0 ? std::clamp(dot(d, way) / size, 0.f, 1.f) : 0;
        const Vec3 at = points[k] + way * t, left = p - at;
        if (const float away = dot(left, left); away < least) {
            least = away;
            best = {at, way * (1 / std::sqrt(std::max(size, 1e-6f))), (float(k) + t) / kSteps, 0};
        }
    }
    best.away = std::sqrt(least);
    return best;
}
