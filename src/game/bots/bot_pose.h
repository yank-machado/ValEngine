// How a bot looks at each instant: joins the third person clips of the game the way its animation program does (TP_Core_AnimGraph).
// The legs and the chest are animated apart, shots and hits are added on top, and the aim turns the chest over the legs. All of that
// leaves the hands a little off the weapon, more so in the body with narrower shoulders, so in the end both arms reach for it again.
#pragma once
#include "engine/render/skeleton.h"
#include <array>
#include <map>
#include <string>
#include <vector>

enum Region { Body, Head, Leg };

// capsule attached to a bone
struct Hitbox {
    int bone = 0, region = Body;
    Vec3 a, b;
    float radius = 0;
};

struct BotClip {
    int additive = 0;  // 1: added in model space, 2: in the bone's own space
    float dur = 1;
    std::vector<int> bones;  // the ones it moves
    std::vector<std::vector<Bone>> frames[2];  // of each body
};

// The two hidden bodies of the game, with the same bones: every agent moves one of them.
struct BotSkeleton {
    std::vector<std::string> names;
    std::vector<int> parents;
    std::vector<Bone> base[2];
    std::vector<Hitbox> boxes;
    std::vector<BotClip> clips;
    std::map<std::string, size_t> clipNames;  // place in clips: weapons share many
    std::map<std::string, std::pair<float, float>> reloadLoops;  // part of the reload clip of a weapon that repeats for each bullet
    const BotClip* clip(const std::string& name) const;
    void add(const std::string& name, BotClip c);
};

// What the bot is doing. Angles in radians, times in seconds since it happened.
struct BotMotion {
    float look = 0, pitch = 0, feet = 0;  // where it aims and where the legs point
    float stride = 0, time = 0;  // laps of the walking cycle, and life of the bot
    float turn = 9, turnSide = 0;  // steps in place to follow the look
    float air = 0, landed = 9;
    float shot = 9, hit = 9, reload = 9, death = 0;
    float defuse = 0, letsGo = 0;  // seconds defusing the spike, and since it let go of it
    static constexpr float kLetsGo = .2f;
    const char* gun = "Vandal";  // what the clips of the weapon in hand have before their names
    float zoom = 0;  // the weapon raised to the eye
    const char *hitClip = "", *deathClip = "";
};

class BotPose {
public:
    static constexpr const char* kDefuser = "Defuser";  // held as one more weapon
    void init(const BotSkeleton& s);
    // Bones inside their parents, facing +X. velocity: of the world. crouch: 0 standing, 1 crouched.
    std::vector<Bone> of(const BotMotion& m, const Vec3& velocity, float crouch, bool alive, int body) const;
    // Sitting on a motorcycle: what holds the hands, the feet and the waist, all of them in the same place as the result.
    struct Ride {
        Vec3 seat, grip[2], out[2], peg[2];  // the left one first; out: along each grip, away from the middle
        Vec3 ahead{1, 0, 0}, up{0, 0, 1};
        float bend = .6f;            // of the back, to the front
        float side = 0, look = 0;    // leaning the body to the right and turning the head to the right, in radians
        float nod = 0;               // the head, up
    };
    std::vector<Bone> ride(const Ride& q, int body) const;  // inside their parents
    std::vector<Matrix> place(const std::vector<Bone>& pose, const Matrix& world) const;
private:
    using Pose = std::vector<Bone>;
    void read(const BotClip& c, float t, bool repeats, int body, Pose& r) const;  // only the bones the clip moves
    void join(Pose& r, const BotClip* c, float t, bool repeats, int body, float weight) const;
    void add(Pose& r, const BotClip* c, float t, bool repeats, int body, float weight, bool upperOnly = false) const;
    // How a weapon is held: what changes from one to another is only from the chest up.
    struct Grip {
        const BotClip *hold[2]{}, *aim[2][9]{}, *shot = nullptr;  // the ninth aim clip is of the middle, which few have
    };
    // The legs, and what they add to the chest. The machine guns have their own; the other weapons share one.
    struct Legs {
        const BotClip *move[3][8]{}, *moveAdd[3][8]{}, *aim[2][8]{}, *idle[2]{}, *turn[2][2]{};
    };
    struct Gun {
        std::array<Grip, 2> grips;  // from the hip and raised to the eye
        Legs legs;
        const BotClip* reload = nullptr;
    };
    struct Held { const Grip* grip; float share; };
    void aim(Pose& r, float yaw, float pitch, float crouch, int body, const std::vector<Held>& held, const Legs& own) const;
    // An arm: where its hand has to be and the side its elbow points to are bones that follow the weapon.
    struct Arm { int shoulder = -1, elbow = -1, hand = -1, target = -1, pole = -1; };
    void reach(Pose& r, const Arm& arm) const;
    void twist(Pose& r, int body) const;
    // Bones that help the skin of the arms and thighs: a share of the turn of another bone around its own length.
    struct Twist { int bone, of; float share; };
    std::vector<Twist> twists_;
    std::array<Arm, 2> arms_;
    std::vector<char> grip_, hands_;  // what the weapon has of the hands: kept by the steps and the breathing, and by the hits
    std::map<std::string, Gun> guns_;
    const Gun& gun(const char* name) const;
    const BotSkeleton* s_ = nullptr;
    std::vector<char> upper_;  // bones from the chest up, and the weapon
    const BotClip* defusal_[2][2]{};  // legs and chest: start and what repeats
    const BotClip *breathe_ = nullptr, *jump_ = nullptr, *land_ = nullptr;
};
