#include "game/bots/bots.h"
#include "game/weapons/trigger.h"
#include <algorithm>
#include <cmath>
#include <deque>
#include <set>
#include <string>
#include <tuple>
#include <utility>

static constexpr float kDegrees = .0174532925f;
// Killed by the spike (FXC_RadianiteBombKill): the body falls slower, by a rate it draws from .55 to .75, and is gone while it does.
static constexpr float kBlastDeath = .65f, kDissolved = .7f;

static float norm(const Vec3& v) { return std::sqrt(dot(v, v)); }
static float turnTo(float from, float to) { return std::remainder(to - from, 360 * kDegrees); }

// Clip of a hit or of a death by the side of the body the bullet comes from.
static const char* sideClip(const char* what, int region, const Vec3& dir, float feet, const char* end = "") {
    static std::set<std::string> names;  // few, and they stay
    static constexpr const char *kRegions[] = {"_Body", "_Head", "_Leg"}, *kSides[] = {"_Front", "_Right", "_Back", "_Left"};
    const int side = int(std::lround(turnTo(feet, std::atan2(-dir.y, -dir.x)) / (90 * kDegrees)) + 4) % 4;
    return names.insert(std::string(what) + kRegions[region] + kSides[side] + end).first->c_str();
}

std::vector<Vec3> walkablePoints(const World& m, Vec3 start, size_t maximum) {
    constexpr float kGridStep = 100;
    std::vector<Vec3> r;
    std::deque<std::tuple<int, int, float>> queue{{0, 0, start.z}};
    std::set<std::tuple<int, int, int>> seen;
    bool first = true;
    while (!queue.empty() && r.size() < maximum) {
        const auto [x, y, z] = queue.front();
        queue.pop_front();
        const Vec3 p{start.x + x * kGridStep, start.y + y * kGridStep, z};
        const RayHit c = m.raycast(p + Vec3{0, 0, 60}, p - Vec3{0, 0, 110}, true);
        if (!c.found || std::fabs(c.n.z) < .7f) continue;
        const Vec3 ground{p.x, p.y, p.z + 60 - 170 * c.t};
        if (!seen.insert({x, y, int(std::floor(ground.z / 80))}).second) continue;
        if (!first && m.deeper(ground + Vec3{0, 0, 46}, 42, 150).background > 1) continue;
        first = false;
        r.push_back(ground);
        for (int d = 0; d < 4; d++) {
            const int dx = d == 0 ? 1 : d == 1 ? -1 : 0, dy = d == 2 ? 1 : d == 3 ? -1 : 0;
            const Vec3 a = ground + Vec3{0, 0, 100};
            if (!m.raycast(a, a + Vec3{dx * kGridStep, dy * kGridStep, 0}, true).found)
                queue.push_back({x + dx, y + dy, ground.z});
        }
    }
    return r;
}

float capsuleRadius(const Vec3& from, const Vec3& dir, const Vec3& a, const Vec3& b, float r) {
    const Vec3 ba = b - a, oa = from - a;
    const float baba = dot(ba, ba), bard = dot(ba, dir), baoa = dot(ba, oa), rdoa = dot(dir, oa), oaoa = dot(oa, oa);
    auto sphere = [&](const Vec3& c) {
        const Vec3 o = from - c;
        const float h = dot(o, dir), k = h * h - dot(o, o) + r * r;
        return k < 0 ? -1.f : -h - std::sqrt(k);
    };
    if (baba > 1e-6f) {
        const float A = baba - bard * bard, B = baba * rdoa - baoa * bard, C = baba * oaoa - baoa * baoa - r * r * baba,
            h = B * B - A * C;
        if (h < 0) return -1;
        if (A > 1e-6f) {
            const float t = (-B - std::sqrt(h)) / A, y = baoa + t * bard;
            if (y > 0 && y < baba) return t;
            return sphere(y <= 0 ? a : b);
        }
        return sphere(bard > 0 ? a : b);
    }
    return sphere(a);
}

const char* gunName(BotGun g) { return catalog()[size_t(g)].name; }

bool isSniper(BotGun g) { return g == BotGun::Marshal || g == BotGun::Outlaw || g == BotGun::Operator; }

void Bots::arm(const std::map<std::string, WeaponStats>& stats) {
    for (int g = 0; g < kBotGuns; g++) {
        WeaponStats& w = guns_[size_t(g)];
        if (const auto i = stats.find(gunName(BotGun(g))); i != stats.end()) {
            w = i->second;
            continue;
        }
        const bool sniper = isSniper(BotGun(g));
        w.shot.fireRate = sniper ? .6f : 9.75f;
        w.shot.damage.distance = {1, 0, sniper ? 150.f : 40.f, 0, 0};
        w.shot.damage.regions = sniper ? std::array{1.f, 1.7f, .8f} : std::array{1.f, 4.f, .85f};
        w.magazine = sniper ? 5 : 25;
        w.speed = sniper ? .76f : .8f;
    }
}

void Bots::init(BotSkeleton e, std::vector<Vec3> points) {
    skeleton = std::move(e);
    points_ = std::move(points);
    pose_.init(skeleton);
    for (const Hitbox& c : skeleton.boxes) if (c.region == Head) head_ = size_t(c.bone);
    if (const auto i = std::find(skeleton.names.begin(), skeleton.names.end(), "Spine1"); i != skeleton.names.end())
        waist_ = size_t(std::max(0, skeleton.parents[size_t(i - skeleton.names.begin())]));
    if (guns_[0].magazine <= 1) arm({});
    for (int g = 0; g < kBotGuns; g++) {
        const std::string name = gunName(BotGun(g));
        Loading& q = loading_[size_t(g)];
        q = {};
        if (const BotClip* c = skeleton.clip(name + "Reload_UB")) q.clip = c->dur;
        if (const auto i = skeleton.reloadLoops.find(name); i != skeleton.reloadLoops.end()) std::tie(q.from, q.until) = i->second;
    }
    auto height = [&](float crouch, float se) {
        // middle of the head box
        const auto r = pose_.place(pose_.of({}, {}, crouch, true, 0), Matrix{1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1});
        for (const Hitbox& c : skeleton.boxes)
            if (c.region == Head) return transformPoint((c.a + c.b) * .5f, r[size_t(c.bone)]).z;
        return se;
    };
    standingHead_ = height(0, 155);
    crouchedHead_ = height(1, standingHead_ - 40);
}

// A random agent among those ready, different from the ones already on the map while there are enough.
void Bots::dress(Bot& b) {
    std::vector<int> all, free;
    for (int i = 0; i < int(agents.size()); i++) {
        if (agents[size_t(i)] < 0) continue;
        all.push_back(i);
        if (std::none_of(list.begin(), list.end(), [&](const Bot& o) { return &o != &b && (o.exists || rules.everyone) && o.agent == i; })) free.push_back(i);
    }
    const auto& from = free.empty() ? all : free;
    b.agent = from.empty() ? -1 : from[rng_() % from.size()];
    b.body = b.agent < 0 ? 0 : agents[size_t(b.agent)];
}

float Bots::head(const Bot& b) const {
    return crouchedHead_ + (standingHead_ - crouchedHead_) * std::clamp((b.j.height - 156) / 40, 0.f, 1.f);
}

// Looks beside p, which the player sees, for a standing place where the player does not see the bot.
bool Bots::hideout(Bot& b, const World& m, const Vec3& eye, const Vec3& p) {
    const float g = std::atan2(eye.y - p.y, eye.x - p.x);
    const Vec3 side{-std::sin(g), std::cos(g), 0}, middle{0, 0, 100}, high{0, 0, standingHead_};
    for (float w : {150.f, 250.f})
        for (float s : {1.f, -1.f}) {
            const Vec3 q = p + side * (w * s);
            if (!m.raycast(eye, q + high).found || !m.raycast(eye, q + middle).found) continue;
            if (m.raycast(p + middle, q + middle, true).found || !m.raycast(q + Vec3{0, 0, 60}, q - Vec3{0, 0, 70}, true).found
                || m.deeper(q + Vec3{0, 0, 60}, 42, 150).background > 1)
                continue;
            b.pointA = q;
            b.pointB = p;
            return true;
        }
    return false;
}

void Bots::appear(Bot& b, const Vec3& p, const Vec3& eye) {
    std::uniform_real_distribution<float> chance(0, 1);
    const int last = b.agent;
    b = {};
    if (uses) uses->appeared(size_t(&b - list.data()));
    b.agent = last;
    if (rules.everyone) b.foe = Bot::kNobody;
    if (rules.everyone && last >= 0 && size_t(last) < agents.size() && agents[size_t(last)] >= 0) b.body = agents[size_t(last)];
    else dress(b);
    b.j.pos = p + Vec3{0, 0, 2};
    b.ant = b.j;
    b.life = (rules.armor ? 150.f : 100.f) * rules.health;
    if (!rules.guns.empty()) b.gun = rules.guns[rules.guns.size() > 1 ? rng_() % rules.guns.size() : 0];
    b.reaction = rules.reaction / rules.slower;
    b.accuracy = .8f;
    b.alive = b.exists = true;
    b.yaw = std::atan2(eye.y - p.y, eye.x - p.x);
    if (!fixedSpots.empty()) b.yaw = fixedYaw;
    b.gaze = b.motion.look = b.motion.feet = b.yaw;
    b.motion.time = chance(rng_) * 4;
    b.before = b.motion;
}

int Bots::call(const Vec3& at, std::optional<float> yaw, std::optional<BotGun> gun, float life, const Player& player) {
    if (pilot) return -1;
    list.reserve(kCrowd);  // whoever holds one of them goes on holding it
    const auto free = [&](auto is) { return std::find_if(list.begin(), list.end(), is); };
    // out of the places of the ones that come back by themselves, while there are others
    auto i = free([&](const Bot& b) { return !b.alive && !b.exists && &b - list.data() >= rules.living; });
    if (i == list.end() && list.size() < kCrowd) i = list.emplace(list.end());
    if (i == list.end()) i = free([](const Bot& b) { return !b.alive; });  // over a body on the ground
    if (i == list.end()) return -1;
    appear(*i, at, player.pos + Vec3{0, 0, player.eye});
    i->asked = true;
    i->mode = StandStill;
    i->pointA = i->pointB = at;
    if (yaw) i->yaw = i->gaze = i->motion.look = i->motion.feet = *yaw;
    i->before = i->motion;
    if (gun) i->gun = *gun;
    if (life > 0) i->life = life;
    return int(i - list.begin());
}

void Bots::dismiss(size_t which) {
    if (which >= list.size()) return;
    list[which].alive = list[which].exists = false;
    list[which].tDeath = 0;
}

bool Bots::spawn(Bot& b, const World& m, const Player& player) {
    const Vec3 eye = player.pos + Vec3{0, 0, player.eye};
    if (pilot) {
        const auto p = pilot->appear(size_t(&b - list.data()), list, eye);
        if (p) appear(b, *p, eye);
        return p.has_value();
    }
    if (!fixedSpots.empty()) {
        const Vec3 p = fixedSpots[size_t(&b - list.data()) % fixedSpots.size()];
        appear(b, p, eye);
        b.pointA = b.pointB = p;
        return true;
    }
    if (points_.empty()) return false;
    std::uniform_int_distribution<size_t> u(0, points_.size() - 1);
    int radii = 0;  // few map searches at a time, so the frame does not stall; the rest waits for the next attempt
    for (int n = 0; n < 60 && radii < 3; n++) {
        const Vec3 p = points_[u(rng_)];
        const float d = norm(p + Vec3{0, 0, 150} - eye);
        if (d < rules.distMin || d > rules.distMax) continue;
        radii++;
        if (!m.sees(eye, p + Vec3{0, 0, 150}))
            continue;  // always spawns in view
        bool nearby = false;
        for (const Bot& o : list) nearby |= &o != &b && o.exists && norm(o.j.pos - p) < 200;
        if (nearby) continue;
        appear(b, p, eye);
        b.side = rng_() & 1 ? 1.f : -1.f;
        // Reference measurement: 45% stand still, 41% move after shooting, 7% crouched and the rest follow a path, which here
        // becomes back and forth or peeking.
        b.mode = rules.mode;
        const unsigned luck = rng_() % 100;
        if (b.mode == Blended) {
            b.crouched = luck < 7;
            b.mode = luck < 52 ? StandStill : luck < 93 ? MoveAfterShooting : luck < 96 ? BackAndForth : Peeking;
            if (b.mode == MoveAfterShooting && !rules.shootBack) b.mode = BackAndForth;
        }
        if (b.mode == Peeking) {
            if (hideout(b, m, eye, p)) {
                b.j.pos = b.pointA + Vec3{0, 0, 2};
                b.ant = b.j;
                b.holds = .5f;
            } else b.mode = BackAndForth;
        }
        if (b.mode != Peeking) {
            // 300 uu: the distance of the back and forth drills
            const float g = std::atan2(eye.y - p.y, eye.x - p.x);
            const Vec3 l{-std::sin(g) * b.side, std::cos(g) * b.side, 0};
            b.pointA = p;
            b.pointB = p + l * 300;
        }
        return true;
    }
    return false;
}

// Chance of the burst continuing after the 1st, 2nd, 3rd and 4th shot onwards, by distance (up to 10 m, up to 20 m, farther):
// reference measurement for automatic weapons.
static constexpr float kContinuous[3][4] = {{.88f, .83f, .89f, .91f}, {.84f, .69f, .85f, .88f}, {.71f, .46f, .72f, .83f}};

bool Bots::mayFight(const Bot& b, int who, const Player&) const {
    if (who == Bot::kPlayer) return !rules.playerOut && !overlooks;
    return who >= 0 && size_t(who) < list.size() && &list[size_t(who)] != &b && list[size_t(who)].alive;
}

// Another bot, as the one who aims at it sees the player.
Player Bots::bodyOf(int who, const Player& player) const {
    if (who < 0) return player;
    Player j = list[size_t(who)].j;
    j.eye = head(list[size_t(who)]);
    return j;
}

// It stays with the one it is fighting while it sees them. Otherwise, the nearest one in front of it.
void Bots::chooseFoe(Bot& b, const World& m, const Player& player) {
    constexpr float kView = 55 * kDegrees;
    const Vec3 from = b.j.pos + Vec3{0, 0, head(b)};
    const auto seen = [&](int who) {
        const Player j = bodyOf(who, player);
        return m.sees(from, j.pos + Vec3{0, 0, j.eye});
    };
    if (mayFight(b, b.foe, player) && seen(b.foe)) {
        b.seesPlayer = true;
        return;
    }
    b.seesPlayer = false;
    std::vector<std::pair<float, int>> ahead;
    for (int i = Bot::kPlayer; i < int(list.size()); i++) {
        if (i == b.foe || !mayFight(b, i, player)) continue;
        const Vec3 d = (i < 0 ? player.pos : list[size_t(i)].j.pos) - b.j.pos;
        if (std::fabs(turnTo(b.yaw, std::atan2(d.y, d.x))) < kView) ahead.emplace_back(dot(d, d), i);
    }
    std::sort(ahead.begin(), ahead.end());
    for (const auto& [away, who] : ahead) {
        if (!seen(who)) continue;
        b.foe = who;
        b.seesPlayer = true;
        b.aware = b.knew = false;
        b.tSees = b.guesses = b.tLost = b.tCalled = 0;
        return;
    }
}

// One shot, straight along dir, with all its pellets. The body of the player is three capsules, and so is the one of another bot.
void Bots::fire(Bot& b, const World& m, const Vec3& from, const Vec3& dir, float away) {
    const WeaponStats& w = guns_[size_t(b.gun)];
    BotShot t;
    t.from = from;
    t.who = int(&b - list.data());
    t.agent = b.agent;
    t.gun = b.gun;
    t.dist = away;
    t.dir = dir;
    t.blind = !b.seesPlayer;
    t.foe = b.foe;
    struct Capsule {
        Vec3 a, b;
        float r;
        int reg, who;
    };
    std::vector<Capsule> c;
    const auto body = [&](const Player& j, int who) {
        const Vec3 eye = j.pos + Vec3{0, 0, j.eye};
        c.insert(c.end(), {{eye, eye, 13, Head, who}, {j.pos + Vec3{0, 0, j.height * .5f}, eye - Vec3{0, 0, 38}, 19, Body, who},
            {j.pos + Vec3{0, 0, 14}, j.pos + Vec3{0, 0, j.height * .42f}, 14, Leg, who}});
    };
    if (!rules.everyone) body(you_, Bot::kPlayer);
    else for (int i = Bot::kPlayer; i < int(list.size()); i++) if (mayFight(b, i, you_)) body(bodyOf(i, you_), i);
    struct Wound { float damage = 0, most = 0, dist = 0; int region = Body; bool wall = false; };
    std::map<int, Wound> wounds;  // of the other bots
    const float spread = w.shot.pellets > 1 ? curveValue(w.released.error, 0, 3) * kDegrees : 0;
    std::uniform_real_distribution<float> u(0, 1);
    float most = 0;
    for (int k = 0; k < w.shot.pellets; k++) {
        Vec3 way = dir;
        if (spread > 0) {
            const float ang = u(rng_) * 360 * kDegrees, r = std::sqrt(u(rng_)) * spread, side = std::hypot(dir.x, dir.y);
            const Vec3 right{-dir.y / side, dir.x / side, 0}, up{-dir.x * dir.z / side, -dir.y * dir.z / side, side};
            way = dir + right * (std::cos(ang) * r) + up * (std::sin(ang) * r);
            way = way * (1 / norm(way));
        }
        float nearby = 1e9f;
        int region = Body, who = Bot::kPlayer;
        for (const auto& q : c)
            if (const float d = capsuleRadius(from, way, q.a, q.b, q.r); d >= 0 && d < nearby) {
                nearby = d;
                region = q.reg;
                who = q.who;
            }
        if (nearby > 1e8f) continue;
        float left = 1;
        if (m.raycast(from, from + way * nearby).found) {
            if (!crosses) continue;
            const BulletPath path = crosses(m, from, way, nearby + 1, b.gun);
            left = path.until < nearby ? 0 : path.left(nearby);
            if (left <= 0) continue;
        }
        const float damage = w.shot.damage.at(nearby, region) * left;
        if (who >= 0) {
            Wound& hit = wounds[who];
            hit.damage += damage;
            hit.wall |= left < 1;
            if (damage > hit.most) hit.most = damage, hit.region = region, hit.dist = nearby;
            continue;
        }
        t.wall |= left < 1;
        t.damage += damage;
        if (damage > most) {
            most = damage;
            t.region = region;
        }
    }
    for (const auto& [who, wound] : wounds) {
        Bot& target = list[size_t(who)];
        Hit h;
        h.found = true;
        h.region = wound.region;
        h.damage = wound.damage;
        h.dist = wound.dist;
        target.j.tag(wound.wall ? Tag::ThroughWall : Tag::Bullet);
        hurt(target, h, dir, t.who, false);
        t.hits = who;
        t.struck = from + dir * wound.dist;
        t.regionHit = wound.region;
        t.kills = h.killed;
        if (h.killed) kills.push_back({t.who, who, b.gun, wound.region == Head, wound.wall});
    }
    shots.push_back(t);
    b.tFlash = 0;
    b.nShot++;
}

float Bots::reloadTime(BotGun g) const {
    const WeaponStats& w = guns_[size_t(g)];
    const Loading& q = loading_[size_t(g)];
    return q.until > q.from ? q.clip + float(w.magazine - 1) * (q.until - q.from) : w.reload.duration;
}

float Bots::reloadClipTime(const Bot& b) const {
    const Loading& q = loading_[size_t(b.gun)];
    const float loop = q.until - q.from, all = loop * float(guns_[size_t(b.gun)].magazine), t = b.tReload;
    return loop <= 0 || t < q.from ? t : t < q.from + all ? q.from + std::fmod(t - q.from, loop) : t - all + loop;
}

void Bots::reload(Bot& b) {
    b.magazine = guns_[size_t(b.gun)].magazine;
    b.shooting = false;
    b.tReload = 0;
    b.wait = reloadTime(b.gun);
}

// Whether it is worth shooting there: nothing between, or only walls that leave enough of the damage.
bool Bots::reaches(const World& m, const Vec3& from, const Vec3& dir, float away, BotGun gun) const {
    constexpr float kLeast = .3f;
    if (!m.raycast(from, from + dir * away).found) return true;
    if (!crosses) return false;
    const BulletPath path = crosses(m, from, dir, away, gun);
    return path.until >= away - 1 && path.left(away) >= kLeast;
}

int Bots::doubting() const {
    return int(std::count_if(list.begin(), list.end(), [](const Bot& b) { return b.alive && b.doubts > 0; }));
}

// The player became a thing of the map. Who was after it until then stops, stares and shoots a little to make sure; who passes right
// beside it sometimes does too. Nothing answers, and they go away.
void Bots::wonder(Bot& b, const World& m, const Vec3& eye, float dt) {
    constexpr float kSaw = 1.5f, kClose = 380, kView = 60 * kDegrees;  // since it last saw the player; cm; to each side
    constexpr float kCurious = .35f, kAgain = .35f, kTrusts = 5;       // chances; seconds
    std::uniform_real_distribution<float> u(0, 1);
    const auto starts = [&](bool more) {
        b.stares = .4f + .6f * u(rng_);
        b.doubts = b.stares + rules.reaction + .45f + .6f * u(rng_);
        b.again = more;
    };
    if (!rules.shootBack || b.dozes) {
        b.doubts = b.stares = 0;
        return;
    }
    if (!overlooked_ && b.aware && (b.seesPlayer || b.tLost < kSaw)) starts(u(rng_) < kAgain);
    if (b.doubts > 0) {
        b.stares = std::max(0.f, b.stares - dt);
        b.doubts -= dt;
        if (b.doubts > 0) {
            b.aware = true;
            b.tCalled = std::max(b.tCalled, .1f);  // turned to it
        } else if (std::exchange(b.again, false)) starts(false);
        else b.doubts = 0, b.trusts = kTrusts;
        return;
    }
    if (b.trusts > 0) {
        b.trusts -= dt;
        return;
    }
    const Vec3 from = b.j.pos + Vec3{0, 0, head(b)}, d = eye - from;
    if (dot(d, d) > kClose * kClose || std::fabs(turnTo(b.yaw, std::atan2(d.y, d.x))) > kView || !m.sees(from, eye)) return;
    b.trusts = kTrusts;  // one thought each time it passes
    if (u(rng_) < kCurious) starts(false);
}

// Whoever saw the player go behind something that its bullets cross shoots through it for a moment, at where the player must be by the
// way it was moving. It does not know where the player really is: turning back is enough to escape.
void Bots::suspect(Bot& b, const World& m, const Player& player, float dt) {
    constexpr float kChance = .7f, kKnows = .2f, kAhead = .35f;  // seconds
    if (!rules.lifelike || !rules.shootBack || b.dozes || b.seesPlayer || !b.aware) b.guesses = 0;
    if (b.seesPlayer) {
        b.knew = b.aware && (b.knew || b.tSees > kKnows);
        b.guess = player.pos;
        b.guessWay = {player.vel.x, player.vel.y, 0};
        return;
    }
    if (!std::exchange(b.knew, false)) {
        b.guesses = std::max(0.f, b.guesses - dt);
        return;
    }
    std::uniform_real_distribution<float> u(0, 1);
    if (!rules.lifelike || !rules.shootBack || b.dozes || !b.aware || !crosses || u(rng_) > kChance) return;
    const Vec3 chest{0, 0, 120}, moves = b.guessWay * kAhead;
    const RayHit wall = m.raycast(b.guess + chest, b.guess + chest + moves, true);
    b.guess = b.guess + moves * (wall.found ? wall.t * .7f : 1.f);
    const Vec3 from = b.j.pos + Vec3{0, 0, head(b)}, d = b.guess + chest - from;
    const float away = norm(d);
    if (!reaches(m, from, d * (1 / away), away, b.gun)) return;
    b.guesses = .7f + .9f * u(rng_);
    b.guessIn = .1f + .25f * u(rng_);
}

// The chest, or the head when what covers the chest stops the bullet.
Vec3 Bots::exposed(const World& m, const Vec3& from, const Player& player, BotGun gun) const {
    const Vec3 chest = player.pos + Vec3{0, 0, player.height * .62f}, d = chest - from;
    const float away = std::max(1.f, norm(d));
    return reaches(m, from, d * (1 / away), away, gun) ? chest : player.pos + Vec3{0, 0, player.eye};
}

// A sniper rifle: one shot after the reaction, that nearly always hits the chest; then the bolt, and another. Whoever moves is harder to
// hit.
void Bots::snipe(Bot& b, const World& m, const Player& player, float dt) {
    constexpr float kMoving = .8f, kAimsAgain = .5f;  // share of the accuracy against who runs; seconds, when the rifle is faster than that
    b.wait = std::max(0.f, b.wait - dt);
    if (b.tSees < b.reaction * rules.slower * b.ready || b.wait > 0 || b.holdsFire) return;
    std::uniform_real_distribution<float> u(0, 1);
    const Vec3 from = b.j.pos + Vec3{0, 0, head(b)}, v = exposed(m, from, player, b.gun) - from;
    const bool hits = u(rng_) < (1 - (1 - b.accuracy) * rules.misses) * (horizontalSpeed(player) > 200 ? kMoving : 1);
    const float away = norm(v), off = hits ? 0 : (45 + 50 * u(rng_)) * (rng_() & 1 ? 1.f : -1.f) / away,
        g = std::atan2(v.y, v.x) + off, h = std::atan2(v.z, std::hypot(v.x, v.y));
    fire(b, m, from, {std::cos(g) * std::cos(h), std::sin(g) * std::cos(h), std::sin(h)}, away);
    b.wait = std::max(kAimsAgain, 1 / guns_[size_t(b.gun)].shot.fireRate);
    if (--b.magazine <= 0) reload(b);
}

// Straight ahead, with no one to aim at.
void Bots::spray(Bot& b, const World& m, float dt) {
    b.wait = std::max(b.wait - dt, -dt);
    b.shooting = true;
    if (b.wait > 0) return;
    const Vec3 dir{std::cos(b.yaw) * std::cos(b.motion.pitch), std::sin(b.yaw) * std::cos(b.motion.pitch), std::sin(b.motion.pitch)};
    fire(b, m, b.j.pos + Vec3{0, 0, head(b)}, dir, 3000);
    b.wait += 1 / guns_[size_t(b.gun)].shot.fireRate;
    if (--b.magazine <= 0) reload(b);
}

// The bot reacts after seeing the player, starts with the aim far off and closes in. Fires bursts, standing still.
void Bots::aim(Bot& b, const World& m, const Player& player, float dt) {
    const Vec3 eye = player.pos + Vec3{0, 0, player.eye}, from = b.j.pos + Vec3{0, 0, head(b)};
    std::uniform_real_distribution<float> u(0, 1);
    b.tFlash += dt;
    if (b.sprays) return spray(b, m, dt);
    const bool blind = !b.seesPlayer && b.guesses > 0;
    if ((!b.seesPlayer && !blind) || b.stares > 0 || !b.aware || !rules.shootBack || (b.holdsFire && (!rules.lifelike || isSniper(b.gun)))) {
        b.tSees = 0;
        b.shooting = false;
        b.error = rules.error;
        b.ready = 1;
        return;
    }
    if (blind) {
        b.tSees = rules.reaction * .5f;  // coming back into sight, the player is still expected
        if (std::exchange(b.guessIn, std::max(0.f, b.guessIn - dt)) > 0) return;
    }
    if (rules.lifelike && b.tSees == 0) {
        // from an aim that was already there to one that has to turn a lot
        constexpr float kFar = 35 * kDegrees;
        const float off = std::min(1.f, std::fabs(turnTo(b.yaw, std::atan2(eye.y - from.y, eye.x - from.x))) / kFar);
        b.ready = .9f + .35f * off;
        b.error = rules.error * (.6f + .4f * off);
    }
    b.tSees += dt;
    if (isSniper(b.gun) && !blind) return snipe(b, m, player, dt);
    if (!blind && b.tSees < rules.reaction * b.ready) return;
    b.error = rules.finalError + (std::max(b.error, rules.finalError) - rules.finalError) * std::exp(-dt / rules.settle);
    b.wait = std::max(b.wait - dt, -dt);
    if (b.holdsFire) {
        b.shooting = false;
        return;
    }
    if (!b.shooting && b.wait <= 0) {
        b.shooting = true;
        b.nShot = 0;
        b.aimsAtHead = u(rng_) < rules.head;
        b.pulls = u(rng_) < .5f ? -1.f : 1.f;
    }
    if (!b.shooting || b.wait > 0) return;
    // through the wall it sweeps from side to side of the place
    constexpr float kSweeps = 45, kSweep = 6;  // cm; radians per second
    const float across = std::atan2(b.guess.y - from.y, b.guess.x - from.x), swept = kSweeps * std::sin(b.guesses * kSweep) * b.pulls;
    const Vec3 target = blind ? b.guess + Vec3{-std::sin(across) * swept, std::cos(across) * swept, 120}
        : b.aimsAtHead ? eye : exposed(m, from, player, b.gun), v = target - from;
    if (std::fabs(turnTo(b.yaw, std::atan2(v.y, v.x))) > 12 * kDegrees) return;  // still turning
    const float ang = u(rng_) * 6.2831853f,
        r = std::sqrt(u(rng_)) * (b.error + 3 * std::min(1.f, horizontalSpeed(b.j) / 200));
    // Leftover recoil the bot did not control: climbs a little and pulls to one side, rolled for each burst.
    const float leftover = (1 - rules.control) * std::min(b.nShot * .9f, 6.f);
    const float g = std::atan2(v.y, v.x) + (r * std::cos(ang) + leftover * .85f * b.pulls) * kDegrees,
        h = std::atan2(v.z, std::hypot(v.x, v.y)) + (r * std::sin(ang) + leftover * .35f) * kDegrees;
    const Vec3 dir{std::cos(g) * std::cos(h), std::sin(g) * std::cos(h), std::sin(h)};
    const float away = norm(v);
    if (blind && !reaches(m, from, dir, away, b.gun)) {
        // that part of the wall stops the bullet: there is no point in going on
        b.guesses = 0;
        b.shooting = false;
        return;
    }
    fire(b, m, from, dir, away);
    if (blind && isSniper(b.gun)) b.guesses = 0;  // one is enough
    const WeaponStats& w = guns_[size_t(b.gun)];
    constexpr float kFinger = 1.3f, kSlow = 5;  // a trigger pulled for each shot is slower than the weapon; from here down there are no bursts
    b.wait += (w.automatic ? 1 : kFinger) / (w.shot.fireRate * (b.gun == BotGun::Odin ? 1 + heatGain(b.nShot - 1) : 1));
    if (--b.magazine <= 0) return reload(b);
    if (w.shot.fireRate < kSlow) return;
    if (u(rng_) >= kContinuous[away < 1000 ? 0 : away <= 2000 ? 1 : 2][std::min(b.nShot, 4) - 1]) {
        // longer pause after a longer burst, also a reference measurement
        b.shooting = false;
        std::normal_distribution<float> g01;
        b.wait = (b.nShot <= 3 ? .34f : b.nShot == 4 ? .6f : .78f) * std::exp(.5f * std::clamp(g01(rng_), -3.f, 3.f));
        b.side = rng_() & 1 ? 1.f : -1.f;
    }
}

// GameObject_Vampire_4_NearsightAOE_Source: on the screen of who looks, and with its middle or one of its sides in sight.
bool Bots::glared(const Bot& b, const World& m) const {
    constexpr float kAcross = 52 * kDegrees, kUp = 36 * kDegrees, kSide = 30;
    const Vec3 from = b.j.pos + Vec3{0, 0, head(b)};
    for (const Vec3& at : glares) {
        const Vec3 d = at - from;
        const float flat = std::hypot(d.x, d.y);
        if (std::fabs(turnTo(b.yaw, std::atan2(d.y, d.x))) > kAcross || std::fabs(std::atan2(d.z, flat) - b.motion.pitch) > kUp) continue;
        const Vec3 side = flat > 1 ? Vec3{-d.y / flat, d.x / flat, 0} * kSide : Vec3{}, up{0, 0, kSide};
        for (const Vec3& p : {at, at + side, at - side, at + up, at - up})
            if (!m.raycast(from, p).found) return true;
    }
    return false;
}

// Shoots the door that is in its way. Who reads the shots takes the life of the door.
void Bots::breakIn(Bot& b, const MapUse::Did& did, float dt) {
    b.tBreaks = std::max(0.f, b.tBreaks - dt);
    if (did.breaks < 0) return;
    const Vec3 from = b.j.pos + Vec3{0, 0, head(b)}, d = did.at - from;
    b.yaw += std::clamp(turnTo(b.yaw, std::atan2(d.y, d.x)), -9 * dt, 9 * dt);
    if (b.tBreaks > 0 || b.magazine <= 0) return;
    const WeaponStats& w = guns_[size_t(b.gun)];
    BotShot t;
    t.from = from;
    t.who = int(&b - list.data());
    t.agent = b.agent;
    t.gun = b.gun;
    t.dist = norm(d);
    t.dir = d * (1 / std::max(1.f, t.dist));
    t.part = did.breaks;
    t.damage = w.shot.damage.at(t.dist, Body) * float(w.shot.pellets);
    shots.push_back(t);
    b.tFlash = 0;
    b.tBreaks = 1 / std::max(.1f, w.shot.fireRate);
    if (--b.magazine <= 0) reload(b);
}

// Where the bot looks: always ahead, the way it appeared. Only one that shoots back turns to the player, after seeing, hearing or
// being hit by them, and it stays that way when it loses them.
void Bots::watch(Bot& b, const Vec3& eye, float dt) {
    const Vec3 from = b.j.pos + Vec3{0, 0, head(b)}, d = eye - from;
    const float g = std::atan2(d.y, d.x), up = std::atan2(d.z, std::hypot(d.x, d.y));
    if (rules.knowsPlayer) {
        b.aware = true;
        if (b.faces) {
            b.yaw = *b.faces;
            b.motion.pitch = b.nods;
            return;
        }
        b.yaw = g;
        b.motion.pitch = up;
        return;
    }
    constexpr float kView = 55 * kDegrees;
    b.tCalled = std::max(0.f, b.tCalled - dt);
    b.tLost = b.seesPlayer ? 0 : b.tLost + dt;
    if (!rules.shootBack || b.dozes || b.tLost > 2) b.aware = false;
    else if (b.seesPlayer && std::fabs(turnTo(b.yaw, g)) < kView) b.aware = true;
    constexpr float kTurns = .35f;  // of the reaction, until the aim starts moving
    const bool turns = b.aware && b.seesPlayer && (!rules.lifelike || b.tSees >= rules.reaction * kTurns);
    const bool alert = rules.shootBack && !b.dozes && (b.tCalled > 0 || turns);
    constexpr float kLost = .4f;  // seconds until who lost the player looks where the pilot says
    const bool looksAhead = !b.aware || (rules.lifelike && b.tLost > kLost && b.guesses <= 0);
    if (b.defuses && b.faces) b.gaze = *b.faces;
    else if (b.guesses > 0) b.gaze = std::atan2(b.guess.y - from.y, b.guess.x - from.x);
    else if (alert) b.gaze = g;
    else if (b.faces && looksAhead) b.gaze = *b.faces;
    const float most = 540 * kDegrees * dt, k = 1 - std::exp(-dt * 14);
    if (b.watches) {
        const Vec3 to = *b.watches - from;
        b.gaze = std::atan2(to.y, to.x);
        b.yaw += std::clamp(turnTo(b.yaw, b.gaze) * k, -most, most);
        b.motion.pitch += (std::atan2(to.z, std::hypot(to.x, to.y)) - b.motion.pitch) * k;
        return;
    }
    b.yaw += std::clamp(turnTo(b.yaw, b.gaze) * k, -most, most);
    const bool ahead = b.faces && (b.defuses || looksAhead);
    b.motion.pitch += ((ahead ? b.nods : b.aware && b.seesPlayer ? up : rules.lifelike ? b.motion.pitch : 0) - b.motion.pitch) * k;
}

// The legs follow the look: at once when running; standing, with steps in place when the chest cannot turn any further.
void Bots::animate(Bot& b, float dt) {
    BotMotion& m = b.motion;
    const float speed = horizontalSpeed(b.j);
    for (float* t : {&m.time, &m.turn, &m.landed, &m.hit, &b.tReload}) *t += dt;
    m.reload = reloadClipTime(b);
    m.look = b.yaw;
    m.shot = b.tFlash;
    if (b.defuses) {
        m.defuse = m.letsGo > 0 ? dt : m.defuse + dt;
        m.letsGo = 0;
    } else if (m.defuse > 0 && (m.letsGo += dt) >= BotMotion::kLetsGo) m.defuse = m.letsGo = 0;
    m.gun = b.defuses ? BotPose::kDefuser : gunName(b.gun);
    m.zoom = std::clamp(m.zoom + (b.zoomed ? dt : -dt) / .15f, 0.f, 1.f);
    // meters of each lap of the walking and running clips: their speed times their duration
    m.stride += dt * speed / (322 + 32 * std::clamp((speed - 371) / 170, 0.f, 1.f));
    if (b.j.onGround) {
        if (m.air > .25f) m.landed = 0;
        m.air = 0;
    } else m.air += dt;
    constexpr float kStarts = 65 * kDegrees, kMost = 85 * kDegrees, kTurn = 90 * kDegrees, kLasts = .7f;
    const float off = turnTo(m.feet, m.look);
    if (speed > 40) {
        m.feet += off * (1 - std::exp(-dt * 12));
        m.turn = 9;
    } else if (m.turn < kLasts) m.feet += m.turnSide * kTurn * dt / kLasts;
    else if (std::fabs(off) > kStarts) {
        m.turn = 0;
        m.turnSide = off > 0 ? 1.f : -1.f;
    }
    if (const float now = turnTo(m.feet, m.look); std::fabs(now) > kMost) m.feet += now - std::copysign(kMost, now);
}

void Bots::walk(Bot& b, const World& m, const Vec3& eye, bool looks, float dt, Command& c) {
    c.crouch = b.crouched;
    if (b.mode == StandStill || b.shooting) return;
    const Vec3 right{-std::sin(b.yaw), std::cos(b.yaw), 0};
    float side = 0, forward = 0;
    if (b.mode == MoveAfterShooting)
        side = b.wait > .12f && b.nShot > 0 ? b.side : 0;  // stops an instant before shooting again
    else {
        b.holds -= dt;
        if (b.holds > 0) return;
        const Vec3 target = b.going ? b.pointB : b.pointA, d{target.x - b.j.pos.x, target.y - b.j.pos.y, 0};
        const float n = norm(d);
        b.tSwap += dt;
        if (n < 25 || b.tSwap > 2) {
            // arrived, or got stuck
            b.going = !b.going;
            b.tSwap = 0;
            if (b.mode != Peeking) return;
            std::uniform_real_distribution<float> u(0, 1);
            if (b.going) b.holds = .6f + .6f * u(rng_);
            else
                // shows up for 150 to 500 ms, as in the drills; sometimes only shows the shoulder and goes back
                b.holds = b.trips-- > 0 ? 0 : .15f + .35f * u(rng_);
            if (b.going && b.trips < 0) b.trips = int(rng_() % 3);
            return;
        }
        side = dot(d, right) / n;
        forward = (d.x * std::cos(b.yaw) + d.y * std::sin(b.yaw)) / n;
    }
    if (side == 0 && forward == 0) return;
    const Vec3 dir = right * side + Vec3{std::cos(b.yaw), std::sin(b.yaw), 0} * forward, ahead = b.j.pos + dir * 90;
    // Map searches are expensive: each bot looks around 16 times per second, on alternating steps.
    if (looks)
        b.blocked = m.raycast(b.j.pos + Vec3{0, 0, 100}, ahead + Vec3{0, 0, 100}, true).found
            || !m.raycast(ahead + Vec3{0, 0, 60}, ahead - Vec3{0, 0, 70}, true).found
            || (b.mode != Peeking && m.raycast(eye, b.j.pos + dir * 100 + Vec3{0, 0, 150}).found);
    if (b.blocked) {
        b.blocked = false;
        if (b.mode == MoveAfterShooting) b.side = -b.side;
        else if (b.mode == BackAndForth) {
            (b.going ? b.pointB : b.pointA) = b.j.pos;
            const Vec3 o = b.going ? b.pointA : b.pointB;
            if (norm(o - b.j.pos) < 60) (b.going ? b.pointA : b.pointB) = b.j.pos - dir * 300;
            b.going = !b.going;
            b.tSwap = 0;
        }
        return;
    }
    c.side = side;
    c.forward = forward;
}

std::vector<OtherBody> Bots::bodies(const Bot* less) const {
    std::vector<OtherBody> r;
    for (const Bot& b : list)
        if (b.alive && &b != less) r.push_back({b.j.pos, b.j.height});
    return r;
}

void Bots::stepFallen(const World& m, const Player& player, float dt) {
    if (!fallen) return;
    fallen->before = fallen->motion;
    fallen->ant = fallen->j;
    fallen->motion.death = fallen->tDeath += dt;
    fallen->j.pos = player.pos;
    if (!fallen->lean && player.onGround) lie(*fallen, m);
}

Hit Bots::harm(size_t which, float damage, const Vec3& dir) {
    Hit a;
    if (which >= list.size() || !list[which].alive) return a;
    a.found = true;
    a.damage = damage;
    hurt(list[which], a, dir, Bot::kPlayer, false);
    return a;
}

void Bots::stand(const Player& player, float yaw, float pitch, BotGun gun, int agent, int body, float dt) {
    if (!standing) {
        standing.emplace();
        standing->exists = standing->alive = true;
    }
    Bot& b = *standing;
    b.j = b.ant = player;
    b.yaw = b.motion.look = b.motion.feet = yaw;
    b.gun = gun;
    b.motion.gun = gunName(gun);
    b.agent = agent;
    b.body = body;
    b.motion.pitch = pitch;
    b.motion.time += dt;
    b.before = b.motion;
}

void Bots::step(const World& m, const Player& player, const MovementSettings& mov, float dt) {
    const Vec3 eye = player.pos + Vec3{0, 0, player.eye};
    you_ = player;
    step_++;
    unsigned n = 0;
    time_ += dt;
    std::uniform_real_distribution<float> u(0, 1);
    size_t wanted = size_t(std::max(0, rules.living));
    for (size_t i = wanted; i < list.size(); i++)
        if (list[i].asked && (list[i].alive || list[i].exists)) wanted = i + 1;
    if (list.size() > wanted) list.resize(wanted);
    while (int(list.size()) < rules.living) {
        list.emplace_back();
        list.back().tDeath = rules.respawn;
    }
    stepFallen(m, player, dt);
    if (pilot) pilot->tick(dt);
    for (Bot& b : list) {
        const size_t which = size_t(&b - list.data());
        if (!b.alive) {
            b.tDeath += dt;
            b.motion.death = b.tDeath * (b.dissolves ? kBlastDeath : 1);
            if (b.exists && !b.lean) lie(b, m);
            if (b.exists && b.tDeath > (b.dissolves ? kDissolved : rules.corpse)) b.exists = false;
            if (int(which) < rules.living && b.tDeath >= rules.respawn && !b.exists && std::fmod(b.tDeath, .1f) < dt) spawn(b, m, player);
            if (!b.alive) {
                b.ant = b.j;
                b.before = b.motion;
                continue;
            }
        }
        const bool looks = (step_ + n++) % 8 == 0;
        b.nearsighted = std::max(0.f, b.nearsighted - dt);
        if (rules.everyone) {
            b.safe = std::max(0.f, b.safe - dt);
            if (!mayFight(b, b.foe, player)) {
                b.foe = Bot::kNobody;
                b.aware = b.knew = b.seesPlayer = false;
                b.guesses = b.tCalled = b.tSees = 0;
            }
            if (looks) chooseFoe(b, m, player);
        } else {
            if (overlooks) wonder(b, m, eye, dt);
            else b.doubts = b.stares = b.trusts = 0;
            if (looks) {
                constexpr float kClears = .3f, kNear = 600;  // FXC_Vampire_4_NearsightAOE_Nearsight and Buff_Vampire_4_NearsightAOE_NearSight_Infinite
                const Vec3 from = b.j.pos + Vec3{0, 0, head(b)};
                if (glared(b, m)) b.nearsighted = kClears;
                b.seesPlayer = !hidden && (b.nearsighted <= 0 || norm(eye - from) < kNear) && (!overlooks || b.doubts > 0) && m.sees(from, eye);
            }
            if (overlooks && b.doubts <= 0) b.seesPlayer = b.aware = false;
        }
        const Player foe = bodyOf(b.foe, player);
        const Vec3 foeEye = foe.pos + Vec3{0, 0, foe.eye};
        b.ant = b.j;
        b.before = b.motion;
        suspect(b, m, foe, dt);
        if (pilot) pilot->prepare(which, b, dt);
        else b.zoomed = isSniper(b.gun) && b.seesPlayer && b.aware;
        const WeaponStats& w = guns_[size_t(b.gun)];
        if (b.loaded != b.gun) {
            b.loaded = b.gun;
            b.magazine = w.magazine;
        }
        if (b.dazed > 0) {
            b.dazed -= dt;
            b.tFlash += dt;
            b.shooting = false;
            b.tSees = 0;
            b.error = rules.error;
            b.yaw += std::sin(time_ * 4 + float(which)) * 1.8f * dt;
            b.motion.pitch += (-.5f - b.motion.pitch) * (1 - std::exp(-dt * 8));
        } else {
            watch(b, foeEye, dt);
            aim(b, m, foe, dt);
        }
        Command c;
        c.yaw = b.yaw;
        if (pilot) c = pilot->drive(which, b, dt);
        else walk(b, m, eye, looks, dt, c);
        if (orders && b.ordered) orders(which, b, c, dt);
        if (uses) {
            const MapUse::Did did = uses->step(which, b.j, b.yaw, c, m, !b.fights(), dt);
            b.busy = did.busy;
            if (did.took) {
                b.ant = b.j;
                b.gaze = b.yaw;
                b.motion.look = b.motion.feet = b.yaw;
                b.before = b.motion;
                crossings.push_back({did.took, b.j.pos, b.yaw});
            }
            breakIn(b, did, dt);
        }
        auto others = bodies(&b);
        if (!rules.playerOut) others.push_back({player.pos, player.height});
        MovementSettings own = mov;
        own.weaponFactor = w.speed * (b.dazed > 0 ? .45f : 1.f) * rules.pace * b.pace;
        if (const auto to = std::exchange(b.pinned, {})) {
            b.j.vel = (*to - b.j.pos) * (1 / dt);
            b.j.pos = *to;
            b.j.onGround = true;
            b.j.height = c.crouch ? mov.crouchedHeight : mov.height;
        } else {
            stepMovement(b.j, c, own, m, dt, &others);
            if (b.j.pos.z < b.ant.pos.z - 200) b.alive = b.exists = false;
        }
        b.feet.pace = pace;
        b.feet.landing = landing;
        if (const Foot foot = b.feet.step(b.ant, b.j, mov, dt); foot != Foot::None) steps.push_back({b.j.pos, foot, b.agent});
        animate(b, dt);
        if (pilot && b.alive && pilot->arrived(which, b)) {
            b.alive = b.exists = false;
            b.tDeath = 0;
        }
    }
    overlooked_ = overlooks;
}

std::vector<Matrix> Bots::bones(const Bot& b, float k) const {
    const bool mine = standing && &b == &*standing;
    if (held && mine) return pose_.place(pose_.ride(held->how, b.body), held->place);
    if (bare && mine) {
        Bot as = b;  // not the one standing: it goes the common way below
        std::vector<Matrix> g = bones(as, k);
        emptyHands(g, b.motion.feet, *bare);
        return g;
    }
    BotMotion m = b.motion;
    m.look = b.before.look + turnTo(b.before.look, m.look) * k;
    m.feet = b.before.feet + turnTo(b.before.feet, m.feet) * k;
    m.pitch = b.before.pitch + (m.pitch - b.before.pitch) * k;
    m.zoom = b.before.zoom + (m.zoom - b.before.zoom) * k;
    m.stride = b.before.stride + (m.stride - b.before.stride) * k;
    // With the game animations the model faces +X, same as zero yaw.
    const float c = std::cos(m.feet), s = std::sin(m.feet);
    const Vec3 pos = b.ant.pos + (b.j.pos - b.ant.pos) * k;
    Vec3 forward{c, s, 0}, side{-s, c, 0}, up{0, 0, 1};
    if (!b.alive && b.lean && *b.lean != 0) {
        const float t = std::clamp(m.death / .5f, 0.f, 1.f), angle = *b.lean * t * t * (3 - 2 * t), ca = std::cos(angle), sa = std::sin(angle);
        const Vec3 u = b.falls;
        for (Vec3* v : {&forward, &side, &up}) {
            const float along = dot(*v, u), high = v->z;
            *v = *v + u * (along * (ca - 1) - high * sa) + Vec3{0, 0, high * (ca - 1) + along * sa};
        }
    }
    return pose_.place(pose_.of(m, b.j.vel, std::clamp((196 - b.j.height) / 40, 0.f, 1.f), b.alive, b.body),
        Matrix{forward.x, forward.y, forward.z, 0, side.x, side.y, side.z, 0, up.x, up.y, up.z, 0, pos.x, pos.y, pos.z, 1});
}

Vec3 Bots::waist(const Bot& b, float k) const { return transformPoint({}, bones(b, k)[waist_]); }

// The clips fall on a flat floor: on stairs and ramps the body turns around its feet until the head is also on the ground.
void Bots::lie(Bot& b, const World& m) const {
    b.lean = 0;
    if (skeleton.names.empty()) return;
    Bot last = b;
    last.ant = last.j;
    last.motion.death = 99;
    last.before = last.motion;
    const Vec3 at = transformPoint({}, bones(last)[head_]), feet = b.j.pos;
    const Vec3 d{at.x - feet.x, at.y - feet.y, 0}, high{0, 0, 150};
    const float away = norm(d);
    if (away < 40 || m.raycast(feet + high, feet + d + high).found) return;
    const Vec3 from = feet + d + high, until = from - Vec3{0, 0, 300};
    const RayHit ground = m.raycast(from, until);
    if (!ground.found) return;
    const float rise = high.z - 300 * ground.t;
    if (std::fabs(rise) > away) return;
    b.falls = d * (1 / away);
    b.lean = std::atan2(rise, away);
}

Hit Bots::aimAt(const Vec3& from, const Vec3& dir, float until, float k, size_t* which) const {
    Hit a;
    a.dist = until;
    for (const Bot& b : list) {
        if (!b.alive) continue;
        const Vec3 v = b.j.pos + Vec3{0, 0, 100} - from;
        const float outside = norm(v - dir * dot(v, dir));
        if (dot(v, dir) < 0 || outside > 180) continue;
        const auto o = bones(b, k);
        for (const Hitbox& c : skeleton.boxes) {
            const float t = capsuleRadius(from, dir, transformPoint(c.a, o[size_t(c.bone)]),
                transformPoint(c.b, o[size_t(c.bone)]), c.radius);
            if (t >= 0 && t < a.dist) {
                a.dist = t;
                a.region = c.region;
                a.bone = c.bone;
                a.found = true;
                if (which) *which = size_t(&b - list.data());
            }
        }
    }
    return a;
}

void Bots::hurt(Bot& target, Hit& a, const Vec3& dir, int by, bool asks) {
    target.dissolves = false;
    if (target.safe > 0) a.damage = 0;
    a.agent = target.agent;
    a.who = int(&target - list.data());
    if (asks && onHurt) {
        const float before = a.damage;
        onHurt(target, a);
        if (!a.found || !target.alive) {
            a = {};
            return;
        }
        if (target.safe > 0) a.damage = 0;
        if (a.damage <= 0 && before > 0) return;
    }
    if (target.tFirst < 0) target.tFirst = time_;
    target.life -= a.damage;
    if (target.life > 0) {
        target.motion.hit = 0;
        target.motion.hitClip = sideClip("HitReact", a.region, dir, target.motion.feet);
        target.tCalled = 1;
        // it turns to who hit it, unless it is already fighting another one
        if (rules.everyone && target.foe != by && !(target.seesPlayer && target.aware)) {
            target.foe = by;
            target.seesPlayer = target.aware = target.knew = false;
            target.tSees = target.guesses = 0;
        }
        return;
    }
    a.killed = true;
    a.lasted = time_ - target.tFirst;
    target.alive = false;
    if (pilot) pilot->slain(size_t(&target - list.data()), by);
    target.tDeath = target.motion.death = 0;
    target.motion.deathClip = sideClip("Death", a.region, dir, target.motion.feet, a.region != Leg && rng_() & 1 ? "_Small" : "");
}

std::vector<Vec3> Bots::blast(const Vec3& center, float radius) {
    std::vector<Vec3> n;
    for (Bot& b : list) {
        const Vec3 d = b.j.pos + Vec3{0, 0, b.j.height / 2} - center;
        if (!b.alive || norm(d) > radius) continue;
        Hit h;
        h.damage = b.life;
        hurt(b, h, d);
        b.dissolves = !b.alive;
        if (b.alive) continue;
        n.push_back(b.j.pos + Vec3{0, 0, b.j.height / 2});
    }
    return n;
}

void Bots::fall(const Player& player, float yaw, float pitch, BotGun gun, int region, const Vec3& dir, int agent, int body) {
    Bot b;
    b.exists = true;
    b.j = b.ant = player;
    b.yaw = yaw;
    b.gun = gun;
    b.agent = agent;
    b.body = body;
    BotMotion& m = b.motion;
    m.look = m.feet = yaw;
    m.pitch = pitch;
    m.gun = gunName(gun);
    m.deathClip = sideClip("Death", region, dir, yaw, region != Leg && rng_() & 1 ? "_Small" : "");
    b.before = m;
    fallen = b;
}

void Bots::emptyHands(std::vector<Matrix>& g, float yaw, float air) const {
    const auto bone = [&](const std::string& name) { return size_t(std::find(skeleton.names.begin(), skeleton.names.end(), name) - skeleton.names.begin()); };
    const auto at = [&](size_t i) { return Vec3{g[i][12], g[i][13], g[i][14]}; };
    const auto unit = [](const Vec3& v) { return v * (1 / std::max(1e-5f, norm(v))); };
    const Vec3 ahead{std::cos(yaw), std::sin(yaw), 0}, right{-std::sin(yaw), std::cos(yaw), 0};
    const size_t feet[2] = {bone("L_Foot"), bone("R_Foot")};
    if (feet[0] >= g.size() || feet[1] >= g.size()) return;
    const float step = std::clamp(dot(at(feet[1]) - at(feet[0]), ahead) / 75, -1.f, 1.f);
    for (int s = 0; s < 2; s++) {
        const std::string side = s ? "R_" : "L_";
        const size_t shoulder = bone(side + "Shoulder"), elbow = bone(side + "Elbow"), hand = bone(side + "Hand");
        if (shoulder >= g.size() || elbow >= g.size() || hand >= g.size()) continue;
        const Vec3 out = right * (s ? 1.f : -1.f);
        const float swing = s ? -step : step;
        const auto point = [&](size_t root, size_t end, const Vec3& way) {
            const Vec3 from = unit(at(end) - at(root)), to = unit(way), a = cross(from, to), around = at(root);
            const Matrix turn = matrix({normal({a.x, a.y, a.z, 1.0001f + dot(from, to)}), {}, {1, 1, 1}});
            std::vector<char> moves(g.size());
            for (size_t i = 0; i < g.size(); i++) {
                const int p = skeleton.parents[i];
                moves[i] = i == root || (p >= 0 && moves[size_t(p)]);
                if (!moves[i]) continue;
                for (size_t c = 12; c < 15; c++) g[i][c] -= c == 12 ? around.x : c == 13 ? around.y : around.z;
                g[i] = g[i] * turn;
                g[i][12] += around.x, g[i][13] += around.y, g[i][14] += around.z;
            }
        };
        const Vec3 down{0, 0, -1};
        point(shoulder, elbow, down + out * (.24f + .6f * air) + ahead * (swing * .55f - .05f));
        point(elbow, hand, down + out * (.06f + .5f * air) + ahead * (.28f + std::max(0.f, swing) * .7f + std::fabs(swing) * .25f));
    }
}

Hit Bots::strike(const Vec3& from, const Vec3& dir, const KnifeSwing& g, const World& m, Vec3& where, float k) {
    Hit a;
    size_t which = 0;
    float best = 1e9f;
    for (const Bot& b : list) {
        if (!b.alive) continue;
        const Vec3 v = b.j.pos + Vec3{0, 0, 100} - from;
        if (norm(v) > g.range + g.radius + 200) continue;
        const auto o = bones(b, k);
        for (const Hitbox& c : skeleton.boxes) {
            const Vec3 p = transformPoint(c.a, o[size_t(c.bone)]), q = transformPoint(c.b, o[size_t(c.bone)]);
            const auto onAxis = [&](const Vec3& x) {
                const Vec3 e = q - p;
                const float n = dot(e, e);
                return p + e * (n > 1e-6f ? std::clamp(dot(x - p, e) / n, 0.f, 1.f) : 0.f);
            };
            float t = norm(onAxis(from) - from) <= g.radius + c.radius ? 0.f
                : capsuleRadius(from, dir, p, q, c.radius + g.radius);
            if (t < 0 || t > g.range) continue;
            const float outside = norm(onAxis(from + dir * t) - from - dir * t);
            if (t == 0 && dot(onAxis(from) - from, dir) < 0) continue;
            const float note = t + outside * .5f;
            if (note >= best)
                continue;  // the nearest and most centered wins
            const Vec3 axis = onAxis(from + dir * t), recovery = from - axis;
            const Vec3 tap = axis + recovery * (std::min(c.radius, norm(recovery)) / std::max(1e-3f, norm(recovery)));
            if (m.raycast(from, tap).found) continue;
            best = note;
            where = tap;
            which = size_t(&b - list.data());
            a.found = true;
            a.bone = c.bone;
            a.dist = norm(tap - from);
        }
    }
    if (!a.found) return a;
    Bot& target = list[which];
    const float n = std::max(1e-3f, std::hypot(dir.x, dir.y)),
        joined = (dir.x * std::cos(target.yaw) + dir.y * std::sin(target.yaw)) / n;
    a.backstab = joined > std::cos(g.angle * .00872664626f);
    a.damage = a.backstab ? g.backstab : g.damage;
    hurt(target, a, dir);
    return a;
}

Hit Bots::shoot(const Vec3& from, const Vec3& dir, float until, const Damage& damage, float k, const BulletPath* walls,
    bool pellet) {
    constexpr float kHeard = 2500;
    if (pilot) pilot->heard(from);
    if (rules.shootBack && rules.hears)
        for (Bot& b : list)
            if (b.alive && norm(b.j.pos - from) < kHeard) b.tCalled = 1;
    size_t which = 0;
    Hit a = aimAt(from, dir, until, k, &which);
    if (!a.found) return a;
    a.damage = damage.at(a.dist, a.region);
    if (walls) a.damage *= walls->left(a.dist);
    constexpr float kFar = 1000;  // from here on a pellet slows less
    const bool slowed = walls && walls->left(a.dist) < 1, little = pellet && a.dist > kFar;
    hurt(list[which], a, dir);
    if (a.found) list[which].j.tag(slowed ? Tag::ThroughWall : little ? Tag::FarPellet : Tag::Bullet);
    return a;
}
