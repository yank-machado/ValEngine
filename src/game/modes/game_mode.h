// Rules of the match: when there are bots, how they behave and what a kill is worth. To create a mode, derive from GameMode and
// return it in makeGameMode.
#pragma once
#include "game/bots/bots.h"
#include "game/player/vitals.h"
#include "game/settings/settings.h"
#include <memory>

struct Level;

class GameMode {
public:
    virtual ~GameMode() = default;
    virtual bool hasBots(const Settings& settings) const = 0;
    virtual BotRules botRules(const Settings& settings, bool playerAlive) const = 0;
    virtual float lifeAfterKill(float) const { return kFullLife; }  // like the deathmatch kit
    virtual bool endlessMagazine(const Settings&) const { return false; }
    virtual bool endlessReserve(const Settings&) const { return false; }
    virtual double respawnDelay() const { return 1.2; }  // seconds
};

std::unique_ptr<GameMode> makeGameMode(const Level& level);
