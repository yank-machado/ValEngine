// What a bot does with the things of the map on its way: the portals take it as they take the player, it climbs the ropes, and it opens or
// breaks the door in front of it. The doors that open by themselves only need it near (MapParts).
#pragma once
#include "game/maps/map_parts.h"
#include "game/maps/portals.h"
#include "game/player/movement.h"
#include <vector>

class MapUse {
public:
    struct Did {
        const PortalCpu* took = nullptr;  // and it is already on the other side
        bool busy = false;  // on a rope, or waiting for a door: it is not stuck
        bool walks = false;  // to at, where the switch of the door is
        int breaks = -1;  // the part it has to shoot, and where
        Vec3 at;
    };
    void init(const MapCpu* map, MapParts* parts) { map_ = map; parts_ = parts; reset(); }  // without parts the doors are left alone
    void reset() { users_.clear(); }
    void appeared(size_t who);
    // Once per step of each one, before its movement, which it changes. free: it is not fighting
    Did step(size_t who, Player& j, float& yaw, Command& c, const World& world, bool free, float dt);
private:
    struct User {
        Portals portals;
        unsigned step = 0;
        Did last;
        int seeks = -1;  // the part whose switch it walks to
        float sought = 0;  // for how long, seconds
    };
    void climb(Player& j, Command& c, const World& world) const;
    Did door(User& u, const Player& j, const Vec3& to, const World& world);
    Did toSwitch(User& u, const Player& j);
    const MapCpu* map_ = nullptr;
    MapParts* parts_ = nullptr;
    std::vector<User> users_;
};
