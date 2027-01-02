// The drills made in the editor: the player clears a place. Each round draws some of the marked bots; they hold what they look at or
// come out of their cover, and it ends when all of them are dead, the time is over or the player dies. With a spike planted by the player
// they leave their places to take it back: one of them goes to defuse it, and those who came along spread out to hold the ways to it. It
// is also won when it explodes.
#pragma once
#include "game/drills/defense_drill.h"
#include "game/drills/drill.h"
#include "game/drills/drill_plan.h"
#include "game/drills/instincts.h"
#include <algorithm>
#include <memory>
#include <random>

// A bot going from where it hides to where it opens, and back.
struct Opener {
    enum State { Hidden, Opening, Out, Returning } state = Hidden;
    float since = 0;  // seconds in this state
    bool jumped = false;
    void go(State s) { state = s, since = 0, jumped = false; }
    Command move(const DrillSpot& spot, const Bot& b, float dt);
};

class AttackDrill : public Drill {
public:
    // ways: of the whole map, when somebody already walked it
    AttackDrill(DrillPlan plan, const World& world, std::shared_ptr<const Ways> ways = {});
    static DrillPlace place(const DrillPlan& plan);

    static constexpr float kShown = 2.4f, kDead = 1.9f, kExploded = 6.2f;  // seconds between the end of a round and the next one
    enum class End { None, Cleared, TimeOut, Died, Defused, Exploded };
    End end() const { return end_; }
    float played() const { return played_; }
    const std::vector<size_t>& drawn() const { return drawn_; }  // the spots of this round
    const DrillPlan& plan() const { return plan_; }

    void reset(unsigned seed) override;
    void playerDied() override { downAt_ = sinceEnd_, finish(End::Died); }
    void playerBack() override { begin(); }
    Command steer(Command c) const override;
    void confine(Player& p) override { eye_ = p.pos + Vec3{0, 0, p.eye}, mind_.step(p, kStep); }
    void heard(const Vec3& from) override { mind_.shot(from); }
    void noise(const Vec3& at) override { mind_.noise(at); }
    int number() const override { return killed_; }
    std::vector<std::pair<const char*, std::string>> columns() const override;
    bool over() const override { return sinceEnd_ > shown(); }
    bool attacks() const override { return true; }
    bool holds() const override { return wait_ > 0; }
    std::optional<std::pair<int, int>> score() const override { return std::pair{wins_, losses_}; }
    std::optional<float> clock() const override { return spike_ ? spike_->left() : plan_.seconds ? left_ : played_; }
    int remaining() const override { return int(actors_.size()) - gone_; }
    News news() const override;

    void tick(float dt) override;
    std::optional<Vec3> appear(size_t which, const std::vector<Bot>& list, const Vec3& eye) override;
    void prepare(size_t which, Bot& b, float dt) override;
    Command drive(size_t which, const Bot& b, float dt) override;
    bool arrived(size_t, const Bot&) override { return false; }
    void died(size_t which) override;
private:
    struct Actor {
        size_t spot = 0;
        DrillSpot as;  // the spot, coming out a little more or less than marked
        Opener opener;
        Instincts instincts;
        Reaction reaction;
        Vec3 feet;
        float shows = 0;  // seconds in sight before going back; 0: it comes to fight
        bool covers = false;  // went back to reload or after showing itself, and comes again
        float delay = 0;  // seconds between the player being in sight and coming out
        bool called = false;  // somebody next to it came out
        bool came = false, placed = false, dead = false;
        float lost = 0;  // seconds without seeing the player
        BotGun gun = BotGun::Vandal;
        // From its place to the spike, when it is its turn.
        enum Turn { Waits, Goes, Defuses, Holds, Cannot } turn = Waits;
        float patience = 0;  // seconds until it goes
        bool follows = false, waits = false;  // comes along with another one, to hold a post; stops near the spike until the others are at theirs
        float regroups = 0;  // seconds it already waited for them
        size_t post = 0;  // of SpikeRoutes::posts
        int tries = 0;
        SpikeRun run;
    };
    void begin();
    void spread(std::vector<size_t> places, size_t count);  // draws so many of them
    void finish(End end);
    void gone();  // one bot less
    float further(const DrillSpot& s);  // cm past where it was told to come out
    void react(Actor& a, const Bot& b, float dt);
    bool goDefuse(size_t which, Actor& a, Bot& b, bool sees, float dt);  // true: it is out of its place
    bool takePost(Actor& a, const Bot& b);  // false: there is none left for it
    bool stays(const Actor& a) const { return plan_.still && !plan_.spike && !a.as.opens; }  // at its mark, whatever it hears or sees
    bool hold(Actor& a, Bot& b);  // of who has a post; false: it is its turn to defuse
    bool somebodyGoes(const Actor& less) const;
    bool isNearest(const Actor& a, size_t which) const;  // to the spike, of those with a post
    float shown() const { return end_ == End::Died ? kDead : end_ != End::Exploded ? kShown : downAt_ < 0 ? kExploded : std::min(kExploded, downAt_ + kDead); }
    float between(float a, float b) { return std::uniform_real_distribution<float>(a, b)(rng_); }

    DrillPlan plan_;
    const World* world_;
    std::shared_ptr<const Ways> ways_;
    Awareness mind_;
    SpikeRoutes routes_;
    std::mt19937 rng_{1};
    std::vector<size_t> drawn_;
    std::vector<Actor> actors_;
    Vec3 eye_;
    std::vector<float> away_;  // of each bot: cm of walking to the spike, while it holds a post
    std::vector<float> level_;  // of each spot: how far up or down a head would be
    End end_ = End::None;
    float left_ = 0, played_ = 0, sinceEnd_ = 0, downAt_ = -1, best_ = 0;
    int killed_ = 0, gone_ = 0, wins_ = 0, losses_ = 0;
    bool isBest_ = false;
    unsigned step_ = 0;
};

// Every marked bot at once, for the editor: standing where it was put or, playing, opening and going
// back, or walking its path, again and again.
class Rehearsal : public BotPilot {
public:
    explicit Rehearsal(const std::vector<DrillSpot>& spots, bool defense = false) : defense_(defense), spots_(spots) {}
    bool playing = false;
    std::vector<Watched> watched;  // of each spot of a defense; whoever knows the map fills it
    BotRules rules() const;

    void tick(float) override { openers_.resize(spots_.size()), walkers_.resize(spots_.size()); }
    std::optional<Vec3> appear(size_t which, const std::vector<Bot>&, const Vec3&) override;
    void prepare(size_t which, Bot& b, float dt) override;
    Command drive(size_t which, const Bot& b, float dt) override;
    bool arrived(size_t, const Bot&) override { return false; }
    void died(size_t) override {}
private:
    struct Going {
        Walker walker;
        float there = 0;  // seconds at the end
    };
    const bool defense_;
    const std::vector<DrillSpot>& spots_;
    std::vector<Opener> openers_;
    std::vector<Going> walkers_;
};
