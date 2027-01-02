// A rope of the map, which one climbs or slides along (BP_RopeAscender).
#pragma once
#include "engine/physics/collision.h"
#include <vector>

// A box turned in any way: each side goes from -1 to 1.
struct TurnedZone {
    Vec3 axis[3], offset;
    bool holds(const Vec3& p) const;
    bool touches(const Vec3& feet, float radius, float height) const;  // a standing body
};

struct Rope {
    struct Place {
        Vec3 at, ahead;  // ahead: the way the line goes there
        float key = 0;  // how far along it, one for each stretch
        float away = 0;
    };

    std::vector<Vec3> points;  // kSteps for each stretch
    Vec3 up, plane;  // of the line; of the plane that says which way one wants to go
    float run = 0, walk = 0, acceleration = 0, braking = 0, sideways = 0;  // cm/s and cm/s2
    float holdsAfter = 0, leavesAfter = 0;  // seconds without it before holding it again, and on it before letting go
    bool automatic = false;  // goes by itself to the end
    TurnedZone zone;  // where one can hold it
    int piece = -1;

    static constexpr int kSteps = 32;
    float last() const { return float(points.size() - 1) / kSteps; }
    Place nearest(const Vec3& p) const;
};
