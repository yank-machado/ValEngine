#include "app/map_reads.h"
#include "engine/core/data_versions.h"
#include "game/maps/map_list.h"
#include "game/rhythm/beatmap.h"
#include "game/ui/language.h"
#include <algorithm>
#include <cmath>
#include <utility>

const std::vector<std::pair<std::wstring, std::string>>& gameMaps() {
    static const auto all = [] {
        std::vector<std::pair<std::wstring, std::string>> r;
        for (const MapInfo& m : allMaps()) r.emplace_back(std::wstring(m.file.begin(), m.file.end()), upperCase(m.name));
        return r;
    }();
    return all;
}

// The extractor writes beside the file and only puts it in its place when it is whole.
void MapReads::drop(const std::wstring& map) const {
    std::error_code e;
    std::filesystem::remove(data_ / (map + L".map.parcial"), e);
}

MapReads::MapReads(const std::filesystem::path& data) : data_(data), reader_(data, L"maps.log") {
    for (const auto& [map, title] : gameMaps()) drop(map);
}

MapReads::~MapReads() {
    reader_.stop();
    if (!now_.empty()) drop(now_);
    if (!later_.empty()) erase(later_);
}

bool MapReads::erase(const std::wstring& map) const {
    std::error_code e;
    drop(map);
    for (const wchar_t* with : {L".map", L".air", L".amb", L".map.version", L".amb.version"}) std::filesystem::remove(data_ / (map + with), e);
    return !std::filesystem::exists(data_ / (map + L".map"), e);
}

std::pair<int, int> MapReads::deleteAll(const std::wstring& playing) {
    reader_.stop();
    now_.clear();
    queue_.clear();
    again_.clear();
    failures_.clear();
    int gone = 0, failed = 0;
    for (const auto& [map, title] : gameMaps()) {
        std::error_code e;
        const bool here = std::filesystem::exists(data_ / (map + L".map"), e);
        if (here && map == playing) {
            later_ = map;
            continue;
        }
        (erase(map) ? gone : failed) += here;
    }
    ended_++;
    want(L"Ascent");
    return {gone, failed};
}

void MapReads::enter(const std::wstring& place) {
    if (later_.empty() || later_ == place) return;
    erase(std::exchange(later_, L""));
    ended_++;
    want(L"Ascent");
}

void MapReads::want(const std::wstring& map) {
    if (std::find(queue_.begin(), queue_.end(), map) != queue_.end()) return;
    std::error_code e;
    const bool here = std::filesystem::exists(data_ / (map + L".map"), e);
    if (here && !DataVersions::current().isOld(data_, textOf(map) + ".map")) return;
    std::erase(again_, map);
    if (here) again_.push_back(map);
    failures_.erase(map);
    queue_.push_back(map);
}

void MapReads::renew() {
    if (std::exchange(renewed_, true)) return;
    for (const auto& [map, title] : gameMaps())
        if (DataVersions::current().isOld(data_, textOf(map) + ".map")) want(map);
}

bool MapReads::renews(const std::wstring& map) const {
    const auto in = [&](const std::vector<std::wstring>& v) { return std::find(v.begin(), v.end(), map) != v.end(); };
    return in(queue_) && in(again_);
}

void MapReads::hurry(const std::wstring& map) {
    const auto q = std::find(queue_.begin(), queue_.end(), map), first = queue_.begin() + (now_.empty() ? 0 : 1);
    if (q != queue_.end() && q > first) std::rotate(first, q, q + 1);
}

void MapReads::step() {
    if (queue_.empty()) return;
    if (!now_.empty()) {
        const int state = reader_.check();
        if (state == 0) return;
        std::error_code e;
        if (state != 1 || !std::filesystem::exists(data_ / (now_ + L".map"), e)) {
            const std::string why = reader_.failure();
            failures_[now_] = why.empty() ? "it stopped" : why;
            drop(now_);
        }
        queue_.erase(queue_.begin());
        now_.clear();
        ended_++;
        return;
    }
    const std::wstring map = queue_.front();
    if (reader_.init({"map", textOf(map), textOf(data_ / (map + L".map"))})) now_ = map;
    else {
        failures_[map] = reader_.available() ? trLater("the reader did not start") : trLater("the reader was not found");
        queue_.erase(queue_.begin());
    }
}

MapReads::State MapReads::of(const std::wstring& map) const {
    if (map == now_) return State::Reading;
    if (std::find(queue_.begin(), queue_.end(), map) != queue_.end()) return State::Waiting;
    return failures_.contains(map) ? State::Failed : State::None;
}

std::string MapReads::failure(const std::wstring& map) const {
    const auto f = failures_.find(map);
    return f == failures_.end() ? "" : f->second;
}

std::string MapReads::doing() const {
    for (size_t i = reader_.log().size(); i--;)
        if (const std::string l = screenLogLine(reader_.log()[i]); !l.empty()) {
            const size_t from = l.find("] ") + 2;
            return l.substr(from, l.find(": ", from) - from);
        }
    return "Starting";
}

// The scenery comes in many pieces, and no one says how many: each one brings it closer to the materials, which come last.
float MapReads::part() const {
    int pieces = 0;
    for (const std::string& l : reader_.log()) {
        if (l.find("] Reading materials and textures") != l.npos) return .85f;
        pieces += l.find("] Reading the scenery") != l.npos;
    }
    return .05f + .75f * (1 - std::exp(-float(pieces) / 14));
}
