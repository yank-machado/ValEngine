// A whole match of the bots against each other, in a floor with some walls: nobody at the keys.
#include "game/deathmatch/deathmatch.h"
#include "game/modes/ranks.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
static int failures = 0;

static void verifies(const char* name, float v, float lo, float hi) {
    const bool ok = v >= lo && v <= hi;
    std::printf("%s %-62s %.3f (expected %.3f to %.3f)\n", ok ? "ok   " : "FAIL", name, v, lo, hi);
    failures += !ok;
}

static BotSkeleton skeleton() {
    BotSkeleton e;
    e.names = {"Root"};
    e.parents = {-1};
    e.boxes = {{0, Body, {0, 0, 100}, {0, 0, 130}, 20}, {0, Head, {0, 0, 165}, {0, 0, 165}, 12}};
    const Bone o{{}, {}, {1, 1, 1}};
    for (auto& body : e.base) body = {o};
    e.add("Idle_LB", {0, 1, {0}, {{{o}}, {{o}}}});
    return e;
}

static std::vector<FreeStart> starts() {
    std::vector<FreeStart> r;
    for (int x = 0; x < 7; x++)
        for (int y = 0; y < 5; y++) r.push_back({{-2700.f + 900 * float(x), -1800.f + 900 * float(y), 0}, {0, 1.5f, 3}, (x + y) % 2 == 0});
    return r;
}

static void build(World& m) {
    m.add({{-3500, -2600, -50}, {3500, 2600, 0}});
    for (int x = 0; x < 3; x++)
        for (int y = 0; y < 3; y++) {
            const float px = -2000.f + 1800 * float(x), py = -1400.f + 1300 * float(y);
            m.add({{px, py, 0}, {px + 600, py + 60, 400}});
            m.add({{px, py, 0}, {px + 60, py + 500, 400}});
        }
    m.prepare();
}

struct Match {
    Deathmatch game;
    Bots bots;
    Player player;
    const World& m;
    MovementSettings mov;
    BotRules rules = Deathmatch::place().bots;
    int kills = 0, twice = 0, hurtSafe = 0;
    Match(const World& world, std::shared_ptr<const Ways> ways, int goal, unsigned seed, int rank = kGold) : game(starts(), world, ways, goal), m(world) {
        bots.pilot = &game;
        bots.init(skeleton(), {});
        applyRank(rules, rank);
        rules.playerOut = true;
        bots.reset(seed);
        game.reset(seed);
        player.pos = {0, 0, -5000};
    }
    void step() {
        bots.rules = rules;
        bots.step(m, player, mov);
        kills += int(bots.kills.size());
        for (const BotKill& k : bots.kills) twice += k.by == k.who;
        bots.kills.clear();
        bots.shots.clear();
        bots.steps.clear();
    }
    void run(float seconds) { for (int i = 0; i < int(seconds * 128); i++) step(); }
};

int main() {
    World world;
    build(world);
    auto ways = std::make_shared<Ways>();
    ways->find(world, {starts()[0].feet});

    std::printf("== a match of the bots ==\n");
    {
        Match g(world, ways, 20, 7);
        g.run(2);
        verifies("all of them are there from the countdown", float(std::count_if(g.bots.list.begin(), g.bots.list.end(), [](const Bot& b) { return b.alive; })), 13, 13);
        float closest = 1e9f;
        for (const Bot& a : g.bots.list)
            for (const Bot& b : g.bots.list)
                if (&a != &b) closest = std::min(closest, std::hypot(a.j.pos.x - b.j.pos.x, a.j.pos.y - b.j.pos.y));
        verifies("   each one in a place of its own", closest, 800, 1e6f);
        verifies("   and nobody shoots before it starts", float(g.kills), 0, 0);
        float until = 0;
        std::vector<Deathmatch::Call> calls;
        float gone = 0;
        int most = 0;
        for (; until < 560 && !g.game.ended(); until += kStep) {
            g.step();
            calls.insert(calls.end(), g.game.calls.begin(), g.game.calls.end());
            g.game.calls.clear();
            most = std::max(most, int(g.game.packs().size()));
            gone += float(std::count_if(g.bots.list.begin(), g.bots.list.end(), [](const Bot& b) { return !b.alive; })) * kStep;
        }
        int sum = 0, deaths = 0, least = 99;
        for (int i = 0; i < Deathmatch::kFighters; i++) {
            sum += g.game.fighter(i).kills;
            deaths += g.game.fighter(i).deaths;
            if (i) least = std::min(least, g.game.fighter(i).deaths);
        }
        verifies("somebody gets to the goal before the time ends", until, 20, 540);
        verifies("   with exactly those kills", float(g.game.fighter(g.game.standings().front()).kills), 20, 20);
        verifies("   every kill is of one of them, over another", float(sum - g.kills) + float(g.twice), 0, 0);
        verifies("   and every one of them fought and died", float(least), 1, 99);
        verifies("   each death out for 1.5 s", gone / float(deaths), 1.3f, 1.75f);
        verifies("   the dead leave packs", float(most), 1, 60);
        verifies("   ten, five and one left, each told once", float(calls.size()), 3, 4);
        verifies("   in that order", float(calls.size() >= 3 && calls[0].kind == Deathmatch::Call::Ten && calls[1].kind == Deathmatch::Call::Five && calls[2].kind == Deathmatch::Call::One), 1, 1);
        const int before = g.kills;
        g.run(Deathmatch::kShown + .2f);
        verifies("   nobody fights after the end", float(g.kills - before), 0, 0);
        verifies("   and then the next one may begin", float(g.game.over()), 1, 1);
    }

    std::printf("\n== the player out of sight ==\n");
    {
        Match g(world, ways, 40, 11);
        g.rules.playerOut = false;
        g.player.pos = {0, 0, 3000};  // over all of them, behind a floor that nothing crosses
        World covered;
        build(covered);
        covered.add({{-3500, -2600, 2500}, {3500, 2600, 2600}});
        covered.prepare();
        float damage = 0;
        int shots = 0;
        for (int i = 0; i < 40 * 128; i++) {
            g.bots.rules = g.rules;
            g.bots.step(covered, g.player, g.mov);
            for (const BotShot& s : g.bots.shots) damage += s.damage, shots++;
            g.bots.shots.clear();
            g.bots.kills.clear();
        }
        verifies("the others fight", float(shots), 50, 1e6f);
        verifies("   and none of their shots hurts who is not there", damage, 0, 0);
    }

    std::printf("\n== the player ==\n");
    {
        Match g(world, ways, 5, 3);
        g.rules.shootBack = false;
        g.rules.playerOut = false;
        g.player.pos = g.game.stand().feet;
        g.player.onGround = true;
        for (int i = 0; i < int(5.1f * 128); i++) g.game.confine(g.player), g.step();
        verifies("plays after five seconds", g.game.wait(), 0, 0);
        const size_t who = 2;
        const Vec3 at = g.bots.list[who].j.pos;
        Damage strong;
        strong.distance = {1, 0, 500, 0, 0};
        strong.regions = {1, 1, 1};
        g.bots.list[who].safe = 0;
        const Hit h = g.bots.shoot(at + Vec3{-200, 0, 115}, {1, 0, 0}, 1000, strong);
        verifies("kills one of them", float(h.killed && g.game.fighter(0).kills == 1 && g.game.fighter(int(who) + 1).deaths == 1), 1, 1);
        verifies("   which leaves a pack", float(g.game.packs().size()), 1, 1);
        g.player.pos = at + Vec3{150, 0, 0};
        g.game.confine(g.player);
        verifies("   that is not taken from afar", float(g.game.tookPack()), 0, 0);
        g.player.pos = at + Vec3{60, 0, 0};
        g.game.confine(g.player);
        verifies("   and is by walking over it", float(g.game.tookPack() && g.game.packs().empty()), 1, 1);
        g.game.killedBy(4);
        g.game.playerDied();
        verifies("dies, and the one who did it has the point", float(g.game.fighter(5).kills == 1 && g.game.fighter(0).deaths == 1 && g.game.number() == 0), 1, 1);
        g.run(1.4f);
        verifies("   waits", float(g.game.mayReturn()), 0, 0);
        g.run(.2f);
        verifies("   1.5 s", float(g.game.mayReturn()), 1, 1);
        g.game.comeBack();
        verifies("   and comes back protected", float(g.game.isSafe()), 1, 1);
        g.player.pos = g.game.stand().feet;
        g.game.confine(g.player);
        verifies("   while it stands still", float(g.game.isSafe()), 1, 1);
        g.player.vel = {300, 0, 0};
        g.game.confine(g.player);
        verifies("   and no longer once it moves", float(g.game.isSafe()), 0, 0);
        g.run(1);
        g.game.reset(9);
        verifies("another match starts from zero", float(g.game.fighter(0).kills + g.game.fighter(5).kills) + float(g.game.packs().size()), 0, 0);
    }

    std::printf("\n== what they notice ==\n");
    {
        // one bot alone with the player, who runs or walks around it out of its sight at first
        const auto noticed = [&](int rank, float speed, float away) {
            int n = 0;
            for (unsigned seed = 1; seed <= 20; seed++) {
                World open;
                open.add({{-3500, -2600, -50}, {3500, 2600, 0}});
                open.prepare();
                Match g(open, ways, 40, seed, rank);
                g.rules.living = 1;
                g.rules.playerOut = false;
                g.game.setRank(rank);
                g.player.pos = {0, 0, -5000};
                g.run(5.2f);
                const Bot& b = g.bots.list[0];
                for (float t = 0; t < 1.2f; t += kStep) {
                    // always behind it
                    const Vec3 back{-std::cos(b.yaw), -std::sin(b.yaw), 0};
                    if (t < .05f) g.player.pos = b.j.pos + back * away;
                    g.player.onGround = true;
                    g.player.vel = {speed, 0, 0};
                    g.game.confine(g.player);
                    g.step();
                    if (b.fights()) { n++; break; }
                }
            }
            return float(n) / 20;
        };
        const float best = noticed(8, 500, 1000), worst = noticed(0, 500, 1000), quiet = noticed(8, 250, 1000);
        verifies("Radiant turns to who runs behind it", best, .85f, 1);
        verifies("   much more than Iron", best - worst, .3f, 1);
        verifies("   and much less to who walks", best - quiet, .3f, 1);
        Match g(world, ways, 40, 5, 8);
        g.game.setRank(8);
        g.rules.living = 1;
        g.run(5.2f);
        float turned = 0, last = g.bots.list[0].yaw;
        for (int i = 0; i < 20 * 128; i++) {
            g.step();
            turned += std::fabs(std::remainder(g.bots.list[0].yaw - last, 6.2831853f));
            last = g.bots.list[0].yaw;
        }
        verifies("alone, it keeps looking around: turns in 20 s", turned / 6.2831853f, 2, 30);
    }

    std::printf("\n== what they hold ==\n");
    {
        const auto all = [](int rank, std::initializer_list<BotGun> guns) {
            int n = 0;
            for (const BotGun g : guns) n += Deathmatch::shareOf(g, rank);
            return float(n) / 10;
        };
        const auto best = {BotGun::Vandal, BotGun::Phantom, BotGun::Operator, BotGun::Sheriff}, heavy = {BotGun::Odin, BotGun::Ares};
        for (int rank = 0; rank < 9; rank++) {
            int sum = 0;
            for (int g = 0; g < kBotGuns; g++) sum += Deathmatch::shareOf(BotGun(g), rank);
            verifies("the shares of a rank are everything", float(sum) / 10, 99, 101);
        }
        verifies("Radiant has only the best ones", all(8, best), 100, 100);
        verifies("Bronze, a lot of machine guns", all(1, heavy), 22, 35);
        verifies("   and fewer of the best ones", all(1, best), 30, 50);
    }

    std::printf("\n== kills in a row ==\n");
    {
        constexpr float kWindows[]{4, 6, 8, 12, 8, 6, 4, 4, 4, 4};
        for (int n = 0; n < 10; n++) verifies("seconds for the next kill", Deathmatch::windowAfter(n + 1), kWindows[n], kWindows[n]);
        Deathmatch d(starts(), world, ways, 40);
        const auto fresh = [&] { d.reset(3); d.skipCountdown(); };
        // the bots come back by hand: only who dies and when matters here
        const auto kill = [&](size_t who) { d.appear(who, std::vector<Bot>(13), {}); d.slain(who, Bot::kPlayer); };
        const auto wait = [&](float s) { for (int i = 0; i < int(s * 100 + .5f); i++) d.tick(.01f); };
        fresh();
        kill(0);
        wait(3.9f);
        verifies("almost four seconds after the first, it still counts", float(d.number()), 1, 1);
        kill(1);
        wait(5.9f);
        verifies("the second one gives six", float(d.number()), 2, 2);
        kill(2);
        wait(8.1f);
        verifies("the third one, eight, and then it is lost", float(d.number()), 0, 0);
        verifies("   but not the kills of the match", float(d.fighter(0).kills), 3, 3);
        kill(3);
        verifies("   and the next one is the first again", float(d.number()), 1, 1);
        kill(4);
        d.playerDied();
        verifies("dying also loses it", float(d.number()), 0, 0);
    }

    std::printf("\n== the time ==\n");
    {
        Match g(world, ways, 100, 5);
        g.rules.shootBack = false;
        g.run(5 + 480 + 1);
        verifies("a minute left is told", float(g.game.calls.size() == 1 && g.game.calls[0].kind == Deathmatch::Call::Minute), 1, 1);
        g.run(60);
        verifies("nine minutes end it", float(g.game.ended()), 1, 1);
        verifies("   with all of them tied in the first place", float(g.game.placeOf(0) == 1 && g.game.tied(0)), 1, 1);
    }
    std::printf("\n%d failures\n", failures);
    return failures;
}
