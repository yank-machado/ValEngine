#include "game/deathmatch/deathmatch.h"
#include "game/ui/language.h"
#include <algorithm>
#include <cmath>
#include <numeric>

namespace {
    constexpr float kEyes = 165;
    // BP_HealthPack: a sphere this wide, lower than the middle of who died, against the capsule of who walks
    constexpr float kPackHeight = 73, kPackRadius = 50, kBodyRadius = 42, kBodyHeight = 196;

    float flat(const Vec3& a, const Vec3& b) { return std::hypot(a.x - b.x, a.y - b.y); }
    float away(const Vec3& a, const Vec3& b) { const Vec3 d = a - b; return std::sqrt(dot(d, d)); }

    // How much better a place is the farther it is from where one died.
    float weightOf(float distance) {
        constexpr float kNone = 1000, kHalf = 4791.9f, kWhole = 7206;
        if (distance <= kHalf) return .5f * std::clamp((distance - kNone) / (kHalf - kNone), 0.f, 1.f);
        return .5f + .5f * std::min(1.f, (distance - kHalf) / (kWhole - kHalf));
    }

    // What they buy, of each 100, in Iron, in Gold and in Radiant; the ranks between them, in between: ours
    struct Bought { BotGun gun; float iron, gold, radiant; };
    constexpr Bought kBought[]{{BotGun::Vandal, 13, 33, 47}, {BotGun::Phantom, 9, 27, 34}, {BotGun::Operator, 4, 7, 12}, {BotGun::Sheriff, 2, 6, 7},
        {BotGun::Odin, 24, 6, 0}, {BotGun::Ares, 10, 3, 0}, {BotGun::Spectre, 12, 5, 0}, {BotGun::Bulldog, 7, 4, 0}, {BotGun::Judge, 8, 2, 0},
        {BotGun::Bucky, 4, 1, 0}, {BotGun::Stinger, 4, 1, 0}, {BotGun::Guardian, 1, 3, 0}, {BotGun::Marshal, 2, 1, 0}, {BotGun::Outlaw, 0, 1, 0}};
    constexpr int kGoldRank = 3, kRadiantRank = 8;
}

Deathmatch::Deathmatch(std::vector<FreeStart> starts, const World& world, std::shared_ptr<const Ways> ways, int goal)
    : starts_(std::move(starts)), world_(&world), ways_(std::move(ways)), goal_(1) {
    setGoal(goal);
    if (!ways_) {
        auto own = std::make_shared<Ways>();
        std::vector<Vec3> from;
        for (const FreeStart& s : starts_) from.push_back(s.feet);
        own->find(world, from);
        ways_ = own;
    }
    reset(1);
}

DrillPlace Deathmatch::place() {
    DrillPlace p;
    p.bots.living = kBots;
    p.bots.respawn = kRespawn;
    p.bots.corpse = kRespawn - .05f;  // the same one comes back: its body has to be gone
    p.bots.hears = false;  // what they hear is a place to go to
    p.bots.lifelike = true;
    p.bots.everyone = true;
    p.bots.reaction = .66f;
    p.bots.head = .25f;
    p.heals = false;
    return p;
}

void Deathmatch::reset(unsigned seed) {
    rng_.seed(seed);
    fighters_ = {};
    actors_ = {};
    packs_.clear();
    calls.clear();
    told_ = {};
    wait_ = kStarts;
    time_ = sinceEnd_ = sinceDown_ = safe_ = 0;
    sinceNoise_ = 99;
    noises_ = {};
    killer_ = Bot::kNobody;
    ended_ = down_ = fired_ = took_ = planned_ = false;
    sights_.assign(starts_.size(), 0);
    counted_ = 0;
    // the initial ones, shuffled; the others only where there are not enough
    first_.resize(starts_.size());
    std::iota(first_.begin(), first_.end(), size_t(0));
    std::shuffle(first_.begin(), first_.end(), rng_);
    std::stable_partition(first_.begin(), first_.end(), [&](size_t i) { return starts_[i].initial; });
    if (starts_.empty()) return;
    stand_ = choose(0, nullptr);
    feet_ = stand_.feet;
}

// Each living one looks at one of the places per step: all of them at once would be seen in the frame.
void Deathmatch::countSights() {
    if (starts_.empty()) return;
    const size_t i = counted_ = (counted_ + 1) % starts_.size();
    const Vec3 up{0, 0, kEyes}, at = starts_[i].feet + up;
    int n = !down_ && world_->sees(feet_ + up, at);
    for (const Actor& a : actors_) n += a.alive && world_->sees(a.feet + up, at);
    sights_[i] = n;
}

// Where the fewest see it and nobody is close; of those, the far ones from where it died are more likely.
Deathmatch::Stand Deathmatch::choose(int who, const Vec3* fell) {
    constexpr float kClose = 1000;  // cm: ours, in the place of the distance of engagement of each weapon
    std::vector<size_t> open;
    if (!fell) open = {first_[size_t(who) % first_.size()]};
    else {
        std::pair<bool, int> best{true, 99};
        for (size_t i = 0; i < starts_.size(); i++) {
            const Vec3& at = starts_[i].feet;
            bool near = !down_ && who != 0 && away(at, feet_) < kClose;
            for (int k = 0; k < kBots; k++) near |= k + 1 != who && actors_[size_t(k)].alive && away(at, actors_[size_t(k)].feet) < kClose;
            const std::pair<bool, int> now{near, sights_[i]};
            if (now > best) continue;
            if (now < best) open.clear();
            best = now;
            open.push_back(i);
        }
    }
    std::vector<double> weights;
    for (const size_t i : open) weights.push_back(fell ? weightOf(away(starts_[i].feet, *fell)) : 1);
    if (std::accumulate(weights.begin(), weights.end(), 0.) <= 0) weights.assign(open.size(), 1);
    const FreeStart& s = starts_[open[std::discrete_distribution<size_t>(weights.begin(), weights.end())(rng_)]];
    return {s.feet, s.yaws.empty() ? 0 : s.yaws[rng_() % s.yaws.size()]};
}

std::vector<int> Deathmatch::standings() const {
    std::vector<int> r(kFighters);
    std::iota(r.begin(), r.end(), 0);
    std::stable_sort(r.begin(), r.end(), [&](int a, int b) {
        const Fighter &x = fighter(a), &y = fighter(b);
        return x.kills != y.kills ? x.kills > y.kills : x.since < y.since;  // who got there first
    });
    return r;
}

int Deathmatch::placeOf(int who) const {
    return 1 + int(std::count_if(fighters_.begin(), fighters_.end(), [&](const Fighter& f) { return f.kills > fighter(who).kills; }));
}

bool Deathmatch::tied(int who) const {
    return std::count_if(fighters_.begin(), fighters_.end(), [&](const Fighter& f) { return f.kills == fighter(who).kills; }) > 1;
}

// Comp_TimedKillStreak: four seconds, and what MakeTimeToAdd gives for the kills before the last one.
float Deathmatch::windowAfter(int streak) {
    constexpr float kBase = 4;
    constexpr std::array<float, 6> kMore{0, 2, 4, 8, 4, 2};
    return kBase + (streak >= 1 && size_t(streak) <= kMore.size() ? kMore[size_t(streak - 1)] : 0);
}

void Deathmatch::score(int who, int victim) {
    Fighter& lost = fighters_[size_t(victim)];
    lost.deaths++;
    lost.streak = 0;
    lost.left = 0;
    if (who < 0 || who == victim || ended_) return;
    Fighter& f = fighters_[size_t(who)];
    f.kills++;
    f.streak++;
    f.window = f.left = windowAfter(f.streak);
    f.since = time_;
    if (who > 0) actors_[size_t(who - 1)].refills = true;
    constexpr std::pair<int, Call::Kind> kTold[]{{10, Call::Ten}, {5, Call::Five}, {1, Call::One}};
    for (const auto& [left, kind] : kTold)
        if (goal_ - f.kills == left && !std::exchange(told_[size_t(kind)], true)) calls.push_back({kind, who});
    if (f.kills >= goal_) finish();
}

void Deathmatch::finish() {
    if (std::exchange(ended_, true)) return;
    sinceEnd_ = 0;
}

void Deathmatch::drop(const Vec3& feet) { packs_.push_back({++packsMade_, feet + Vec3{0, 0, kPackHeight}}); }

// Who stands there takes the packs within reach.
bool Deathmatch::take(const Vec3& feet) {
    return std::erase_if(packs_, [&](const Pack& p) {
        return flat(p.at, feet) <= kPackRadius + kBodyRadius && p.at.z + kPackRadius >= feet.z && p.at.z - kPackRadius <= feet.z + kBodyHeight;
    }) > 0;
}

void Deathmatch::slain(size_t which, int by) {
    if (which >= actors_.size() || !std::exchange(actors_[which].alive, false)) return;
    Actor& a = actors_[which];
    a.fell = a.feet;
    a.hasFallen = true;
    drop(a.feet);
    score(by + 1, int(which) + 1);
}

void Deathmatch::playerDied() {
    if (std::exchange(down_, true)) return;
    sinceDown_ = 0;
    drop(feet_);
    const int by = std::exchange(killer_, Bot::kNobody);
    score(by >= 0 ? by + 1 : -1, 0);
}

void Deathmatch::comeBack() {
    stand_ = choose(0, &feet_);
    feet_ = stand_.feet;
    down_ = fired_ = took_ = false;
    safe_ = kSafe;
}

Command Deathmatch::steer(Command c) const {
    if (!holds()) return c;
    c.forward = c.side = 0;
    c.jump = false;
    return c;
}

void Deathmatch::confine(Player& p) {
    if (down_) return;
    feet_ = p.pos;
    // BP_DeathmatchGameMode: whoever moves or fires is no longer protected
    if (wait_ <= 0 && horizontalSpeed(p) > 10) safe_ = 0;
    if (p.onGround && horizontalSpeed(p) > Noise::kRuns) makeNoise(0, feet_, Noise::kSteps);
    if (!ended_) took_ |= take(feet_);
}

void Deathmatch::heard(const Vec3&) {
    safe_ = 0;
    fired_ = true;
    makeNoise(0, feet_, Noise::kShot);
}

void Deathmatch::noise(const Vec3& at) { makeNoise(0, at, Noise::kSteps); }

void Deathmatch::makeNoise(int who, const Vec3& feet, float reach) {
    constexpr float kLasts = .3f;  // seconds: a step after the other
    Noise& n = noises_[size_t(who)];
    if (n.left <= 0 || reach >= n.reach) n.reach = reach, n.left = kLasts;
    n.at = feet;
    if (reach < Noise::kShot) return;
    noiseAt_ = feet;
    sinceNoise_ = 0;
}

Drill::News Deathmatch::news() const {
    if (!ended_) return {};
    constexpr const char* kPlaces[]{trLater("1ST PLACE"), trLater("2ND PLACE"), trLater("3RD PLACE"), trLater("4TH PLACE"), trLater("5TH PLACE"),
        trLater("6TH PLACE"), trLater("7TH PLACE"), trLater("8TH PLACE"), trLater("9TH PLACE"), trLater("10TH PLACE"),
        trLater("11TH PLACE"), trLater("12TH PLACE"), trLater("13TH PLACE"), trLater("14TH PLACE")};
    const int place = placeOf(0), kills = fighters_[0].kills;
    return {kPlaces[place - 1], tied(0) ? tr("(TIED)") : std::to_string(kills) + (kills == 1 ? tr(" KILL") : tr(" KILLS")), place == 1, sinceEnd_, kShown - sinceEnd_};
}

void Deathmatch::tick(float dt) {
    planned_ = false;
    countSights();
    if (wait_ > 0) {
        wait_ = std::max(0.f, wait_ - dt);
        return;
    }
    if (ended_) {
        sinceEnd_ += dt;
        return;
    }
    constexpr float kMinute = 60;
    time_ += dt;
    if (kRound - time_ <= kMinute && !std::exchange(told_[Call::Minute], true)) calls.push_back({Call::Minute, standings().front()});
    if (time_ >= kRound) return finish();
    safe_ = std::max(0.f, safe_ - dt);
    sinceDown_ += dt;
    sinceNoise_ += dt;
    for (Fighter& f : fighters_)
        if (f.streak > 0 && (f.left -= dt) <= 0) f.streak = 0, f.left = 0;
    for (Noise& n : noises_) n.left -= dt;
    for (Pack& p : packs_) p.left -= dt;
    std::erase_if(packs_, [](const Pack& p) { return p.left <= 0; });
}

BotGun Deathmatch::drawGun() {
    int luck = int(rng_() % 1000);
    for (const Bought& b : kBought)
        if ((luck -= shareOf(b.gun, rank_)) < 0) return b.gun;
    return BotGun::Vandal;
}

int Deathmatch::shareOf(BotGun gun, int rank) {
    for (const Bought& b : kBought) {
        if (b.gun != gun) continue;
        const bool low = rank < kGoldRank;
        const float t = low ? float(rank) / kGoldRank : float(rank - kGoldRank) / (kRadiantRank - kGoldRank), from = low ? b.iron : b.gold;
        return int(std::lround(10 * (from + ((low ? b.gold : b.radiant) - from) * t)));
    }
    return 0;
}

std::optional<Vec3> Deathmatch::appear(size_t which, const std::vector<Bot>&, const Vec3&) {
    if (which >= actors_.size() || starts_.empty() || ended_) return {};
    Actor& before = actors_[which];
    before.alive = false;  // one that fell out of the map has no points, and neither has anybody else
    const Stand s = choose(int(which) + 1, before.hasFallen ? &before.fell : nullptr);
    constexpr int kChanges = 25;  // of each 100: buys another weapon
    Actor a;
    a.gun = before.hasFallen && int(rng_() % 100) >= kChanges ? before.gun : drawGun();
    a.fell = a.feet = s.feet;
    a.hasFallen = true;
    a.yaw = s.yaw;
    a.alive = true;
    a.instincts.begin(rng_);
    a.senses.begin(rng_);
    actors_[which] = a;
    return s.feet;
}

// Where it goes next: after who got away, to a pack when it is hurt, to the shots, or to anywhere.
bool Deathmatch::plan(Actor& a, const Bot& b) {
    constexpr float kFollows = 2500, kPacks = 1400, kHunts = 4000, kFar = 7000, kLeast = 1200;  // cm
    constexpr float kHurt = 110, kOld = 4;  // life, and seconds
    if (planned_ || ways_->empty()) return false;
    planned_ = true;  // one way is found in each step
    const auto goes = [&](const Vec3& to, float most) {
        const Vec3 d = to - b.j.pos;
        SpikeRun run;
        if (!run.begin(ways_->walk(*world_, b.j.pos, to, most), std::atan2(d.y, d.x))) return false;
        a.run = run;
        return true;
    };
    if (std::exchange(a.chases, false) && goes(b.guess, kFollows)) return true;
    if (b.life < kHurt)
        for (const Pack& p : packs_)
            if (p.left > 2 && away(p.at, b.j.pos) < kPacks && goes(p.at - Vec3{0, 0, kPackHeight}, kPacks * 1.5f)) return true;
    if (std::exchange(a.hunts, false) && a.senses.knows() && goes(a.senses.at(), kHunts)) {
        a.hunts = true;
        a.huntsAt = a.senses.at();
        return true;
    }
    // somewhere else; the better ones, more to where the shots are
    const bool follows = sinceNoise_ < kOld && between(0, 1) < senseSkill(rank_).hunts;
    const Vec3* best = nullptr;
    for (int tries = 0, found = 0; tries < 12 && found < (follows ? 4 : 1); tries++) {
        const Vec3& to = starts_[rng_() % starts_.size()].feet;
        const float d = away(to, b.j.pos);
        if (d < kLeast || d > kFar * .7f) continue;
        found++;
        if (!best || away(to, noiseAt_) < away(*best, noiseAt_)) best = &to;
    }
    return best && goes(*best, kFar);
}

// What it does about who it hears: goes after them, waits for them, or just goes on with its eyes on where they would come out.
void Deathmatch::sense(size_t which, Bot& b, float dt) {
    constexpr float kHunted = 3000, kChanged = 600, kQuiet = 1300;  // cm
    constexpr int kWaits = 30;  // of each 100
    Actor& a = actors_[which];
    const SenseSkill skill = senseSkill(rank_);
    a.senses.listen(a.feet, int(which) + 1, noises_, skill, dt, rng_);
    const float far = a.senses.knows() ? away(a.senses.at(), a.feet) : 1e9f;
    if (a.senses.takeNews()) {
        a.hunts = a.sneaks = false;
        if (far < kHunted && between(0, 1) < skill.hunts) {
            a.hunts = true;
            a.sneaks = between(0, 1) < skill.sneaks;
            a.run.reset();
            a.rests = 0;
        } else if (far < Senses::kNear && int(rng_() % 100) < kWaits) {
            a.run.reset();
            a.rests = between(.8f, 2.2f);
        }
    }
    if (!a.senses.knows()) a.hunts = a.sneaks = false;
    else if (a.hunts && a.run && away(a.senses.at(), a.huntsAt) > kChanged) a.run.reset();
    a.quiet = a.sneaks && far < kQuiet;
    const bool rests = !a.run || a.run->there();
    if (!rests) a.looks = a.run->faces(b.j.pos);
    const Senses::Look look = a.senses.look(*world_, *ways_, a.feet, a.looks, rests, skill, dt, rng_);
    b.faces = look.yaw;
    if (look.pitch) a.pitch = *look.pitch;
    b.nods = a.pitch;
}

void Deathmatch::prepare(size_t which, Bot& b, float dt) {
    if (which >= actors_.size() || !actors_[which].alive) return;
    Actor& a = actors_[which];
    a.feet = b.j.pos;
    b.gun = a.gun;
    if (!std::exchange(a.placed, true)) {
        b.safe = kSafe;
        b.yaw = b.gaze = b.motion.look = b.motion.feet = a.looks = a.yaw;
        b.before = b.motion;
    }
    if (horizontalSpeed(b.j) > 10 || b.tFlash < .1f) b.safe = 0;
    if (b.tFlash < dt * 1.5f) makeNoise(int(which) + 1, a.feet, Noise::kShot);
    else if (b.j.onGround && horizontalSpeed(b.j) > Noise::kRuns) makeNoise(int(which) + 1, a.feet, Noise::kSteps);
    if (!ended_ && take(a.feet)) {
        b.life = 150;
        a.refills = true;
    }
    if (std::exchange(a.refills, false) && b.wait < .5f) b.loaded.reset();  // a full magazine
    const bool sees = b.fights();
    if (b.life < std::exchange(a.life, b.life) && !sees && b.foe != Bot::kNobody && !holds())
        a.senses.told(b.foe + 1, b.foe < 0 ? feet_ : actors_[size_t(b.foe)].feet);
    if (sees) {
        if (a.lost > .5f) a.swings = rng_() % 100 < 35 ? between(.25f, .5f) : between(0, .2f);
        a.lost = 0;
        a.swings -= dt;
        a.run.reset();
    } else {
        constexpr float kGivesUp = .6f;
        if (a.lost < kGivesUp && a.lost + dt >= kGivesUp) {
            a.instincts.calm();
            a.chases = b.foe != Bot::kNobody && rng_() % 100 < 60;
            a.rests = a.chases ? 0 : between(0, .8f);
        }
        a.lost += dt;
    }
    if (a.step++ % 32 == which % 32) a.pitch = headLevel(*world_, b.j.pos + Vec3{0, 0, kEyes}, b.yaw);
    b.faces = a.looks;
    b.nods = a.pitch;
    if (!sees && !holds()) sense(which, b, dt);
    b.zoomed = isSniper(b.gun) && sees && horizontalSpeed(b.j) < 60;
    b.dozes = holds();
    b.holdsFire = holds() || horizontalSpeed(b.j) > 60 || !b.j.onGround;
}

Command Deathmatch::drive(size_t which, const Bot& b, float dt) {
    Command still;
    still.yaw = b.yaw;
    if (which >= actors_.size() || !actors_[which].alive || holds()) return still;
    Actor& a = actors_[which];
    constexpr float kStays = .6f;  // seconds after losing sight of someone
    if (b.fights() && b.j.onGround && a.swings > 0) {
        // not yet stopped: it goes on the way it was going
        const float speed = horizontalSpeed(b.j);
        if (speed < 60) return still;
        Command c = still;
        c.forward = (b.j.vel.x * std::cos(b.yaw) + b.j.vel.y * std::sin(b.yaw)) / speed;
        c.side = (b.j.vel.y * std::cos(b.yaw) - b.j.vel.x * std::sin(b.yaw)) / speed;
        return c;
    }
    if (b.fights() && b.j.onGround) return a.instincts.fight(b, *world_, false, dt);
    if (a.lost < kStays && b.j.onGround) return still;
    if (a.run && (a.run->there() || a.run->stuck())) {
        a.run.reset();
        a.rests = rng_() % 100 < 55 ? 0 : between(.4f, 2.2f);
    }
    if (!a.run) {
        if ((a.rests -= dt) > 0 || !b.j.onGround || !plan(a, b)) return still;
    }
    Command c = a.run->move(b, dt);
    c.walk |= a.quiet;
    return c;
}
