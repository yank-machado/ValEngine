#include "game/drills/attack_drill.h"
#include "game/ui/language.h"
#include <algorithm>
#include <cmath>
#include <cstdio>

namespace {
    constexpr float kAir = .675f;  // seconds of a jump
    constexpr float kEyes = 165;  // height of who looks out
    constexpr float kReaction = .66f, kHead = .25f;  // in Gold; the reaction runs from the moment it sees the player, even while it still moves
    constexpr float kLongWait = .9f;  // seconds until it can shoot again from which it goes back behind its cover
    constexpr float kView = .96f;  // half of what a bot sees ahead, in radians, as in Bots::watch

    float braking(float speed) { return speed * speed / (2 * (3000 + 2.4f * speed)); }  // cm until it stops
    float flat(const Vec3& a, const Vec3& b) { return std::hypot(a.x - b.x, a.y - b.y); }
}

Command Opener::move(const DrillSpot& spot, const Bot& b, float dt) {
    Command c;
    c.yaw = b.yaw;
    since += dt;
    if (!spot.opens) state = Hidden;
    if (state == Hidden) c.crouch = spot.crouched;
    if (state == Out) c.crouch = spot.way == OpenWay::Crouch;
    if (state == Hidden || state == Out) return c;
    const Vec3 to = state == Opening ? *spot.opens : spot.pos;
    const float left = flat(to, b.j.pos), speed = horizontalSpeed(b.j), way = std::atan2(to.y - b.j.pos.y, to.x - b.j.pos.x);
    const auto run = [&] {
        c.forward = std::cos(way - b.yaw);
        c.side = std::sin(way - b.yaw);
    };
    const bool jumps = state == Opening && spot.way == OpenWay::Jump;
    // whoever finds something in the way stays where it is
    constexpr float kStuck = 4;
    if (since > kStuck || (!jumps && left <= braking(speed) + 6) || (jumps && jumped && b.j.onGround && since > .1f)) {
        go(state == Opening ? Out : Hidden);
        return c;
    }
    if (jumps) {
        // off the ground so as to land there; from close by, right away
        if (!b.j.onGround) {
            jumped = true;
            if (left > 30) run();
            return c;
        }
        run();
        if (speed > 100 && left - braking(speed) <= speed * kAir) c.jump = true;
        return c;
    }
    c.walk = state == Opening && spot.way == OpenWay::Walk;
    run();
    return c;
}

AttackDrill::AttackDrill(DrillPlan plan, const World& world, std::shared_ptr<const Ways> ways)
    : plan_(std::move(plan)), world_(&world), ways_(waysFor(plan_, world, std::move(ways))), mind_(world, *ways_) {
    for (const DrillSpot& s : plan_.spots) level_.push_back(headLevel(world, s.looksFrom() + Vec3{0, 0, kEyes}, s.yaw));
    if (!plan_.spike) return;
    std::vector<Vec3> places;
    for (const DrillSpot& s : plan_.spots) places.push_back(s.pos);
    routes_.find(world, plan_.spike->pos, places, ways_.get());
}

DrillPlace AttackDrill::place(const DrillPlan& plan) {
    DrillPlace p;
    p.start = plan.start;
    p.yaw = plan.yaw;
    p.heals = false;
    p.bots.living = plan.bots().second;
    p.bots.respawn = 0;  // the drill itself says when
    p.bots.hears = false;  // the drill tells them what they hear
    p.bots.lifelike = true;
    p.bots.reaction = kReaction;
    p.bots.head = kHead;
    return p;
}

void AttackDrill::reset(unsigned seed) {
    rng_.seed(seed);
    wins_ = losses_ = 0;
    best_ = 0;
    begin();
}

void AttackDrill::begin() {
    wait_ = kCountdown;
    end_ = End::None;
    left_ = float(plan_.seconds);
    played_ = sinceEnd_ = 0;
    downAt_ = -1;
    killed_ = gone_ = 0;
    isBest_ = false;
    mind_.clear();
    spike_.reset();
    if (plan_.spike) spike_.emplace(*plan_.spike, true);
    drawn_.clear();
    actors_.clear();
    std::vector<size_t> all(plan_.spots.size());
    for (size_t i = 0; i < all.size(); i++) all[i] = i;
    std::shuffle(all.begin(), all.end(), rng_);
    all = plan_.places(all);
    const auto [least, most] = plan_.bots(all.size());
    spread(all, size_t(std::uniform_int_distribution<int>(least, most)(rng_)));
    std::shuffle(drawn_.begin(), drawn_.end(), rng_);
    for (size_t i : drawn_) {
        Actor a;
        a.spot = i;
        a.as = plan_.spots[i];
        a.instincts.begin(rng_);
        if (a.as.opens) {
            const Vec3 d = *a.as.opens - a.as.pos;
            if (const float far = flat(*a.as.opens, a.as.pos); far > 1) *a.as.opens = *a.as.opens + Vec3{d.x, d.y, 0} * (further(a.as) / far);
            constexpr int kBaits = 22;  // of each 100, show themselves first to draw a shot
            if (a.as.way == OpenWay::Run && int(rng_() % 100) < kBaits) a.shows = between(.04f, .12f);
        }
        a.delay = between(.05f, .7f);
        a.patience = between(2, 9);
        const int gun = plan_.spots[i].gun;
        a.gun = BotGun(gun < 0 ? int(rng_() % unsigned(kBotGuns)) : gun);
        actors_.push_back(a);
    }
}

// Halves the map again and again, giving to each half its share of the bots: no part of it stays empty while another one is full.
void AttackDrill::spread(std::vector<size_t> places, size_t count) {
    count = std::min(count, places.size());
    if (!count) return;
    if (count == places.size()) {
        drawn_.insert(drawn_.end(), places.begin(), places.end());
        return;
    }
    const auto at = [&](size_t i) -> const Vec3& { return plan_.spots[i].looksFrom(); };
    Vec3 low = at(places[0]), high = low;
    for (size_t i : places) {
        low = {std::min(low.x, at(i).x), std::min(low.y, at(i).y), 0};
        high = {std::max(high.x, at(i).x), std::max(high.y, at(i).y), 0};
    }
    const bool alongX = high.x - low.x > high.y - low.y;
    std::sort(places.begin(), places.end(), [&](size_t a, size_t b) { return alongX ? at(a).x < at(b).x : at(a).y < at(b).y; });
    // an odd one falls to either side
    const size_t half = (places.size() + rng_() % 2) / 2, rest = places.size() - half;
    const float share = float(count) * float(half) / float(places.size());
    const size_t first = std::clamp(size_t(share + between(0, 1)), count - std::min(count, rest), std::min(count, half));
    const auto middle = places.begin() + std::ptrdiff_t(half);
    spread({places.begin(), middle}, first);
    spread({middle, places.end()}, count - first);
}

// Nobody comes out twice to the same point: a bit farther, while there is floor and no wall.
float AttackDrill::further(const DrillSpot& s) {
    constexpr float kMost = 70, kBody = 50;
    const float far = flat(*s.opens, s.pos), wanted = between(0, kMost);
    if (s.way == OpenWay::Jump || far < 1) return 0;
    const Vec3 way{(s.opens->x - s.pos.x) / far, (s.opens->y - s.pos.y) / far, 0}, to = *s.opens + way * (wanted + kBody), chest{0, 0, 100}, low{0, 0, 40};
    const bool clear = !world_->raycast(*s.opens + chest, to + chest, true).found && !world_->raycast(*s.opens + low, to + low, true).found
        && world_->raycast(to + low, to - low, true).found;
    return clear ? wanted : 0;
}

void AttackDrill::finish(End end) {
    if (end_ != End::None) return;
    end_ = end;
    sinceEnd_ = 0;
    if (end != End::Cleared && end != End::Exploded) {
        losses_++;
        return;
    }
    wins_++;
    if (end == End::Exploded) return;  // always at the same time
    if (best_ == 0 || played_ < best_) {
        isBest_ = best_ > 0;
        best_ = played_;
    }
}

Command AttackDrill::steer(Command c) const {
    if (!holds()) return c;
    c.forward = c.side = 0;
    c.jump = false;
    return c;
}

std::vector<std::pair<const char*, std::string>> AttackDrill::columns() const {
    char time[16] = "-";
    if (best_ > 0) std::snprintf(time, sizeof time, "%.1fs", best_);
    return {{tr("CLEARED"), std::to_string(wins_)}, {tr("LOST"), std::to_string(losses_)}, {tr("BEST TIME"), time}, {tr("LEFT"), std::to_string(remaining())}};
}

Drill::News AttackDrill::news() const {
    char time[16];
    std::snprintf(time, sizeof time, tr("%.1f SECONDS"), played_);
    const std::string left = std::to_string(remaining()) + (remaining() == 1 ? tr(" ENEMY LEFT") : tr(" ENEMIES LEFT"));
    News n{"", left, false, sinceEnd_, shown() - sinceEnd_};
    switch (end_) {
    case End::Cleared:
        n.text = "CLEARED";
        n.with = isBest_ ? std::string(tr("BEST TIME: ")) + time : time;
        n.good = true;
        break;
    case End::Defused: n.text = "SPIKE DEFUSED"; break;
    case End::Exploded: n.text = "SPIKE DETONATED", n.good = true; break;
    case End::TimeOut: n.text = "TIME OUT"; break;
    case End::Died: n.text = "YOU DIED"; break;
    default: break;
    }
    return n;
}

void AttackDrill::tick(float dt) {
    step_++;
    if (wait_ > 0) {
        wait_ = std::max(0.f, wait_ - dt);
        return;
    }
    if (spike_) spike_->step(dt);
    if (end_ != End::None) {
        sinceEnd_ += dt;
        return;
    }
    if (spike_) {
        played_ += dt;
        if (spike_->state() == Spike::Defused) finish(End::Defused);
        if (spike_->state() == Spike::Exploded) finish(End::Exploded);
        return;
    }
    if (actors_.empty()) return;
    played_ += dt;
    left_ = std::max(0.f, left_ - dt);
    if (plan_.seconds && left_ <= 0) finish(End::TimeOut);
}

bool AttackDrill::somebodyGoes(const Actor& less) const {
    return std::any_of(actors_.begin(), actors_.end(), [&](const Actor& q) {
        return &q != &less && q.came && !q.dead && (q.turn == Actor::Goes || q.turn == Actor::Defuses);
    });
}

// The nearest one that is free, and before any other one of a way nobody watches yet.
bool AttackDrill::takePost(Actor& a, const Bot& b) {
    constexpr float kWatched = 900;  // cm it would rather walk than watch the same way as another one
    const std::vector<SpikeRoutes::Post>& all = routes_.posts();
    std::vector<std::pair<float, size_t>> order;
    for (size_t i = 0; i < all.size(); i++) {
        bool taken = false;
        float cost = flat(all[i].at, b.j.pos);
        for (const Actor& q : actors_) {
            if (&q == &a || q.dead || q.turn != Actor::Holds) continue;
            taken |= q.post == i;
            if (all[q.post].way == all[i].way) cost += kWatched;
        }
        if (!taken) order.emplace_back(cost, i);
    }
    std::sort(order.begin(), order.end());
    for (const auto& [cost, i] : order) {
        const Vec3 d = all[i].look - all[i].at;
        if (!a.run.begin(routes_.to(b.j.pos, all[i].at), std::atan2(d.y, d.x))) continue;
        a.post = i;
        return true;
    }
    return false;
}

bool AttackDrill::isNearest(const Actor& a, size_t which) const {
    for (size_t i = 0; i < actors_.size() && i < away_.size(); i++) {
        const Actor& q = actors_[i];
        if (&q != &a && q.came && !q.dead && q.turn == Actor::Holds && away_[i] < away_[which]) return false;
    }
    return true;
}

// On the way it looks ahead; there, at where the way it watches comes into view.
bool AttackDrill::hold(Actor& a, Bot& b) {
    const Vec3 eyes = b.j.pos + Vec3{0, 0, kEyes}, d = routes_.posts()[a.post].look - eyes;
    const bool there = a.run.there();
    a.instincts.watch(b, mind_, eyes, there ? std::atan2(d.y, d.x) : a.run.faces(b.j.pos), there ? std::atan2(d.z, std::hypot(d.x, d.y)) : 0, true);
    return a.patience > 0 || somebodyGoes(a);
}

// With no spike it comes back to its place; from a place it holds near the spike, there. Otherwise it goes on from wherever it got to.
void AttackDrill::react(Actor& a, const Bot& b, float dt) {
    if (plan_.still && !spike_) return;
    const bool waits = a.turn == Actor::Waits || a.turn == Actor::Cannot, posted = a.turn == Actor::Holds && a.run.there();
    const Opener::State at = a.opener.state;
    const bool leaves = !a.follows && (posted || (waits && at != Opener::Opening && at != Opener::Returning));
    std::optional<Vec3> home;
    if (posted) home = routes_.posts()[a.post].at;
    else if (!spike_ || a.turn == Actor::Cannot) home = at == Opener::Out ? *a.as.opens : a.as.pos;
    const bool wasAway = a.reaction.away();
    a.reaction.step(b, mind_, a.instincts, leaves, home, dt, rng_);
    if (a.reaction.away() && !home && a.reaction.does() == Reaction::Nothing) {
        a.tries = std::max(a.tries, 1);
        a.reaction.clear();
    } else if (wasAway && !a.reaction.away()) a.called = at == Opener::Out;
}

// Only one of them to defuse, and only while there is time for it; those near it come along and hold the ways to the spike, and one of
// these takes its place if it falls. In sight of the player it lets go and fights, unless it is about to finish.
bool AttackDrill::goDefuse(size_t which, Actor& a, Bot& b, bool sees, float dt) {
    constexpr float kFinishes = 1, kGoesOn = .8f, kHurries = 5;  // seconds; kHurries: with no more than this to spare nobody waits
    const Vec3 d = spike_->pos() - b.j.pos;
    const float needs = Spike::kDefuse - (spike_->half() ? Spike::kHalf : 0);
    const bool fights = sees || a.lost < kGoesOn, looks = (step_ + which) % 8 == 0;
    if (a.turn == Actor::Cannot) return a.tries > 0;
    if (a.turn == Actor::Waits && a.follows) {
        a.patience -= fights ? 0 : dt;
        if (fights || a.patience > 0 || !b.j.onGround) return a.tries > 0;
        if (takePost(a, b)) {
            a.turn = Actor::Holds;
            a.patience = between(.6f, 2);  // from when nobody is defusing
        } else {
            a.follows = false;
            a.patience = between(2, 5);
            return a.tries > 0;
        }
    }
    const float far = looks ? routes_.length(b.j.pos) : 0, spare = spike_->left() - needs - far / SpikeRun::kSpeed;
    if (a.turn == Actor::Holds) {
        away_.resize(actors_.size());
        if (looks) away_[which] = far;
        if (!fights && !somebodyGoes(a)) a.patience -= dt;
        if (hold(a, b) || fights || !looks || !b.j.onGround || far < 0 || spare < 0 || !isNearest(a, which)) return true;
        if (!a.run.begin(routes_, b.j.pos)) return true;
        a.turn = Actor::Goes;
        a.regroups = 1e9f;  // the others are already where they hold
    }
    if (a.turn == Actor::Waits) {
        a.patience -= fights ? 0 : dt;
        if (fights || !looks || !b.j.onGround) return a.tries > 0;
        if (far < 0 || spare < 0 || (a.patience > 0 && spare > kHurries)) return a.tries > 0;
        if (somebodyGoes(a)) return a.tries > 0;
        a.turn = a.run.begin(routes_, b.j.pos) ? Actor::Goes : Actor::Cannot;
        if (a.turn == Actor::Cannot) return a.tries > 0;
        constexpr float kTogether = 1200;
        constexpr int kComes = 85;  // of each 100
        for (Actor& q : actors_)
            if (&q != &a && q.came && !q.dead && q.turn == Actor::Waits && flat(plan_.spots[q.spot].pos, plan_.spots[a.spot].pos) < kTogether && int(rng_() % 100) < kComes) {
                q.follows = true;
                q.patience = between(.1f, .7f);
            }
    }
    if (a.turn == Actor::Goes) {
        // it does not kneel before the others are at their posts, for as long as there is time
        constexpr float kStops = 450, kRegroups = 2.5f;
        a.waits = b.j.onGround && a.regroups < kRegroups && flat(d, {}) < kStops && spike_->left() - needs > kHurries && std::any_of(actors_.begin(), actors_.end(),
            [&](const Actor& q) { return &q != &a && q.came && !q.dead && q.follows && (q.turn == Actor::Waits || (q.turn == Actor::Holds && !q.run.there())); });
        const Vec3 eyes = b.j.pos + Vec3{0, 0, kEyes};
        a.instincts.watch(b, mind_, eyes, a.run.faces(b.j.pos), 0, true);
        if (a.waits) {
            a.regroups += dt;
            return true;
        }
        if (spike_->reaches(b.j.pos)) a.turn = Actor::Defuses;
        else if (a.run.stuck()) {
            a.turn = ++a.tries < 3 ? Actor::Waits : Actor::Cannot;
            a.follows = false;
            a.patience = between(.5f, 1.5f);
        }
        return true;
    }
    b.faces = std::atan2(d.y, d.x);
    const bool ending = spike_->holder() == int(which) && Spike::kDefuse - spike_->progress() < kFinishes;
    if (!b.j.onGround || horizontalSpeed(b.j) > 60 || (fights && !ending)) return true;
    constexpr float kLooks = 110, kMiddle = 35;  // cm: its eyes while crouched, and the middle of the spike
    b.nods = std::atan2(d.z + kMiddle - kLooks, std::max(40.f, std::hypot(d.x, d.y)));
    b.defuses = b.holdsFire = true;
    spike_->hold(int(which));
    return true;
}

void AttackDrill::gone() {
    if (++gone_ == int(actors_.size())) finish(End::Cleared);
}

std::optional<Vec3> AttackDrill::appear(size_t which, const std::vector<Bot>&, const Vec3&) {
    if (which >= actors_.size()) return {};
    Actor& a = actors_[which];
    if (a.came) {
        // fell out of the map, without anybody killing it
        if (!a.dead) {
            a.dead = true;
            gone();
        }
        return {};
    }
    a.came = true;
    return plan_.spots[a.spot].pos;
}

void AttackDrill::prepare(size_t which, Bot& b, float dt) {
    if (which >= actors_.size()) return;
    Actor& a = actors_[which];
    const DrillSpot& s = plan_.spots[a.spot];
    b.gun = a.gun;
    const bool plays = !holds() && end_ == End::None, runs = a.reaction.does() == Reaction::Goes || a.reaction.does() == Reaction::Returns;
    a.feet = b.j.pos;
    if (plays) mind_.look(b);
    if (a.turn == Actor::Waits || a.turn == Actor::Cannot)
        a.instincts.watch(b, mind_, (a.reaction.away() || a.tries ? b.j.pos : a.as.looksFrom()) + Vec3{0, 0, kEyes}, runs ? a.reaction.faces(b.j.pos) : s.yaw,
            runs ? 0 : level_[a.spot], plays);
    if (!a.placed) {
        a.placed = true;
        b.yaw = b.gaze = b.motion.look = b.motion.feet = s.yaw;
        b.before = b.motion;
    }
    const bool fights = b.fights();
    b.zoomed = isSniper(b.gun) && fights && horizontalSpeed(b.j) < 60;
    b.dozes = holds();
    b.holdsFire = holds() || end_ != End::None || horizontalSpeed(b.j) > 60 || !b.j.onGround;
    a.lost = fights ? 0 : a.lost + dt;
    if (a.lost > .5f) a.instincts.calm();
    b.defuses = false;
    if (!plays) return;
    react(a, b, dt);
    if (a.reaction.away()) {
        const float ahead = a.reaction.faces(b.j.pos);
        if (a.turn == Actor::Holds) a.instincts.watch(b, mind_, b.j.pos + Vec3{0, 0, kEyes}, ahead, 0, true);
        return;
    }
    Opener& o = a.opener;
    if (spike_ && o.state != Opener::Opening && o.state != Opener::Returning && goDefuse(which, a, b, fights, dt)) return;
    if (!s.opens) return;
    if (o.state == Opener::Hidden && !fights) {
        if ((step_ + which) % 8 == 0 && !a.called) {
            // it comes out for whoever could be seen from there, on the side it watches
            const Vec3 from = *a.as.opens + Vec3{0, 0, kEyes}, d = eye_ - from;
            a.called = std::fabs(std::remainder(std::atan2(d.y, d.x) - s.yaw, 6.2831853f)) < kView && world_->sees(from, eye_);
        }
        const bool ready = !a.covers || b.wait < .2f;
        if (a.called && ready && (a.delay -= dt) <= 0) {
            o.go(Opener::Opening);
            a.covers = false;
            // the ones next to it may come out together
            for (Actor& q : actors_)
                if (&q != &a && !q.called && flat(plan_.spots[q.spot].pos, s.pos) < 600 && rng_() % 100 < 60) {
                    q.called = true;
                    q.delay = between(.03f, .35f);
                }
        }
    } else if (fights && a.shows > 0 && o.state == Opener::Opening) {
        // only a shoulder, and it comes back at once
        if ((a.shows -= dt) <= 0) {
            a.shows = 0;
            o.go(Opener::Returning);
            a.covers = a.called = true;
            a.delay = between(.15f, .55f);
        }
    } else if (fights && o.state == Opener::Out && s.way != OpenWay::Crouch && b.wait > kLongWait) {
        o.go(Opener::Returning);
        a.covers = a.called = true;
        a.delay = between(.05f, .4f);
    } else if (o.state == Opener::Out && a.lost > 3 && o.since > 3) {
        o.go(Opener::Returning);
        a.called = false;
        a.delay = between(.2f, 1.2f);
    } else if (o.state == Opener::Returning && fights && !a.covers) o.go(Opener::Out);
}

Command AttackDrill::drive(size_t which, const Bot& b, float dt) {
    if (which >= actors_.size()) return {};
    Actor& a = actors_[which];
    if (stays(a)) {
        Command c;
        c.yaw = b.yaw;
        c.crouch = a.as.crouched;
        return c;
    }
    if (a.reaction.away() && end_ == End::None) {
        const bool fights = b.fights() && b.j.onGround;
        return fights ? a.instincts.fight(b, *world_, false, dt) : a.reaction.move(b, dt);
    }
    if (a.turn == Actor::Goes || a.turn == Actor::Defuses || a.turn == Actor::Holds || a.tries) {
        Command still;
        still.yaw = b.yaw;
        still.crouch = b.defuses;
        const bool fights = b.fights(), walks = a.turn == Actor::Goes || a.turn == Actor::Holds;
        if (fights && b.j.onGround && a.turn != Actor::Defuses && end_ == End::None) return a.instincts.fight(b, *world_, false, dt);
        return !walks || a.waits || (a.reaction.does() == Reaction::Holds && b.j.onGround) || end_ != End::None || (fights && b.j.onGround) ? still : a.run.move(b, dt);
    }
    const bool stands = a.opener.state == Opener::Out || (a.opener.state == Opener::Hidden && !a.as.opens);
    if (stands && b.fights() && b.j.onGround && end_ == End::None)
        return a.instincts.fight(b, *world_, a.opener.state == Opener::Out ? a.as.way == OpenWay::Crouch : a.as.crouched, dt);
    return a.opener.move(a.as, b, dt);
}

void AttackDrill::died(size_t which) {
    if (which >= actors_.size() || actors_[which].dead) return;
    actors_[which].dead = true;
    killed_++;
    mind_.death(actors_[which].feet);
    // nobody runs to the spike right behind the one who fell on it
    for (Actor& a : actors_)
        if (!a.follows || a.turn == Actor::Holds) a.patience = std::max(a.patience, between(.5f, 2.5f));
    gone();
}

BotRules Rehearsal::rules() const {
    BotRules r;
    r.living = int(spots_.size());
    r.shootBack = false;
    r.knowsPlayer = true;
    r.respawn = r.corpse = 0;
    return r;
}

std::optional<Vec3> Rehearsal::appear(size_t which, const std::vector<Bot>&, const Vec3&) {
    if (which >= spots_.size()) return {};
    return spots_[which].pos;
}

void Rehearsal::prepare(size_t which, Bot& b, float dt) {
    if (which >= openers_.size()) return;
    const DrillSpot& s = spots_[which];
    b.gun = BotGun(s.gun < 0 ? int(which * 7 % size_t(kBotGuns)) : s.gun);
    b.faces = s.yaw;
    b.holdsFire = true;
    b.zoomed = false;
    Opener& o = openers_[which];
    constexpr float kWaits = 1, kShows = 1.4f;
    if (playing && defense_) {
        Going& w = walkers_[which];
        b.faces = w.walker.faces(s, which < watched.size() ? watched[which] : Watched{s.looksFrom() + Vec3{std::cos(s.yaw), std::sin(s.yaw), 0} * 1000.f, 0}, b.j.pos);
        if (!w.walker.there || (w.there += dt) < kShows) return;
        w = {};
    } else if (playing) {
        if (o.state == Opener::Hidden && s.opens && o.since > kWaits) o.go(Opener::Opening);
        if (o.state == Opener::Out && o.since > kShows) o.go(Opener::Returning);
        return;
    }
    if (!playing) walkers_[which] = {};
    o.go(Opener::Hidden);
    if (flat(b.j.pos, s.pos) < 3 && std::fabs(b.j.pos.z - s.pos.z) < 20) return;
    b.j.pos = s.pos + Vec3{0, 0, 2};
    b.j.vel = {};
    b.ant = b.j;
}

Command Rehearsal::drive(size_t which, const Bot& b, float dt) {
    if (which >= openers_.size()) return {};
    if (!defense_) return openers_[which].move(spots_[which], b, dt);
    if (playing) return walkers_[which].walker.move(spots_[which], b, dt);
    Command c;
    c.yaw = b.yaw;
    c.crouch = spots_[which].crouched && spots_[which].path.empty();
    return c;
}
