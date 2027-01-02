// What the bots of a drill know together about the player, as a team that talks: who one of them sees, who they hear, and from where
// an ally was killed. From there on the player may be as far as they could walk since then, less every place that a bot looks at
// and finds empty. Nothing here ever says where the player really is.
#pragma once
#include "game/bots/bots.h"
#include "game/drills/drill_plan.h"
#include "game/maps/ways.h"
#include <memory>
#include <vector>

// The ways given, or those of the map around the places of a drill.
std::shared_ptr<const Ways> waysFor(const DrillPlan& plan, const World& world, std::shared_ptr<const Ways> ways);

class Awareness {
public:
    enum Kind { Steps, Shot, Defuse, Seen, Death };
    struct News {
        int number = 0;  // another one: something happened
        Kind kind = Steps;
        Vec3 at;  // the feet of the player when it happened
        Vec3 ally;  // of a death
        float since = 1e9f, reach = 0;  // seconds; cm from which it is heard, for what one hears
    };
    Awareness(const World& world, const Ways& ways) : world_(&world), ways_(&ways) {}
    void clear();
    void step(const Player& p, float dt);  // once per step: running is heard by who is near, walking is not
    void shot(const Vec3& eyes);
    void defuse(const Vec3& spike);
    void noise(const Vec3& at);  // a door that opened or a portal that took somebody
    void death(const Vec3& feet);  // of an ally
    void look(const Bot& b);  // once per step of each bot: who it sees, and what it finds empty
    // Empty when nobody knows anything, or it was too long ago.
    const News* news() const;
    // A point of ways() where the player may be: the one it could be in for longer. before: the last answer, which stays while it holds.
    int expected(int before = -1) const;
    bool maybe(int point) const { return point >= 0 && size_t(point) < in_.size() && in_[size_t(point)]; }
    size_t places() const { return all_.size(); }
    const Ways& ways() const { return *ways_; }
    const World& world() const { return *world_; }
private:
    struct Place {
        int point;
        float from;  // since when, in the time of now_
    };
    void happened(Kind kind, const Vec3& feet, float reach);
    void around(const Vec3& feet, float radius);
    void add(int point, float from);
    void spread();
    const World* world_;
    const Ways* ways_;
    News news_;
    Vec3 player_;  // of this step, only to take from it what is seen or heard
    float now_ = 0, spreads_ = 0, steps_ = 0, shotAt_ = -1e9f, seenAt_ = -1e9f;
    float near_ = 1e9f, nearest_ = 1e9f;  // cm from the player to the closest bot, in this step and in the last one
    bool seen_ = false;  // somebody sees the player
    Vec3 shotFrom_;
    std::vector<Place> all_;
    std::vector<char> in_;
    size_t next_ = 0;
    unsigned turn_ = 0;
};
