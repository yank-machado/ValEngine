// A mod: a folder of "mods", next to "data", with mod.txt, which says what it is and what can be chosen, main.lua, which is what it does, and
// whatever it uses. What the player chose is apart, in mods.txt: the folder can be given to someone else as it is. docs/MODS.md has the
// rules for who writes one. Independent of window and video.
#pragma once
#include <filesystem>
#include <map>
#include <string>
#include <variant>
#include <vector>

struct ModOption {
    enum Kind { Key, Switch, Number, Choice } kind = Switch;
    std::string id, name;
    float standard = 0, least = 0, most = 1;  // Key: its code; Choice: the place in choices
    std::vector<std::string> choices;
};

struct ModFile {
    static constexpr int kApi = 1;  // goes up when a mod written before would stop working
    std::filesystem::path folder;
    std::string id, name, author, version, about;
    std::vector<ModOption> options;
    std::string error;  // why it cannot run; empty: it can
    const ModOption* option(const std::string& id) const;
};

ModFile readMod(const std::filesystem::path& folder);
std::vector<ModFile> listMods(const std::filesystem::path& folder);  // by name
// A file of the mod, by the name its code gives it; empty when it would be out of the folder.
std::filesystem::path modPath(const std::filesystem::path& folder, const std::string& name);
int keyCalled(const std::string& name);  // "F5", "Space Bar"; 0: nobody knows it
std::filesystem::path newModFolder(const std::filesystem::path& folder, const std::string& name);  // one nobody has; it is not created

using ModValue = std::variant<bool, double, std::string>;

// What the player decided about each mod, and what each one asked to keep.
struct ModChoices {
    struct One {
        bool on = false;
        std::map<std::string, float> options;
        std::map<std::string, ModValue> saved;
    };
    std::map<std::string, One> mods;  // by id
    std::string author;  // of the last one created here
    std::vector<std::string> given;  // the ones that come with the game and were already put in the folder
    bool read(const std::filesystem::path& file);
    bool write(const std::filesystem::path& file) const;
    float value(const ModFile& m, const ModOption& o) const;
};
