// What is told in the chat: each thing once, when it changes, and in which channel.
#include "app/chat.h"
#include "game/modes/ranks.h"
#include <cstdio>
#include <filesystem>

static int failures = 0;
static void check(bool ok, const std::string& what) {
    if (!ok) failures++;
    std::printf("%s %s\n", ok ? "ok  " : "FAIL", what.c_str());
}

using Channel = ChatLog::Channel;

static bool ends(const GameChat& chat, size_t count, Channel channel = Channel::System, const std::string& text = "") {
    const auto& l = chat.log().lines();
    const bool ok = l.size() == count && (!count || (l.back().channel == channel && l.back().text == text));
    if (!ok) std::printf("     %d lines, the last one: %s\n", int(l.size()), l.empty() ? "" : l.back().text.c_str());
    return ok;
}

// Only how its round goes.
struct FakeDrill : Drill {
    News how;
    void go(float wait, const std::string& text, bool good) {
        wait_ = wait;
        how.text = text;
        how.good = good;
    }
    void reset(unsigned) override {}
    void playerDied() override {}
    void playerBack() override {}
    Command steer(Command c) const override { return c; }
    void confine(Player&) override {}
    int number() const override { return 0; }
    std::vector<std::pair<const char*, std::string>> columns() const override { return {}; }
    bool over() const override { return false; }
    bool holds() const override { return false; }
    std::optional<std::pair<int, int>> score() const override { return std::pair{2, 1}; }
    std::optional<float> clock() const override { return {}; }
    int remaining() const override { return -1; }
    News news() const override { return how; }
    void tick(float) override {}
    std::optional<Vec3> appear(size_t, const std::vector<Bot>&, const Vec3&) override { return {}; }
    Command drive(size_t, const Bot&, float) override { return {}; }
    bool arrived(size_t, const Bot&) override { return false; }
    void died(size_t) override {}
};

static Scoreboard board(int kills, int shots, int hits, int head) {
    Scoreboard s;
    s.kills = kills;
    s.shots = shots;
    s.hits = hits;
    s.head = head;
    return s;
}

int main() {
    const GameReader reader(std::filesystem::temp_directory_path(), L"val_game_chat_tests.log");
    {
        GameChat c;
        c.error("Spike", "", 1);
        check(ends(c, 0), "nothing failed: nothing is told");
        c.error("Spike", "no file", 2);
        c.error("Spike", "no file", 3);
        check(ends(c, 1, Channel::Error, "Spike: no file"), "an error is told once");
        c.error("Spike", "", 4);
        c.error("Spike", "no file", 5);
        check(ends(c, 2, Channel::Error, "Spike: no file"), "   and again when it comes back");
        c.version(false, 6);
        c.version(true, 7);
        c.version(true, 8);
        check(ends(c, 3, Channel::System, "A new version is ready: Esc, then Update and restart"), "a new version is told once");
    }
    {
        GameChat c;
        c.skin(false, reader, "Prime", 1);
        check(ends(c, 0), "no reading, no line");
        c.skin(true, reader, "Prime", 1);
        c.skin(true, reader, "Prime", 2);
        check(ends(c, 1, Channel::System, "Reading Prime from your VALORANT") && c.log().lines().back().busy, "a reading is one line that goes on");
        c.skin(false, reader, "Prime", 3);
        check(c.log().lines().size() == 1 && c.log().lines().back().channel == Channel::Error && c.log().lines().back().text.starts_with("Could not read Prime: "),
            "   and the same line says that it failed");
        c.notice("The read failed. See the log below.", reader, 3);
        check(c.log().lines().size() == 1, "   and the notice of the window does not repeat it");
        c.notice("The Vandal is ready", reader, 4);
        check(ends(c, 2, Channel::System, "The Vandal is ready"), "   another notice is told");
    }
    {
        GameChat c;
        c.refresh("", 0, "", 1);
        c.refresh("the bots", 0, "", 2);
        c.refresh("the bots", 1, "", 2.1);
        c.refresh("", 2, "disk full", 3);
        check(ends(c, 1, Channel::Warning, "2 files could not be updated, and stay as they were: disk full"), "the refresh says how many files failed");
        c.refresh("the spike", 2, "disk full", 70);
        c.refresh("", 2, "disk full", 135);
        check(ends(c, 2, Channel::System, "Ready: what this version changed, in 1:05"), "   and those of before are not counted again");
        Progress p;
        p.doneCount = 3;
        p.total = 9;
        p.seconds = 130;
        c.allSkins(p, -1, 140);
        check(c.log().lines().size() == 2, "all the skins: silent while nobody asks for them");
        c.allSkins(p, 0, 141);
        check(ends(c, 3, Channel::System, "Reading all skins: 3 of 9, 2 min left"), "   how it goes");
        c.allSkins(p, -1, 142);
        c.allSkins(p, -1, 143);
        check(ends(c, 3, Channel::Warning, "Stopped reading: 3 of 9 skins"), "   and how it ended");
    }
    {
        GameChat c;
        c.stops(false, .2, {1, 2, 3}, 1);
        check(ends(c, 0), "a stop while it opens is not told");
        c.stops(false, .2, {1, 2, 3}, 5);
        check(ends(c, 1, Channel::Warning, "The game stopped for 200 ms, at 1 2 3"), "a stop while playing is");
        c.stops(false, .2, {1, 2, 3}, 10);
        c.stops(true, .2, {1, 2, 3}, 20);
        c.stops(false, .2, {1, 2, 3}, 20.5);
        c.stops(false, .01, {1, 2, 3}, 40);
        check(c.log().lines().size() == 1, "   not one after the other, nor right after a menu, nor a short one");
        check(!c.ticks(true, 2, 50), "no sound while it opens");
        check(!c.ticks(true, 20, 51), "   nor later for that same line");
        c.say(Channel::System, "one", 52);
        check(c.ticks(true, 20, 52), "a new line has its sound");
        c.say(Channel::System, "two", 55);
        check(!c.ticks(true, 20, 55), "   but not soon after the last one");
        c.say(Channel::System, "three", 70);
        check(!c.ticks(false, 20, 70), "   nor when it is not seen");
    }
    {
        GameChat c;
        FakeDrill d;
        c.drill("Site A", 0, 9, 1);
        check(ends(c, 1, Channel::Match, std::string("Site A, ") + kRanks[0].name + " bots, ammo as in a match"), "the drill that was opened");
        d.go(3, "", false);
        c.round(d, board(5, 50, 25, 5), 40, 2);
        d.go(0, "", false);
        c.round(d, board(5, 50, 25, 5), 43, 5);
        d.go(0, "All dead", true);
        c.round(d, board(6, 60, 30, 6), 63, 25);
        c.round(d, board(6, 60, 30, 6), 64, 26);
        check(ends(c, 2, Channel::Match, "Round won 2-1: 1 kill, 50% accuracy, 20% HS, 0:20"), "a round is told once, with its own numbers");
        check(!c.songEnds(false) && c.songEnds(true) && !c.songEnds(true), "a song ends once");
        BotShot shot;
        shot.damage = 39.6f;
        shot.region = Leg;
        shot.dist = 1540;
        c.death("Jett", shot, 30);
        check(ends(c, 3, Channel::Match, std::string("Killed by Jett with the ") + gunName(shot.gun) + ": 40 to the legs, 15m"), "who killed the player");
        c.matchOver(board(6, 60, 30, 6), 75, 1, 31);
        check(ends(c, 4, Channel::Match, "Match over: 6 kills, 50% accuracy, 20% HS, 1:15, 1 death"), "the match has all the numbers");
        c.matchOver({}, 75, 1, 32);
        check(c.log().lines().size() == 4, "   and one without a shot is not told");
    }
    std::printf("%d failures\n", failures);
    return failures > 0;
}
