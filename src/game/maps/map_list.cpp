#include "game/maps/map_list.h"
#include "map_list_text.h"
#include <sstream>

static std::vector<MapInfo> readMaps() {
    std::vector<MapInfo> r;
    std::istringstream all(kMapListText);
    for (std::string line; std::getline(all, line);) {
        std::istringstream words(line);
        MapInfo m;
        std::string picture;
        if (line.starts_with("#") || !(words >> m.file >> m.name >> picture)) continue;
        for (std::string region; words >> region;) m.regions.push_back(region);
        r.push_back(std::move(m));
    }
    return r;
}

const std::vector<MapInfo>& allMaps() {
    static const std::vector<MapInfo> all = readMaps();
    return all;
}

const MapInfo* findMap(const std::string& file) {
    for (const MapInfo& m : allMaps())
        if (m.file == file) return &m;
    return nullptr;
}
