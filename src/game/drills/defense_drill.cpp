#include "game/drills/defense_drill.h"
#include "game/ui/language.h"
#include <algorithm>
#include <cmath>

namespace {
    constexpr float kEyes = 165;
    constexpr float kGoesOn = .8f;  // seconds without seeing the player until it walks again
    constexpr float kReaction = .66f, kHead = .25f;  // in Gold; the reaction runs from the moment it sees the player, even while it still moves
    constexpr float kLeaves = 6;  // seconds at the end of the path with nobody in sight: it got in

    float flat(const Vec3& a, const Vec3& b) { return std::hypot(a.x - b.x, a.y - b.y); }
    float away(const Vec3& v) { return std::sqrt(dot(v, v)); }
}

DefenseDrill::DefenseDrill(DrillPlan plan, const World& world, std::shared_ptr<const Ways> ways)
    : plan_(std::move(plan)), world_(&world), ways_(waysFor(plan_, world, std::move(ways))), mind_(world, *ways_) {
    std::vector<Vec3> ends;
    for (const DrillSpot& s : plan_.spots) {
        watched_.push_back(watched(s, plan_.start, world));
        ends.push_back(s.looksFrom());
    }
    if (plan_.spike) routes_.find(world, plan_.spike->pos, ends, ways_.get());
}

DrillPlace DefenseDrill::place(const DrillPlan& plan) {
    DrillPlace p;
    p.start = plan.start;
    p.yaw = plan.yaw;
    p.bots.living = plan.atOnce + kBodies;
    p.bots.respawn = 0;  // the drill itself says when
    p.bots.hears = false;  // the drill tells them what they hear
    p.bots.lifelike = true;
    p.bots.reaction = kReaction;
    p.bots.head = kHead;
    return p;
}

int DefenseDrill::living() const {
    return int(std::count_if(actors_.begin(), actors_.end(), [](const Actor& a) { return a.alive; }));
}

void DefenseDrill::reset(unsigned seed) {
    rng_.seed(seed);
    kills_ = deaths_ = gotIn_ = best_ = wins_ = losses_ = 0;
    last_.reset();
    begin();
}

void DefenseDrill::begin() {
    wait_ = kCountdown;
    actors_.clear();
    mind_.clear();
    along_.reset();
    gap_ = sinceEnd_ = 0;
    downAt_ = -1;
    end_ = End::None;
    came_ = gone_ = 0;
    spike_.reset();
    if (plan_.spike) spike_.emplace(*plan_.spike, false);
    defusing_ = false;
    streak_ = 0;
}

void DefenseDrill::playerDied() {
    deaths_++;
    downAt_ = sinceEnd_;
    finish(End::Died);
}

void DefenseDrill::finish(End end) {
    if (ended()) return;
    end_ = end;
    sinceEnd_ = 0;
    (end == End::Defused ? wins_ : losses_)++;
}

void DefenseDrill::gone() {
    gone_++;
}

Command DefenseDrill::steer(Command c) const {
    if (!holds()) return c;
    c.forward = c.side = 0;
    c.jump = false;
    return c;
}

std::vector<std::pair<const char*, std::string>> DefenseDrill::columns() const {
    if (plan_.spike) return {{tr("WON"), std::to_string(wins_)}, {tr("LOST"), std::to_string(losses_)}, {tr("KILLS IN A ROW"), std::to_string(best_)}};
    return {{tr("STREAK"), std::to_string(streak_)}, {tr("BEST"), std::to_string(best_)}, {tr("GOT IN"), std::to_string(gotIn_)}};
}

Drill::News DefenseDrill::news() const {
    if (!ended()) return {};
    News n{"YOU DIED", std::to_string(streak_) + (streak_ == 1 ? tr(" KILL") : tr(" KILLS")), false, sinceEnd_, shown() - sinceEnd_};
    if (end_ == End::Exploded) n.text = "SPIKE DETONATED";
    if (end_ == End::Defused) n.text = "SPIKE DEFUSED", n.good = true;
    return n;
}

void DefenseDrill::tick(float dt) {
    if (wait_ > 0) {
        wait_ = std::max(0.f, wait_ - dt);
        return;
    }
    if (spike_) spike_->step(dt);
    if (ended()) {
        sinceEnd_ += dt;
        return;
    }
    gap_ -= dt;
    if (!spike_) return;
    hearDefuse();
    if (spike_->state() == Spike::Defused) finish(End::Defused);
    if (spike_->state() == Spike::Exploded) finish(End::Exploded);
}

// Never where another one stands, nor the same place twice in a row; out of the sight of the player whenever there is a way.
std::optional<size_t> DefenseDrill::draw(const std::vector<Bot>& list, const Vec3& eye) {
    constexpr float kRoom = 90;
    std::vector<size_t> hidden, seen;
    for (size_t i = 0; i < plan_.spots.size(); i++) {
        const Vec3& at = plan_.spots[i].pos;
        if (std::any_of(list.begin(), list.end(), [&](const Bot& b) { return b.alive && away(b.j.pos - at) < kRoom; })) continue;
        (world_->sees(at + Vec3{0, 0, kEyes}, eye) ? seen : hidden).push_back(i);
    }
    std::vector<size_t>& from = hidden.empty() ? seen : hidden;
    if (along_ && std::find(from.begin(), from.end(), *along_) != from.end()) return *along_;
    if (from.size() > 1 && last_) std::erase(from, *last_);
    if (from.empty()) return {};
    return from[rng_() % from.size()];
}

std::optional<Vec3> DefenseDrill::appear(size_t which, const std::vector<Bot>& list, const Vec3& eye) {
    if (which >= actors_.size()) actors_.resize(which + 1);
    if (std::exchange(actors_[which].alive, false)) gone();  // one that fell out of the map
    if (holds() || ended() || gap_ > 0 || living() >= plan_.atOnce) return {};
    if (spike_ && plan_.enemies && came_ >= plan_.enemies) return {};
    const auto spot = draw(list, eye);
    if (!spot) return {};
    const DrillSpot& s = plan_.spots[*spot];
    Actor a;
    a.spot = *spot;
    a.alive = true;
    a.instincts.begin(rng_);
    // some stop as soon as they see the player, others swing wide
    a.swings = rng_() % 100 < 35 ? between(.3f, .55f) : between(0, .22f);
    came_++;
    a.gun = BotGun(s.gun < 0 ? int(rng_() % unsigned(kBotGuns)) : s.gun);
    actors_[which] = a;
    const bool followed = std::exchange(along_, std::nullopt).has_value();
    last_ = spot;
    gap_ = plan_.gap * between(.6f, 1.4f);
    // one that starts next to it may come along
    if (plan_.atOnce > 1 && !followed && rng_() % 100 < 50) {
        std::vector<size_t> near;
        for (size_t i = 0; i < plan_.spots.size(); i++)
            if (i != *spot && away(plan_.spots[i].pos - s.pos) < 600) near.push_back(i);
        if (!near.empty()) {
            along_ = near[rng_() % near.size()];
            gap_ = std::min(gap_, between(.2f, .5f));
        }
    }
    return s.pos;
}

void DefenseDrill::prepare(size_t which, Bot& b, float dt) {
    if (which >= actors_.size() || !actors_[which].alive) return;
    Actor& a = actors_[which];
    const DrillSpot& s = plan_.spots[a.spot];
    b.gun = a.gun;
    const Watched& w = watched_[a.spot];
    if (spike_ && !ended()) goToSpike(a, b, dt);
    float yaw = a.walker.faces(s, w, b.j.pos), pitch = a.walker.nods(s, w, b.j.pos);
    if (a.reaction.does() == Reaction::Goes || a.reaction.does() == Reaction::Returns) yaw = a.reaction.faces(b.j.pos), pitch = 0;
    else if (a.run) {
        // ahead, and once it stops, at who is on the spike
        const bool stops = a.pushes ? !defusing_ : a.run->there();
        const Vec3 d = spike_->pos() + Vec3{0, 0, 110} - b.j.pos - Vec3{0, 0, kEyes};
        yaw = stops ? std::atan2(d.y, d.x) : a.run->faces(b.j.pos);
        pitch = stops ? std::atan2(d.z, std::max(100.f, std::hypot(d.x, d.y))) : 0;
    }
    a.feet = b.j.pos;
    if (!ended()) mind_.look(b);
    a.instincts.watch(b, mind_, b.j.pos + Vec3{0, 0, kEyes}, yaw, pitch, !ended());
    if (!a.placed) {
        a.placed = true;
        b.yaw = b.gaze = b.motion.look = b.motion.feet = *b.faces;
        b.before = b.motion;
    }
    const bool sees = b.fights();
    a.lost = sees ? 0 : a.lost + dt;
    if (sees) a.swings -= dt;
    if (a.lost > .5f) a.instincts.calm();
    if (!ended()) react(a, b, dt);
    // it stops to shoot, and walks on once the player is out of sight
    a.fights = sees || (a.fights && a.lost < kGoesOn);
    b.zoomed = isSniper(b.gun) && sees && horizontalSpeed(b.j) < 60;
    b.dozes = ended();
    b.holdsFire = ended() || horizontalSpeed(b.j) > 60 || !b.j.onGround;
    a.unseen = a.walker.there && !b.seesPlayer && a.reaction.does() == Reaction::Nothing ? a.unseen + dt : 0;
}

// Called to the spike, or jumping, it does not leave; and it comes back to where its path ends, since it was going there.
void DefenseDrill::react(Actor& a, const Bot& b, float dt) {
    const DrillSpot& s = plan_.spots[a.spot];
    const bool wasAway = a.reaction.away(), free = !a.called && !a.run;
    a.reaction.step(b, mind_, a.instincts, free, s.path.empty() ? s.pos : s.path.back(), dt, rng_);
    if (wasAway && !a.reaction.away()) a.walker.there = true;
}

// The player started: one of them comes for sure, the one that was already coming if there is one, and others get closer to see the spike.
void DefenseDrill::hearDefuse() {
    const bool before = std::exchange(defusing_, spike_->holder() == Spike::kPlayer);
    if (!defusing_) return;
    mind_.defuse(spike_->pos());
    if (before) return;
    constexpr int kCovers = 75;  // of each 100
    std::vector<Actor*> free;
    for (Actor& a : actors_)
        if (a.alive && !a.fights && (a.walker.there || a.reaction.away())) free.push_back(&a);
    std::shuffle(free.begin(), free.end(), rng_);
    std::stable_sort(free.begin(), free.end(), [](const Actor* a, const Actor* b) { return a->pushes > b->pushes; });
    for (size_t i = 0; i < free.size(); i++) {
        Actor& a = *free[i];
        if (i && (a.run || int(rng_() % 100) >= kCovers)) continue;  // who already has a place stays there
        a.pushes = !i;
        a.called = true;
        a.delay = between(.3f, 1.2f);
    }
}

// The nearest place with the spike in sight that nobody has.
bool DefenseDrill::takePost(Actor& a, const Bot& b) {
    const std::vector<SpikeRoutes::Post>& all = routes_.posts();
    std::vector<std::pair<float, size_t>> order;
    for (size_t i = 0; i < all.size(); i++)
        if (std::none_of(actors_.begin(), actors_.end(), [&](const Actor& q) { return &q != &a && q.alive && q.run && !q.pushes && q.post == i; }))
            order.emplace_back(flat(all[i].at, b.j.pos), i);
    std::sort(order.begin(), order.end());
    for (const auto& [cost, i] : order) {
        const Vec3 d = spike_->pos() - all[i].at;
        SpikeRun run;
        if (!run.begin(routes_.to(b.j.pos, all[i].at), std::atan2(d.y, d.x))) continue;
        a.run = run;
        a.post = i;
        return true;
    }
    return false;
}

// Who goes to the spike does it only while the player is defusing; when they stop, it holds wherever it got to.
void DefenseDrill::goToSpike(Actor& a, const Bot& b, float dt) {
    if (!a.called || a.fights || (a.delay -= dt) > 0) return;
    a.called = false;
    if (!defusing_) return;
    if (a.reaction.away()) a.walker.there = true;
    a.reaction.clear();
    if (!a.pushes) {
        takePost(a, b);
        return;
    }
    if (SpikeRun run; run.begin(routes_, b.j.pos)) a.run = run;
}

Command DefenseDrill::drive(size_t which, const Bot& b, float dt) {
    Command still;
    still.yaw = b.yaw;
    if (which >= actors_.size() || !actors_[which].alive) return still;
    Actor& a = actors_[which];
    const DrillSpot& s = plan_.spots[a.spot];
    // in the air it goes on: nobody stops halfway through a jump
    if (ended()) return still;
    const bool sees = b.fights();
    if (sees && b.j.onGround && (a.run || a.reaction.away() || a.walker.there || a.swings <= 0)) return a.instincts.fight(b, *world_, a.walker.there && s.crouched && !a.run && !a.reaction.away(), dt);
    if (a.reaction.does() != Reaction::Nothing && (b.j.onGround || a.reaction.away())) return sees && b.j.onGround ? still : a.reaction.move(b, dt);
    if (a.run) return (a.fights || (a.pushes && !defusing_)) && b.j.onGround ? still : a.run->move(b, dt);
    if (a.fights && a.swings <= 0 && b.j.onGround && !a.walker.there) return still;
    return a.walker.move(s, b, dt);
}

bool DefenseDrill::arrived(size_t which, const Bot&) {
    if (which >= actors_.size() || !actors_[which].alive || actors_[which].unseen < kLeaves || ended() || spike_) return false;
    actors_[which].alive = false;
    gotIn_++;
    return true;
}

void DefenseDrill::died(size_t which) {
    if (which >= actors_.size() || !std::exchange(actors_[which].alive, false)) return;
    mind_.death(actors_[which].feet);
    kills_++;
    best_ = std::max(best_, ++streak_);
    gone();
}
