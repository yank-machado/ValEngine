// Everything the application reads from the installed VALORANT: one line for each, in game_data.cpp, with its file, the version this application
// reads, the command of the extractor and how the screen calls it. Setup reads what is needed to open; the rest is read while one plays.
#pragma once
#include "game/weapons/skins.h"
#include <array>
#include <filesystem>
#include <optional>
#include <string>
#include <vector>

// In the order the screen and the chat tell of them.
enum class GameData { Hud, Knife, Hands, Agents, Impacts, Surfaces, Voices, Banners, Stats, Sky, Spike, Deathmatch, Abilities, Ascent, Bot, Icons, Count };

struct GameDataInfo {
    const char* file;  // inside the data folder: a file, or the folder of many
    const char* version;  // its first four letters; null: each of its files has its own, or none
    const char* command;  // of the extractor
    const char* subject;  // what the command wants before the file; null: nothing
    bool toFolder;  // the command takes the data folder, and not the file
    const wchar_t* log;  // null: only Setup reads it
    const char* name;  // on the screen; null: it is not told there
    const char* told;  // in the chat
};

const GameDataInfo& infoOf(GameData what);
std::filesystem::path dataPath(const std::filesystem::path& data, GameData what);
std::vector<std::string> commandOf(const std::filesystem::path& data, GameData what);
bool hasVersion(const std::filesystem::path& file, const char* version);  // false for a file of another version, or that is not there
bool hasCurrent(const std::filesystem::path& data, GameData what);  // only for what has a version

// The readings that go on while one plays, each with a process and a log of its own.
class Readings {
public:
    explicit Readings(const std::filesystem::path& data);
    void start(GameData what, const std::vector<std::string>& more = {});  // more: after the arguments of the command
    void startWith(GameData what, const std::vector<std::string>& args);
    bool isReading(GameData what) const { return at(what).on; }
    // Twice a second, how it goes: 0 reading, 1 finished well, 2 failed. Nothing between one look and the next, or when it is not being read.
    std::optional<int> poll(GameData what, double time);
    const GameReader& reader(GameData what) const { return at(what).reader; }
    std::string names() const;  // for the screen, separated by commas
private:
    struct One {
        GameReader reader;
        bool on = false;
        double checked = 0;
    };
    const One& at(GameData what) const { return all_[size_t(what)]; }
    std::filesystem::path data_;
    std::vector<One> all_;  // never changes size: two threads start readings while the place opens
};
