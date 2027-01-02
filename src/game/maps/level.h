// Where the match happens: geometry, light, player spawn and fixed bot spots. A level comes from a .map file converted by the
// extractor or from code (the built-in rooms). To add a custom map, write one more builder and register it in kBuiltIns.
#pragma once
#include "engine/assets/map_file.h"
#include "engine/render/air_light.h"
#include "engine/render/glass.h"
#include "engine/render/renderer.h"
#include "game/drills/drill.h"
#include "game/player/movement.h"
#include <optional>
#include <string>
#include <vector>

// Text in relief floating in the air, facing -x.
struct SignSpot {
    std::wstring text;
    Vec3 center;
    float width = 0, relief = 0;
};

// The rhythm room: a 16:9 area in the air, facing -x, where the orbs appear and the video can play. The player walks on the ground, with
// see-through walls at the sides and behind and an invisible one ahead; the floor goes on from it until the area, only to be seen.
struct WallScreen {
    Vec3 center;
    float width = 0;
    Vec3 videoCenter;  // farther away, like the screen of a cinema
    float videoWidth = 0;
    Box ground;
};

struct Level {
    std::wstring name;
    std::wstring file;  // empty when nothing was requested on the command line
    bool hasMap = false;  // true: drawn from map; false: drawn from blocks
    MapCpu map;
    AirLight air;  // what lights weapons and people
    std::vector<Block> blocks;
    std::vector<GlassBox> glass;  // drawn over the map
    std::vector<Box> playerWalls;  // invisible, stop only the player
    World blocksWorld;
    Player start;
    float startYaw = 0;
    float botYaw = 3.1415927f;  // where the bots of botSpots face: -x
    std::vector<Vec3> botSpots;  // place of each bot, in order; empty: they roll on the map
    std::optional<SignSpot> sign;
    std::optional<WallScreen> screen;
    std::optional<DrillPlace> drill;  // the map is whole, and one part of it is used
    std::optional<Vec3> skyColor;  // linear light; empty: the renderer's own
    bool isSkinsRange = false;
    bool isMenu = false;  // nobody plays here: the main menu is over it
    bool isBackdrop = false;  // the map is only seen: one walks on the blocks
    bool hasSun() const { return hasMap; }  // places in the sun and places in the shade
    std::vector<World::Veil>& veils() { return (hasMap && !isBackdrop ? map.collision : blocksWorld).veils; }  // the smokes in it
    World& solids() { return hasMap && !isBackdrop ? map.collision : blocksWorld; }
    const World& world() const { return hasMap && !isBackdrop ? map.collision : blocksWorld; }
};

// Picks the built-in room for the request. A .map file starts from the training room, which stays in use if the file fails.
void buildLevel(Level& level, const std::wstring& request);
// Reads the .map file. The drawing data (textures, meshes, pieces) can be dropped once the scene has it.
bool loadLevelFile(Level& level, std::string& error);
void startFromMap(Level& level);  // the player spawns at the first spawn point of the map, which is of the defenders
