// The Deathmatch of the game: fourteen alone against each other, and the first one to get to the goal wins. Times, places, packs and what
// the announcer tells come from the files of the game; how the bots move between fights is ours. Only rules: no video, sound or window.
#pragma once
#include "game/deathmatch/senses.h"
#include "game/drills/drill.h"
#include "game/drills/instincts.h"
#include "game/drills/walker.h"
#include <algorithm>
#include <array>
#include <random>

// A place of the map where one may come back.
struct FreeStart {
    Vec3 feet;
    std::vector<float> yaws;  // it looks to one of these
    bool initial = false;  // also where the match begins
};

class Deathmatch : public Drill {
public:
    static constexpr int kBots = 13, kFighters = kBots + 1;  // the player is the first fighter, and the bot k is the fighter k + 1
    static constexpr int kGoal = 40, kLeastGoal = 5, kMostGoal = 100;
    static constexpr float kStarts = 5, kRound = 540, kRespawn = 1.5f, kSafe = 5, kShown = 3;  // seconds; the last one, until the next match, is ours
    static constexpr int kAmmo = 30;  // bullets of a kill, in the magazine and in the reserve
    static constexpr float kAmmoAfter = .1f;  // seconds after it

    Deathmatch(std::vector<FreeStart> starts, const World& world, std::shared_ptr<const Ways> ways, int goal);
    static DrillPlace place();

    struct Fighter {
        int kills = 0, deaths = 0;
        int streak = 0;  // kills in a row, each one before the time of the last one ran out
        float window = 0, left = 0;  // seconds: how long there was for the next one, and how long there still is
        float since = 0;  // the time of the match when it made the last one
    };
    const Fighter& fighter(int who) const { return fighters_[size_t(who)]; }
    std::vector<int> standings() const;  // the best first
    int placeOf(int who) const;  // from 1; those with the same kills share it
    bool tied(int who) const;
    int goal() const { return goal_; }
    void setGoal(int kills) { goal_ = std::clamp(kills, 1, kMostGoal); }  // before reset
    bool ended() const { return ended_; }
    void skipCountdown() { wait_ = 0, safe_ = kSafe; }  // after another match, whose end was already a wait
    static float windowAfter(int streak);  // seconds for the next kill
    void setRank(int rank) { rank_ = rank; }  // of the bots: what they buy from then on, and how much they notice
    static int shareOf(BotGun gun, int rank);  // of each thousand that one of that rank buys

    // A pack of life on the ground, for whoever walks over it.
    struct Pack {
        static constexpr float kLasts = 8;
        int id = 0;
        Vec3 at;
        float left = kLasts;
    };
    const std::vector<Pack>& packs() const { return packs_; }
    bool tookPack() { return std::exchange(took_, false); }  // the player, since the last time it was asked

    // What the announcer tells, each thing once in a match. who: a fighter
    struct Call {
        enum Kind { Minute, Ten, Five, One } kind;
        int who = 0;
    };
    std::vector<Call> calls;  // whoever reads them empties it

    struct Stand { Vec3 feet; float yaw = 0; };
    const Stand& stand() const { return stand_; }  // of the player, in this life
    bool mayReturn() const { return down_ && !ended_ && sinceDown_ >= kRespawn; }
    void comeBack();  // the player, to another stand
    void killedBy(int bot) { killer_ = bot; }  // before playerDied: the place in Bots::list
    bool isDown() const { return down_; }
    bool mayBuy() const { return down_ || !fired_; }  // not after the first shot of each life
    bool isSafe() const { return safe_ > 0 || wait_ > 0; }  // the player

    void reset(unsigned seed) override;
    void playerDied() override;
    void playerBack() override {}
    Command steer(Command c) const override;
    void confine(Player& p) override;
    void heard(const Vec3& from) override;
    void noise(const Vec3& at) override;
    int number() const override { return fighters_[0].streak; }
    std::vector<std::pair<const char*, std::string>> columns() const override { return {}; }
    bool over() const override { return ended_ && sinceEnd_ > kShown; }
    bool holds() const override { return wait_ > 0 || ended_; }
    std::optional<std::pair<int, int>> score() const override { return {}; }
    std::optional<float> clock() const override { return std::max(0.f, kRound - time_); }
    int remaining() const override { return -1; }
    News news() const override;

    void tick(float dt) override;
    std::optional<Vec3> appear(size_t which, const std::vector<Bot>& list, const Vec3& eye) override;
    void prepare(size_t which, Bot& b, float dt) override;
    Command drive(size_t which, const Bot& b, float dt) override;
    bool arrived(size_t, const Bot&) override { return false; }
    void died(size_t which) override { slain(which, Bot::kPlayer); }
    void slain(size_t which, int by) override;
private:
    struct Actor {
        bool alive = false, placed = false, refills = false;
        Vec3 feet, fell;  // where it is, and where it died
        bool hasFallen = false;
        float yaw = 0;
        BotGun gun = BotGun::Vandal;
        Instincts instincts;
        std::optional<SpikeRun> run;
        float rests = 0, lost = 9, swings = 0;  // seconds: it stays where it is, without fighting, and until it stops to shoot
        float looks = 0, pitch = 0, life = 0;
        Senses senses;
        bool hunts = false, sneaks = false, quiet = false;  // after somebody it heard, without making noise; and already close to them
        Vec3 huntsAt;
        bool chases = false;  // the one it was fighting went out of sight
        unsigned step = 0;
    };
    Stand choose(int who, const Vec3* fell);
    void countSights();
    void score(int who, int victim);
    void drop(const Vec3& feet);
    bool take(const Vec3& feet);
    void finish();
    bool plan(Actor& a, const Bot& b);
    void sense(size_t which, Bot& b, float dt);
    void makeNoise(int who, const Vec3& feet, float reach);
    BotGun drawGun();
    float between(float a, float b) { return std::uniform_real_distribution<float>(a, b)(rng_); }

    std::vector<FreeStart> starts_;
    const World* world_;
    std::shared_ptr<const Ways> ways_;
    std::mt19937 rng_{1};
    int goal_;
    std::vector<size_t> first_;  // the stand of each fighter when the match begins
    std::vector<int> sights_;  // of each start: how many of the living see it
    size_t counted_ = 0;
    std::array<Fighter, kFighters> fighters_{};
    std::array<Actor, kBots> actors_{};
    std::vector<Pack> packs_;
    int packsMade_ = 0;
    std::array<bool, 4> told_{};
    Stand stand_;
    Vec3 feet_;  // of the player
    Vec3 noiseAt_;
    std::array<Noise, kFighters> noises_{};
    int rank_ = 3;
    float time_ = 0, sinceEnd_ = 0, sinceDown_ = 0, safe_ = 0, sinceNoise_ = 99;
    int killer_ = Bot::kNobody;
    bool ended_ = false, down_ = false, fired_ = false, took_ = false, planned_ = false;
};
