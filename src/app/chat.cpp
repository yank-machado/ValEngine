#include "app/chat.h"
#include "game/modes/ranks.h"
#include <algorithm>
#include <cmath>
#include <cstdio>

namespace {
    constexpr const char* kSkin = "skin";
    constexpr double kLongFrame = .05;  // seconds: a stop one feels
    constexpr double kBetweenStops = 10;  // seconds between two lines about it
    constexpr double kTickAgain = 10, kTickFirst = 3;  // seconds, as in ThreadedChatMessageDisplayBoxV2

    template <class... A> std::string line(const char* how, A... a) {
        char b[256];
        std::snprintf(b, sizeof b, how, a...);
        return b;
    }

    std::string minutes(double seconds) { return line("%d:%02d", int(seconds) / 60, int(seconds) % 60); }

    int percent(int part, int all) { return all ? 100 * part / all : 0; }
}

bool GameChat::ticks(bool seen, double elapsed, double time) {
    if (log_.last() == heard_) return false;
    heard_ = log_.last();
    if (!seen || elapsed <= kTickFirst || time - tick_ <= kTickAgain) return false;
    tick_ = time;
    return true;
}

void GameChat::follow(const std::string& what, bool isReading, const GameReader& r, const std::string& name, double time) {
    Job& j = jobs_[what];
    if (isReading && !j.line) {
        j = {log_.say(Channel::System, "Reading " + name + " from your VALORANT", time, true), time, name};
    } else if (isReading && time - j.told > .5) {
        j.told = time;
        for (size_t k = r.log().size(); k--;)
            if (const std::string l = screenLogLine(r.log()[k]); !l.empty()) {
                const size_t from = l.find("] ") + 2;
                log_.change(j.line, Channel::System, "Reading " + j.name + ": " + l.substr(from, l.find(": ", from) - from), time, true);
                break;
            }
    } else if (!isReading && j.line) {
        const bool good = r.result() == 1;
        log_.change(j.line, good ? Channel::System : Channel::Error, good ? "Ready: " + j.name + ", in " + minutes(time - j.since)
            : "Could not read " + j.name + ": " + (r.failure().empty() ? "it stopped" : r.failure()), time, false);
        if (!good && what == kSkin) skinFailed_ = time;
        j = {};
    }
}

void GameChat::readings(const Readings& all, double time) {
    for (size_t i = 0; i < size_t(GameData::Count); i++)
        if (const GameData what = GameData(i); infoOf(what).told) follow(infoOf(what).file, all.isReading(what), all.reader(what), infoOf(what).told, time);
}

void GameChat::skin(bool isReading, const GameReader& reader, const std::string& name, double time) { follow(kSkin, isReading, reader, name, time); }

void GameChat::refresh(const std::string& news, int failures, const std::string& failure, double time) {
    Job& again = jobs_["refresh"];
    if (!news.empty()) {
        if (!again.line) again = {log_.say(Channel::System, "Updating what comes from your VALORANT: " + news, time, true), time, "", time};
        else if (time - again.told > .5) {
            again.told = time;
            log_.change(again.line, Channel::System, "Updating what comes from your VALORANT: " + news, time, true);
        }
    } else if (again.line) {
        const int failed = failures - std::exchange(refreshFailures_, failures);
        log_.change(again.line, failed ? Channel::Warning : Channel::System, failed ? line("%d files could not be updated, and stay as they were: ", failed) + failure
            : "Ready: what this version changed, in " + minutes(time - again.since), time, false);
        again = {};
    }
}

void GameChat::allSkins(const Progress& p, int state, double time) {
    if (state == 0) {
        const std::string now = p.total ? line("Reading all skins: %d of %d", p.doneCount, p.total) + (p.seconds > 60 ? line(", %d min left", p.seconds / 60) : "")
            : "Reading all skins";
        if (!allSkins_) allSkins_ = log_.say(Channel::System, now, time, true);
        else log_.change(allSkins_, Channel::System, now, time, true);
    } else if (allSkins_) {
        const std::string count = line("%d of %d skins", p.doneCount, p.total);
        log_.change(std::exchange(allSkins_, 0), state == 1 && !p.failures ? Channel::System : Channel::Warning,
            state == 1 ? "Ready: " + count + (p.failures ? line(", %d failed (extraction.log)", p.failures) : "") : "Stopped reading: " + count, time, false);
    }
}

void GameChat::error(const std::string& of, const std::string& text, double time) {
    if (isNews(of, text) && !text.empty()) say(Channel::Error, of + ": " + text, time);
}

// How a reading ended was already said.
void GameChat::notice(const std::string& text, const GameReader& reader, double time) {
    if (!isNews("notice", text)) return;
    const bool failed = text.starts_with("The read failed");
    if (failed && time != skinFailed_) say(Channel::Error, "The read failed: " + reader.failure(), time);
    else if (!failed && !text.empty())
        say(text.starts_with("Could not") || text.starts_with("The read") ? Channel::Error : Channel::System, text, time);
}

void GameChat::version(bool isReady, double time) {
    if (std::exchange(version_, isReady) != isReady && isReady) say(Channel::System, "A new version is ready: Esc, then Update and restart", time);
}

void GameChat::stops(bool expected, double gap, const Vec3& p, double time) {
    if (expected) calm_ = time;
    if (gap <= kLongFrame || time - calm_ <= 1 || time - stopped_ <= kBetweenStops) return;
    stopped_ = time;
    say(Channel::Warning, line("The game stopped for %d ms, at %d %d %d", int(std::lround(gap * 1000)), int(p.x), int(p.y), int(p.z)), time);
}

void GameChat::drill(const std::string& title, int rank, int ammo, double time) {
    static constexpr const char* kAmmo[]{"endless magazine", "endless ammo, with reloading", "ammo as in a match"};
    say(Channel::Match, title + ", " + kRanks[size_t(rank)].name + " bots, " + kAmmo[std::clamp(ammo, 0, 2)], time);
}

void GameChat::round(const Drill& drill, const Scoreboard& board, double matchTime, double time) {
    const bool waits = drill.wait() > 0;
    if (std::exchange(from_.waits, waits) && !waits) {
        from_.board = board;
        from_.at = matchTime;
    }
    const Drill::News news = drill.news();
    if (std::exchange(from_.news, news.text) == news.text || news.text.empty()) return;
    const auto score = drill.score();
    say(Channel::Match, std::string(news.good ? "Round won" : "Round lost") + (score ? line(" %d-%d", score->first, score->second) : "") + ": " + numbers(board, matchTime - from_.at), time);
}

void GameChat::song(const std::string& title, int score, float accuracy, int bestCombo, int misses, double time) {
    say(Channel::Match, title + line(": %d points, %.1f%% accuracy, best combo %d, %d missed", score, accuracy * 100, bestCombo, misses), time);
}

void GameChat::death(const std::string& killer, const BotShot& b, double time) {
    static constexpr const char* kWhere[]{"head", "body", "legs"};
    say(Channel::Match, "Killed by " + killer + " with the " + gunName(b.gun)
        + line(": %d to the %s, %dm", int(std::lround(b.damage)), kWhere[b.region == Head ? 0 : b.region == Leg ? 2 : 1], int(std::lround(b.dist / 100))), time);
}

// The numbers since the round, or the match, began.
std::string GameChat::numbers(const Scoreboard& s, double seconds) const {
    const Scoreboard& b = from_.board;
    const int kills = s.kills - b.kills, hits = s.hits - b.hits;
    return line("%d %s, %d%% accuracy, %d%% HS, ", kills, kills == 1 ? "kill" : "kills", percent(hits, s.shots - b.shots), percent(s.head - b.head, hits))
        + minutes(seconds);
}

// Before the numbers go back to zero, and when the game closes.
void GameChat::matchOver(const Scoreboard& board, double matchTime, int deaths, double time) {
    forgetMatch();
    if (board.shots == 0 && board.kills == 0) return;
    say(Channel::Match, "Match over: " + numbers(board, matchTime) + (deaths ? line(", %d %s", deaths, deaths == 1 ? "death" : "deaths") : ""), time);
}
