#include "game/abilities/reyna.h"
#include <algorithm>
#include <cmath>
#include <utility>

namespace {
    constexpr float kWaits = .22f;  // EquipQueueTime of the abilities
    // Ability_Vampire_4_NearsightAoE, its projectile and GameObject_Vampire_4_NearsightAOE_Source
    constexpr float kTakesOut = .77f, kThrows = .5f, kReach = 1000, kOffWall = 10, kEyeSpeed = 2250, kSlowsIn = .5f, kSlowed = .5f;
    constexpr float kForms = .4f, kEyeLasts = 2, kLeavesHand = .5f;
    // Comp_Vampire_SpawnBloodPool and StateComp_Vampire_GetHealPool
    constexpr float kOrbLasts = 3, kOrbView = .5f, kTellsNone = 1;  // the view is a cosine: 60 degrees
    constexpr float kOrbGlows = 1;  // InitialLifeSpan of FXC_Vampire_E_Escaped_PoolConsume
    // Ability_Vampire_Q_Heal and Comp_Equippable_Vampire_OverhealManager. The game adds the healing up in native code: that the 50 are all
    // it gives, and not only the most of what goes over the life, is our reading; the two are the same for who is not hurt.
    constexpr float kDevours = .5f, kHeals = 50, kHealTime = 3, kOutOfSight = .6f;
    constexpr float kMostExtra = 50, kExtraStays = 10, kExtraFades = 25;
    // Ability_Vampire_E_Escape and ForceModule_Vampire_E_SpeedBuff. The curve of the speed goes from 0 to 1: that it is a share of the whole
    // time, and not seconds, is our reading.
    constexpr float kEscapes = 1.5f, kCanStop = .5f, kComesBack = .6f, kFaster = 2, kQuicker = 2.25f, kFastUntil = .6f, kEscapeMoves = .85f;
    // Ability_Vampire_X_Frenzy and Buff_Vampire_X_Frenzy
    constexpr float kFrenzies = 1, kFrenzyMoves = .8f, kFrenzyHealTime = 2.5f, kFrenzyWaits = .05f;
    constexpr AbilityKit::Stim kFrenzy{1.1f, 1.1f, .9f, .9f};
    constexpr int kPoints = 7;
}

void Reyna::refill() {
    hands_ = Weapon;
    t_ = 0;
    frenzy_ = false;
    fill();
    ultimate = {kPoints, kPoints};
    eyes_.clear();
    orbs_.clear();
    drinks_.clear();
    taken_ = 0;
    sinceHealed_ = 99;
    extra = mends = 0;
    untouchable = unseen = false;
    notice = {};
    asked_ = {};
    recharge = {};
    clouds.clear();
    glares.clear();
    thrown.clear();
    shots.clear();
    events.clear();
    say("reset");
    show();
}

void Reyna::fill() { leers_ = souls_ = 2; }

// The eye that is already out goes on without her.
void Reyna::drop() {
    if (hands_ == Leer) say("leer.away");
    if (untouchable) say("dismiss.end");
    endGlow();
    if (hands_ != Weapon) say("down");
    hands_ = Weapon;
    untouchable = unseen = false;
    asked_ = {};
    for (const Orb& o : orbs_) say("orb.gone", o.id, o.at);
    const auto drinksFrom = [&](bool orb) { return std::any_of(drinks_.begin(), drinks_.end(), [&](const Drink& d) { return (d.orb != 0) == orb; }); };
    if (drinksFrom(true)) say("devour.end");
    if (drinksFrom(false)) say("empress.healed");
    orbs_.clear();
    drinks_.clear();
    extra = mends = 0;
    // the points are only spent when it ends
    if (std::exchange(frenzy_, false)) {
        ultimate.now = 0;
        say("empress.end");
    }
    notice = {};
    show();
}

float Reyna::weaponFactor() const { return hands_ == Dismiss ? kEscapeMoves : hands_ == Empress ? kFrenzyMoves : 1; }

void Reyna::take(Hands what, const char* as, bool loud) {
    if (hands_ == Leer && what != Thrown) say("leer.away");
    hands_ = what;
    t_ = 0;
    events.push_back({as, 0, {}, 1, loud});
}

void Reyna::giveBack() {
    hands_ = Weapon;
    say("down");
}

Reyna::Orb* Reyna::find(int id) {
    for (Orb& o : orbs_)
        if (o.id == id) return &o;
    return nullptr;
}

// The first one in the order they came, and not the one closest to the middle of the screen. There is no limit to how far it is.
Reyna::Orb* Reyna::within(const AbilityInput& in, const World& world) {
    for (Orb& o : orbs_) {
        const Vec3 d = o.at - in.eye;
        const float away = std::sqrt(dot(d, d));
        if (o.used || (away > 1 && dot(d, in.look) / away < kOrbView) || world.raycast(in.eye, o.at).found) continue;
        return &o;
    }
    return nullptr;
}

void Reyna::spend(int id, const char* as) {
    if (const Orb* o = find(id)) say(as, id, o->at);
    std::erase_if(orbs_, [&](const Orb& o) { return o.id == id; });
}

void Reyna::endGlow() {
    if (const int id = std::exchange(taken_, 0)) say("orb.drained", id);
}

void Reyna::endDismiss() {
    say(unseen ? "dismiss.unseen.end" : "dismiss.end");
    untouchable = unseen = false;
    hands_ = Back;
    t_ = 0;
}

void Reyna::answer(const AbilityInput& in, const World& world) {
    if (hands_ == Dismiss) {
        asked_ = {};
        if (in.clicked[AbilityE] && t_ >= kCanStop) endDismiss();
        return;
    }
    for (size_t k = 0; k < kAbilities; k++) asked_[k] = in.clicked[k] ? kWaits : asked_[k] - kStep;
    if (blocksWeapons()) return;
    const auto asks = [&](AbilityKey k) { return asked_[k] > 0; };
    if (asks(AbilityX) && !frenzy_ && ultimate.now >= ultimate.most) {
        asked_ = {};
        frenzy_ = true;
        take(Empress, "empress");
    } else if ((asks(AbilityQ) && !frenzy_) || asks(AbilityE)) {
        // during the Empress the Devour does nothing, because the orbs heal by themselves, and the Dismiss is free
        const bool heals = asks(AbilityQ) && !frenzy_;
        asked_ = {};
        if (!frenzy_ && souls_ <= 0) return;
        Orb* o = within(in, world);
        if (!o) {
            notice = {"NO SOUL ORB AVAILABLE", kTellsNone};
            return;
        }
        if (!frenzy_) souls_--;
        if (heals) {
            o->used = true;
            drinks_.push_back({o->id, kHeals, kHeals / kHealTime});
            say("devour.orb", o->id, o->at);
            take(Devour, "devour", true);
        } else {
            endGlow();
            taken_ = o->id;
            glows_ = kOrbGlows;
            spend(o->id, "orb.taken");
            untouchable = true;
            unseen = frenzy_;
            take(Dismiss, unseen ? "dismiss.unseen" : "dismiss", true);
        }
    } else if (asks(AbilityC) && hands_ != Leer && leers_ > 0) {
        asked_ = {};
        take(Leer, "leer");
    }
}

void Reyna::killed(bool) {
    if (!frenzy_ && ultimate.now < ultimate.most && ++ultimate.now == ultimate.most) say("ultimate.ready");
    show();
}

// Without anything to use it with, there is no orb.
void Reyna::fell(const Vec3& middle) {
    if (!frenzy_ && souls_ <= 0) return;
    orbs_.push_back({++lastId_, middle});
    say("orb", lastId_, middle);
    if (!frenzy_) return;
    drinks_.push_back({0, kHeals, kHeals / kFrenzyHealTime, kFrenzyWaits});
    say("empress.heal");
}

// Being hit ends the Devour, and its orb is lost. What the Empress gives goes on.
void Reyna::hurt() {
    bool ended = false;
    for (const Drink& d : drinks_)
        if (d.orb) {
            spend(d.orb, "orb.gone");
            ended = true;
        }
    std::erase_if(drinks_, [](const Drink& d) { return d.orb != 0; });
    if (ended) say("devour.end");
}

void Reyna::push(Command& c, const Player&, const World&, float) const {
    if (hands_ != Dismiss) return;
    const float slows = std::clamp((t_ / kEscapes - kFastUntil) / (1 - kFastUntil), 0.f, 1.f);
    c.top *= kFaster + (1 - kFaster) * slows;
    c.quick *= kQuicker + (1 - kQuicker) * slows;
}

// It goes through walls, to a place at a fixed distance, and if that one is inside something it stays before it.
void Reyna::throwEye(const AbilityInput& in, const World& world) {
    leers_--;
    eyeLeft_ = kReach;
    constexpr float kBeyond = 4;  // times the reach: where what it may be inside of has ended
    for (const Stretch& s : world.through(in.eye, in.eye + in.look * (kReach * kBeyond)))
        if (s.in * kBeyond < 1 && s.out * kBeyond > 1) eyeLeft_ = std::max(0.f, kReach * kBeyond * s.in - kOffWall);
    thrown.push_back({++lastId_, in.eye, in.eye, in.look * kEyeSpeed});
    thrown.back().joins = kLeavesHand;
    take(Thrown, "leer.throw");
    say("leer.fly", lastId_, in.eye);
}

void Reyna::fly(float dt) {
    for (auto& e : thrown) {
        e.before = e.pos;
        const Vec3 way = e.vel * (1 / std::sqrt(dot(e.vel, e.vel)));
        const float speed = kEyeSpeed * (1 - (1 - kSlowed) * std::min(1.f, e.age / kSlowsIn)), goes = std::min(eyeLeft_, speed * dt);
        e.age += dt;
        e.vel = way * speed;
        e.pos = e.pos + way * goes;
        eyeLeft_ -= goes;
        if (eyeLeft_ > 0) continue;
        eyes_.push_back({e.id, e.pos, 0});
        say("leer.form", e.id, e.pos);
        e.id = 0;
    }
    std::erase_if(thrown, [](const auto& e) { return e.id == 0; });
    glares.clear();
    for (Eye& e : eyes_) {
        e.age += dt;
        if (e.age >= kEyeLasts) say("leer.gone", e.id, e.at);
        else if (e.age >= kForms) glares.push_back(e.at);
    }
    std::erase_if(eyes_, [](const Eye& e) { return e.age >= kEyeLasts; });
}

void Reyna::drink(const AbilityInput& in, const World& world, float dt) {
    bool healed = false, wasDevouring = false, devours = false, healsAlone = false, healedAlone = false;
    for (Drink& d : drinks_) {
        wasDevouring |= d.orb != 0;
        if ((d.wait -= dt) > 0) continue;
        if (const Orb* o = d.orb ? find(d.orb) : nullptr) {
            d.unseen = world.raycast(in.eye, o->at).found ? d.unseen + dt : 0;
            if (d.unseen > kOutOfSight) {
                d.left = 0;
                spend(d.orb, "orb.gone");
                continue;
            }
        }
        // what the life does not need goes over it
        const float gives = std::min(d.left, d.rate * dt), fills = std::clamp(gives, 0.f, std::max(0.f, missing_));
        d.left -= gives;
        missing_ -= fills;
        mends += fills;
        extra = std::min(kMostExtra, extra + gives - fills);
        healed = true;
        if (d.left <= 1e-4f) {
            d.left = 0;
            if (d.orb) spend(d.orb, "orb.spent");
            else healedAlone = true;
        } else devours |= d.orb != 0;
    }
    std::erase_if(drinks_, [](const Drink& d) { return d.left <= 0; });
    for (const Drink& d : drinks_) healsAlone |= d.orb == 0;
    if (wasDevouring && !devours) say("devour.end");
    if (healedAlone && !healsAlone) say("empress.healed");
    sinceHealed_ = healed || frenzy_ ? 0 : sinceHealed_ + dt;
    if (sinceHealed_ > kExtraStays) extra = std::max(0.f, extra - kExtraFades * dt);
    for (Orb& o : orbs_) o.age += o.used ? 0 : dt;
    for (size_t k = orbs_.size(); k-- > 0;)
        if (orbs_[k].age >= kOrbLasts) spend(orbs_[k].id, "orb.gone");
}

void Reyna::step(const AbilityInput& in, const Player&, const World& world, float dt) {
    t_ += dt;
    missing_ = in.missing;
    notice.left = std::max(0.f, notice.left - dt);
    fly(dt);
    drink(in, world, dt);
    if ((glows_ -= dt) <= 0) endGlow();
    switch (hands_) {
        case Leer:
            if (in.leaves) {
                say("leer.away");
                giveBack();
            } else if (in.fire && t_ >= kTakesOut) throwEye(in, world);
            break;
        case Thrown:
            if (t_ >= kThrows) giveBack();
            break;
        case Devour:
            if (t_ >= kDevours) giveBack();
            break;
        case Dismiss:
            if (t_ >= kEscapes) endDismiss();
            break;
        case Back:
            if (t_ >= kComesBack) giveBack();
            break;
        case Empress:
            if (t_ >= kFrenzies) giveBack();
            break;
        default:
            break;
    }
    answer(in, world);
    if (endless) {
        fill();
        if (!frenzy_) ultimate.now = ultimate.most;
    }
    show();
}

void Reyna::show() {
    const bool dismisses = hands_ == Dismiss;
    slots[AbilityC] = {leers_, 2, leers_ > 0 || hands_ == Leer, hands_ == Leer};
    slots[AbilityQ] = {souls_, 2, souls_ > 0 && !frenzy_, hands_ == Devour};
    slots[AbilityE] = {souls_, 2, souls_ > 0 || frenzy_ || dismisses, dismisses};
    slots[AbilityX] = {frenzy_ ? 1 : 0, 1, frenzy_ || ultimate.now >= ultimate.most, frenzy_};
    ultimate.active = frenzy_;
    stim = frenzy_ ? kFrenzy : Stim{};
    timer = dismisses ? Timer{kEscapes - t_, kEscapes, t_ >= kCanStop ? "[ PRESS AGAIN TO CANCEL ]" : ""} : Timer{};
}
