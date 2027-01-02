// The first time, or after a version that reads something else: what the game needs to open is read from the installed VALORANT, and the
// screen says what is going on. The rest is read while playing (App::startReaders).
#pragma once
#include "game/weapons/skins.h"
#include <filesystem>
#include <list>
#include <optional>
#include <string>
#include <vector>

class Setup {
public:
    enum State { Waiting, Reading, Ready, Failed };

    struct Job {
        std::string name, now;  // now: what it is doing, or why it failed
        std::vector<std::string> args;
        int parts = 1, done = 0;  // files
        State state = Waiting;
        std::unique_ptr<GameReader> reader;
    };

    Setup(const std::filesystem::path& data, bool ascentComes);  // finds what is missing. ascentComes: it is being read while one plays
    bool needed() const { return !jobs.empty(); }
    void step(double time);  // a few at a time
    void retry();
    bool finished() const;
    bool failed() const;  // nothing else is running, and something went wrong
    const std::optional<std::string>& blocked() const { return blocked_; }  // why nothing at all can be read: no key, no mappings, no VALORANT
    float progress() const;
    std::list<Job> jobs;
private:
    std::filesystem::path data_;
    double checked_ = 0;
    bool opened_ = false;  // a reader already opened the packages of the game
    std::optional<std::string> blocked_;
};
