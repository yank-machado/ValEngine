// The catalog of what is read from the game: every line whole, and none that data_versions.txt does not know.
#include "app/game_data.h"
#include "engine/core/data_versions.h"
#include "game/abilities/ability_kit.h"
#include <cstdio>
#include <cstring>
#include <fstream>
#include <set>
#include <sstream>

static int failures = 0;
static void check(bool ok, const std::string& what) {
    if (!ok) failures++;
    std::printf("%s %s\n", ok ? "ok  " : "FAIL", what.c_str());
}

int main(int count, char** args) {
    std::ostringstream text;
    if (count > 1) text << std::ifstream(args[1]).rdbuf();
    const DataVersions versions(text.str());
    const std::set<std::string> lists{"surfaces", "banners"};  // one list stands for the whole folder
    std::set<std::string> files;
    std::set<std::wstring> logs;
    for (size_t i = 0; i < size_t(GameData::Count); i++) {
        const GameData what = GameData(i);
        const GameDataInfo& d = infoOf(what);
        const std::string file = d.file ? d.file : "";
        check(!file.empty() && d.command && files.insert(file).second, "line " + std::to_string(i) + " has a file of its own and a command: " + file);
        if (file.empty() || !d.command) continue;
        check(!d.version || std::strlen(d.version) == 4, file + ": its version has four letters");
        check(!d.log || (logs.insert(d.log).second && d.told), file + ": what is read while playing has a log of its own and is told in the chat");
        const std::string inside = file.find('.') != file.npos ? file : file + (lists.contains(file) ? "/list.txt" : file == "agents" ? "/any.agent" : "/any." + file);
        check(versions.of(inside) > 0, file + ": data_versions.txt has its number");
        const auto command = commandOf("data", what);
        check(command.size() == (d.subject ? 3u : 2u) && command.front() == d.command && std::filesystem::path(command.back()) == (d.toFolder ? std::filesystem::path("data") : std::filesystem::path("data") / file),
            file + ": its command ends where it goes");
    }

    const auto folder = std::filesystem::temp_directory_path() / L"val_game_data_tests";
    std::error_code e;
    std::filesystem::remove_all(folder, e);
    std::filesystem::create_directories(folder, e);
    check(!hasCurrent(folder, GameData::Hud), "what is not there is not current");
    std::ofstream(dataPath(folder, GameData::Hud), std::ios::binary) << infoOf(GameData::Hud).version << "rest";
    check(hasCurrent(folder, GameData::Hud), "the version of this application is");
    std::ofstream(dataPath(folder, GameData::Hud), std::ios::binary) << "TRU0rest";
    check(!hasCurrent(folder, GameData::Hud), "another one is not");
    check(!hasCurrent(folder, GameData::Voices), "nor what has no version of its own");

    for (const std::string& agent : agentsWithKit()) check(versions.of(kitOf(agent)->file()) > 0, agent + ": data_versions.txt has the number of its abilities");
    const GameDataInfo& first = infoOf(GameData::Abilities);
    check(kitOf(first.subject) && std::string(kitOf(first.subject)->file()) == first.file, "the line of the abilities is of an agent that has them");

    Readings none(folder);
    check(none.names().empty() && !none.isReading(GameData::Hud) && !none.poll(GameData::Hud, 10), "nothing is being read at first");
    std::filesystem::remove_all(folder, e);
    std::printf("%d failures\n", failures);
    return failures > 0;
}
