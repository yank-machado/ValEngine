// Who goes through the portals of a map: the player and what the player throws. Only the rules; whoever draws and plays is told.
#pragma once
#include "engine/assets/map_file.h"
#include <vector>

class Portals {
public:
    void init(const MapCpu& map) { map_ = &map; reset(); }
    void reset();
    // Once per step. The portal that takes the player in this one, or null.
    const PortalCpu* step(float dt, const Vec3& feet, float radius, float height);
    bool holds() const { return taking_ >= 0; }  // about to take: the player stands still
    // Where the feet of who it takes come out, not through a wall nor under the floor.
    static Vec3 lands(const PortalCpu& p, const World& world, const Vec3& feet, float radius, float height);
    const PortalCpu* takes(int thrown, const Vec3& at);  // what was thrown goes at once
private:
    struct Gone {
        int who;  // 0: the player
        size_t portal;
        float left;
    };
    bool rests(int who, size_t portal) const;
    const MapCpu* map_ = nullptr;
    std::vector<Gone> gone_;
    int taking_ = -1;
    float wait_ = 0;
};
