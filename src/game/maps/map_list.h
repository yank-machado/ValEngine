// The maps of the game: tools/extractor/maps.txt, which the extractor reads too.
#pragma once
#include <string>
#include <vector>

struct MapInfo {
    std::string file, name;  // how the files of the game call it, and how people do
    std::vector<std::string> regions;  // its parts: A, B, C, Mid
};

const std::vector<MapInfo>& allMaps();
const MapInfo* findMap(const std::string& file);  // null: a map nobody wrote there
