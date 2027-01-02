#include "game/drills/attack_drill.h"
#include "game/modes/ranks.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <map>
static int failures = 0;

static void verifies(const char* name, float v, float lo, float hi) {
    const bool ok = v >= lo && v <= hi;
    std::printf("%s %-58s %.3f (expected %.3f to %.3f)\n", ok ? "ok   " : "FAIL", name, v, lo, hi);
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

// A floor, a wall to hide behind and a box to stand on.
static void build(World& m) {
    m.add({{-4000, -4000, -50}, {4000, 4000, 0}});
    m.add({{1000, 0, 0}, {1050, 800, 400}});
    m.add({{900, -900, 0}, {1100, -700, 120}});
    m.prepare();
}

// The floor is the same for every match of these tests.
static std::shared_ptr<const Ways> waysOf(const DrillPlan& p, const World& world) {
    static const auto ways = waysFor(p, world, {});
    return ways;
}

struct Match {
    AttackDrill drill;
    Bots bots;
    Player player;
    const World& m;
    MovementSettings mov;
    BotRules rules;
    Match(const DrillPlan& p, const World& world, unsigned seed, int rank = kGold) : drill(p, world, waysOf(p, world)), m(world) {
        bots.pilot = &drill;
        bots.init(skeleton(), {});
        rules = AttackDrill::place(p).bots;
        applyRank(rules, rank);
        bots.reset(seed);
        drill.reset(seed);
        player.pos = p.start;
        player.onGround = true;
    }
    void run(float seconds) {
        for (int i = 0; i < int(seconds * 128); i++) {
            bots.rules = rules;
            drill.confine(player);
            bots.step(m, player, mov);
            for (const BotShot& s : bots.shots) shots++, dealt += s.damage, blind += s.blind, through += s.wall, longest = std::max(longest, s.blind ? unseen : 0);
            unseen = bots.list[0].seesPlayer ? 0 : unseen + kStep;
            bots.shots.clear();
            if (!firstHit && dealt >= 150) firstHit = time;
            time += kStep;
        }
    }
    void kill(size_t which) {
        const Bot& b = bots.list[which];
        const Vec3 at = b.j.pos + Vec3{0, 0, 115}, from = at - Vec3{300, 0, 0};
        for (int k = 0; k < 9 && bots.list[which].alive; k++) bots.shoot(from, {1, 0, 0}, 20000);
    }
    int alive() const {
        int n = 0;
        for (const Bot& b : bots.list) n += b.alive;
        return n;
    }
    float dealt = 0, time = 0, firstHit = 0, unseen = 0, longest = 0;  // the first bot without seeing the player, now and in a shot
    int shots = 0, blind = 0, through = 0;  // without seeing the player; that hit it through a wall
};

int main() {
    World m;
    build(m);
    constexpr float kHalf = 3.1415927f;
    DrillPlan p;
    p.title = "Attack B, with spaces";
    p.map = "Ascent";
    p.start = {-500, -100, 1};
    p.seconds = 20;
    p.few = 25;
    p.many = 50;
    for (int i = 0; i < 8; i++) {
        DrillSpot s;
        s.pos = {1500, -1500 + i * 300.f, 1};
        s.yaw = kHalf;
        s.gun = i % 2 ? 4 : -1;
        s.crouched = i == 3;
        p.spots.push_back(s);
    }
    p.spots[2].opens = Vec3{1500, 900, 1};
    p.spots[2].way = OpenWay::Jump;

    const auto file = std::filesystem::temp_directory_path() / "val_attack_drill_test.drill";
    DrillPlan q;
    verifies("saved and read again", float(savePlan(p, file) && loadPlan(q, file)), 1, 1);
    std::filesystem::remove(file);
    verifies("   the same title", float(q.title == p.title && q.map == p.map), 1, 1);
    verifies("   the same places", float(q.spots.size()), 8, 8);
    verifies("   with where they open", float(q.spots[2].opens && std::fabs(q.spots[2].opens->y - 900) < .1f && q.spots[2].way == OpenWay::Jump), 1, 1);
    verifies("   crouched and armed", float(q.spots[3].crouched && q.spots[3].gun == 4 && q.spots[4].gun == -1), 1, 1);
    verifies("a file that is not a drill", float(loadPlan(q, "does_not_exist.drill")), 0, 0);

    // the draw
    std::map<size_t, int> times, seen;
    for (unsigned seed = 1; seed <= 200; seed++) {
        AttackDrill d(p, m);
        d.reset(seed);
        times[d.drawn().size()]++;
        for (size_t i : d.drawn()) seen[i]++;
    }
    verifies("from 2 to 4 bots each round", float(times[2] + times[3] + times[4]), 200, 200);
    verifies("   and not always the same number", float(std::min({times[2], times[3], times[4]})), 30, 100);
    DrillPlan full = p;
    full.few = full.many = 100;
    AttackDrill whole(full, m);
    whole.reset(1);
    verifies("all of the places when told to", float(whole.drawn().size()), 8, 8);
    verifies("every place comes up", float(seen.size()), 8, 8);
    DrillPlan twins = p;
    twins.spots = {p.spots[0], p.spots[0]};
    AttackDrill two(twins, m);
    two.reset(1);
    verifies("nobody inside another", float(two.drawn().size()), 1, 1);

    // three crowded corners: each of them gets its share in every round
    {
        DrillPlan crowd = p;
        crowd.spots.clear();
        for (const Vec3 corner : {Vec3{-3000, 0, 1}, Vec3{0, 2000, 1}, Vec3{3000, 0, 1}})
            for (int i = 0; i < 10; i++) {
                DrillSpot s;
                s.pos = corner + Vec3{float(i % 4) * 90, float(i / 4) * 90, 0};
                s.crouched = i % 2;
                crowd.spots.push_back(s);
            }
        crowd.few = crowd.many = 50;
        int fewest = 99, fullest = 0;
        std::map<size_t, int> came;
        for (unsigned seed = 1; seed <= 500; seed++) {
            AttackDrill d(crowd, m);
            d.reset(seed);
            int each[3]{};
            for (size_t i : d.drawn()) each[i / 10]++, came[i]++;
            fewest = std::min({fewest, each[0], each[1], each[2]});
            fullest = std::max({fullest, each[0], each[1], each[2]});
        }
        verifies("half of each corner, never much less", float(fewest), 3, 5);
        verifies("   nor much more", float(fullest), 5, 7);
        int rarest = 999, commonest = 0;
        for (const auto& [spot, n] : came) rarest = std::min(rarest, n), commonest = std::max(commonest, n);
        verifies("   and every mark comes as often as the others", float(came.size() == 30 ? rarest : 0), 200, 250);
        verifies("   none of them nearly always", float(commonest), 250, 300);
        // the same place marked twice, standing and crouched, is a single one for the count
        for (int i = 0; i < 10; i++) {
            DrillSpot s = crowd.spots[size_t(i)];
            s.pos.x += 5;
            crowd.spots.push_back(s);
        }
        verifies("marks on top of each other do not count twice", float(crowd.bots().second), 15, 15);
    }

    // a round
    {
        DrillPlan one = p;
        one.spots.resize(2);
        one.few = one.many = 100;
        Match g(one, m, 3);
        g.run(2.9f);
        verifies("in their places during the countdown", float(g.alive()), 2, 2);
        verifies("   without shooting", float(g.shots), 0, 0);
        Command c;
        c.forward = 1;
        verifies("   and the player waits too", g.drill.steer(c).forward, 0, 0);
        verifies("looking where they were told to", std::fabs(std::remainder(g.bots.list[0].yaw - kHalf, 2 * kHalf)), 0, .02f);
        g.run(4);
        verifies("then they shoot who is ahead", float(g.shots), 3, 200);
        g.kill(0);
        verifies("one left", float(g.drill.remaining()), 1, 1);
        g.kill(1);
        verifies("cleared when all of them are dead", float(g.drill.end() == AttackDrill::End::Cleared), 1, 1);
        verifies("   on the score", float(g.drill.score()->first), 1, 1);
        g.run(1);
        verifies("   shown for a moment", float(g.drill.over()), 0, 0);
        g.run(2);
        verifies("   and then another round", float(g.drill.over()), 1, 1);
        verifies("nobody comes back in the same round", float(g.alive()), 0, 0);
        g.bots.list.clear();
        g.drill.playerBack();
        g.run(1);
        verifies("the next one has its bots", float(g.alive()), 2, 2);
        g.run(25);
        verifies("the time ends it", float(g.drill.end() == AttackDrill::End::TimeOut), 1, 1);
        verifies("   and counts as lost", float(g.drill.score()->second), 1, 1);
    }

    // from behind
    {
        DrillPlan one = p;
        one.spots = {p.spots[4]};
        one.few = one.many = 100;
        Match g(one, m, 3);
        g.player.pos = {2600, -300, 1};
        g.run(9);
        verifies("who comes from behind is not seen", float(g.shots), 0, 0);
        for (int k = 0; k < 2; k++) g.bots.shoot({2600, -300, 116}, {-1, 0, 0}, 3000, Damage{});
        g.run(3);
        verifies("until hitting it", float(g.shots), 1, 200);
        // out of its sight, it goes back to what it watched
        g.player.pos = {1500, -3990, -1500};
        g.run(5);
        verifies("and goes back to its side after losing the player", std::fabs(std::remainder(g.bots.list[0].yaw - kHalf, 2 * kHalf)), 0, .05f);
    }

    // coming out from behind the wall, in every way
    const char* ways[] = {"run", "walk", "jump", "crouch"};
    for (int way = 0; way < kOpenWays; way++) {
        DrillPlan one = p;
        DrillSpot s;
        s.pos = {1300, 400, 1};
        s.yaw = kHalf;
        s.opens = Vec3{1300, -150, 1};
        s.way = OpenWay(way);
        s.crouched = way == int(OpenWay::Walk);
        one.spots = {s};
        one.few = one.many = 100;
        one.seconds = 0;
        std::printf("-- %s\n", ways[way]);
        Match g(one, m, 5);
        g.player.pos = {900, 780, 1};
        g.run(8);
        verifies("stays hidden while nobody can be seen", std::fabs(g.bots.list[0].j.pos.y - 400), 0, 5);
        verifies("   crouched if told to", g.bots.list[0].j.height, s.crouched ? 155.f : 195.f, s.crouched ? 157.f : 197.f);
        g.player.pos = {-500, -100, 1};
        float nearest = 1e9f, highest = 0, lowest = 999;  // lowest: before the first shot; one that sprays may crouch
        for (int i = 0; i < 128 * 4; i++) {
            g.run(1 / 128.f);
            if (!g.shots || way == int(OpenWay::Crouch)) lowest = std::min(lowest, g.bots.list[0].j.height);
            highest = std::max(highest, g.bots.list[0].j.pos.z);
            nearest = std::min(nearest, std::fabs(g.bots.list[0].j.pos.y + 150));
        }
        // a little farther each time, and with the steps of who is fighting
        verifies("comes out when the player passes", nearest, 0, 100);
        verifies("   jumping only if told to", float(highest > 60), way == int(OpenWay::Jump), way == int(OpenWay::Jump));
        if (!s.crouched) verifies("   crouching only if told to", float(lowest < 160), way == int(OpenWay::Crouch), way == int(OpenWay::Crouch));
        verifies("   and shoots", float(g.shots), 1, 200);
        g.player.pos = {900, 780, 1};
        g.run(8);
        verifies("goes back after losing the player", std::fabs(g.bots.list[0].j.pos.y - 400), 0, 30);
    }

    // the aim: where it waits, what it hears, and what that is worth
    {
        verifies("from above, looks down at the head of who passes", headLevel(m, {1000, -800, 285}, kHalf), -.32f, -.02f);
        verifies("   on the same floor, straight ahead", headLevel(m, {3000, -2000, 165}, kHalf), -.01f, .01f);
        const Vec3 behind{1300, 700, 175};
        const auto p1 = comesOut(m, {-500, 300, 165}, behind);
        verifies("behind the end of the wall, it waits at the end", float(p1 && p1->y > 780 && p1->y < 1300), 1, 1);
        verifies("   and in the middle of a longer one, nowhere", float(comesOut(m, {900, 400, 165}, {1100, 400, 175}).has_value()), 0, 0);

        const auto first = [&](float yaw) {
            DrillPlan one = p;
            one.spots = {p.spots[4]};
            one.spots[0].gun = 13;
            one.spots[0].yaw = yaw;
            one.few = one.many = 100;
            one.seconds = 0;
            float sum = 0;
            for (unsigned k = 1; k <= 40; k++) {
                Match g(one, m, k);
                g.player.pos = {0, -300, 1};
                while (!g.shots && g.time < 12) g.run(1 / 128.f);
                sum += g.time - 3;
            }
            return sum / 40;
        };
        const float there = first(kHalf), aside = first(kHalf - .8f);
        std::printf("     first shot in %.2f s, or %.2f s looking away\n", there, aside);
        verifies("an aim that was already there shoots sooner", aside - there, .08f, .6f);

        DrillPlan one = p;
        one.spots = {p.spots[4]};
        one.spots[0].gun = 13;
        one.few = one.many = 100;
        one.seconds = 0;
        Match g(one, m, 4);
        g.player.pos = {0, -300, 1};
        g.run(3);
        float widest = 0, fastest = 0;
        for (int i = 0; i < 128 * 12; i++) {
            g.run(1 / 128.f);
            const Bot& b = g.bots.list[0];
            widest = std::max(widest, std::fabs(b.j.pos.y - one.spots[0].pos.y));
            fastest = std::max(fastest, horizontalSpeed(b.j));
        }
        verifies("sidesteps between bursts", fastest, 200, 560);
        verifies("   without leaving its place", widest, 30, 170);
    }

    // what it hears
    {
        DrillPlan one = p;
        one.spots = {p.spots[4]};
        one.few = one.many = 100;
        one.seconds = 0;
        const auto side = [](const Match& g) { return g.bots.list[0].yaw; };
        const auto off = [&](const Match& g, float yaw) { return std::fabs(std::remainder(side(g) - yaw, 2 * kHalf)); };
        Match g(one, m, 3);
        g.player.pos = {2600, -300, 1};
        g.player.vel = {-200, 0, 0};
        g.run(6);
        verifies("walking behind it is not heard", off(g, kHalf), 0, .05f);
        g.player.vel = {-520, 0, 0};
        g.run(1.2f);
        verifies("   running is, and it turns", off(g, 0), 0, .2f);
        verifies("   and shoots who it finds there", float((g.run(2), g.shots)), 1, 200);

        // with a wall between them it looks to that side, and holds it
        one.spots[0].yaw = 0;
        Match h(one, m, 3);
        h.player.pos = {500, 500, 1};
        h.run(3.5f);
        h.player.vel = {0, 520, 0};
        h.run(1);
        const float first = side(h);
        verifies("heard through a wall, turns to that side", std::fabs(std::remainder(first - 2.5f, 2 * kHalf)), 0, 1.1f);
        verifies("   without shooting", float(h.shots), 0, 0);
        float moves = 0;
        for (int i = 0; i < 64; i++) {
            h.player.pos.y += 2;
            h.run(1 / 64.f);
            moves = std::max(moves, off(h, first));
        }
        verifies("   and does not follow the steps along it", moves, 0, .15f);
        h.player.vel = {};
        h.run(5);
        verifies("   and goes back when it is quiet", off(h, 0), 0, .05f);
    }

    // through a wall: only at who it saw go behind it
    {
        DrillPlan one = p;
        one.spots = {p.spots[4]};
        one.spots[0].gun = 13;
        one.few = one.many = 100;
        one.seconds = 0;
        const WallRules soft{{.8f}, {{0, 1}, {100, 0}}};
        int blind[2]{}, through = 0, never = 0;
        float longest = 0;
        for (int crosses = 0; crosses < 2; crosses++)
            for (unsigned k = 1; k <= 20; k++) {
                Match g(one, m, k);
                if (crosses)
                    g.bots.crosses = [&](const World& w, const Vec3& from, const Vec3& dir, float range, BotGun) { return crossWalls(w, from, dir, range, soft, {}); };
                g.player.pos = {500, -100, 1};
                g.run(4.2f);
                // runs behind the wall, and stops there
                g.player.vel = {0, 540, 0};
                for (int i = 0; i < 128; i++) g.player.pos.y += 540 / 128.f * (g.player.pos.y < 330), g.run(1 / 128.f);
                g.player.vel = {};
                g.run(6);
                blind[crosses] += g.blind;
                through += g.through;
                longest = std::max(longest, g.longest);
                if (!crosses) continue;
                Match h(one, m, k);
                h.bots.crosses = g.bots.crosses;
                h.player.pos = {500, 500, 1};
                h.player.vel = {0, 520, 0};
                h.run(8);
                never += h.blind;
            }
        std::printf("     %d shots through the wall, %d of them hit\n", blind[1], through);
        verifies("shoots through the wall at who went behind it", float(blind[1]), 40, 400);
        verifies("   and may hit", float(through), 3, 200);
        verifies("   for a moment only", longest, .1f, 2);
        verifies("   not through one that stops the bullet", float(blind[0]), 0, 0);
        verifies("   nor at who it only heard", float(never), 0, 0);
    }

    // one of them dies: the others know from where, and do something about it
    {
        DrillPlan two = p;
        two.spots = {p.spots[4], p.spots[4]};
        two.spots[0].pos = {2000, 300, 1};
        two.spots[1].pos = {1600, 600, 1};
        two.spots[0].yaw = two.spots[1].yaw = 1.5f;
        for (DrillSpot& s : two.spots) s.gun = 13;
        two.few = two.many = 100;
        two.seconds = 0;
        // the player is past the end of the wall, seen by the first one only
        const Vec3 killer{1000, -500, 1};
        int looks = 0, leaves = 0, told = 0, still = 0;
        constexpr int kTimes = 40;
        for (unsigned k = 1; k <= kTimes; k++)
            for (const bool dies : {true, false}) {
                Match g(two, m, k);
                g.rules.shootBack = true;
                g.player.pos = {-3000, 3000, -2000};
                g.run(4);
                const size_t ally = g.bots.list[0].j.pos.x > 1800 ? 0 : 1;
                const Bot& other = g.bots.list[1 - ally];
                const Vec3 from = other.j.pos;
                if (dies) {
                    g.player.pos = killer;
                    const Vec3 eye = killer + Vec3{0, 0, 165}, d = g.bots.list[ally].j.pos + Vec3{0, 0, 115} - eye;
                    for (int i = 0; i < 9 && g.bots.list[ally].alive; i++) g.bots.shoot(eye, d * (1 / std::sqrt(dot(d, d))), 20000);
                    told += !g.bots.list[ally].alive;
                    g.player.pos = {-3000, 3000, -2000};
                }
                float nearest = 9;
                for (int i = 0; i < 128 * 5 / 2; i++) {
                    g.run(1 / 128.f);
                    if (i < 128) nearest = std::min(nearest, std::fabs(std::remainder(other.yaw - std::atan2(killer.y - other.j.pos.y, killer.x - other.j.pos.x), 2 * kHalf)));
                }
                if (dies) looks += nearest < .2f;
                (dies ? leaves : still) += std::hypot(other.j.pos.x - from.x, other.j.pos.y - from.y) > 150;
            }
        std::printf("     %d of %d look to where the shot came from, %d go for it\n", looks, told, leaves);
        verifies("an ally falls: the other one looks to who did it", float(looks) / float(std::max(1, told)), .9f, 1);
        verifies("   some go for them", float(leaves) / kTimes, .2f, .8f);
        verifies("   and with nothing heard nobody moves", float(still), 0, 0);
    }

    // the rehearsal of the editor
    {
        std::vector<DrillSpot> spots = p.spots;
        spots[0].pos = {1000, -800, 121};
        spots[2].pos = {2500, 300, 1};
        spots[2].opens = Vec3{2500, 900, 1};
        Rehearsal r(spots);
        Bots b;
        b.pilot = &r;
        b.init(skeleton(), {});
        b.reset(1);
        Player nobody;
        nobody.pos = {0, 0, -2000};
        const MovementSettings mov;
        const auto run = [&](float seconds, float* farthest = nullptr) {
            for (int i = 0; i < int(seconds * 128); i++) {
                b.rules = r.rules();
                b.step(m, nobody, mov);
                if (farthest) *farthest = std::max(*farthest, b.list[2].j.pos.y);
            }
        };
        run(1);
        verifies("everybody in the editor", float(b.list.size()), 8, 8);
        verifies("   on the box too", b.list[0].j.pos.z, 119, 123);
        spots[1].pos.x = 1700;
        run(.1f);
        verifies("   and follows the mark", b.list[1].j.pos.x, 1699, 1701);
        r.playing = true;
        float out = 0;
        run(12, &out);
        verifies("playing, comes out", out, 860, 960);
        spots.pop_back();
        run(.1f);
        verifies("a deleted one is gone", float(b.list.size()), 7, 7);
    }

    // the ranks: how long the player lives in front of one bot
    {
        DrillPlan one = p;
        one.spots = {p.spots[4]};
        one.spots[0].gun = 13;
        one.few = one.many = 100;
        one.seconds = 0;
        float last = 1e9f;
        for (int rank = 0; rank < int(kRanks.size()); rank++) {
            float sum = 0;
            constexpr int kTries = 60;
            for (int k = 0; k < kTries; k++) {
                Match g(one, m, unsigned(k + 1), rank);
                g.player.pos = {0, -300, 1};
                g.run(12);
                sum += (g.firstHit ? g.firstHit : 12) - 3;
            }
            const float mean = sum / kTries;
            std::printf("   %-10s kills in %.2f s\n", kRanks[size_t(rank)].name, mean);
            verifies("each rank is harder than the one before", mean, 0, last);
            last = mean;
        }
        BotRules plain, gold;
        applyRank(gold, kGold);
        verifies("Gold is what there was before", float(plain.reaction == gold.reaction && plain.error == gold.error && std::fabs(plain.head - gold.head) < 1e-6f
            && std::fabs(plain.control - gold.control) < 1e-6f && gold.misses == 1), 1, 1);
    }
    // a spike of the player: they leave their places to defuse it, one at a time
    {
        DrillPlan one = p;
        one.few = one.many = 100;
        one.spots = {p.spots[2], p.spots[2]};
        one.spots[0].pos = {1500, 450, 1};  // behind the wall, with no straight way to the spike
        one.spots[0].opens.reset();
        one.spots[1].pos = {1000, -800, 121};  // on the box
        one.spots[1].opens.reset();
        one.spike = SpikeSpot{{-500, 400, 0}, 0, 40};
        const auto far = [](Match& g) { g.player.pos = {-3000, -3000, -2000}, g.player.onGround = false; };
        Match g(one, m, 3);
        far(g);
        g.run(3.2f);
        verifies("the spike waits for the countdown", g.drill.spike()->left(), 39.7f, 39.9f);
        verifies("   and is of the player", float(g.drill.spike()->ours()), 1, 1);
        int most = 0;
        bool crouched = false, looks = false;
        for (float t = 0; t < 40 && g.drill.end() == AttackDrill::End::None; t += .1f) {
            g.run(.1f);
            int away = 0;
            for (size_t i = 0; i < g.bots.list.size(); i++) {
                const Bot& b = g.bots.list[i];
                away += std::fabs(b.j.pos.x - (i < 2 ? one.spots[g.drill.drawn()[i]].pos.x : 0)) > 150;
                crouched |= b.defuses && b.j.height < 160;
                const Vec3 d = one.spike->pos - b.j.pos;
                looks |= b.defuses && b.motion.pitch < -.2f && std::fabs(std::remainder(b.yaw - std::atan2(d.y, d.x), 6.2831853f)) < .1f;
            }
            most = std::max(most, away);
        }
        verifies("a bot defuses it, around the wall or off the box", float(g.drill.end() == AttackDrill::End::Defused), 1, 1);
        verifies("   only one leaves its place", float(most), 1, 1);
        verifies("   crouched", float(crouched), 1, 1);
        verifies("   looking down at it", float(looks), 1, 1);
        verifies("   and the round is lost", float(g.drill.score()->second), 1, 1);

        for (int i = 0; i < 2; i++) {
            DrillPlan alone = one;
            alone.spots = {one.spots[size_t(i)]};
            Match k(alone, m, 5);
            far(k);
            k.run(38);
            verifies(i ? "one on the box gets to it" : "one behind the wall gets to it", float(k.drill.end() == AttackDrill::End::Defused), 1, 1);
        }

        // four together: one on the spike and the others around it, each in its place
        {
            DrillPlan group = one;
            group.spots.assign(4, one.spots[0]);
            for (int i = 0; i < 4; i++) group.spots[size_t(i)].pos = {1500.f + float(i % 2) * 200, 450.f + float(i / 2) * 200, 1};
            group.spike->seconds = 60;
            int defused = 0, together = 0, apart = 0, tookOver = 0;
            constexpr int kTimes = 8;
            for (unsigned seed = 1; seed <= kTimes; seed++) {
                Match k(group, m, seed);
                far(k);
                const auto kneels = [&] {
                    int who = -1;
                    for (size_t i = 0; i < k.bots.list.size(); i++)
                        if (k.bots.list[i].alive && k.bots.list[i].defuses) who = int(i);
                    return who;
                };
                while (kneels() < 0 && k.time < 40) k.run(.1f);
                k.run(1.5f);
                const int who = kneels();
                if (who < 0) continue;
                float closest = 1e9f, nearSpike = 1e9f;
                int around = 0;
                for (size_t i = 0; i < k.bots.list.size(); i++) {
                    if (int(i) == who) continue;
                    const auto away = [&](const Vec3& q) { return std::hypot(q.x - k.bots.list[i].j.pos.x, q.y - k.bots.list[i].j.pos.y); };
                    nearSpike = std::min(nearSpike, away(group.spike->pos));
                    around += away(group.spike->pos) < 1500;
                    for (size_t j = 0; j < k.bots.list.size(); j++)
                        if (j != i) closest = std::min(closest, away(k.bots.list[j].j.pos));
                }
                together += nearSpike > 300 && around >= 2;
                apart += closest > 150;
                k.kill(size_t(who));
                k.run(6);
                tookOver += kneels() >= 0;
                k.run(20);
                defused += k.drill.end() == AttackDrill::End::Defused;
            }
            verifies("one defuses while the others hold around it", float(together), kTimes - 1, kTimes);
            verifies("   each in its own place", float(apart), kTimes - 1, kTimes);
            verifies("   and another takes over when it falls", float(tookOver), kTimes - 1, kTimes);
            verifies("   until it is defused", float(defused), kTimes, kTimes);
        }

        Match h(one, m, 3);
        far(h);
        h.run(3.5f);
        for (size_t i = 0; i < h.bots.list.size(); i++) h.kill(i);
        h.run(.2f);
        verifies("killing them all wins", float(h.drill.end() == AttackDrill::End::Cleared && h.drill.score()->first == 1), 1, 1);

        one.spike->seconds = 8;
        Match k(one, m, 3);
        far(k);
        k.run(3 + 8.5f);
        verifies("with no time left nobody goes, and it explodes", float(k.drill.end() == AttackDrill::End::Exploded && k.drill.score()->first == 1), 1, 1);
        k.run(6.5f);
        verifies("   and starts again", float(k.drill.over()), 1, 1);
    }

    // Running and shooting around them: with "still" nobody leaves the mark, and they shoot all the same.
    for (const bool still : {false, true}) {
        DrillPlan calm = p;
        calm.spike.reset();
        calm.defense = false;
        calm.seconds = 0;
        calm.few = calm.many = 100;
        calm.still = still;
        for (DrillSpot& spot : calm.spots) spot.opens.reset();
        int left = 0, shots = 0;
        for (unsigned seed = 1; seed <= 12; seed++) {
            Match t(calm, m, seed);
            t.run(4);
            std::vector<Vec3> at;
            for (const Bot& b : t.bots.list) at.push_back(b.j.pos);
            std::vector<float> far(at.size());
            for (int k = 0; k < 20; k++) {
                t.player.vel = {0, k % 2 ? 500.f : -500.f, 0};
                t.player.pos.y += k % 2 ? 250.f : -250.f;
                if (k % 3 == 0) t.drill.heard(t.player.pos);
                t.run(.5f);
                for (size_t i = 0; i < at.size(); i++) far[i] = std::max(far[i], std::hypot(t.bots.list[i].j.pos.x - at[i].x, t.bots.list[i].j.pos.y - at[i].y));
            }
            left += int(std::count_if(far.begin(), far.end(), [](float d) { return d > 5; }));
            shots += t.shots;
        }
        verifies(still ? "standing still, nobody leaves the mark" : "free to move, many leave their marks", float(left), still ? 0.f : 10.f, still ? 0.f : 1e6f);
        verifies("   and they shoot", float(shots), 20, 1e6f);
    }

    std::printf("%d failure(s)\n", failures);
    return failures != 0;
}
