// What goes on when the player leaves one place for another: the window, the video card, the interface the reading of all the skins and of the maps, and the updates.
// Everything else belongs to App, which is born and ends with each place.
#pragma once
#include "app/game_hud/hud_art.h"
#include "app/map_reads.h"
#include "app/refresher.h"
#include "engine/audio/sound.h"
#include "engine/render/renderer.h"
#include "game/weapons/skins.h"
#include "update/updater.h"
#include <filesystem>
#include <memory>
#include <optional>
#include <string>
#include <vector>

struct Program {
    HWND window = nullptr;
    Renderer renderer;
    std::shared_ptr<const HudPack> hud;  // the drawings of the interface
    std::unique_ptr<GameReader> extractor;
    std::unique_ptr<Refresher> refresher;
    std::unique_ptr<MapReads> mapReads;
    std::unique_ptr<update::Updater> updater;  // null: not installed, as in the folder of the project
    std::string notOpened;  // a new version that the launcher had to take back
    bool restarted = false, pressed = false;  // for the update; pressed: by a test
    Progress extraction;
    int extracting = -1;  // -1 nothing, 0 reading, 1 finished, 2 failed

    struct Next {
        std::wstring map;  // the name of its file, without the extension
        std::filesystem::path drill;  // one made in the editor, to play as soon as the map opens
        bool horde = false;  // instead of one of those
        bool deathmatch = false;  // or this
    };
    std::wstring map;  // the one chosen in the main menu
    enum class Side { Attack, Defense, Deathmatch } side = Side::Attack;  // and what is seen of it: the drills of a side, or the deathmatch
    // The sounds of the menus: the click that opens a place is heard to its end while the place opens.
    std::vector<SoundEvent> menuSounds;
    Sound menuSound;
    std::optional<Next> next;  // where to go after this place; none: the program ends
};
