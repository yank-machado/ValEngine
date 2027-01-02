// What goes into the chat: what is being read from the game, how each match went, and what failed. Each thing is told once, when it
// changes, whatever the mode. Without video, sound or window: whoever draws it reads the log, and whoever plays it asks ticks.
#pragma once
#include "app/game_data.h"
#include "game/bots/bots.h"
#include "game/drills/drill.h"
#include "game/modes/scoreboard.h"
#include "game/ui/chat_log.h"
#include <functional>
#include <map>
#include <string>
#include <utility>

class GameChat {
public:
    using Channel = ChatLog::Channel;
    bool open = false;  // as the player left it, with its key

    const ChatLog& log() const { return log_; }
    void keepIn(const std::filesystem::path& file) { log_.keepIn(file); }
    void say(Channel channel, const std::string& text, double time) { log_.say(channel, text, time); }
    // The same words about the same thing are not told twice. True when they are new.
    bool isNews(const std::string& about, const std::string& now) { return std::exchange(told_[about], now) != now; }
    bool ticks(bool seen, double elapsed, double time);  // whether something new came that is worth its sound; once per frame

    // One line for each reading, from its start to how it ended.
    void readings(const Readings& all, double time);
    void skin(bool isReading, const GameReader& reader, const std::string& name, double time);
    // The maps added in the main menu. title: the one being read, or empty; failure: why one could not be read, or empty.
    void map(const std::string& title, const std::function<std::string(const std::string& title)>& failure, double time);
    void stopMap(double time);  // before all of them are deleted
    void refresh(const std::string& news, int failures, const std::string& failure, double time);  // what an update changed
    void allSkins(const Progress& progress, int state, double time);  // state: 0 reading, 1 finished well

    void error(const std::string& of, const std::string& text, double time);
    void notice(const std::string& text, const GameReader& reader, double time);  // of the weapons window, after skin
    void version(bool isReady, double time);
    // gap: seconds of the last frame; expected: it may be slow now
    void stops(bool expected, double gap, const Vec3& at, double time);

    void drill(const std::string& title, int rank, int ammo, double time);
    // match: what a deathmatch is called; empty: a drill
    void round(const Drill& drill, const Scoreboard& board, double matchTime, double time, const std::string& match = {});
    bool songEnds(bool ended) { return std::exchange(from_.songEnded, ended) != ended && ended; }
    void song(const std::string& title, int score, float accuracy, int bestCombo, int misses, double time);
    void death(const std::string& killer, const BotShot& shot, double time);
    void matchOver(const Scoreboard& board, double matchTime, int deaths, double time);
    void forgetMatch() { from_ = {}; }
private:
    struct Job {
        int line = 0;  // of the chat; 0: nothing being read
        double since = 0;
        std::string name;
        double told = 0;
    };
    void follow(const std::string& what, bool isReading, const GameReader& reader, const std::string& name, double time);
    std::string numbers(const Scoreboard& board, double seconds) const;

    ChatLog log_;
    // What was already told is kept, to tell only what changes.
    std::map<std::string, Job> jobs_;
    std::map<std::string, std::string> told_;
    int allSkins_ = 0, heard_ = 0;  // the line of the reading of all skins; the last line that was heard
    int refreshFailures_ = 0;
    bool version_ = false;
    struct {
        Scoreboard board;  // when the round began
        double at = 0;
        bool waits = false, songEnded = false;
        std::string news;
    } from_;
    double tick_ = -99, calm_ = 0, stopped_ = -99, skinFailed_ = -99;
};
