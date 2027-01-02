#include "app/game_data.h"
#include "app/game_hud/hud_art.h"
#include "app/menu/skin_pictures.h"
#include "engine/assets/map_file.h"
#include "game/abilities/ability_view.h"
#include "game/bots/bot_renderer.h"
#include "game/deathmatch/deathmatch_view.h"
#include "game/rhythm/beatmap.h"
#include "game/spike/spike_view.h"
#include "game/ui/language.h"
#include <cstring>
#include <fstream>

// The numbers of data_versions.txt and the commands of the extractor (DataFiles.cs) speak of these same files.
static const std::array<GameDataInfo, size_t(GameData::Count)> kAll{{
    {"Game.hud", HudArt::kVersion, "hud", nullptr, false, L"hud.log", "interface", "the interface"},
    {"Knife.weapon", "TRAm", "weapons", nullptr, true, L"knife.log", "knife", "the knife"},
    {"hands", nullptr, "hands", nullptr, true, L"hands.log", "hands", "the hands"},
    {"agents", nullptr, "agents", nullptr, true, L"agents.log", "agents", "the agents"},
    {"Impacts.fx", "TRIA", "impacts", nullptr, false, L"impacts.log", "bullet marks", "the bullet marks"},
    {"surfaces", nullptr, "surfaces", nullptr, true, L"surfaces.log", "steps", "the steps"},
    {"voices", nullptr, "voices", nullptr, true, L"voices.log", "voices", "the voices"},
    {"banners", nullptr, "kill-banners", nullptr, true, L"banners.log", "kill banners", "the kill banners"},
    {"WeaponStats.txt", nullptr, "table", nullptr, false, L"stats.log", "weapon numbers", "the weapon numbers"},
    {"Sky.map", kMapVersions[0], "sky", nullptr, false, L"sky.log", "sky", "the sky"},
    {"Spike.spike", SpikeView::kVersion, "spike", nullptr, false, L"spike.log", nullptr, "the spike"},
    {"Deathmatch.dm", DeathmatchView::kVersion, "deathmatch", nullptr, false, nullptr, nullptr, nullptr},
    {"Jett.abilities", AbilityView::kVersion, "abilities", "Wushu", false, L"abilities.log", nullptr, "the abilities"},
    {"Ascent.map", kMapVersions[0], "map", "Ascent", false, nullptr, nullptr, nullptr},
    {"Bot.bot", BotRenderer::kVersion, "bot", nullptr, false, nullptr, nullptr, nullptr},
    {"icons", nullptr, "icons", nullptr, true, nullptr, "pictures of the skins", nullptr},
}};

const GameDataInfo& infoOf(GameData what) { return kAll[size_t(what)]; }

std::filesystem::path dataPath(const std::filesystem::path& data, GameData what) { return data / infoOf(what).file; }

std::vector<std::string> commandOf(const std::filesystem::path& data, GameData what) {
    const GameDataInfo& i = infoOf(what);
    std::vector<std::string> r{i.command};
    if (i.subject) r.push_back(i.subject);
    r.push_back(textOf(i.toFolder ? data : data / i.file));
    return r;
}

bool hasVersion(const std::filesystem::path& file, const char* version) {
    std::ifstream f(file.c_str(), std::ios::binary);
    char m[4]{};
    return f.read(m, 4) && std::memcmp(m, version, 4) == 0;
}

bool hasCurrent(const std::filesystem::path& data, GameData what) {
    const char* version = infoOf(what).version;
    return version && hasVersion(dataPath(data, what), version);
}

Readings::Readings(const std::filesystem::path& data) : data_(data) {
    all_.reserve(kAll.size());
    for (const GameDataInfo& i : kAll) all_.push_back({GameReader(data, i.log ? i.log : L"read.log")});
}

void Readings::start(GameData what, const std::vector<std::string>& more) {
    std::vector<std::string> args = commandOf(data_, what);
    args.insert(args.end(), more.begin(), more.end());
    startWith(what, args);
}

void Readings::startWith(GameData what, const std::vector<std::string>& args) {
    One& o = all_[size_t(what)];
    o.on = o.reader.init(args);
}

std::optional<int> Readings::poll(GameData what, double time) {
    One& o = all_[size_t(what)];
    if (!o.on || time - o.checked <= .5) return {};
    o.checked = time;
    const int r = o.reader.check();
    if (r) o.on = false;
    return r;
}

std::string Readings::names() const {
    std::string r;
    for (size_t i = 0; i < kAll.size(); i++)
        if (all_[i].on && kAll[i].name) r += (r.empty() ? "" : ", ") + std::string(tr(kAll[i].name));
    return r;
}
