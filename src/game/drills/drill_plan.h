// A drill made in the editor, as it is saved: where the player starts and every place where a bot may be. Each round draws some of them.
#pragma once
#include "engine/physics/collision.h"
#include "game/spike/spike.h"
#include <filesystem>
#include <optional>
#include <string>
#include <utility>
#include <vector>

// Crouch: runs and crouches when it gets there. On a path, Jump is only at the end of it, and there is no Crouch.
enum class OpenWay { Run, Walk, Jump, Crouch };
inline constexpr int kOpenWays = 4;

struct DrillSpot {
    Vec3 pos;  // feet
    float yaw = 0;  // to where it looks; whoever comes from behind is not seen
    int gun = 13;  // see BotGun; -1: any of them
    bool crouched = false;  // while it waits
    std::optional<Vec3> opens;  // hides at pos and comes out to here when the player can be seen from it
    OpenWay way = OpenWay::Run;
    std::vector<Vec3> path;  // of a defense: where it goes from pos, one after the other; it stays at the last one
    const Vec3& looksFrom() const { return opens ? *opens : path.empty() ? pos : path.back(); }
};

struct DrillPlan {
    static constexpr int kMostSpots = 60, kMostBots = 30, kMostSteps = 24, kMostAtOnce = 10, kMostEnemies = 30;
    static constexpr float kLeastFuse = 5;
    std::string title = "New drill";
    std::string site;  // one of regionsOf(map); empty: others
    std::string map;  // name of the map file, without extension
    Vec3 start;
    float yaw = 0;
    bool defense = false;  // the bots come to the player, without end; if not, the player goes to them
    int atOnce = 3;  // of a defense: bots alive at the same time
    float gap = 2;  // of a defense: seconds from one to the next, more or less
    int seconds = 60;  // 0: no limit; with a spike, it is the spike who says
    std::optional<SpikeSpot> spike;  // already planted: by the player, or by the bots in a defense
    int enemies = 5;  // of a defense with a spike: how many come in a round; 0: they never stop
    bool still = false;  // of an attack with no spike: who waits at a mark never leaves it, only turns, aims and shoots
    int few = 60, many = 90;  // of each 100 places, how many have a bot in a round, the same in every part of the map
    std::vector<DrillSpot> spots;
    // Marks closer than this are the same place, in different ways: only one of them comes in a round.
    static constexpr float kSame = 80;
    static bool samePlace(const DrillSpot& a, const DrillSpot& b);
    std::vector<size_t> places(const std::vector<size_t>& order) const;  // one mark of each place, the first in this order
    std::pair<int, int> bots(size_t places) const;  // of a round with so many places: the least and the most
    std::pair<int, int> bots() const;
    std::string fullTitle() const { return site.empty() ? title : site + " - " + title; }
    bool settle();  // brings what was read to what can be; false: not a drill
};

bool loadPlan(DrillPlan& plan, const std::filesystem::path& file);  // false: not a drill
bool savePlan(const DrillPlan& plan, const std::filesystem::path& file);

struct SavedDrill {
    std::filesystem::path file;
    std::string title;  // with the site
    size_t spots = 0;
    bool defense = false;
    std::string site, name;  // as in DrillPlan
};
std::vector<SavedDrill> savedDrills(const std::filesystem::path& folder, const std::string& map);  // by site and name
std::vector<std::string> regionsOf(const std::string& map);  // the parts of a map, as the game calls them: A, B, C, Mid
std::string siteTitle(const std::string& site);  // A SITE, MID, OTHERS...
bool comesBefore(const std::string& siteA, const std::string& siteB);  // the letters, Mid and, at the end, the others
std::filesystem::path newDrillFile(const std::filesystem::path& folder);  // a name nobody uses
