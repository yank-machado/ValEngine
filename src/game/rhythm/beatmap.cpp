#include "game/rhythm/beatmap.h"
#include "engine/core/safe_file.h"
#include <algorithm>
#include <cmath>
#include <fstream>
#include <sstream>

static const char kTag[] = "VALBEAT1";
static constexpr double kShortestCut = 1;  // seconds of song left by a cut

std::string textOf(const std::filesystem::path& path) {
    const auto u = path.u8string();
    return {u.begin(), u.end()};
}

std::filesystem::path pathOf(const std::string& text) { return std::u8string(text.begin(), text.end()); }

void Beatmap::add(Orb orb) {
    orb.id = nextId_++;
    orbs.push_back(orb);
    sort();
}

void Beatmap::sort() {
    std::stable_sort(orbs.begin(), orbs.end(), [](const Orb& a, const Orb& b) { return a.time < b.time; });
}

Orb* Beatmap::find(unsigned id) {
    const auto i = std::find_if(orbs.begin(), orbs.end(), [&](const Orb& o) { return o.id == id; });
    return i == orbs.end() ? nullptr : &*i;
}

void Beatmap::startAt(double time) {
    start = std::max(0., time);
    if (end > 0 && end < start + kShortestCut) end = 0;
}

void Beatmap::endAt(double time) {
    end = std::max(kShortestCut, time);
    if (end < start + kShortestCut) start = 0;
}

Beatmap Beatmap::played() const {
    Beatmap m = *this;
    std::erase_if(m.orbs, [&](const Orb& o) { return !plays(o.time); });
    if (end > 0)
        for (Orb& o : m.orbs)
            if (o.end() > end) o.hold = std::max(100.f, float((end - o.time) * 1000));
    return m;
}

double Beatmap::snap(double time) const {
    const double step = 60. / bpm / division;
    return std::max(0., firstBeat + std::round((time - firstBeat) / step) * step);
}

// Only looking for a file of another computer already makes Windows sign in there, and a beatmap may come from anybody: the video has to be on a
// drive, or on the same share as the beatmap.
static bool mayOpen(const std::filesystem::path& video, const std::filesystem::path& beatmap) {
    const auto root = video.root_name().native();
    return root.empty() || (root.size() == 2 && root[1] == L':') || root == beatmap.root_name().native();
}

static bool readBeatmap(const std::filesystem::path& file, Beatmap& map, std::string& error) {
    std::ifstream in(file);
    std::string line;
    if (!in) error = "The file could not be opened";
    else {
        std::getline(in, line);
        if (line.starts_with("\xEF\xBB\xBF")) line.erase(0, 3);  // some text editors add this mark
        if (!line.starts_with(kTag)) error = std::string("The first line is not ") + kTag;
    }
    if (!error.empty()) return false;
    Beatmap m;
    while (std::getline(in, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        std::istringstream s(line);
        std::string name;
        s >> name;
        const auto number = [&](float& target, float lo, float hi) {
            float v;
            if (s >> v && std::isfinite(v)) target = std::clamp(v, lo, hi);
        };
        const std::string rest = line.size() > name.size() ? line.substr(name.size() + 1) : "";
        if (name == "title") m.title = rest;
        else if (name == "video") m.video = pathOf(rest);
        else if (name == "approach") number(m.approach, 200, 3000);
        else if (name == "size") number(m.size, .03f, .25f);
        else if (name == "perfect") number(m.perfect, 10, 300);
        else if (name == "late") number(m.late, 50, 1000);
        else if (name == "bpm") number(m.bpm, 20, 400);
        else if (name == "first_beat") number(m.firstBeat, 0, 3600);
        else if (name == "start" || name == "end") {
            double v;
            if (s >> v && std::isfinite(v)) (name == "start" ? m.start : m.end) = std::max(0., v);
        } else if (name == "division") {
            float v = 2;
            number(v, 1, 8);
            m.division = int(v);
        } else if (name == "tap" || name == "hold") {
            Orb o;
            o.type = name == "tap" ? OrbType::Tap : OrbType::Hold;
            if (!(s >> o.time >> o.x >> o.y) || !std::isfinite(o.time) || o.time < 0) continue;
            o.x = std::clamp(o.x, 0.f, 1.f);
            o.y = std::clamp(o.y, 0.f, 1.f);
            if (o.type == OrbType::Hold) number(o.hold, 100, 60000);
            m.add(o);
        }
    }
    if (m.end > 0 && m.end <= m.start) m.end = 0;
    // a video that travels together with the beatmap
    std::error_code e;
    if (!mayOpen(m.video, file)) m.video = file.parent_path() / m.video.filename();
    else if (m.video.is_relative()) m.video = file.parent_path() / m.video;
    else if (!std::filesystem::exists(m.video, e))
        if (const auto here = file.parent_path() / m.video.filename(); std::filesystem::exists(here, e)) m.video = here;
    if (m.title.empty()) m.title = textOf(file.stem());
    map = std::move(m);
    return true;
}

// Files written outside the application may have anything in them.
bool loadBeatmap(const std::filesystem::path& file, Beatmap& map, std::string& error) {
    error.clear();
    try {
        return readBeatmap(file, map, error);
    } catch (const std::exception&) {
        error = "The text of the file is not UTF-8";
        return false;
    }
}

bool saveBeatmap(const std::filesystem::path& file, const Beatmap& m) {
    std::error_code e;
    std::filesystem::create_directories(file.parent_path(), e);
    // written aside and swapped, so a failure never leaves half a beatmap
    std::filesystem::path fresh = file;
    fresh += L".tmp";
    {
        std::ofstream out(fresh, std::ios::trunc);
        const bool isBeside = m.video.parent_path() == file.parent_path();
        out << kTag << "\ntitle " << m.title << "\nvideo " << textOf(isBeside ? m.video.filename() : m.video) << "\napproach "
            << m.approach << "\nsize " << m.size << "\nperfect " << m.perfect << "\nlate " << m.late << "\nbpm " << m.bpm
            << "\nfirst_beat " << m.firstBeat << "\ndivision " << m.division << '\n' << std::fixed;
        out.precision(3);
        if (m.start > 0) out << "start " << m.start << '\n';
        if (m.end > 0) out << "end " << m.end << '\n';
        for (const Orb& o : m.orbs) {
            out.precision(4);
            out << (o.type == OrbType::Tap ? "tap " : "hold ") << o.time << ' ' << o.x << ' ' << o.y;
            out.precision(0);
            if (o.type == OrbType::Hold) out << ' ' << o.hold;
            out << '\n';
        }
        if (!out.flush()) return false;
    }
    return settleFile(fresh, file);
}
