// What the mods tell the bots to do (bots.order in docs/MODS.md), from one step to the next.
#pragma once
#include "game/drills/walker.h"
#include "game/maps/ways.h"
#include "game/mods/mod_script.h"
#include <map>

class BotOrders {
public:
    // ways: of the map, or null while they are being found. false: there is no way to go there
    bool give(size_t which, Bot& b, const ModHost::Order* o, const Ways* ways, const World& world);
    void follow(size_t which, Bot& b, Command& c, float dt);
    bool arrived(size_t which, const Bot& b) const;
private:
    struct One {
        ModHost::Order order;
        SpikeRun run;
    };
    std::map<size_t, One> all_;
};
