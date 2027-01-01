// What the detailed log of the training needs to remember from one frame to the next. Who writes it is App, in training_log_play.cpp.
#pragma once
#include "game/bots/bots.h"
#include "game/modes/training_log.h"
#include "game/settings/keys.h"
#include <array>
#include <deque>
#include <map>
#include <string>
#include <vector>

// A target is a life of a bot, and not its place in Bots::list.
struct LoggedTarget {
    int id = 0;
    bool alive = false, visible = false, shown = false;  // shown: the log said that it is in view
    double last = 0;  // when it was last in view
};

// Where the head of an enemy is from the aim: degrees to the right and up, and how big it looks.
struct AimOffset {
    int who = -1;  // -1: nobody
    float right = 0, up = 0, radius = 0, dist = 0;
    float away() const { return std::sqrt(right * right + up * up); }
};

// A shot before its damage is done, when it can still be asked where it would go in other ways.
struct ShotStory {
    bool asked = false;
    AimOffset target;
    int withoutRoll = -1, aimOnly = -1;  // region; -1: nobody
};

struct LoggedHit {
    Hit hit;
    bool wall = false;
};

struct TrainingRecord {
    TrainingLog log;
    std::string place, level;
    std::vector<LoggedTarget> targets;
    int nextId = 1;
    double aimedAt = -9, watchedAt = -1, perfAt = 0, latency = -1;
    long mouseX = 0, mouseY = 0;
    std::vector<double> frames, latencies, reactions;  // ms
    std::array<bool, kActionCount> held{};
    std::string weapon, news;
    bool reloading = false, markDown = false;
    std::map<std::string, std::string> errors;
    int shots = 0, hits = 0, head = 0, kills = 0, deaths = 0, marks = 0;
    double played = 0;
    std::filesystem::path picture;  // of a mark, to save when this frame is drawn

    // The last shots, as the screen explains them.
    struct Line {
        std::string what, why;
        bool good = false;
        double at = 0;
    };
    std::deque<Line> lines;
};
