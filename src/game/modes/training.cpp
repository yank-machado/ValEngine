#include "game/modes/training.h"
#include "engine/core/safe_file.h"
#include <algorithm>
#include <cmath>
#include <fstream>
#include <sstream>

static const char kTag[] = "VALTRAIN1";

float middleOf(std::vector<float> v) {
    if (v.empty()) return 0;
    std::sort(v.begin(), v.end());
    const size_t half = v.size() / 2;
    return v.size() % 2 ? v[half] : (v[half - 1] + v[half]) / 2;
}

ReactionClock::Eye& ReactionClock::at(size_t who) {
    if (who >= eyes_.size()) eyes_.resize(who + 1);
    return eyes_[who];
}

void ReactionClock::watch(size_t who, bool alive, bool seen, double now) {
    Eye& e = at(who);
    if (!alive) e = {};
    else if (seen) {
        if (e.since < 0) e.since = now;
        e.last = now;
    } else if (now - e.last > kForgets) e.since = -1;
}

void ReactionClock::hit(size_t who, double now, std::vector<float>& reactions) {
    Eye& e = at(who);
    if (!e.answered && e.since >= 0)
        if (const float took = float(now - std::max(e.since, busyUntil_)); took >= kLeast) reactions.push_back(took);
    e.answered = true;
    busyUntil_ = now;
}

// Fits in one piece of a line.
static std::string clean(std::string t) {
    for (char& c : t)
        if (c == '\t' || c == '\n' || c == '\r') c = ' ';
    return t;
}

std::string lineOf(const TrainingSession& s) {
    std::ostringstream o;
    o << s.when << '\t' << s.place << '\t' << s.level << '\t' << std::lround(s.seconds) << '\t' << s.shots << '\t' << s.hits << '\t'
      << s.head << '\t' << s.kills << '\t' << s.headshotKills << '\t' << s.deaths << '\t' << s.reactions << '\t' << s.reaction << '\t' << s.killTime;
    return o.str();
}

bool readLine(const std::string& line, TrainingSession& s) {
    TrainingSession r;
    std::istringstream in(line);
    if (!std::getline(in, r.when, '\t') || !std::getline(in, r.place, '\t') || !std::getline(in, r.level, '\t')) return false;
    if (!(in >> r.seconds >> r.shots >> r.hits >> r.head >> r.kills >> r.headshotKills >> r.deaths >> r.reactions >> r.reaction >> r.killTime)) return false;
    if (r.when.empty() || r.place.empty() || r.hits < 0 || r.shots < r.hits || r.head < 0 || r.hits < r.head || !(r.reaction >= 0) || !(r.killTime >= 0)) return false;
    s = std::move(r);
    return true;
}

// false: the file is there and is of another version, which must not be lost
static bool readAll(const std::filesystem::path& file, std::vector<TrainingSession>& all) {
    std::ifstream in(file);
    std::string line;
    std::error_code e;
    if (!in) return !std::filesystem::exists(file, e);
    std::getline(in, line);
    if (!line.starts_with(kTag)) return false;
    all.clear();
    while (std::getline(in, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (TrainingSession s; readLine(line, s)) all.push_back(std::move(s));
    }
    return true;
}

void Training::keepIn(const std::filesystem::path& file) {
    file_ = file;
    all_.clear();
    if (!readAll(file_, all_)) file_.clear();
}

void Training::begin(const std::string& when, const std::string& place, const std::string& level) {
    from_ = {};
    fromDeaths_ = 0;
    fromSeconds_ = 0;
    if (clean(place) == now_.place && level == now_.level) return;
    now_ = {};
    now_.place = clean(place);
    split(when, level);
}

void Training::split(const std::string& when, const std::string& level) {
    const std::string place = now_.place;
    now_ = {};
    now_.when = when;
    now_.place = place;
    now_.level = level;
    reactions_.clear();
    killTime_ = 0;
}

void Training::take(const Scoreboard& b, int deaths, double seconds) {
    if (now_.place.empty() || (b.shots == from_.shots && b.kills == from_.kills && deaths == fromDeaths_)) return;
    now_.seconds += seconds - fromSeconds_;
    now_.shots += b.shots - from_.shots;
    now_.hits += b.hits - from_.hits;
    now_.head += b.head - from_.head;
    now_.kills += b.kills - from_.kills;
    now_.headshotKills += b.headshotKills - from_.headshotKills;
    now_.deaths += deaths - fromDeaths_;
    killTime_ += b.killTime - from_.killTime;
    reactions_.insert(reactions_.end(), b.reactions.begin() + std::ptrdiff_t(from_.reactions.size()), b.reactions.end());
    now_.reactions = int(reactions_.size());
    now_.reaction = middleOf(reactions_);
    now_.killTime = now_.kills ? killTime_ / float(now_.kills) : 0;
    from_ = b;
    fromDeaths_ = deaths;
    fromSeconds_ = seconds;
    if (now_.counts()) save();
}

// What is on the disk is read again: another copy of the program may have written there.
void Training::save() {
    if (!file_.empty()) readAll(file_, all_);
    const auto mine = std::find_if(all_.rbegin(), all_.rend(), [&](const TrainingSession& s) { return s.when == now_.when && s.sameAs(now_); });
    if (mine != all_.rend()) *mine = now_;
    else all_.push_back(now_);
    if (file_.empty()) return;
    std::filesystem::path fresh = file_;
    fresh += L".tmp";
    {
        std::ofstream out(fresh, std::ios::trunc);
        out << kTag << '\n';
        for (const TrainingSession& s : all_) out << lineOf(s) << '\n';
        if (!out.flush()) return;
    }
    settleFile(fresh, file_);
}
