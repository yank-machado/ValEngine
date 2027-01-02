// Reads the player's local VALORANT settings (sensitivity, toggles, hand, blood, tracers, enemy highlight color,
// crosshairs and key bindings).
// Files are only read, never written. Independent of window and video so it can be tested without opening the game.
#pragma once
#include "game/settings/settings.h"
#include <filesystem>
#include <string>
#include <vector>

struct ValorantImport {
    std::string account;
    bool sens = false;
    int crosshairs = 0;
    int keys = 0;
};

// %LOCALAPPDATA%/VALORANT/Saved/Config; empty when LOCALAPPDATA is not set.
std::filesystem::path valorantConfigFolder();

// Account folders containing Windows/RiotUserSettings.ini, most recently modified first.
std::vector<std::filesystem::path> valorantAccounts(const std::filesystem::path& configDir = valorantConfigFolder());

// Reads one account folder into settings. On failure, settings is left unchanged and error explains why.
bool importValorantConfig(Settings& settings, const std::filesystem::path& accountDir, ValorantImport& result, std::string& error);

// Reads the most recently modified account folder under configDir.
bool importLatestValorantConfig(Settings& settings, ValorantImport& result, std::string& error,
    const std::filesystem::path& configDir = valorantConfigFolder());
