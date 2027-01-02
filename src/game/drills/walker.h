// How the bots of the drills go along a path.
#pragma once
#include "game/bots/bots.h"
#include "game/drills/drill_plan.h"
#include "game/drills/spike_routes.h"
#include <utility>

// What a bot on a path keeps its aim on: the place it was told to look at from the end. It looks there from a little before the path
// comes out to it, walking sideways or backwards if it has to; until then it just runs ahead.
struct Watched {
    Vec3 at;
    float from = 0;  // cm of the path, walked, when it starts looking there
};
// start: where the player holds, which says how far away the place is. Never where the player is now.
Watched watched(const DrillSpot& spot, const Vec3& start, const World& world);

// A bot going along its path, up to the end. Whatever is in the way it jumps over, or gives up.
struct Walker {
    size_t next = 0;  // point of the path it is going to
    bool there = false, stuck = false;  // stuck: could not go on, and stays where it is
    Command move(const DrillSpot& spot, const Bot& b, float dt);
    float faces(const DrillSpot& spot, const Watched& watch, const Vec3& pos) const;  // where it looks, from pos
    float nods(const DrillSpot& spot, const Watched& watch, const Vec3& pos) const;  // and how far up or down
private:
    bool aims(const DrillSpot& spot, const Watched& watch, const Vec3& pos) const;  // already at what it was told to
    float nearest_ = 1e9f, since_ = 0, rest_ = 0;  // seconds without getting any closer, and until another jump
    bool jumped_ = false;
    std::optional<Vec3> seen_;  // where it was in the last step
};

// The point of the path nobody gets to on foot; empty when all of it can be walked. It walks the path: not for every frame.
std::optional<size_t> blockedAt(const DrillSpot& spot, const World& world, const MapCpu* map = nullptr);  // map: for its portals and ropes

// A bot that left its place, for the spike or for the player.
class SpikeRun {
public:
    static constexpr float kSpeed = 480;  // cm per second, with some to spare
    bool begin(const SpikeRoutes& routes, const Vec3& from);  // false: there is no way
    bool begin(std::vector<Vec3> path, float yaw);  // to somewhere else, looking there to that side
    bool there() const { return walker_.there; }
    bool stuck() const { return walker_.stuck; }
    Command move(const Bot& b, float dt) { return walker_.move(way_, b, dt); }
    float faces(const Vec3& pos) const;  // ahead
private:
    Walker walker_;
    DrillSpot way_;
};
