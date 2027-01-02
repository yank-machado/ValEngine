// What is inside the program for the mods: the ones to begin from and their documentation (mods.rc).
#pragma once
#include <filesystem>
#include <string>
#include <vector>

struct ModTemplate {
    const char *name, *says;
    const wchar_t *about, *code;  // mod.txt and main.lua
};
const std::vector<ModTemplate>& modTemplates();
bool writeMod(const std::filesystem::path& folder, const ModTemplate& from, const std::string& name, const std::string& author);  // empty name: as it is
std::string embedded(const wchar_t* name);
