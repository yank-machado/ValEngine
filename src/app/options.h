// What the command line and the environment ask for. Everything a test run can fake is read here, once.
#pragma once
#include "engine/render/renderer.h"
#include <array>
#include <filesystem>
#include <string>
#include <utility>
#include <vector>

// a key held during a stretch of the test, in seconds since the start
struct FakeKey {
    int k;
    float from, until;
};

// a drag, or a click when it does not move, with the left (0) or right (1) button over the interface
struct FakeClick {
    int button;
    float from, until, x0, y0, x1, y1;
};

// --test <folder> <fps> <menu 0|1> [map] [x y z yaw]: walks by itself for 3 s, measures the FPS, saves the image and closes.
// The VAL_* variables below change what the test does; docs/TESTING.md lists them.
struct TestOptions {
    bool on = false;
    std::filesystem::path folder;  // where the results go
    float fps = 0;
    bool menu = false, shop = false;  // which window stays open
    bool visible = false;  // shows the window and lets the sound out; without it the test runs unseen and unheard
    std::string language;  // VAL_LANGUAGE, English when unset
    bool fullscreen = false;
    std::array<float, 2> resolution{};  // 0 x 0: the one of the window
    float renderScale = 100, trueStretch = 0;
    bool hasPosition = false;
    Vec3 position;
    float yaw = 0;  // radians
    double time = 3;  // seconds until the capture
    double limit = 180;  // real seconds until it gives up, so that an unseen test never stays running
    double fixedStep = 0;  // fixed clock, to measure without the computer's hiccups
    float volume = 0;
    bool hasCamera = false;  // fixed study camera
    float botAway = 0, botSide = 0;  // camera in front of the first bot
    Camera camera;
    std::string action;  // what the hands do; see WeaponButtons App::testButtons
    std::string weapon, swapTo, skin, request, trace, hands, agent;
    bool hasPieces = false;
    unsigned grip = 0, side = 0;  // instead of the roll
    std::vector<std::string> botGuns;  // of each bot, in order
    float botsReload = -1;  // all of them held at this instant of the reload
    std::string bots, botsMode, blood, tracers, voices, left;
    std::vector<FakeKey> keys;
    std::vector<FakeClick> clicks;
    long mouse = 0, mouseDown = 0;  // counts, at 2 s
    std::array<float, 5> move{};  // degrees per second (side, height), step (forward, side) and how long it lasts, in seconds
    std::string crosshairCode;
    int tab = -1, subtab = 0;
    std::string collection;  // weapon to open in the Collection, or "Agent"
    std::wstring skinSearch;  // VAL_SKIN_SEARCH can include text outside the system code page
    bool toggle = false;
    bool refresh = false;  // reads again what is of an older version
    std::string updateFrom;  // where the new versions are, instead of GitHub: http://127.0.0.1:<port>
    bool update = false;  // presses the update button at 2 s
    double shotAt = 2.8;
    double dies = -1;  // when the player is killed; negative: never
    bool noEffects = false, download = false;
    float bloom = -1;
    std::vector<std::pair<std::string, float>> sequence;  // VAL_THEN="inspect 1.5 reload 6"
    std::string strip;  // VAL_STRIP="equip 0.1 0.3 0.5"
    std::string match;
    int kills = 0;
    std::wstring song;  // beatmap of the rhythm mode
    double songFrom = 0;
    bool songVideo = false;
    int deathmatch = 0, deathmatchRank = -1;  // kills that win it; 0: none. Rank of the bots, from 0
    std::string drill;  // one made in the editor: the name of its file; with editor, opens it there
    std::string clipboard;  // what was copied before; the one of the computer is never touched
    bool setup = false;  // reads what is missing before the map, as outside the tests
    bool editor = false, newSong = false;  // newSong: the editor places the first orbs, as in a new beatmap
};

struct Options {
    bool preview = false;  // --preview: interactive settings and the built-in training room, no game files
    std::wstring map;  // --map <file>: a map converted by the extractor, or a built-in one by name; without it, the main menu
    std::filesystem::path drill;  // one made in the editor, to play as soon as the map opens
    bool horde = false;  // instead of one of those
    bool deathmatch = false;  // or this
    std::filesystem::path exe;
    std::string version;  // of this delivery: tools/dev.ps1 leaves it in version.txt, next to the application
    TestOptions test;
};

Options readOptions();
