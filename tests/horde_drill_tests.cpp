#include "game/drills/horde_drill.h"
#include "game/modes/ranks.h"
#include <bitset>
#include <cmath>
#include <cstdio>
#include <map>
static int failures = 0;

static void verifies(const char* name, float v, float lo, float hi) {
    const bool ok = v >= lo && v <= hi;
    std::printf("%s %-62s %.3f (expected %.3f to %.3f)\n", ok ? "ok   " : "FAIL", name, v, lo, hi);
    failures += !ok;
}
static float flat(const Vec3& a, const Vec3& b) { return std::hypot(a.x - b.x, a.y - b.y); }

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

// A yard with pillars around the middle, a step to climb on one side and a closed room in a corner.
static void build(World& m) {
    m.add({{-4000, -4000, -50}, {4000, 4000, 0}});
    for (int k = 0; k < 12; k++) {
        const float g = float(k) * 6.2831853f / 12, x = std::cos(g) * 1300, y = std::sin(g) * 1300;
        m.add({{x - 180, y - 180, 0}, {x + 180, y + 180, 400}});
    }
    m.add({{-4000, 600, 0}, {-500, 1000, 55}});
    m.add({{3000, 2950, 0}, {4000, 3000, 400}});
    m.add({{2950, 2950, 0}, {3000, 4000, 400}});
    m.prepare();
}

struct Match {
    HordeDrill drill;
    Bots bots;
    Player player;
    const World& m;
    MovementSettings mov;
    BotRules rules;
    int shots = 0, most = 0, appeared = 0, inSight = 0;
    float closest = 1e9f, longest = 0;  // cm from the player to where they appear; seconds alive
    std::bitset<8> sides;
    std::map<size_t, float> ages;
    Match(const World& world, std::shared_ptr<const Ways> ways, const Vec3& start, unsigned seed) : drill(start, world, std::move(ways)), m(world) {
        bots.pilot = &drill;
        bots.init(skeleton(), {});
        rules = HordeDrill::place(start, 0).bots;
        rules.shootBack = false;
        applyRank(rules, kGold);
        bots.reset(seed);
        drill.reset(seed);
        player.pos = start;
        player.onGround = true;
    }
    void run(float seconds, bool kills = false) {
        drill.shoots = rules.shootBack;
        for (int i = 0; i < int(seconds * 128); i++) {
            bots.rules = rules;
            drill.confine(player);
            bots.step(m, player, mov);
            shots += int(bots.shots.size());
            bots.shots.clear();
            bots.steps.clear();
            int now = 0;
            for (size_t k = 0; k < bots.list.size(); k++) {
                const Bot& b = bots.list[k];
                if (!b.alive) {
                    ages.erase(k);
                    continue;
                }
                now++;
                if (!ages.count(k)) {
                    appeared++;
                    closest = std::min(closest, flat(b.j.pos, player.pos));
                    inSight += m.sees(b.j.pos + Vec3{0, 0, 165}, player.pos + Vec3{0, 0, player.eye}) && flat(b.j.pos, player.pos) < 2500;
                }
                longest = std::max(longest, ages[k] += kStep);
                if (const float d = flat(b.j.pos, player.pos); d < 800) sides.set(size_t((std::atan2(b.j.pos.y - player.pos.y, b.j.pos.x - player.pos.x) / 6.2831853f + .5f) * 7.99f));
            }
            most = std::max(most, now);
            if (kills && i % 64 == 0) kill();
        }
    }
    bool kill() {
        for (Bot& b : bots.list) {
            if (!b.alive || flat(b.j.pos, player.pos) > 900) continue;
            const Vec3 at = b.j.pos + Vec3{0, 0, 115};
            for (int k = 0; k < 9 && b.alive; k++) bots.shoot(at - Vec3{200, 0, 0}, {1, 0, 0}, 20000);
            return true;
        }
        return false;
    }
};

int main() {
    World m;
    build(m);
    const Vec3 middle{0, 0, 1};
    auto ways = std::make_shared<Ways>();
    ways->find(m, {middle});

    WaysIn in(*ways);
    in.find(ways->nearest(middle), 4000);
    float wrong = 0, off = 0;
    for (int i : in.all()) {
        float left = 0;
        int at = i, steps = 0;
        for (; in.next(at) >= 0 && steps < 1000; at = in.next(at), steps++) {
            const Vec3 d = ways->at(at) - ways->at(in.next(at));
            left += std::sqrt(dot(d, d));
        }
        wrong += at != ways->nearest(middle);
        off = std::max(off, std::fabs(left - in.away(i)));
    }
    verifies("from everywhere the steps lead to the player", wrong, 0, 0);
    verifies("   and are as long as they say", off, 0, 1);
    verifies("   from most of the yard", float(in.all().size()), 5000, 12000);
    in.find(ways->nearest(middle), 500);
    verifies("looking again forgets the last time", float(in.all().size()), 50, 200);

    {
        Match p(m, ways, middle, 3);
        p.run(2.9f);
        verifies("nobody during the countdown", float(p.appeared), 0, 0);
        p.run(40);
        verifies("five at the same time", float(p.most), 5, 5);
        verifies("they keep coming", float(p.appeared), 20, 200);
        verifies("they appear out of sight", float(p.inSight), 0, 0);
        verifies("   and never next to the player", p.closest, 995, 1e5f);
        verifies("they come from every side", float(p.sides.count()), 7, 8);
        verifies("they get to who does nothing", float(p.drill.reached()), 15, 200);
        verifies("   and nobody gets lost on the way", p.longest, 2, 20);
        verifies("without shooting nobody shoots", float(p.shots), 0, 0);
        verifies("nobody was killed", float(p.drill.score()->first), 0, 0);
    }
    for (int k = 1; k < kApproaches; k++) {
        Match p(m, ways, middle, 5);
        p.drill.approach = Approach(k);
        p.run(33);
        char name[64];
        std::snprintf(name, sizeof name, "way of coming %d gets to the player", k);
        verifies(name, float(p.drill.reached()), 8, 100);
    }
    {
        Match p(m, ways, middle, 7);
        p.run(40, true);
        verifies("killed before they get there, the streak grows", float(p.drill.number()), 10, 200);
        verifies("   and the kills", float(p.drill.score()->first), 10, 200);
        const int best = p.drill.bestStreak();
        p.run(15);
        verifies("one that gets there ends it", float(p.drill.number()), 0, 0);
        verifies("   and the best one stays", float(p.drill.bestStreak()), float(best), float(best));
        p.drill.playerDied();
        verifies("whoever dies sees how it went", float(!p.drill.news().text.empty()), 1, 1);
        p.run(2);
        verifies("   and goes back to the start", float(p.drill.over()), 1, 1);
        p.drill.playerBack();
        verifies("   after another countdown", p.drill.wait(), 3, 3);
    }
    {
        Match p(m, ways, middle, 9);
        p.drill.atOnce = 12;
        p.run(25);
        verifies("as many as asked", float(p.most), 12, 12);
        p.drill.atOnce = 1;
        p.run(15);
        p.most = 0;
        p.run(10);
        verifies("   and fewer, as soon as they are gone", float(p.most), 1, 1);
    }
    {
        Match p(m, ways, middle, 11);
        p.rules.shootBack = true;
        p.run(30);
        verifies("the ones that shoot do it", float(p.shots), 20, 5000);
        verifies("   and still come closer", float(p.drill.reached()), 3, 200);
    }
    {
        Match p(m, ways, middle, 13);
        p.run(6);
        p.player.pos = {-2500, -2500, 1};
        p.run(30);
        verifies("they follow who moves", float(p.drill.reached()), 5, 200);
        const int before = p.drill.reached();
        p.player.pos = {-2000, 800, 56};
        p.run(30);
        verifies("and climb a step to get there", float(p.drill.reached() - before), 5, 200);
    }
    {
        // the middle of the yard has more sides to come from than its corners
        const auto at = HordeDrill::open(m, *ways);
        verifies("finds a place to start", float(at.has_value()), 1, 1);
        if (at) verifies("   away from the corners", std::max(std::fabs(at->pos.x), std::fabs(at->pos.y)), 0, 3000);
        verifies("without any floor there is none", float(HordeDrill::open(m, Ways{}).has_value()), 0, 0);
    }
    std::printf("%d failed\n", failures);
    return failures;
}
