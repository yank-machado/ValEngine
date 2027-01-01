// Reaction time, and what is kept of each training session.
#include "game/modes/training.h"
#include "game/modes/training_log.h"
#include <cmath>
#include <cstdio>
#include <fstream>
#include <iterator>
static int failures = 0;

static void verifies(const char* n, bool ok) {
    std::printf("%s %s\n", ok ? "ok   " : "FAIL", n);
    failures += !ok;
}
static bool near(double a, double b) { return std::abs(a - b) < 1e-3; }

static void testReactions() {
    std::vector<float> r;
    ReactionClock c;
    c.watch(0, true, false, 1);
    c.watch(0, true, true, 2);
    c.watch(1, true, true, 2);
    c.hit(0, 2.3, r);
    verifies("from seeing it until the first hit", r.size() == 1 && near(r[0], .3));
    verifies("who was already hit is not looked for again", !c.waits(0) && c.waits(1));
    c.hit(0, 2.5, r);
    verifies("only the first hit of each one counts", r.size() == 1);
    c.watch(1, true, true, 2.5);
    c.hit(1, 2.9, r);
    verifies("the second one counts from the last hit on the first", r.size() == 2 && near(r[1], .4));
    c.watch(0, false, false, 3);
    c.watch(0, true, true, 4);
    c.hit(0, 4.25, r);
    verifies("another life counts again", r.size() == 3 && near(r[2], .25));
    c.hit(5, 5, r);
    verifies("hit without being seen, as through a wall", r.size() == 3);
    c.watch(2, true, true, 6);
    c.hit(2, 6.05, r);
    verifies("nobody reacts that soon", r.size() == 3);
    c.watch(3, true, true, 7);
    c.watch(3, true, false, 7.3);
    c.watch(3, true, true, 7.4);
    c.hit(3, 7.6, r);
    verifies("a blink does not start it again", r.size() == 4 && near(r[3], .6));
    c.watch(4, true, true, 8);
    c.watch(4, true, false, 9);
    c.watch(4, true, true, 10);
    c.hit(4, 10.2, r);
    verifies("out of sight for long, it is new", r.size() == 5 && near(r[4], .2));
    verifies("middle", near(middleOf({3, 1, 9}), 3) && near(middleOf({4, 1, 2, 9}), 3) && middleOf({}) == 0);
}

static Scoreboard board(int shots, int hits, int head, int kills, float killTime, std::vector<float> reactions) {
    Scoreboard s;
    s.shots = shots, s.hits = hits, s.head = head, s.kills = kills, s.killTime = killTime, s.reactions = std::move(reactions);
    return s;
}

static void testSessions() {
    const auto file = std::filesystem::temp_directory_path() / "val_training_tests.txt";
    std::filesystem::remove(file);
    {
        Training t;
        t.keepIn(file);
        t.begin("2027-01-01 10:00:00", "", "Gold");
        t.take(board(50, 20, 5, 5, 1, {}), 0, 60);
        verifies("where there is no training nothing is kept", t.sessions().empty());
        t.begin("2027-01-01 10:01:00", "ASCENT: A - \tdrill", "Gold");
        t.take(board(5, 2, 1, 1, .2f, {.3f}), 0, 10);
        verifies("a few shots are not a session", t.sessions().empty() && !std::filesystem::exists(file));
        t.take(board(20, 10, 5, 4, 1, {.3f, .5f}), 1, 30);
        verifies("what was already taken is not counted twice", t.sessions().size() == 1 && t.sessions()[0].shots == 20 && t.sessions()[0].deaths == 1 && near(t.sessions()[0].seconds, 30));
        t.begin("2027-01-01 10:02:00", "ASCENT: A - \tdrill", "Gold");
        t.take(board(20, 20, 5, 4, 1, {.4f}), 0, 30);
        const TrainingSession& s = t.sessions().back();
        verifies("starting again is the same session", t.sessions().size() == 1 && s.shots == 40 && near(s.accuracy(), 75) && near(s.headshots(), 100. / 3));
        verifies("reaction and time to kill", near(s.reaction, .4) && s.reactions == 3 && near(s.killTime, .25));
        t.split("2027-01-01 10:03:00", "Radiant");
        t.take(board(32, 26, 6, 5, 1.5f, {.4f, .6f}), 0, 50);
        verifies("another difficulty is another session", t.sessions().size() == 2 && t.sessions()[1].shots == 12 && near(t.sessions()[1].reaction, .6) && near(t.sessions()[1].killTime, .5));
    }
    Training t;
    t.keepIn(file);
    verifies("read again", t.sessions().size() == 2 && t.sessions()[0].place == "ASCENT: A -  drill" && t.sessions()[0].shots == 40 && t.sessions()[1].level == "Radiant" && near(t.sessions()[1].reaction, .6));
    std::ofstream(file, std::ios::app) << "broken\tline\n2027-01-01 11:00:00\tSKINS RANGE\t\t60\t30\t15\t3\t2\t1\t0\t0\t0\t0.1\n";
    t.keepIn(file);
    verifies("a broken line is left out, and the level may be empty", t.sessions().size() == 3 && t.sessions()[2].title() == "SKINS RANGE");
    std::ofstream(file) << "VALTRAIN9\nsomething newer\n";
    t.keepIn(file);
    t.begin("2027-01-01 12:00:00", "SKINS RANGE", "");
    t.take(board(20, 10, 5, 4, 1, {}), 0, 30);
    std::ifstream in(file);
    const std::string kept{std::istreambuf_iterator<char>(in), {}};
    verifies("the file of a newer version is not lost", kept == "VALTRAIN9\nsomething newer\n" && t.sessions().size() == 1);
    in.close();
    std::filesystem::remove(file);
}

static std::string whole(const std::filesystem::path& file) {
    std::ifstream in(file);
    return {std::istreambuf_iterator<char>(in), {}};
}

static void testLog() {
    verifies("a line", LogLine("x").number("a", 1.5).number("b", 2).number("c", -.0001).number("d", std::nan("")).flag("e", true).text("f", "a\"b\\\n").list("g", {1, -2.25}).done()
        == R"({"type":"x","a":1.5,"b":2,"c":0,"d":null,"e":true,"f":"a\"b\\\u000a","g":[1,-2.25]})");
    verifies("whole numbers keep their zeros", LogLine::written(100, 0) == "100" && LogLine::written(100, 2) == "100");
    const auto is = [](const char* a, const char* b) { return a && std::string(a) == b; };
    verifies("why", is(whyOf(3, 3, 3, true), "hit") && is(whyOf(2, 0, 0, true), "luck") && is(whyOf(0, 3, 3, true), "spread") && is(whyOf(0, 0, 3, true), "recoil")
        && is(whyOf(0, 0, 0, true), "aim") && !whyOf(0, 0, 0, false));
    verifies("part of them", partOf({5, 1, 3, 2, 4}, .5) == 3 && partOf({5, 1, 3}, 1) == 5 && partOf({}, .5) == 0);

    const auto folder = std::filesystem::temp_directory_path() / "val_training_log_tests";
    std::filesystem::remove_all(folder);
    TrainingLog log;
    log.keepIn(folder);
    log.add(LogLine("lost"), 1);
    log.open("2027-01-01 10:00:00", LogLine("session").number("version", 1), 100);
    log.addAt(LogLine("aim"), 100.5, 101);
    log.close();
    verifies("without a shot there is no file", !std::filesystem::exists(folder));
    log.open("2027-01-01 10:00:00", LogLine("session").number("version", 1), 0);
    log.startAt(100);
    log.addAt(LogLine("aim"), 100.5, 101);
    log.keep();
    log.add(LogLine("shot").number("n", 1), 101.25);
    log.close();
    const auto file = folder / "2027-01-01_10-00-00.jsonl";
    verifies("the lines, with their time", whole(file) == "{\"type\":\"session\",\"t\":0,\"version\":1}\n{\"type\":\"aim\",\"t\":0.5}\n{\"type\":\"shot\",\"t\":1.25,\"n\":1}\n");
    log.open("2027-01-01 10:00:00", LogLine("session"), 0);
    log.keep();
    log.close();
    verifies("two in the same second", std::filesystem::exists(folder / "2027-01-01_10-00-00_2.jsonl") && whole(file).size() > 50);
    std::ofstream(folder / "notes.jsonl") << "mine";
    for (int k = 0; k < int(TrainingLog::kSessions); k++) {
        char when[32];
        std::snprintf(when, sizeof when, "2027-01-02 10:00:%02d", k);
        log.open(when, LogLine("session"), 0);
        log.keep();
    }
    log.close();
    verifies("only the newest ones stay, and nothing else is deleted", !std::filesystem::exists(file) && std::filesystem::exists(folder / "2027-01-02_10-00-00.jsonl")
        && std::filesystem::exists(folder / "notes.jsonl"));
    std::filesystem::remove_all(folder);
}

int main() {
    testReactions();
    testLog();
    testSessions();
    std::printf("%d failures\n", failures);
    return failures != 0;
}
