#include "game/abilities/jett.h"
#include <algorithm>
#include <cmath>
#include <utility>

namespace {
    constexpr float kRad = .0174532925f;

    constexpr float kWaits = .22f;  // EquipQueueTime of the abilities
    // Ability_Wushu_4_Smoke and its projectile
    constexpr float kThrown = 2900, kThrowUp = 8 * kRad, kThrowOver = 8, kThrowFalls = 2500 * .45f, kThrowLasts = 2, kBends = 400 * kRad;
    constexpr float kOffWall = 65, kSmokeCommit = .15f, kSmokeEnds = .25f, kTellsEnd = .75f;
    // Ability_Wushu_Q
    constexpr float kRise = .35f, kRiseFrom = .1f, kRiseEnds = .25f, kRiseMost = 2000, kRiseSide = 1000;
    // Ability_Wushu_E
    constexpr float kPriming = 1, kPrimed = 7.5f, kBonus = .2f, kWarns = 3, kDash = .45f, kDashEnds = .15f, kDashSpeed = 4500;
    constexpr float kDashMoves = .85f, kDashPull = 100000, kDashBrakes = 27000, kDashSideways = 50000, kDashWall = .6427876f;
    constexpr int kKillsForDash = 2;
    // Ability_Wushu_Passive
    constexpr float kGlideSpeed = 520, kGlideFall = 210, kGlidePull = 30, kGlideMost = 550, kGlideGravity = .06f, kGlideTop = .8f;
    constexpr float kGlideFloor = 35;
    // What is heard of it (FXC_Wushu_Glide, FXC_Wushu_GlideLand): one that comes soon after another is quieter, and turning changes it
    constexpr float kGlideQuiet = .1f, kGlideRests = 1, kLandQuiet = .35f, kLandRests = .75f, kLandLate = .6f, kTurns = 10 * kRad, kTurnEases = .25f;
    constexpr float kFrame = .035f;  // seconds: the view only turns once per frame, and a step without it is not looking straight
    // FXC_Wushu_4_SmokeProjectile: the turns of the smoke add up, and what they were fades
    constexpr float kBankEvery = .05f, kBankStays = .8f, kBankMost = 45 * kRad;
    // Ability_Wushu_X_Dagger_Production
    constexpr float kFirstDraw = 1.02f, kShown = .55f, kDraw = .5f, kFastDraw = .15f, kThrowEvery = .167f, kBurstCommit = .45f, kBurstSpread = 3;
    constexpr float kDaggerRange = 10000;
    constexpr int kPoints = 8;

    // The same at any distance.
    Damage daggerDamage() {
        Damage d;
        d.distance = {1, 0, 50, 0, 0};
        d.regions = {1, 3, .85f};
        return d;
    }

    float toward(float from, float to, float most) { return std::clamp(to - from, -most, most); }

    // The requested way, no longer than 1.
    Vec3 wanted(const Command& c) {
        const float s = std::sin(c.yaw), k = std::cos(c.yaw);
        const Vec3 d{k * c.forward - s * c.side, s * c.forward + k * c.side, 0};
        const float n = std::hypot(d.x, d.y);
        return n > 1 ? d * (1 / n) : d;
    }
}

void Jett::refill() {
    hands_ = back_ = Weapon;
    t_ = 0;
    rise_ = dashed_ = 9999;
    fill();
    smoke_ = 0;
    letGo_ = -1;
    wind_ = Still;
    tWind_ = 0;
    daggers_ = 0;
    drawn_ = shown_ = gliding_ = false;
    tGlide_ = tGlided_ = 9999;
    turning = 0;
    asked_ = {};
    clouds.clear();
    thrown.clear();
    shots.clear();
    events.clear();
    say("reset");
    show();
}

void Jett::fill() {
    smokes_ = 2;
    updrafts_ = dashes_ = 1;
    ultimate = {kPoints, kPoints};
    recharge = {0, kKillsForDash, AbilityE};
}

void Jett::drop() {
    if (hands_ != Weapon) say("down");
    hands_ = back_ = Weapon;
    if (wind_ != Still) say("dash.over");
    wind_ = Still;
    rise_ = dashed_ = 9999;
    asked_ = {};
    if (std::exchange(gliding_, false)) say("glide.end");
    smoke_ = 0;
    daggers_ = 0;
    drawn_ = false;
    show();
}

void Jett::take(Hands what) {
    if (hands_ == Knives || hands_ == Weapon) back_ = hands_;
    hands_ = what;
    t_ = 0;
}

// The knives, when they were out and some are left, or else the weapon.
void Jett::giveBack() {
    if (back_ == Knives && daggers_ <= 0) {
        back_ = Weapon;
        drawn_ = false;
    }
    hands_ = back_;
    t_ = 0;
    returned_ = true;
}

void Jett::drawKnives(float ready, const char* as) {
    wait_ = 0;
    draw_ = shown_ ? ready : kFirstDraw;
    say(shown_ ? as : "knives.first");
}

// The keys. The updraft and the dash take the hands from anything, even from each other (OverrideHolstering); the others, when they
// come too soon, wait a little for them.
void Jett::answer(const AbilityInput& in, const Player& p) {
    for (size_t k = 0; k < kAbilities; k++) asked_[k] = in.clicked[k] ? kWaits : asked_[k] - kStep;
    const auto asks = [&](AbilityKey k) { return asked_[k] > 0; };
    const auto done = [&] { asked_ = {}; };
    // getting the dash ready takes nothing to the hands
    if (in.clicked[AbilityE] && wind_ == Still && dashes_ > 0) {
        dashes_--;
        wind_ = Priming;
        tWind_ = 0;
        recharge.now = 0;
        say("dash.prime");
    }
    if (wind_ == Still || wind_ == Priming) asked_[AbilityE] = 0;
    if (asks(AbilityE) && canDash()) {
        done();
        beginDash(in, p);
    }
    if (asks(AbilityQ) && updrafts_ > 0) {
        done();
        updrafts_--;
        // the smoke stops bending; the dash goes on to its end, brakes included, because in the game its state
        // does nothing when another ability takes the hands
        smoke_ = 0;
        jumpZ_ = p.onGround ? 0 : std::max(0.f, p.pos.z + p.height / 2 - p.output);
        take(Updraft);
        rise_ = 0;
        shout("updraft");
        return;
    }
    if (blocksWeapons()) return;
    if (asks(AbilityC) && smokes_ > 0) {
        done();
        take(Smoke);
        throwSmoke(in);
    } else if (asks(AbilityX) && hands_ != Knives && (drawn_ || ultimate.now >= ultimate.most)) {
        done();
        take(Knives);
        back_ = Knives;
        if (!std::exchange(drawn_, true)) {
            ultimate.now = 0;
            daggers_ = kDaggers;
            shown_ = false;
        }
        drawKnives(kDraw, "knives.again");
    }
}

void Jett::killed(bool byAbility) {
    if (!byAbility && ultimate.now < ultimate.most && ++ultimate.now == ultimate.most) say("ultimate.ready");
    if (dashes_ == 0 && wind_ == Still && ++recharge.now >= recharge.needed) {
        recharge.now = 0;
        dashes_ = 1;
        say("dash.recharged");
    }
    // only the ones thrown one by one come back
    if (byAbility && !lastBurst_ && drawn_) daggers_ = kDaggers;
    show();
}

bool Jett::falls(const Command& c, const Player& p) const { return c.jumpHeld && !p.onGround && p.vel.z <= 0; }

void Jett::push(Command& c, const Player& p, const World& world, float dt) const {
    const float slow = tagged(p);
    const Vec3 way = wanted(c);
    if (falls(c, p)) {
        c.gravity *= kGlideGravity;
        c.top *= kGlideTop;
    }
    if (falls(c, p) && !world.raycast(p.pos + Vec3{0, 0, 1}, p.pos - Vec3{0, 0, kGlideFloor}, true).found) {
        const Vec3 to = Vec3{way.x * kGlideSpeed * (1 - slow), way.y * kGlideSpeed * (1 - slow), std::max(p.vel.z, -kGlideFall)} - p.vel;
        Vec3 f = to * kGlidePull;
        if (const float n = std::sqrt(dot(f, f)); n > kGlideMost) f = f * (kGlideMost / n);
        c.force = c.force + f;
    }
    if (rise_ >= kRiseFrom && rise_ < kRise) {
        const float u = std::min(1.f, (rise_ + dt) / kRise);
        const float strength = 1150 - 450 * std::clamp(jumpZ_ / 200, 0.f, 1.f);
        const float rises = strength * (1 - .5f * slow)
            * (u < .35f ? curvePiece(u, 0, 0, .5681018f, .35f, .1f, .6187686f) : curvePiece(u, .35f, .1f, .6187608f, 1, 1, 0));
        c.force.z += std::clamp(rises - p.vel.z, 0.f, kRiseMost) / dt;
        c.force = c.force + way * (kRiseSide * (1 - slow));
    }
    if (dashed_ < kDash) {
        const float u = dashed_ / kDash, now = p.vel.x * dash_.x + p.vel.y * dash_.y;
        const bool ends = u >= kDashMoves;
        const float speed = kDashSpeed * (u < .7f ? .6f : curvePiece(u, .7f, .6f, 0, 1.3f, .7f, 0));
        const float along = toward(now, ends ? 0 : speed, (ends ? kDashBrakes : kDashPull) * dt);
        const Vec3 side = Vec3{p.vel.x, p.vel.y, 0} - dash_ * now;
        c.force = c.force + dash_ * (along / dt);
        if (const float n = std::hypot(side.x, side.y); ends && n > 0) c.force = c.force - side * (std::min(1.f, kDashSideways * dt / n) / dt);
    }
}

void Jett::throwSmoke(const AbilityInput& in) {
    smokes_--;
    smoke_ = ++lastId_;
    letGo_ = -1;
    const float flat = std::hypot(in.look.x, in.look.y), rise = std::min(std::atan2(in.look.z, flat) + kThrowUp, 89 * kRad);
    const Vec3 way = flat > 1e-4f ? Vec3{in.look.x / flat, in.look.y / flat, 0} : Vec3{1, 0, 0};
    const Vec3 from = in.eye + Vec3{0, 0, kThrowOver};
    thrown.push_back({smoke_, from, from, (way * std::cos(rise) + Vec3{0, 0, std::sin(rise)}) * kThrown, 0});
    say("smoke.throw", smoke_, from);
    say("smoke.fly", smoke_, from);
}

void Jett::glide(bool glides, const AbilityInput& in, const Player& p, float dt) {
    tGlide_ += dt;
    tGlided_ += dt;
    const float turned = std::fabs(std::remainder(in.moves.yaw - std::exchange(yaw_, in.moves.yaw), 6.2831853f));
    tStraight_ = turned >= kTurns * dt ? 0 : tStraight_ + dt;
    turning += ((tStraight_ < kFrame ? 1.f : 0.f) - turning) * std::min(1.f, dt / kTurnEases);
    if (glides && !gliding_) {
        say("glide.jump", 0, {}, kGlideQuiet + (1 - kGlideQuiet) * std::min(1.f, tGlide_ / kGlideRests));
        say("glide.start");
        tGlide_ = turning = 0;
    } else if (!glides && gliding_) {
        say("glide.end");
        tGlided_ = 0;
    }
    gliding_ = glides;
    if (p.onGround && tGlided_ <= kLandLate) {
        say("glide.land", 0, {}, kLandQuiet + (1 - kLandQuiet) * std::min(1.f, tGlide_ / kLandRests));
        tGlided_ = 9999;
    }
}

void Jett::fly(const AbilityInput& in, const World& world, float dt) {
    for (Thrown& s : thrown) {
        s.before = s.pos;
        s.age += dt;
        const auto yaws = [&] { return std::atan2(s.vel.y, s.vel.x); };
        const auto rises = [&] { return std::atan2(s.vel.z, std::hypot(s.vel.x, s.vel.y)); };
        const float yaw = yaws(), rise = rises();
        if (s.id == smoke_ && letGo_ < 0 && (in.down[AbilityC] || t_ < kSmokeCommit)) {
            // turns to where one looks, and keeps its speed
            const float speed = std::sqrt(dot(s.vel, s.vel)), flat = std::hypot(s.vel.x, s.vel.y);
            const float now = std::atan2(s.vel.y, s.vel.x), most = kBends * dt * flat / speed;
            const float g = now + toward(0, std::remainder(std::atan2(in.look.y, in.look.x) - now, 6.2831853f), most);
            const float up = in.look.z * speed, across = std::sqrt(std::max(0.f, speed * speed - up * up));
            s.vel = {std::cos(g) * across, std::sin(g) * across, up};
        } else s.vel.z -= kThrowFalls * dt;
        const auto bank = [&](float& b, float turn) {
            b = b * std::pow(kBankStays, dt / kBankEvery) + turn / kBankEvery / kBankMost;
        };
        bank(s.yawing, std::remainder(yaws() - yaw, 6.2831853f));
        bank(s.pitching, rises() - rise);
        const Vec3 to = s.pos + s.vel * dt;
        const RayHit c = world.raycast(s.pos, to);
        s.pos = c.found ? s.pos + (to - s.pos) * c.t : to;
        if (!c.found && s.age < kThrowLasts) continue;
        if (c.found) {
            // off the wall, and never through the one across from it
            const Vec3 n = dot(c.n, s.vel) > 0 ? c.n * -1.f : c.n, near = s.pos + n;
            const RayHit other = world.raycast(near, near + n * kOffWall);
            s.pos = near + n * (kOffWall * (other.found ? other.t * .9f : 1.f));
        }
        clouds.push_back({s.id, s.pos, 0});
        say("smoke.open", s.id, s.pos);
        if (s.id == smoke_) smoke_ = 0;
        s.id = 0;
    }
    std::erase_if(thrown, [](const Thrown& s) { return s.id == 0; });
    for (SmokeCloud& c : clouds) {
        const float before = c.left();
        c.age += dt;
        if (before > kTellsEnd && c.left() <= kTellsEnd) say("smoke.ends", c.id, c.center);
        if (before > 0 && c.left() <= 0) say("smoke.closes", c.id, c.center);
    }
    std::erase_if(clouds, [](const SmokeCloud& c) { return c.gone(); });
}

void Jett::beginDash(const AbilityInput& in, const Player&) {
    wind_ = Still;
    take(Dash);
    dashed_ = 0;
    smoke_ = 0;
    const Command& c = in.moves;
    dash_ = wanted(c);
    if (const float n = std::hypot(dash_.x, dash_.y); n > .01f) dash_ = dash_ * (1 / n);
    else dash_ = {std::cos(c.yaw), std::sin(c.yaw), 0};
    const float ahead = dash_.x * std::cos(c.yaw) + dash_.y * std::sin(c.yaw), left = dash_.x * -std::sin(c.yaw) + dash_.y * std::cos(c.yaw);
    // diagonals go with the side they are closest to; halfway, forward and back win
    shout(std::fabs(ahead) >= std::fabs(left) - .001f ? ahead > 0 ? "dash.forward" : "dash.reverse" : left > 0 ? "dash.left" : "dash.right");
}

void Jett::knives(const AbilityInput& in, float dt) {
    if (draw_ > 0) {
        draw_ -= dt;
        shown_ = shown_ || draw_ <= kFirstDraw - kShown;
        return;
    }
    wait_ = std::max(0.f, wait_ - dt);
    if (wait_ > 0) return;
    if (daggers_ <= 0) {
        drawn_ = false;
        hands_ = back_ = Weapon;
        say("down");
        return;
    }
    if (in.burst) {
        shots.push_back({AbilityX, daggerDamage(), kDaggerRange, daggers_, kBurstSpread, in.eye, in.look, kDaggers - daggers_});
        say("knives.burst" + std::to_string(daggers_), daggers_);
        daggers_ = 0;
        wait_ = kBurstCommit;
        lastBurst_ = true;
    } else if (in.fire) {
        shots.push_back({AbilityX, daggerDamage(), kDaggerRange, 1, 0, in.eye, in.look, kDaggers - daggers_});
        say("knives.throw" + std::to_string(kDaggers - daggers_ + 1), kDaggers - daggers_ + 1);
        daggers_--;
        wait_ = kThrowEvery;
        lastBurst_ = false;
    }
}

void Jett::step(const AbilityInput& in, const Player& p, const World& world, float dt) {
    t_ += dt;
    rise_ += dt;
    if (dashed_ < kDash) {
        dashed_ += dt;
        const float n = std::sqrt(dot(p.wall, p.wall));
        const bool stopped = n > 0 && -dot(p.wall, dash_) / n > kDashWall;
        if (stopped || dashed_ >= kDash) {
            dashed_ = 9999;
            if (hands_ == Dash) t_ = kDash;
            say("dash.arrive");
        }
    }
    tWind_ += dt;
    fly(in, world, dt);

    glide(falls(in.moves, p), in, p, dt);

    switch (hands_) {
        case Smoke:
            if (letGo_ < 0 && t_ >= kSmokeCommit && (!in.down[AbilityC] || !smoke_)) {
                letGo_ = 0;
                smoke_ = 0;
                say("smoke.letgo");
            } else if (letGo_ >= 0 && (letGo_ += dt) >= kSmokeEnds) giveBack();
            break;
        case Updraft:
            if (t_ >= kRise + kRiseEnds) giveBack();
            break;
        case Dash:
            if (t_ >= kDash + kDashEnds) giveBack();
            break;
        case Knives:
            if (in.leaves) {
                hands_ = back_ = Weapon;
                if (daggers_ <= 0) drawn_ = false;  // spent: the next one starts from the beginning
                say("down");
            } else knives(in, dt);
            break;
        default:
            break;
    }

    if (wind_ == Priming && tWind_ >= kPriming) {
        wind_ = Primed;
        tWind_ -= kPriming;
        warned_ = false;
        say("dash.ready");
    } else if (wind_ == Primed) {
        if (!warned_ && tWind_ >= kPrimed - kWarns) {
            warned_ = true;
            say("dash.warning");
        }
        if (tWind_ >= kPrimed) {
            wind_ = Bonus;
            tWind_ = 0;
            say("dash.bonus");
        }
    } else if (wind_ == Bonus && tWind_ >= kBonus) {
        wind_ = Still;
        say("dash.over");
    }

    answer(in, p);
    if (std::exchange(returned_, false) && !blocksWeapons()) {
        if (hands_ == Knives) drawKnives(kFastDraw, "knives.back");
        else say("down");
    }
    if (endless) fill();
    show();
}

void Jett::show() {
    slots[AbilityC] = {smokes_, 2, smokes_ > 0 || hands_ == Smoke, hands_ == Smoke};
    slots[AbilityQ] = {updrafts_, 1, updrafts_ > 0 || hands_ == Updraft, hands_ == Updraft};
    slots[AbilityE] = {dashes_, 1, dashes_ > 0 || wind_ != Still || hands_ == Dash, hands_ == Dash || wind_ != Still};
    slots[AbilityX] = {drawn_ ? 1 : 0, 1, drawn_ || ultimate.now >= ultimate.most, hands_ == Knives};
    timer = wind_ == Primed ? Timer{kPrimed - tWind_, kPrimed, "[ PRESS AGAIN TO DASH ]"} : Timer{};
    ultimate.active = drawn_;
    ammo = hands_ == Knives ? daggers_ : -1;
    magazine = kDaggers;
}
