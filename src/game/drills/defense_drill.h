// The defense drills made in the editor: the player holds a place and enemies keep coming along the paths marked for them, a few at a
// time, always at the same pace. It never ends; when the player dies it starts again from the countdown.
// With a spike planted by them there are rounds: they hold the end of their paths, and it is won only by getting to the spike and
// defusing it. Of those who hear the defuse one comes to the spike, and others to where they see it from.
#pragma once
#include "game/drills/drill.h"
#include "game/drills/drill_plan.h"
#include "game/drills/instincts.h"
#include "game/drills/spike_routes.h"
#include "game/drills/walker.h"
#include <algorithm>
#include <memory>
#include <random>

class DefenseDrill : public Drill {
public:
    // ways: of the whole map, when somebody already walked it
    DefenseDrill(DrillPlan plan, const World& world, std::shared_ptr<const Ways> ways = {});
    static DrillPlace place(const DrillPlan& plan);

    static constexpr float kDead = 1.9f, kShown = 2.4f, kExploded = 6.2f;  // seconds between the end and the next countdown
    enum class End { None, Died, Defused, Exploded };  // only the first two without a spike
    End end() const { return end_; }
    int gotIn() const { return gotIn_; }
    int bestStreak() const { return best_; }
    int living() const;

    void reset(unsigned seed) override;
    void playerDied() override;
    void playerBack() override { begin(); }
    Command steer(Command c) const override;
    void confine(Player& p) override { eye_ = p.pos + Vec3{0, 0, p.eye}, mind_.step(p, kStep); }
    void heard(const Vec3& from) override { mind_.shot(from); }
    void noise(const Vec3& at) override { mind_.noise(at); }
    int number() const override { return streak_; }
    std::vector<std::pair<const char*, std::string>> columns() const override;
    bool over() const override { return ended() && sinceEnd_ > shown(); }
    bool holds() const override { return wait_ > 0; }
    std::optional<std::pair<int, int>> score() const override { return plan_.spike ? std::pair{wins_, losses_} : std::pair{kills_, deaths_}; }
    std::optional<float> clock() const override { return spike_ ? std::optional(spike_->left()) : std::nullopt; }
    int remaining() const override { return plan_.spike && plan_.enemies ? plan_.enemies - gone_ : -1; }
    News news() const override;

    void tick(float dt) override;
    std::optional<Vec3> appear(size_t which, const std::vector<Bot>& list, const Vec3& eye) override;
    void prepare(size_t which, Bot& b, float dt) override;
    Command drive(size_t which, const Bot& b, float dt) override;
    bool arrived(size_t which, const Bot& b) override;
    void died(size_t which) override;
private:
    static constexpr int kBodies = 4;  // places for the dead ones still on the ground
    struct Actor {
        size_t spot = 0;
        Walker walker;
        BotGun gun = BotGun::Vandal;
        bool alive = false, placed = false, fights = false;
        Instincts instincts;
        Reaction reaction;
        Vec3 feet;
        float swings = 0;  // seconds it still goes on after seeing the player, before stopping to shoot
        float lost = 0, unseen = 0;  // seconds without fighting, and at the end without seeing the player
        bool called = false, pushes = false;  // heard the player defusing; pushes: goes all the way to the spike
        size_t post = 0;  // of SpikeRoutes::posts, for the others
        float delay = 0;  // seconds until it goes
        std::optional<SpikeRun> run;
    };
    void begin();
    void finish(End end);
    void gone();  // one enemy less
    bool ended() const { return end_ != End::None; }
    float shown() const { return end_ == End::Died ? kDead : end_ != End::Exploded ? kShown : downAt_ < 0 ? kExploded : std::min(kExploded, downAt_ + kDead); }
    void react(Actor& a, const Bot& b, float dt);
    void hearDefuse();
    void goToSpike(Actor& a, const Bot& b, float dt);
    bool takePost(Actor& a, const Bot& b);
    std::optional<size_t> draw(const std::vector<Bot>& list, const Vec3& eye);
    float between(float a, float b) { return std::uniform_real_distribution<float>(a, b)(rng_); }

    DrillPlan plan_;
    const World* world_;
    std::shared_ptr<const Ways> ways_;
    Awareness mind_;
    std::mt19937 rng_{1};
    std::vector<Watched> watched_;  // of each spot
    SpikeRoutes routes_;
    bool defusing_ = false;  // the player
    std::vector<Actor> actors_;  // by place in the list of the bots
    std::optional<size_t> last_, along_;  // along_: comes right behind the last one
    Vec3 eye_;
    float gap_ = 0, sinceEnd_ = 0;  // gap_: seconds until the next one
    float downAt_ = -1;  // when the explosion took the player, after the end
    End end_ = End::None;
    int came_ = 0, gone_ = 0, wins_ = 0, losses_ = 0;  // came_, gone_: enemies of this round
    int streak_ = 0, best_ = 0, kills_ = 0, deaths_ = 0, gotIn_ = 0;
};
