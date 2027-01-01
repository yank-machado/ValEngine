// The horde: enemies who come to the player from every side of a real map, without end. Nobody marks anything: they appear out of sight,
// somewhere on the floor of the map (Ways), and run to wherever the player is by the shortest way. The streak is lost when one gets
// there, or when the player dies.
#pragma once
#include "game/drills/drill.h"
#include "game/maps/ways.h"
#include <memory>
#include <random>

// How they come. Mixed gives each one a way of its own, and some change it halfway.
enum class Approach { Mixed, Straight, Strafing, Jumping, Crouching, StopAndGo, Circling };
inline constexpr int kApproaches = 7;

// From every point of the map, the way to one of them. All of it is walked at once, from there backwards.
class WaysIn {
public:
    static constexpr float kGate = 800;  // cm of walking from the end: which side one comes from is where it is then
    explicit WaysIn(const Ways& ways);
    void find(int to, float most);  // most: cm of walking
    bool reaches(int i) const { return i >= 0 && far_[size_t(i)] < kNone; }
    float away(int i) const { return far_[size_t(i)]; }
    int next(int i) const { return next_[size_t(i)]; }  // -1: it is the end
    int gate(int i) const { return gate_[size_t(i)]; }
    const std::vector<int>& all() const { return all_; }  // every point with a way, nearly by distance
private:
    static constexpr float kNone = 1e9f, kBucket = 40;
    const Ways* ways_;
    std::vector<int> start_, from_;  // of each point, who walks to it
    std::vector<float> far_;
    std::vector<int> next_, gate_, all_;
    std::vector<std::vector<int>> open_;  // by distance
};

class HordeDrill : public Drill {
public:
    static constexpr int kMostAtOnce = 12;
    HordeDrill(const Vec3& start, const World& world, std::shared_ptr<const Ways> ways);
    static DrillPlace place(const Vec3& start, float yaw);
    struct Start {
        Vec3 pos;
        float yaw = 0;
    };
    // The place of the map with the most room and the most sides to come from. It tries many: not for every frame.
    static std::optional<Start> open(const World& world, const Ways& ways);

    // what whoever plays chooses; it may change at any time
    Approach approach = Approach::Mixed;
    int atOnce = 5;
    bool shoots = false;  // they stop on the way to shoot; without it they only run

    int reached() const { return reached_; }
    int bestStreak() const { return best_; }
    int living() const;

    void reset(unsigned seed) override;
    void playerDied() override;
    void playerBack() override { begin(); }
    Command steer(Command c) const override;
    void confine(Player& p) override { player_ = p.pos; }
    int number() const override { return streak_; }
    std::vector<std::pair<const char*, std::string>> columns() const override;
    bool over() const override { return ended_ && sinceEnd_ > kDead; }
    bool holds() const override { return wait_ > 0; }
    std::optional<std::pair<int, int>> score() const override { return std::pair{kills_, reached_}; }
    std::optional<float> clock() const override { return std::nullopt; }
    int remaining() const override { return -1; }
    News news() const override;

    void tick(float dt) override;
    std::optional<Vec3> appear(size_t which, const std::vector<Bot>& list, const Vec3& eye) override;
    void prepare(size_t which, Bot& b, float dt) override;
    Command drive(size_t which, const Bot& b, float dt) override;
    bool arrived(size_t which, const Bot& b) override;
    void died(size_t which) override;
private:
    static constexpr float kDead = 1.9f;  // seconds between the death and the next countdown
    static constexpr int kBodies = 4;  // places for the dead ones still on the ground
    struct Runner {
        bool alive = false, placed = false;
        Approach way = Approach::Straight;
        float side = 0;  // which way it sways: 1, -1 or 0
        bool resting = false, crouched = false;
        float left = 0, changes = 0;  // seconds until the next decision, and until it comes another way
        Vec3 target;
        int at = -1;  // the last point of the ways it was on
        float looks = 0;  // seconds until it looks for the way again
        float nearest = 1e9f, stuck = 0, rest = 0;  // cm of way left at best; seconds without getting closer, and until another jump
        bool fires = false;
        float phase = 0;  // seconds until it stops to shoot, or runs again
        float turn = 0, nod = 0;  // where it looks
    };
    void begin();
    void follow(float dt);
    Approach next();
    void start(Runner& r, Approach way);
    void decide(Runner& r);
    Vec3 ahead(Runner& r, const Vec3& feet) const;
    bool room(const Vec3& feet, const Vec3& way) const;
    float between(float a, float b) { return std::uniform_real_distribution<float>(a, b)(rng_); }
    float anySide() { return rng_() & 1 ? 1.f : -1.f; }
    Runner* runner(size_t which) { return which < runners_.size() && runners_[which].alive ? &runners_[which] : nullptr; }

    const World* world_;
    std::shared_ptr<const Ways> ways_;
    WaysIn in_;
    std::mt19937 rng_{1};
    std::vector<Runner> runners_;  // by place in the list of the bots
    std::vector<Approach> bag_;
    Vec3 home_, player_;
    int goal_ = -1, lastGate_ = -1;  // goal_: the point of the ways where the player is
    float follows_ = 0, gap_ = 0, sinceEnd_ = 0;
    bool ended_ = false;
    int kills_ = 0, reached_ = 0, streak_ = 0, best_ = 0;
};
