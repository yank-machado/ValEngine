// What a bot of the deathmatch knows of the others before it sees them: who it hears running or shooting, where they would come out, and
// the corners it checks when it knows nothing. How well, by rank, is ours. It never knows of who walks and does not shoot.
#pragma once
#include "game/bots/bots.h"
#include "game/maps/ways.h"
#include <optional>
#include <random>
#include <span>

// The last noise of each fighter.
struct Noise {
    Vec3 at;  // its feet
    float reach = 0, left = 0;  // cm from which it is heard; seconds
    static constexpr float kSteps = 2500, kShot = 4500;
    static constexpr float kRuns = 400;  // cm per second: walking is slower with any weapon
};

struct SenseSkill {
    float hears, heeds;  // times the reach; share of the noises it takes notice of, except the closest ones
    float reacts, blurs;  // seconds to take notice; cm of error
    float every;  // seconds between the corners it checks as it runs
    float remembers;  // seconds
    float hunts, sneaks;  // share of the noises it goes after; and of those, walking when it gets close
};
SenseSkill senseSkill(int rank);

class Senses {
public:
    static constexpr float kEyes = 165, kNear = 2000;  // cm: closer than this it keeps its aim where they would come out
    void begin(std::mt19937& rng);
    // Once per step. noises: of all the fighters; self: its own place there
    void listen(const Vec3& feet, int self, std::span<const Noise> noises, const SenseSkill& s, float dt, std::mt19937& rng);
    void told(int who, const Vec3& at);  // it was hit from there, or just lost them
    // Where to look. ahead: where it is going, or was told to look; rests: it is not going anywhere
    struct Look { float yaw; std::optional<float> pitch; };
    Look look(const World& world, const Ways& ways, const Vec3& feet, float ahead, bool rests, const SenseSkill& s, float dt, std::mt19937& rng);
    bool takeNews() { return std::exchange(news_, false); }
    bool knows() const { return who_ != Bot::kNobody; }
    const Vec3& at() const { return at_; }
    int who() const { return who_; }  // a fighter
private:
    void check(const World& world, const Vec3& eyes, float ahead, bool rests, std::mt19937& rng);
    int who_ = Bot::kNobody, pending_ = Bot::kNobody;
    Vec3 at_, off_, opens_, openedFrom_, openedFor_;
    float age_ = 0, noticeIn_ = 0;
    bool news_ = false, ignores_ = false, open_ = false;
    float yaw_ = 0, pitch_ = 0, left_ = 0, next_ = 1, side_ = 1;  // of the corner it checks: where, for how long, and until the next one
    unsigned step_ = 0;
};
