// What is kept of each training session, to see the progress: accuracy, headshots, reaction and time to kill. A session is the time
// spent in one place with one difficulty, however many times it starts again.
#pragma once
#include "game/modes/scoreboard.h"
#include <filesystem>
#include <string>
#include <vector>

float middleOf(std::vector<float> values);  // the median: a long wait for one of them does not change it. 0 without any

// How long the player takes to hit an enemy that shows up: from the moment it is seen, or from the last hit on another one when the player was
// busy with it, until the first bullet that hits it. Once in the life of each one.
class ReactionClock {
public:
    static constexpr float kLeast = .1f;  // nobody reacts sooner: the aim was already there
    static constexpr double kForgets = .5;  // seconds out of sight until seeing it is new again

    void clear() {
        eyes_.clear();
        busyUntil_ = 0;
    }
    bool waits(size_t who) const { return who >= eyes_.size() || !eyes_[who].answered; }  // false: no need to know if it is seen
    void watch(size_t who, bool alive, bool seen, double now);  // once per frame, for each one
    void hit(size_t who, double now, std::vector<float>& reactions);
private:
    struct Eye {
        double since = -1, last = 0;  // -1: not seen
        bool answered = false;
    };
    Eye& at(size_t who);
    std::vector<Eye> eyes_;
    double busyUntil_ = 0;
};

struct TrainingSession {
    static constexpr int kLeastShots = 10;  // with fewer, the percentages say nothing
    std::string when;  // 2027-01-31 18:05:00, when it began
    std::string place, level;  // level: the difficulty; empty where it changes nothing
    double seconds = 0;
    int shots = 0, hits = 0, head = 0, kills = 0, headshotKills = 0, deaths = 0, reactions = 0;
    float reaction = 0, killTime = 0;  // seconds; 0: not measured

    bool counts() const { return shots >= kLeastShots; }
    float accuracy() const { return shots ? 100.f * float(hits) / float(shots) : 0; }
    float headshots() const { return hits ? 100.f * float(head) / float(hits) : 0; }
    bool sameAs(const TrainingSession& o) const { return place == o.place && level == o.level; }  // can be compared
    std::string title() const { return level.empty() ? place : place + ", " + level; }
};

std::string lineOf(const TrainingSession& s);
bool readLine(const std::string& line, TrainingSession& s);  // false: not a session

class Training {
public:
    void keepIn(const std::filesystem::path& file);
    // The numbers of the scoreboard start from zero. In the same place and with the same difficulty, the session goes on.
    void begin(const std::string& when, const std::string& place, const std::string& level);
    void split(const std::string& when, const std::string& level);  // another difficulty, with the scoreboard as it is
    void take(const Scoreboard& board, int deaths, double seconds);  // what was done since the last time, already saved
    const std::vector<TrainingSession>& sessions() const { return all_; }  // from the oldest one
    const TrainingSession& now() const { return now_; }
private:
    void save();
    std::filesystem::path file_;
    std::vector<TrainingSession> all_;
    TrainingSession now_;
    std::vector<float> reactions_;
    float killTime_ = 0;  // sum
    Scoreboard from_;  // what was already taken
    int fromDeaths_ = 0;
    double fromSeconds_ = 0;
};
