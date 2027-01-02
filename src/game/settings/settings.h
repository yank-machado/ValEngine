#pragma once
#include "game/ui/crosshair.h"
#include "game/ui/language.h"
#include "game/player/movement.h"
#include "game/settings/keys.h"
#include "game/training/key_tap.h"
#include <filesystem>
#include <string>

inline constexpr size_t kMaxCrosshairs = 15;

struct Settings {
    static constexpr MovementSettings mov{};  // game values, not editable
    Language language = Language::English;
    // same as in the game: see degreesPerCount. adsSens and scopeSens multiply the sensitivity while aiming
    float sens = 0.4f, adsSens = 1, scopeSens = 1;
    Keys keys;
    float toggleCrouch = 0, toggleWalk = 0;  // 0 hold, 1 toggle
    std::vector<Crosshair> crosshairs = std::vector<Crosshair>(1);
    float currentCrosshair = 0, showCrosshair = 1;
    const Crosshair& crosshair() const { return crosshairs[size_t(currentCrosshair)]; }
    float gameFps = 240, menuFps = 60;  // 0 = unlimited
    float resolutionWidth = 0, resolutionHeight = 0;  // stretched to the window; 0: the one of the monitor
    float trueStretch = 0;  // the world is stretched too, and not only the interface
    float renderScale = 100;  // of the world, in %
    float vsync = 0;  // 1: lock presentation to monitor refresh rate (eliminates tearing)
    float showHud = 1;  // off: only the crosshair and the kill banner stay
    float showChat = 1;  // off: no message comes up; its key still opens the chat, also without the HUD
    float showInfo = 1, volume = 0.5f;
    float musicVolume = .6f, musicOffset = 0;  // rhythm mode; offset in ms: positive for sound that reaches the ear late
    float musicVideo = 0, editorVideo = 1;  // the video of the song: behind the orbs while playing, and in the beatmap editor
    float editorSnap = 0;  // beatmap editor: orbs stick to the beat grid; off, orbs go exactly where they are put
    float hitVolume = .6f, hitSound = 0;  // rhythm mode; hitSound: position in the list of hit_sounds.cpp
    float musicBanner = 0;  // kill banner on each perfect; off, as it covers the orbs
    float blood = 1;  // on bots: 1 blood, 0 sparks
    float tracers = 1;  // what the bullets leave in the air
    float toggleAim = 0, toggleScope = 1;
    float loopKills = 0;  // 1: the kills of the round go from 1 to 5, the ace, and start again
    float endlessAbilities = 0;  // 1: using an ability does not spend it
    float leftHanded = 0;  // the hand that holds the weapons: 0 the right one, 1 the left one
    float autoEquip = 0;  // which weapon comes back after the spike or an ability: 0 the most recent one (as the game comes, on PC), 1 the strongest
    float botsArmor = 1, botsShoot = 1, botsHitboxes = 0;
    float narration = 1;  // the announcer and the agents speak
    float killBanner = 1, skull = 1;
    float botsGun = 13;  // see BotGun; -1: each one with any of them
    float botsRank = 3;  // see kRanks
    float deathmatchGoal = 40;  // kills that win it
    float drillAmmo = 1;  // in drills: 0 the magazine never empties, 1 only the reserve, 2 as in a match
    float pixelOpenings = 0, pixelMarks = 1;  // over the map: where angles open, and what the player marked
    float recordLog = 1, shotReport = 0;  // the detailed log of the training (docs/TRAINING_LOG.md); the last shots explained on the screen
    float hordeApproach = 0, hordeCount = 5, hordeShoot = 0;  // the horde: see Approach; enemies at the same time; 1: they shoot too
    // the taps that help with a shot, only inside the engine: see TapOn; in ms. The holds are the best for the Vandal (tap_lab.h)
    float counterTap = 0, counterDelay = 0, counterHold = 95;
    float crouchTap = 0, crouchDelay = 0, crouchHold = 700;
    ShotTaps taps() const {
        return {{TapOn(int(counterTap)), counterDelay / 1000, counterHold / 1000}, {TapOn(int(crouchTap)), crouchDelay / 1000, crouchHold / 1000}};
    }
    float outline = 1, outlineColor = 0;  // see BotHighlight
    // only for the tests: bots that appear around the player on an open map; see BotsMode
    float botsEnabled = 0, botsCount = 3, botsMode = 0;
    bool botsNear = false;
};

bool loadSettings(Settings& a, const std::filesystem::path& file);
bool saveSettings(const Settings& a, const std::filesystem::path& file);
