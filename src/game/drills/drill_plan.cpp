#include "game/drills/drill_plan.h"
#include "engine/core/safe_file.h"
#include "game/maps/map_list.h"
#include "game/ui/language.h"
#include <algorithm>
#include <cctype>
#include <cmath>
#include <fstream>
#include <numeric>
#include <sstream>

// One thing per line: its name and its values. Unknown lines are skipped, so that an old version opens a newer file.
static constexpr const char* kHeader = "drill 1";

namespace {
    bool good(const Vec3& v) { return std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z); }
    int siteOrder(const std::string& site) { return site.empty() ? 2 : site.size() == 1 ? 0 : 1; }
}

bool DrillPlan::settle() {
    if (map.empty() || !good(start) || !std::isfinite(yaw)) return false;
    if (title.empty()) title = "Drill";
    const std::vector<std::string> regions = regionsOf(map);
    if (std::find(regions.begin(), regions.end(), site) == regions.end()) site.clear();
    if (spike) {
        if (!good(spike->pos) || !std::isfinite(spike->yaw) || !std::isfinite(spike->seconds)) spike.reset();
        else spike->seconds = std::clamp(spike->seconds, kLeastFuse, Spike::kFuse);
    }
    for (DrillSpot& s : spots) s.gun = std::clamp(s.gun, -1, 19);
    atOnce = std::clamp(atOnce, 1, kMostAtOnce);
    gap = std::isfinite(gap) ? std::clamp(gap, 0.f, 20.f) : 2;
    enemies = std::clamp(enemies, 0, kMostEnemies);
    seconds = std::clamp(seconds, 0, 600);
    many = std::clamp(many, 1, 100);
    few = std::clamp(few, 1, many);
    return true;
}

bool DrillPlan::samePlace(const DrillSpot& a, const DrillSpot& b) {
    const auto near = [](const Vec3& p, const Vec3& q) { return std::hypot(p.x - q.x, p.y - q.y) < kSame && std::fabs(p.z - q.z) < 150; };
    return near(a.pos, b.pos) || near(a.looksFrom(), b.looksFrom());
}

std::vector<size_t> DrillPlan::places(const std::vector<size_t>& order) const {
    std::vector<size_t> r;
    for (size_t i : order)
        if (std::none_of(r.begin(), r.end(), [&](size_t o) { return samePlace(spots[i], spots[o]); })) r.push_back(i);
    return r;
}

std::pair<int, int> DrillPlan::bots(size_t places) const {
    const auto part = [&](int of100) { return std::clamp(int(std::lround(double(places) * of100 / 100)), 1, kMostBots); };
    return {part(few), part(many)};
}

std::pair<int, int> DrillPlan::bots() const {
    std::vector<size_t> all(spots.size());
    std::iota(all.begin(), all.end(), size_t(0));
    return bots(places(all).size());
}

bool loadPlan(DrillPlan& plan, const std::filesystem::path& file) {
    std::ifstream in(file);
    std::string line;
    if (!std::getline(in, line) || !line.starts_with(kHeader)) return false;
    DrillPlan p;
    bool saysSite = false;
    while (std::getline(in, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        std::istringstream s(line);
        std::string what;
        s >> what >> std::ws;
        if (what == "title") std::getline(s, p.title);
        else if (what == "map") std::getline(s, p.map);
        else if (what == "site") saysSite = true, std::getline(s, p.site);
        else if (what == "seconds") s >> p.seconds;
        else if (what == "fill") s >> p.few >> p.many;
        else if (what == "defense") p.defense = true, s >> p.atOnce >> p.gap;
        else if (what == "still") s >> p.still;
        else if (what == "enemies") s >> p.enemies;
        else if (what == "spike") {
            SpikeSpot q;
            if (s >> q.pos.x >> q.pos.y >> q.pos.z >> q.yaw >> q.seconds) p.spike = q;
        } else if (what == "start") s >> p.start.x >> p.start.y >> p.start.z >> p.yaw;
        else if (what == "spot") {
            DrillSpot q;
            if (s >> q.pos.x >> q.pos.y >> q.pos.z >> q.yaw >> q.gun >> q.crouched && good(q.pos) && std::isfinite(q.yaw)
                && p.spots.size() < size_t(DrillPlan::kMostSpots)) {
                if (int way = 0; s >> way) q.way = OpenWay(std::clamp(way, 0, kOpenWays - 1));  // older files do not have it
                p.spots.push_back(q);
            }
        } else if (what == "path" && !p.spots.empty()) {
            Vec3 v;
            if (s >> v.x >> v.y >> v.z && good(v) && p.spots.back().path.size() < size_t(DrillPlan::kMostSteps)) p.spots.back().path.push_back(v);
        } else if (what == "opens" && !p.spots.empty()) {
            Vec3 v;
            int way = 0;
            if (s >> v.x >> v.y >> v.z >> way && good(v)) {
                p.spots.back().opens = v;
                p.spots.back().way = OpenWay(std::clamp(way, 0, kOpenWays - 1));
            }
        }
    }
    // in older files the site is only in the title, as in "A - Main to site"
    if (const size_t cut = p.title.find(" - "); !saysSite && cut != std::string::npos && cut + 3 < p.title.size())
        for (const std::string& r : regionsOf(p.map))
            if (upperCase(r) == upperCase(p.title.substr(0, cut))) {
                p.site = r;
                p.title.erase(0, cut + 3);
                break;
            }
    if (!p.settle()) return false;
    plan = std::move(p);
    return true;
}

bool savePlan(const DrillPlan& p, const std::filesystem::path& file) {
    std::error_code e;
    std::filesystem::create_directories(file.parent_path(), e);
    std::filesystem::path fresh = file;
    fresh += L".tmp";
    std::ofstream out(fresh, std::ios::trunc);
    out << std::fixed;
    out.precision(3);
    const auto place = [&](const Vec3& v) -> std::ostream& { return out << v.x << ' ' << v.y << ' ' << v.z; };
    out << kHeader << "\ntitle " << p.title << "\nmap " << p.map << "\nsite " << p.site << "\nseconds " << p.seconds << "\nfill " << p.few << ' ' << p.many << '\n';
    if (p.defense) out << "defense " << p.atOnce << ' ' << p.gap << '\n';
    if (p.still) out << "still 1\n";
    out << "start ";
    place(p.start) << ' ' << p.yaw << '\n';
    if (p.spike) {
        out << "spike ";
        place(p.spike->pos) << ' ' << p.spike->yaw << ' ' << p.spike->seconds << "\nenemies " << p.enemies << '\n';
    }
    for (const DrillSpot& s : p.spots) {
        out << "spot ";
        place(s.pos) << ' ' << s.yaw << ' ' << s.gun << ' ' << s.crouched << ' ' << int(s.way) << '\n';
        for (const Vec3& v : s.path) {
            out << "path ";
            place(v) << '\n';
        }
        if (!s.opens) continue;
        out << "opens ";
        place(*s.opens) << ' ' << int(s.way) << '\n';
    }
    out.close();
    return out && settleFile(fresh, file);
}

std::vector<std::string> regionsOf(const std::string& map) {
    const MapInfo* m = findMap(map);
    return m ? m->regions : std::vector<std::string>{"A", "B", "C", "Mid"};  // a map nobody wrote there has everything
}

std::string siteTitle(const std::string& site) { return site.empty() ? "OTHERS" : site.size() == 1 ? upperCase(site) + " SITE" : upperCase(site); }

bool comesBefore(const std::string& a, const std::string& b) {
    return std::pair(siteOrder(a), upperCase(a)) < std::pair(siteOrder(b), upperCase(b));
}

std::vector<SavedDrill> savedDrills(const std::filesystem::path& folder, const std::string& map) {
    std::vector<SavedDrill> r;
    std::error_code e;
    for (const auto& f : std::filesystem::directory_iterator(folder, e)) {
        DrillPlan p;
        if (f.path().extension() != L".drill" || !loadPlan(p, f.path()) || p.map != map) continue;
        r.push_back({f.path(), p.fullTitle(), p.spots.size(), p.defense, p.site, p.title});
    }
    std::sort(r.begin(), r.end(), [](const SavedDrill& a, const SavedDrill& b) {
        if (a.site != b.site) return comesBefore(a.site, b.site);
        return std::pair(upperCase(a.name), a.file) < std::pair(upperCase(b.name), b.file);
    });
    return r;
}

std::filesystem::path newDrillFile(const std::filesystem::path& folder) {
    std::error_code e;
    for (int n = 1;; n++)
        if (auto f = folder / ("drill" + std::to_string(n) + ".drill"); !std::filesystem::exists(f, e)) return f;
}
