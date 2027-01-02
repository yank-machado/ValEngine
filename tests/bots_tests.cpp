#include "engine/assets/data_names.h"
#include "game/bots/bots.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <map>
#include <sstream>
static int failures = 0;

static void verifies(const char* name, float v, float lo, float hi) {
    const bool ok = v >= lo && v <= hi;
    std::printf("%s %-44s %.3f (expected %.3f to %.3f)\n", ok ? "ok   " : "FAIL", name, v, lo, hi);
    failures += !ok;
}

int main() {
    verifies("ray on the sphere", capsuleRadius({-100, 0, 0}, {1, 0, 0}, {0, 0, 0}, {0, 0, 0}, 10), 90, 90);
    verifies("ray on the capsule side", capsuleRadius({-100, 0, 5}, {1, 0, 0}, {0, 0, 0}, {0, 0, 50}, 10), 89.9f, 90.1f);
    verifies("ray on the capsule end", capsuleRadius({-100, 0, 55}, {1, 0, 0}, {0, 0, 0}, {0, 0, 50}, 10), 91, 92);
    verifies("ray passing far away", capsuleRadius({-100, 0, 70}, {1, 0, 0}, {0, 0, 0}, {0, 0, 50}, 10), -1, -1);
    verifies("ray on the axis", capsuleRadius({0, 0, 200}, {0, 0, -1}, {0, 0, 0}, {0, 0, 50}, 10), 139.9f, 140.1f);
    // 40 x 40 m room with a wall in the middle and a floorless hole beyond the limits.
    World m;
    m.add(Box{{-2000, -2000, -50}, {2000, 2000, 0}});
    m.add(Box{{-500, 500, 0}, {500, 540, 300}});
    m.prepare();
    const auto ps = walkablePoints(m, {0, 0, 1});
    verifies("walkable points (41 x 41 minus 11 in the wall)", float(ps.size()), 1670, 1670);
    int inside = 0;
    for (const Vec3& p : ps) inside += std::fabs(p.x) < 540 && p.y > 460 && p.y < 580;
    verifies("points inside the wall", float(inside), 0, 0);
    // Minimal skeleton: one bone on the ground, body and head.
    BotSkeleton e;
    e.names = {"Root"};
    e.parents = {-1};
    e.boxes = {{0, Body, {0, 0, 100}, {0, 0, 130}, 20}, {0, Head, {0, 0, 165}, {0, 0, 165}, 12},
        {0, Leg, {0, 0, 20}, {0, 0, 70}, 12}};
    const Bone o{{}, {}, {1, 1, 1}};
    for (auto& body : e.base) body = {o};
    e.add("Idle_LB", {0, 1, {0}, {{{o}}, {{o}}}});
    Bots b;
    b.init(e, ps);
    b.rules.living = 1;
    b.rules.knowsPlayer = true;
    b.rules.mode = StandStill;
    const MovementSettings mov;
    const Vec3 eye{0, 0, 175};
    Player player;
    player.eye = 175;
    b.rules.shootBack = false;
    auto spawns = [&](unsigned s) {
        b.reset(s);
        for (int i = 0; i < 400 && (b.list.empty() || !b.list[0].alive); i++) b.step(m, player, mov);
        for (int i = 0; i < 64; i++) b.step(m, player, mov);
        return b.list[0].alive;
    };
    auto aim = [&](float z) {
        const Vec3 p = b.list[0].j.pos + Vec3{0, 0, z} - eye;
        return p * (1 / std::sqrt(dot(p, p)));
    };
    verifies("spawned", spawns(1), 1, 1);
    Hit a = b.shoot(eye, aim(165), 20000);
    verifies("one headshot kills with armor", a.killed && a.region == Head, 1, 1);
    // From afar, 150 life and armor survive one shot to the head: Sheriff 145 after 30 m, Phantom 140 after 15 m. The second
    // kills.
    {
        struct L {
            const char* name;
            float full, distant, meters;
        };
        for (const L& q : {L{"Sheriff", 160, 145, 30}, L{"Phantom", 156, 140, 15}})
            for (bool distant : {false, true}) {
                Damage d;
                d.distance = {1, 0, (distant ? q.distant : q.full), 0, 0};
                d.regions = {1, 1, 1};
                spawns(9);
                const Hit t1 = b.shoot(eye, aim(165), 20000, d);
                verifies((std::string(q.name) + (distant ? " from afar to the head: no kill" : " up close to the head: kills"))
                    .c_str(), t1.killed, distant ? 0.f : 1.f, distant ? 0.f : 1.f);
                if (distant) verifies("   the second one kills", b.shoot(eye, aim(165), 20000, d).killed, 1, 1);
            }
    }
    spawns(2);
    int n = 0;
    do {
        a = b.shoot(eye, aim(115), 20000);
        n++;
    } while (!a.killed && n < 20);
    verifies("body shots with armor", float(n), 4, 4);
    b.rules.armor = false;
    spawns(3);
    n = 0;
    do {
        a = b.shoot(eye, aim(115), 20000);
        n++;
    } while (!a.killed && n < 20);
    verifies("body shots without armor", float(n), 3, 3);
    spawns(4);
    n = 0;
    do {
        a = b.shoot(eye, aim(45), 20000);
        n++;
    } while (!a.killed && n < 20);
    verifies("leg shots without armor", float(n), 3, 3);
    spawns(5);
    {
        BulletPath wall;
        wall.after = {{100, .6f}};
        const float open = b.shoot(eye, aim(115), 20000).damage, behind = b.shoot(eye, aim(115), 20000, {}, 1, &wall).damage;
        verifies("behind a wall takes part of the damage", behind / open, .599f, .601f);
    }
    {
        BulletPath wall;
        wall.after = {{10, .5f}};
        const auto tagged = [&](bool pellet, const BulletPath* walls) {
            spawns(4);
            b.shoot(eye, aim(45), 20000, {}, 1, walls, pellet);
            const auto& t = b.list[0].j.tTagged;
            return t[0] == 0 ? 0 : t[1] == 0 ? 1 : t[2] == 0 ? 2 : -1;
        };
        verifies("a bullet slows the bot", tagged(false, nullptr), 0, 0);
        verifies("through a wall it slows less", tagged(false, &wall), 2, 2);
    }
    verifies("wall in front protects", b.shoot(eye, aim(115), 100).found, 0, 0);
    verifies("shot upwards misses", b.shoot(eye, {0, 0, 1}, 20000).found, 0, 0);
    // Damage falloff on the 20 weapons: real shots at a bot, just before and just after each distance where the damage changes.
    // The body values were copied from the game; the distance comes only from the shooter's position.
    {
        std::map<std::string, Table> t;
        std::ifstream f(STATS_FILE);
        for (std::string l; std::getline(f, l);) {
            std::istringstream s(l);
            std::string ar, nm;
            s >> ar >> nm;
            auto& v = t[ar][nm];
            for (float x; s >> x;) v.push_back(x);
        }
        verifies("weapons in the damage table", float(t.size()), 20, 20);
        // meters where the range begins, body damage
        struct F {
            const char* weapon;
            std::vector<std::pair<float, float>> spans;
        };
        const std::vector<F> right = {{"Classic", {{0, 26}, {30, 22}}}, {"Shorty", {{0, 11}, {7, 6}, {15, 3}}},
            {"Frenzy", {{0, 26}, {20, 21}}}, {"Ghost", {{0, 30}, {30, 25}}}, {"Bandit", {{0, 39}, {30, 34}}},
            {"Sheriff", {{0, 55}, {30, 50}}}, {"Stinger", {{0, 27}, {15, 23}}}, {"Spectre", {{0, 26}, {15, 22}, {30, 20}}},
            {"Bucky", {{0, 17}, {8, 13}, {12, 9}}}, {"Judge", {{0, 17}, {10, 10}, {15, 7}}}, {"Bulldog", {{0, 35}}},
            {"Guardian", {{0, 65}}}, {"Phantom", {{0, 39}, {20, 35}}}, {"Vandal", {{0, 40}}}, {"Warden", {{0, 50}}},
            {"Marshal", {{0, 101}}}, {"Outlaw", {{0, 140}}}, {"Operator", {{0, 150}}}, {"Ares", {{0, 30}, {30, 28}}},
            {"Odin", {{0, 38}, {30, 31}}}};
        for (const F& q : right) {
            const Damage d = WeaponStats::assemble(t.at(q.weapon)).shot.damage;
            int errors = 0;
            verifies((std::string(q.weapon) + ": damage ranges").c_str(), float(d.steps().size()), float(q.spans.size()),
                float(q.spans.size()));
            const auto lands = [&](float meters, float height, float radius) {
                spawns(7);
                const Vec3 target = b.list[0].j.pos + Vec3{0, 0, height};
                return b.shoot(target + Vec3{meters * 100 + radius, 0, 0}, {-1, 0, 0}, 20000, d);
            };
            for (size_t i = 0; i < q.spans.size(); i++)
                for (float m2 : {q.spans[i].first + .05f, i + 1 < q.spans.size() ? q.spans[i + 1].first - .05f : 90.f}) {
                    const Hit c = lands(m2, 115, 20), h = lands(m2, 165, 12), p = lands(m2, 45, 12);
                    errors += c.region != Body || h.region != Head || p.region != Leg || std::fabs(c.dist - m2 * 100) > 1;
                    const float body = q.spans[i].second;
                    errors += c.damage != body;
                    errors += h.damage != d.at(m2 * 100, Head) || p.damage != d.at(m2 * 100, Leg) || h.damage <= c.damage
                        || p.damage >= c.damage;
                    if (errors)
                        std::printf("     %s at %.2f m: body %.0f head %.0f leg %.0f\n", q.weapon, m2, c.damage, h.damage,
                            p.damage);
                }
            verifies((std::string(q.weapon) + ": wrong damage by distance").c_str(), float(errors), 0, 0);
        }
    }
    // Knife: Ability_Melee_Base numbers. Bot from the front, from the back, too far and behind the wall.
    {
        Table t{{names::kStatSpeed, {1}}, {names::kEquip, {.6f}}, {names::kStatKnife, {.25f}},
            {names::kStatKnife1, {.18f, .5f, 135, 40, 50, 100, 180}}, {names::kStatKnife2, {.18f, .5f, 135, 40, 50, 100, 180}},
            {names::kStatKnife3, {.18f, .5f, 135, 40, 50, 100, 180}}, {names::kStatKnifeAlt, {.18f, 1, 125, 30, 75, 150, 180}}};
        const WeaponStats f = WeaponStats::assemble(t);
        const KnifeSwing &light = f.knife.swings[0], &strong = f.knife.swings[3];
        verifies("knife without weight", f.speed, 1, 1);
        b.rules.armor = true;
        Vec3 where;
        const auto bumps = [&](float meters, float side, const KnifeSwing& g, const World& w) {
            Bot& x = b.list[0];
            const Vec3 fr{std::cos(x.yaw), std::sin(x.yaw), 0};
            const float s = side;
            return b.strike(x.j.pos + fr * (meters * 100 * s) + Vec3{0, 0, 115}, fr * -s, g, w, where);
        };
        spawns(11);
        Hit c = bumps(1.2f, 1, light, m);
        verifies("knife from the front", c.damage, 50, 50);
        verifies("   does not count as backstab", c.backstab, 0, 0);
        verifies("   two swings do not kill with armor", bumps(1.2f, 1, light, m).killed, 0, 0);
        verifies("   three swings kill with armor", bumps(1.2f, 1, light, m).killed, 1, 1);
        spawns(12);
        verifies("heavy from the front", bumps(1.2f, 1, strong, m).damage, 75, 75);
        verifies("   two kill with armor", bumps(1.2f, 1, strong, m).killed, 1, 1);
        spawns(13);
        verifies("light to the back", bumps(1.2f, -1, light, m).damage, 100, 100);
        spawns(14);
        c = bumps(1.2f, -1, strong, m);
        verifies("heavy to the back kills with armor", c.damage + float(c.killed), 151, 151);
        spawns(15);
        verifies("light range: 1.9 m from the center hits", bumps(1.9f, 1, light, m).found, 1, 1);
        verifies("   2 m misses", bumps(2.f, 1, light, m).found, 0, 0);
        verifies("heavy range: 1.7 m hits", bumps(1.7f, 1, strong, m).found, 1, 1);
        verifies("   1.8 m misses", bumps(1.8f, 1, strong, m).found, 0, 0);
        verifies("encostado pega", bumps(.3f, 1, light, m).found, 1, 1);
        spawns(16);
        {
            const Vec3 p = b.list[0].j.pos;
            World w;
            w.add(Box{p + Vec3{-60, -60, 0}, p + Vec3{60, 60, 300}});
            w.prepare();
            verifies("wall in between protects from the knife", bumps(1.2f, 1, light, w).found, 0, 0);
        }
    }
    // A bone in front of the body (+X) must be on the side of whoever it faces.
    b.rules.armor = true;
    spawns(6);
    {
        const auto o2 = b.bones(b.list[0]);
        const Vec3 f = transformPoint({50, 0, 0}, o2[0]) - b.list[0].j.pos, d = eye - b.list[0].j.pos;
        verifies("bot faces the player (cosine)", (f.x * d.x + f.y * d.y) / (50 * std::hypot(d.x, d.y)), .999f, 1.001f);
    }
    b.rules.living = 5;
    b.rules.mode = BackAndForth;
    b.reset(9);
    int fell = 0, hidden = 0, total = 0;
    float vmax = 0, traveled = 0;
    for (int i = 0; i < 128 * 30; i++) {
        b.step(m, player, mov);
        for (const Bot& x : b.list)
            if (x.alive) {
                total++;
                fell += x.j.pos.z < -10;
                hidden += m.raycast(eye, x.j.pos + Vec3{0, 0, 150}).found;
                vmax = std::max(vmax, horizontalSpeed(x.j));
                traveled += horizontalSpeed(x.j) * kStep;
            }
    }
    verifies("living bots on average", total / (128 * 30.f), 4.8f, 5);
    verifies("falls off the map", float(fell), 0, 0);
    verifies("time hidden (fraction)", float(hidden) / total, 0, .05f);
    verifies("maximum bot speed", vmax, 500, 545);
    verifies("really move (uu/s)", traveled / (30 * 5), 250, 540);
    // What takes the sight of a bot: the Leer, and a player nobody sees.
    b.rules = {};
    b.rules.living = 1;
    b.rules.mode = StandStill;
    b.rules.knowsPlayer = true;
    b.rules.distMin = 900;
    b.rules.distMax = 1100;
    b.reset(21);
    const auto sees = [&](float seconds) {
        for (int i = 0; i < int(seconds * 128); i++) b.step(m, player, mov);
        return float(b.list[0].seesPlayer);
    };
    verifies("a bot sees the player", sees(3), 1, 1);
    {
        const Vec3 from = b.list[0].j.pos + Vec3{0, 0, 160}, d = eye - from;
        b.glares = {from + d * .4f + Vec3{0, 0, 100}};
        verifies("looking at the eye, not any more", sees(.2f), 0, 0);
        b.glares = {from - d * .4f};
        verifies("the sight takes 0.3 s to come back", sees(.1f), 0, 0);
        verifies("an eye behind it does nothing", sees(.4f), 1, 1);
        b.glares.clear();
        b.hidden = true;
        verifies("a hidden player is not seen", sees(.2f), 0, 0);
        b.hidden = false;
    }
    // A player that became a thing: who saw it change stares, shoots a little and gives up; the others pass by.
    for (const int place : {0, 1, 2}) {
        const bool saw = place == 0, near = place == 2;
        b.rules = {};
        b.rules.living = 1;
        b.rules.mode = StandStill;
        b.rules.distMin = near ? 200 : 900;
        b.rules.distMax = near ? 340 : 1100;
        int checked = 0, late = 0, close = 0, games = 200;
        float first = 99, last = 0, all = 0;
        for (int p = 0; p < games; p++) {
            b.overlooks = false;
            b.reset(unsigned(900 + p));
            for (int i = 0; i < 400 && (b.list.empty() || !b.list[0].alive); i++) b.step(m, player, mov);
            Bot& q = b.list[0];
            for (int i = 0; saw && i < 64; i++) {
                q.yaw = std::atan2(-q.j.pos.y, -q.j.pos.x);
                b.step(m, player, mov);
            }
            b.shots.clear();
            b.overlooks = true;
            if (!saw) q.aware = q.seesPlayer = false, q.yaw = std::atan2(-q.j.pos.y, -q.j.pos.x) + (near ? 0.f : 3.1f);
            int n = 0;
            for (float t = 0; t < 12; t += kStep) {
                b.step(m, player, mov);
                if (!b.shots.empty()) first = std::min(first, t), last = std::max(last, t), late += t > 6;
                n += int(b.shots.size());
                b.shots.clear();
            }
            checked += n > 0;
            all += float(n);
            close += b.doubting();
        }
        b.overlooks = false;
        verifies(saw ? "who saw it change shoots to make sure" : near ? "right beside it, only some wonder" : "who did not see it leaves it alone", float(checked) / float(games), saw ? .8f : near ? .2f : 0.f, saw ? 1.f : near ? .8f : 0.f);
        if (!saw) continue;
        verifies("  after staring (s)", first, .4f, 1.5f);
        verifies("  a few shots", all / float(games), 2, 14);
        verifies("  and gives up (s)", last, 1, 6);
        verifies("  for good", float(late + close), 0, 0);
    }
    // Bots shooting at a player standing still at 10 m, without a wall.
    auto combat = [&](float head, float reaction) {
        b.rules = {};
        b.rules.knowsPlayer = true;
        b.rules.living = 1;
        b.rules.mode = StandStill;
        b.rules.distMin = 900;
        b.rules.distMax = 1100;
        b.rules.head = head;
        b.rules.reaction = reaction;
        struct R {
            float first = 0, death = 0, hit = 0, headBone = 0;
            int early = 0;
        } r;
        const int matchesPlayed = 200;
        int shots = 0, ac = 0, headBone = 0;
        for (int p = 0; p < matchesPlayed; p++) {
            b.reset(unsigned(100 + p));
            float life = 150, t = 0, didSpawn = -1, prim = -1;
            while (life > 0 && t < 30) {
                b.step(m, player, mov);
                t += kStep;
                if (didSpawn < 0 && !b.list.empty() && b.list[0].alive) didSpawn = t - kStep;
                for (const BotShot& x : b.shots) {
                    if (prim < 0) prim = t - didSpawn;
                    shots++;
                    ac += x.damage > 0;
                    headBone += x.damage > 100;
                    life -= x.damage;
                }
                b.shots.clear();
            }
            r.first += prim / matchesPlayed;
            r.death += (t - didSpawn) / matchesPlayed;
            r.early += prim < reaction - 1e-4f;
        }
        r.hit = float(ac) / shots;
        r.headBone = float(headBone) / ac;
        return r;
    };
    {
        const auto r = combat(.22f, .585f);
        verifies("first bot shot (s)", r.first, .585f, .68f);
        verifies("shots before the reaction", float(r.early), 0, 0);
        verifies("time until the bot kills (s)", r.death, 1, 4);
        verifies("bot hit fraction", r.hit, .1f, .7f);
        verifies("headshots, below the 22% aimed", r.headBone, .05f, .22f);
        const auto s = combat(1, .2f);
        verifies("aiming at the head kills sooner", s.death, 0, r.death);
        verifies("0.2 s reaction applies", s.first, .2f, .3f);
    }
    {
        b.rules = {};
        b.rules.knowsPlayer = true;
        b.rules.living = 1;
        b.rules.mode = StandStill;
        b.reset(5);
        player.pos = {0, 900, 0};
        int t = 0;
        for (int i = 0; i < 128 * 5; i++) {
            for (Bot& x : b.list)
                if (x.alive) {
                    x.j.pos = x.ant.pos = {0, 100, 0};
                }
            b.step(m, player, mov);
            if (i > 64) t += int(b.shots.size());
            b.shots.clear();
        }
        verifies("does not shoot through the wall", float(t), 0, 0);
        player.pos = {};
    }
    // Each movement mode: 40 short matches, with the player standing in the middle of the room.
    auto mode = [&](BotsMode md, bool shootBack) {
        struct R {
            int n = 0;
            float walks = 0, seen = 0, goes = 0, walkingShot = 0, shots = 0, crouched = 0, distant = 0;
        } r;
        b.rules = {};
        b.rules.knowsPlayer = true;
        b.rules.living = 1;
        b.rules.mode = md;
        b.rules.shootBack = shootBack;
        b.rules.error = 6.5f;
        for (int p = 0; p < 400 && r.n < 40; p++) {
            b.reset(unsigned(500 + p));
            for (int i = 0; i < 200 && (b.list.empty() || !b.list[0].alive); i++) b.step(m, player, mov);
            if (b.list.empty() || !b.list[0].alive || (md != Blended && b.list[0].mode != md)) continue;
            r.n++;
            const Vec3 p0 = b.list[0].j.pos;
            bool before = false;
            int vis = 0;
            for (int i = 0; i < 128 * 8; i++) {
                b.step(m, player, mov);
                const Bot& x = b.list[0];
                const float v = horizontalSpeed(x.j);
                r.walks += v * kStep / 8;
                const bool seesPlayer = !m.raycast(eye, x.j.pos + Vec3{0, 0, 165}).found;
                vis += seesPlayer;
                r.goes += seesPlayer && !before;
                before = seesPlayer;
                r.distant = std::max(r.distant, std::hypot(x.j.pos.x - p0.x, x.j.pos.y - p0.y));
                r.shots += float(b.shots.size());
                if (v > 200) r.walkingShot += float(b.shots.size());
                b.shots.clear();
            }
            r.seen += vis / (128 * 8.f);
            r.crouched += b.list[0].j.height < 160;
        }
        const float n = float(std::max(r.n, 1));
        r.walks /= n;
        r.seen /= n;
        r.goes /= n;
        r.walkingShot /= std::max(r.shots, 1.f);
        r.crouched /= n;
        r.shots /= n;
        return r;
    };
    {
        const auto r = mode(StandStill, true);
        verifies("standing bots do not move (uu/s)", r.walks, 0, 1);
        verifies("standing bots shoot within 8 s", r.shots, 15, 80);
    }
    {
        const auto r = mode(MoveAfterShooting, true);
        verifies("move between bursts (uu/s)", r.walks, 40, 350);
        verifies("shots fired while running (fraction)", r.walkingShot, 0, .1f);
    }
    {
        const auto r = mode(BackAndForth, false);
        verifies("back and forth (uu/s)", r.walks, 250, 540);
        verifies("back and forth stays close (uu)", r.distant, 200, 650);
    }
    {
        const auto r = mode(Peeking, false);
        verifies("peekers found", float(r.n), 10, 40);
        verifies("peekers show up within 8 s (times)", r.goes, 2, 12);
        verifies("peekers in view (fraction)", r.seen, .1f, .8f);
    }
    {
        const auto r = mode(Blended, true);
        verifies("mixed: crouched (fraction)", r.crouched, 0, .25f);
    }
    // Bots that do not know where the player is look ahead, never following them, until there is someone to shoot.
    {
        b.rules = {};
        b.rules.living = 5;
        b.rules.mode = StandStill;
        b.rules.shootBack = false;
        b.reset(21);
        for (int i = 0; i < 128 * 3; i++) b.step(m, player, mov);
        std::vector<float> before;
        for (const Bot& x : b.list) before.push_back(x.yaw);
        float turned = 0;
        for (int i = 0; i < 128 * 10; i++) {
            player.pos = {200 * std::cos(float(i) / 128), 200 * std::sin(float(i) / 128), 0};
            b.step(m, player, mov);
            for (size_t k = 0; k < b.list.size(); k++) turned = std::max(turned, std::fabs(b.list[k].yaw - before[k]));
        }
        player.pos = {};
        verifies("calm bots alive", float(std::count_if(b.list.begin(), b.list.end(), [](const Bot& x) { return x.alive; })), 5, 5);
        verifies("calm bots do not turn while the player walks around (rad)", turned, 0, .001f);
        b.rules.living = 1;
        b.rules.shootBack = true;
        float first = 0;
        int faced = 0;
        for (int p = 0; p < 60; p++) {
            b.reset(unsigned(900 + p));
            float t = 0;
            for (; t < 20 && b.shots.empty(); t += kStep) b.step(m, player, mov);
            first += t / 60;
            faced += t < 20;
            b.shots.clear();
        }
        verifies("bots that notice the player within 20 s", float(faced), 57, 60);
        verifies("   on average, first shot (s)", first, .585f, 1.2f);  // they appear facing the player
        b.reset(3);
        for (int i = 0; i < 300; i++) b.step(m, player, mov);
        const Bot& x = b.list[0];
        const float feet = std::fabs(std::remainder(x.motion.look - x.motion.feet, 6.2831853f));
        verifies("chest never turns more than 85 degrees over the legs", feet, 0, 1.49f);
    }
    // Any weapon, with its own numbers.
    {
        bool order = true;
        const std::pair<BotGun, const char*> some[] = {{BotGun::Classic, "Classic"}, {BotGun::Sheriff, "Sheriff"}, {BotGun::Judge, "Judge"},
            {BotGun::Vandal, "Vandal"}, {BotGun::Operator, "Operator"}, {BotGun::Odin, "Odin"}};
        for (const auto& [g, name] : some) order &= std::string(gunName(g)) == name;
        verifies("names of the weapons", order, 1, 1);
        WeaponStats sheriff, judge;
        sheriff.automatic = false;
        sheriff.magazine = 6;
        sheriff.reload.duration = 2.25f;
        sheriff.shot.fireRate = 4;
        sheriff.shot.damage.distance = {1, 0, 55, 0, 0};
        sheriff.shot.damage.regions = {1, 2.9f, .85f};
        judge.magazine = 5;
        judge.reload.duration = 2.2f;
        judge.automatic = true;
        judge.shot.fireRate = 3.5f;
        judge.shot.pellets = 12;
        judge.shot.damage.distance = {1, 0, 17, 0, 0};
        Bots a;
        a.arm({{"Sheriff", sheriff}, {"Judge", judge}});
        a.init(e, ps);
        a.rules = {};
        a.rules.living = 1;
        a.rules.mode = StandStill;
        a.rules.knowsPlayer = true;
        a.step(m, player, mov);
        verifies("without a choice, a Vandal", float(int(a.list[0].gun)), 13, 13);
        for (const BotGun g : {BotGun::Sheriff, BotGun::Judge, BotGun::Operator}) {
            a.rules.guns = {g};
            a.reset(5);
            float last = -1, shortest = 99, longest = 0, most = 0;
            int n = 0, others = 0;
            for (int i = 0; i < 128 * 60; i++) {
                a.step(m, player, mov);
                for (const BotShot& q : a.shots) {
                    const float now = float(i) * kStep;
                    if (last >= 0) shortest = std::min(shortest, now - last), longest = std::max(longest, now - last);
                    last = now;
                    n++;
                    others += q.gun != g;
                    most = std::max(most, q.damage);
                }
                a.shots.clear();
            }
            std::printf("-- %s: %d shots, %.2f to %.2f s apart, up to %.0f\n", gunName(g), n, shortest, longest, most);
            verifies("only this weapon", float(others), 0, 0);
            if (g == BotGun::Sheriff) {
                verifies("Sheriff: slower than the weapon can", shortest, .25f, 1);
                verifies("Sheriff: waits the reload", longest, 2.2f, 4);
                verifies("Sheriff: its damage", most, 55, 160);
            } else if (g == BotGun::Judge) {
                verifies("Judge: many pellets in one shot", most, 18, 17 * 12 * 4);
                verifies("Judge: waits the reload", longest, 2.1f, 4);
            } else verifies("Operator: one shot at a time", shortest, 1.6f, 1.8f);
        }
    }
    // The breathing moves the shoulders and the weapon apart: the hand stays on the weapon, and the arm keeps its size.
    {
        BotSkeleton s;
        s.names = {"Root", "Spine1", "L_Shoulder", "L_Elbow", "L_Hand", "MasterWeaponAim", "L_Weapon_HandTarget", "L_Weapon_HandOffset", "L_Hand_IKpv_IUE"};
        s.parents = {-1, 0, 1, 2, 3, 0, 5, 6, 5};
        const auto at = [](float x, float y, float z) { return Bone{{}, {x, y, z}, {1, 1, 1}}; };
        for (auto& body : s.base)
            body = {at(0, 0, 0), at(0, 0, 140), at(0, 20, 0), at(25, 0, 0), at(25, 0, 0), at(35, 0, 130), at(0, 10, 0), at(2, 0, 0), at(0, 40, -40)};
        const Bone away{{0, 0, std::sin(.1f), std::cos(.1f)}, {0, 0, 4}, {0, 0, 0}};
        s.add("Idle_UB", {2, 1, {2, 5}, {{{away, away}}, {{away, away}}}});
        BotPose pose;
        pose.init(s);
        const auto g = pose.place(pose.of({}, {}, 0, true, 0), {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1});
        const auto apart = [&](size_t a, size_t b) { return std::hypot(g[a][12] - g[b][12], g[a][13] - g[b][13], g[a][14] - g[b][14]); };
        verifies("the hand stays on the weapon", apart(4, 7), 0, .01f);
        verifies("the arm keeps its size", apart(2, 3) + apart(3, 4), 49.9f, 50.1f);
    }
    // The shot moves the chest and leaves the legs alone, standing or crouched.
    {
        BotSkeleton s;
        s.names = {"Root", "Spine1", "Pelvis"};
        s.parents = {-1, 0, 0};
        const Bone still{{}, {}, {1, 1, 1}}, bent{{0, std::sin(.3f), 0, std::cos(.3f)}, {0, 0, 5}, {0, 0, 0}};
        for (auto& body : s.base) body = {still, still, still};
        s.add("VandalFireAdd", {1, 1, {1, 2}, {{{bent, bent}}, {{bent, bent}}}});
        BotPose pose;
        pose.init(s);
        BotMotion shooting;
        shooting.shot = .1f;
        const auto r = pose.of(shooting, {}, 0, true, 0);
        verifies("the shot moves the chest", r[1].t.z, 4.9f, 5.1f);
        verifies("the shot leaves the legs alone", std::fabs(r[2].t.z) + std::fabs(r[2].r.y), 0, 1e-4f);
    }
    std::printf("%d failure(s)\n", failures);
    return failures != 0;
}
