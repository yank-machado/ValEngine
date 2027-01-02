#include "game/maps/level.h"
#include <cmath>
#include <filesystem>
#include <iterator>

namespace {
    constexpr int kMetal = 5, kWood = 6, kGlass = 8, kGlassFloor = 37;  // EAresSurfaceType

    std::vector<Block> createRoom() {
        const Vec3 surface{.42f, .44f, .46f}, pair{.62f, .56f, .46f}, cx{.25f, .48f, .52f}, orange{.75f, .38f, .16f};
        return {{{{-2000, -1500, -50}, {3000, 1500, 0}}, surface}, {{{-2050, -1500, 0}, {-2000, 1500, 500}}, pair},
            {{{3000, -1500, 0}, {3050, 1500, 500}}, pair}, {{{-2050, -1550, 0}, {3050, -1500, 500}}, pair},
            {{{-2050, 1500, 0}, {3050, 1550, 500}}, pair}, {{{600, -1000, 0}, {760, -300, 300}}, pair},
            {{{600, 300, 0}, {760, 1000, 300}}, pair}, {{{1300, -150, 0}, {1500, 50, 110}}, cx, -.35f, kMetal},
            {{{1500, 250, 0}, {1700, 450, 200}}, cx, -.35f, kMetal}, {{{0, 700, 0}, {200, 1000, 40}}, orange, -.35f, kWood},
            {{{200, 700, 0}, {400, 1000, 80}}, orange, -.35f, kWood}, {{{400, 700, 0}, {600, 1000, 120}}, orange, -.35f, kWood}};
    }
    void trainingRoom(Level& level) {
        level.blocks = createRoom();
        level.start.pos = {-1200, 0, 1};
    }

    // Skins map: a floor of glass high in the sky of Ascent. The five bots stand side by side on a low stage, in front of the glass wall
    // where the name floats. The colors of the blocks are only seen while the sky was not read from the game.
    void skinsRange(Level& level) {
        constexpr float side = 1600, back = 2400, behind = -1000, high = 900, rail = 100, thin = 8, over = 4000;
        constexpr float row = 1500, gap = 240, step = 12, deep = 130, half = gap * 2 + 150;
        level.isSkinsRange = true;
        level.isBackdrop = true;
        level.file = std::filesystem::path(level.file).replace_filename(L"Sky.map").wstring();
        const auto glass = [&](const Box& box, float joints, float milk, int surface) {
            level.glass.push_back({box, joints, milk});
            level.blocks.push_back({box, {.55f, .68f, .76f}, 0, surface});
        };
        // the farthest first. The game has a kind of glass made to be walked on, with steps of its own
        glass({{back, -side, 0}, {back + thin, side, high}}, 800, 0, kGlass);
        glass({{behind, -side, -20}, {back, side, 0}}, 400, .02f, kGlassFloor);
        glass({{behind, -side, 0}, {back, -side + thin, rail}}, 800, .02f, kGlass);
        glass({{behind, side - thin, 0}, {back, side, rail}}, 800, .02f, kGlass);
        glass({{behind, -side, 0}, {behind + thin, side, rail}}, 800, .02f, kGlass);
        glass({{row - deep, -half, 0}, {row + deep, half, step}}, 0, .28f, kMetal);
        level.playerWalls = {{{behind - 40, -side - 40, 0}, {behind, side + 40, over}}, {{back, -side - 40, 0}, {back + 40, side + 40, over}},
            {{behind, -side - 40, 0}, {back, -side, over}}, {{behind, side, 0}, {back, side + 40, over}}};
        level.start.pos = {0, 0, 1};
        for (int k = -2; k <= 2; k++) level.botSpots.push_back({row, float(k) * gap, step});
        level.map.sun = {-.6869f, .3760f, .6219f};
        level.skyColor = Vec3{.33f, .42f, .62f};
        level.sign = SignSpot{L"@koalabrezo", {back - 60, 0, 520}, 1500, 14};
    }

    // The place behind the main menu: the sky of the skins map, with nothing in front.
    void menuSky(Level& level) {
        level.isMenu = level.isBackdrop = true;
        level.file = std::filesystem::path(level.file).replace_filename(L"Sky.map").wstring();
        level.blocks = {{{{-100, -100, -50}, {100, 100, 0}}, {.55f, .68f, .76f}}};
        level.start.pos = {0, 0, 1};
        level.skyColor = Vec3{.33f, .42f, .62f};
    }

    // Rhythm room: a platform open to the sky. The orbs appear ahead, centered at the height of the eyes. What is seen is drawn by
    // SpaceScene (app/rhythm); the block here only stops the player and the bullets.
    void rhythmRoom(Level& level) {
        constexpr float half = 640, front = 800, eye = 175, over = 900, thick = 40;
        // as wide as the area of the orbs and with its proportion; ahead, the same floor goes on, broken, until that area
        const Box ground{{260 - half * 2 * 9 / 16, -half, -50}, {260, half, 0}};
        const Vec3 &a = ground.min, &b = ground.max;
        level.blocks = {{{a, {front, b.y, 0}}, {}, 0, kMetal}};
        level.playerWalls = {{{a.x - thick, a.y, 0}, {a.x, b.y, over}}, {{b.x, a.y, 0}, {b.x + thick, b.y, over}},
            {{a.x - thick, a.y - thick, 0}, {b.x + thick, a.y, over}}, {{a.x - thick, b.y, 0}, {b.x + thick, b.y + thick, over}}};
        level.start.pos = {0, 0, 1};
        level.skyColor = Vec3{};
        level.screen = WallScreen{{front, 0, eye}, half * 2, {2000, 0, 440}, 2720, ground};
    }

    // Turns the sky so that the big islands and the golden clouds stay behind the bots, with the sun at their side.
    void placeSky(MapCpu& sky) {
        const float a = -45 * .0174532925f, c = std::cos(a), s = std::sin(a);
        const auto turn = [&](float& x, float& y) {
            const float before = x;
            x = x * c - y * s;
            y = before * s + y * c;
        };
        for (PieceCpu& p : sky.pieces)
            for (int row = 0; row < 4; row++) turn(p.m[row * 4], p.m[row * 4 + 1]);
        turn(sky.sun.x, sky.sun.y);
        sky.fog[0] = 0;  // up here the air is clear: it shows what is below the floor
    }

    // Rooms made in code. The name is the file name requested, without extension.
    struct BuiltIn {
        const wchar_t* name;
        void (*build)(Level&);
    };

    constexpr BuiltIn kBuiltIns[] = {{L"Menu", menuSky}, {L"Skins", skinsRange}, {L"Rhythm", rhythmRoom}};
}

void buildLevel(Level& level, const std::wstring& request) {
    level.file = request;
    level.name = std::filesystem::path(request).stem().wstring();
    void (*build)(Level&) = trainingRoom;
    bool isRoom = false;
    for (const BuiltIn& b : kBuiltIns)
        if (level.name == b.name) {
            build = b.build;
            isRoom = true;
        }
    build(level);
    if (isRoom && !level.isBackdrop) level.file.clear();
    for (const Block& b : level.blocks) level.blocksWorld.add(b.box, 0, b.surface);
    for (const Box& b : level.playerWalls) level.blocksWorld.add(b, 1);
    level.blocksWorld.prepare();
}

bool loadLevelFile(Level& level, std::string& error) {
    level.hasMap = loadMap(level.file, level.map, error);
    if (level.hasMap && level.isBackdrop) placeSky(level.map);
    else if (level.hasMap && level.air.load(std::filesystem::path(level.file).replace_extension(L".air").wstring()))
        level.air.scale(level.map.indirectLight);
    return level.hasMap;
}

void startFromMap(Level& level) {
    if (level.map.spawnPoints.empty()) return;
    // they stand a little over the floor
    constexpr float kOver = 50, kUnder = 300;
    Vec3& at = level.start.pos = level.map.spawnPoints[0].pos;
    if (const RayHit floor = level.world().raycast(at + Vec3{0, 0, kOver}, at - Vec3{0, 0, kUnder}, true); floor.found)
        at.z += kOver - (kOver + kUnder) * floor.t;
    level.startYaw = level.map.spawnPoints[0].yaw;
}
