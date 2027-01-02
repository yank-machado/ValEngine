#include "game/modes/game_mode.h"
#include "game/maps/level.h"
#include "game/modes/ranks.h"
#include <algorithm>

namespace {
    // A map to walk on and shoot, alone: the enemies are those of its drills. The tests put bots around the player to measure them.
    class OpenMap : public GameMode {
    public:
        bool hasBots(const Settings& s) const override { return s.botsEnabled > 0; }

        BotRules botRules(const Settings& s, bool playerAlive) const override {
            BotRules r{int(s.botsCount), BotsMode(int(s.botsMode)), s.botsArmor > 0, s.botsNear ? 200.f : 600.f,
                s.botsNear ? 520.f : 3500.f, 1, s.botsShoot > 0 && playerAlive, .585f, 6.5f, .22f, .61f};
            if (s.botsGun >= 0) r.guns = {BotGun(int(s.botsGun))};
            else {
                r.guns.clear();
                for (int g = 0; g < kBotGuns; g++) r.guns.push_back(BotGun(g));
            }
            applyRank(r, int(s.botsRank));
            return r;
        }

        bool endlessReserve(const Settings&) const override { return true; }
    };

    // Skins map: five still targets that never shoot.
    class SkinsRange : public OpenMap {
    public:
        bool hasBots(const Settings&) const override { return true; }

        BotRules botRules(const Settings& s, bool playerAlive) const override {
            BotRules r = OpenMap::botRules(s, playerAlive);
            r.living = 5;
            r.mode = StandStill;
            r.shootBack = false;
            return r;
        }
    };

    // A drill of a map (game/drills), which brings its own rules for the bots.
    class DrillMode : public GameMode {
    public:
        explicit DrillMode(const DrillPlace& place) : rules_(place.bots), heals_(place.heals), horde_(place.horde) {}
        bool hasBots(const Settings&) const override { return true; }

        BotRules botRules(const Settings& s, bool playerAlive) const override {
            BotRules r = rules_;
            r.armor = s.botsArmor > 0 || r.everyone;
            r.shootBack = r.everyone || ((horde_ ? s.hordeShoot : s.botsShoot) > 0 && playerAlive);
            r.playerOut = r.everyone && !playerAlive;
            applyRank(r, int(s.botsRank));
            return r;
        }

        float lifeAfterKill(float life) const override { return heals_ ? kFullLife : life; }
        bool endlessMagazine(const Settings& s) const override { return s.drillAmmo == 0 && !rules_.everyone; }
        bool endlessReserve(const Settings& s) const override { return s.drillAmmo < 2 && !rules_.everyone; }
    private:
        BotRules rules_;
        bool heals_, horde_;
    };

    // Shoot the orbs of a song (game/rhythm). No bots, and the magazine never empties.
    class Rhythm : public GameMode {
    public:
        bool hasBots(const Settings&) const override { return false; }
        BotRules botRules(const Settings&, bool) const override { return {}; }
        bool endlessMagazine(const Settings&) const override { return true; }
    };
}

std::unique_ptr<GameMode> makeGameMode(const Level& level) {
    if (level.screen) return std::make_unique<Rhythm>();
    if (level.drill) return std::make_unique<DrillMode>(*level.drill);
    if (level.isSkinsRange) return std::make_unique<SkinsRange>();
    return std::make_unique<OpenMap>();
}
