#include "game/audio/surface_sounds.h"
#include "engine/core/file_reader.h"
#include "engine/render/model.h"
#include <algorithm>
#include <cmath>
#include <fstream>
#include <sstream>

namespace {
    constexpr const char *kVersion = "TRV2", *kList = "TRV3";
    constexpr float kHeard = 4000;  // MaxImpactEffectAudioDistance
    constexpr const char* kEnemy = ".enemy";

    std::vector<float> numbers(const std::string& text) {
        std::istringstream s(text);
        std::vector<float> r;
        for (float v; s >> v;) r.push_back(v);
        return r;
    }

    float along(const std::vector<float>& c, float x) {
        if (c.empty()) return 0;
        x = std::clamp(x, 0.f, float(c.size() - 1));
        const size_t k = size_t(x), n = std::min(k + 1, c.size() - 1);
        return c[k] + (c[n] - c[k]) * (x - float(k));
    }

    // The cutoff of a low pass of Wwise: straight down to 7 kHz at 30, and from there by the same ratio to 17 Hz at 100.
    float cutoff(float percent) {
        return percent <= 30 ? 20000 - 13000 * percent / 30 : 7000 * std::pow(17.f / 7000, (percent - 30) / 70);
    }

    const char* momentOf(Foot foot) { return foot == Foot::Run ? "run" : foot == Foot::Jump ? "jump" : "land"; }

    // the first wall sounds the same for every size of bullet
    int categoryOf(Touch::Kind kind) {
        switch (kind) {
            case Touch::First: return 0;
            case Touch::FirstStops: return 3;
            case Touch::Next: return 4;
            case Touch::NextStops: return 5;
            default: return 6;
        }
    }
}

bool SurfaceSounds::isCurrent(const std::filesystem::path& folder) {
    std::ifstream f(folder / L"list.txt");
    std::string first;
    return std::getline(f, first) && first == kList;
}

bool SurfaceSounds::init(const std::filesystem::path& folder) {
    if (!isCurrent(folder)) return false;
    folder_ = folder;
    lines_.clear();
    rules_.clear();
    ruleOf_.clear();
    std::ifstream f(folder / L"list.txt");
    for (std::string l; std::getline(f, l);) {
        std::istringstream s(l);
        Line q;
        if (!std::getline(s, q.kind, '\t') || !std::getline(s, q.who, '\t')) continue;
        if (q.kind == "pace") pace = std::max(.1f, std::strtof(q.who.c_str(), nullptr));
        if (q.kind == "landing") landing = std::strtof(q.who.c_str(), nullptr);
        if (q.kind == "path") {
            path_ = numbers(q.who);
            continue;
        }
        if (q.kind == "muffled" || q.kind == "rule") {
            std::string part;
            std::vector<std::vector<float>> all;
            while (std::getline(s, part, '\t')) all.push_back(numbers(part));
            if (q.kind == "rule" && all.size() == 4) rules_.push_back({all[0], all[1], all[2], all[3]});
            if (q.kind == "muffled" && all.size() == 1 && !all[0].empty()) ruleOf_[q.who] = size_t(all[0][0]);
            continue;
        }
        if (std::getline(s, q.moment, '\t') && std::getline(s, q.event)) lines_.push_back(q);
    }
    for (const Line& q : lines_)
        if (q.kind == "weapon" || q.kind == "impact" || (q.kind == "agent" && q.who == agent_)) load(q.event);
    return true;
}

void SurfaceSounds::use(const std::string& agent) {
    agent_ = agent;
    for (const Line& q : lines_)
        if (q.kind == "agent" && q.who == agent) load(q.event);
}

void SurfaceSounds::expect(const std::string& agent) {
    for (const Line& q : lines_)
        if (q.kind == "agent" && q.who == agent) load(q.event + kEnemy);
}

void SurfaceSounds::load(const std::string& event) {
    if (event.empty() || folder_.empty() || events_.contains(event) || loading_.contains(event)) return;
    loading_[event] = std::async(std::launch::async, read, folder_ / (event + ".sounds"));
}

void SurfaceSounds::update() {
    std::erase_if(loading_, [&](auto& l) {
        if (l.second.wait_for(std::chrono::seconds(0)) != std::future_status::ready) return false;
        events_[l.first] = l.second.get();
        return true;
    });
}

// A file that is missing or broken is an event without sound.
std::unique_ptr<SurfaceSounds::Event> SurfaceSounds::read(const std::filesystem::path& file) try {
    auto e = std::make_unique<Event>();
    FileReader l;
    if (!readWhole(file, l.b)) return e;
    char mark[4];
    l.copy(mark, 4);
    if (std::memcmp(mark, kVersion, 4)) return e;
    std::vector<int> which(l.count(4));
    for (int& w : which) w = l.one<int>();
    e->sounds = readEvents(l);
    for (SoundEvent& s : e->sounds) {
        auto& curves = e->curves.emplace_back();
        for (SoundVoice& v : s.voices) {
            v.quieter = l.one<float>();
            v.louder = l.one<float>();
            l.copy(curves.emplace_back(41).data(), 41 * sizeof(float));
        }
    }
    for (int w : which)
        if (w < -1 || w >= int(e->sounds.size())) return std::make_unique<Event>();
    // the impacts of bullets: 25 at once in the game, fewer on metal and on snow
    if (file.stem().string().find("Bullet_Impact") != std::string::npos)
        for (size_t s = 0; s < which.size(); s++)
            if (which[s] >= 0) e->sounds[size_t(which[s])].most = s == 5 ? 6 : s == 10 ? 8 : 25;
    e->which = std::move(which);
    return e;
} catch (const std::exception&) {
    return std::make_unique<Event>();
}

void SurfaceSounds::play(Sound& sound, const Line& line, int surface, float dist, float side,
    const Muffle& muffle) {
    const auto e = events_.find(line.event);
    if (e == events_.end() || surface < 0 || size_t(surface) >= e->second->which.size()) return;
    const int w = e->second->which[size_t(surface)];
    if (keepsList) played += line.kind + ' ' + line.moment + ' ' + std::to_string(surface) + ' ' + line.event + (w < 0 ? " silent\n" : "\n");
    if (w < 0) return;
    SoundEvent& s = e->second->sounds[size_t(w)];
    if (dist < 0) sound.play(s);
    else sound.playDistant(s, e->second->curves[size_t(w)], dist, side, muffle);
}

Muffle SurfaceSounds::muffle(const std::string& event, float dist, float detour) const {
    const auto k = ruleOf_.find(event);
    if (k == ruleOf_.end() || k->second >= rules_.size()) return {};
    const Rule& r = rules_[k->second];
    const float wall = along(path_, detour / 75) * 2;
    return {cutoff(along(r.dull, dist / 250)), along(r.low, wall), along(r.high, wall), along(r.gain, wall)};
}

void SurfaceSounds::step(Sound& sound, Foot foot, int surface, const std::string& weapon) {
    if (foot == Foot::None) return;
    for (const Line& q : lines_)
        if (q.moment == momentOf(foot) && ((q.kind == "agent" && q.who == agent_) || (q.kind == "weapon" && q.who == weapon)))
            play(sound, q, surface);
}

void SurfaceSounds::stepOf(Sound& sound, const std::string& agent, Foot foot, int surface, float dist, float side,
    float detour) {
    if (foot == Foot::None) return;
    for (Line q : lines_)
        if (q.kind == "agent" && q.who == agent && q.moment == momentOf(foot)) {
            const Muffle m = muffle(q.event, dist, detour);
            q.event += kEnemy;
            play(sound, q, surface, dist, side, m);
        }
}

// The game plays two sounds: the one of the knife and the one every knife shares, which is the one of a bullet on the first wall.
void SurfaceSounds::knife(Sound& sound, const std::string& event, int surface, float dist) {
    play(sound, {"knife", {}, "hit", event}, surface, dist);
    impact(sound, Touch::First, surface, dist, 0);
}

void SurfaceSounds::impact(Sound& sound, Touch::Kind kind, int surface, float dist, float side) {
    if (dist > kHeard) return;
    const std::string category = std::to_string(categoryOf(kind));
    for (const Line& q : lines_)
        if (q.kind == "impact" && q.who == category) play(sound, q, surface, dist, side);
}
