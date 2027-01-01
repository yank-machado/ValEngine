// The abilities of an agent, without video or sound. Each agent has its own rules on top of this; the application only knows the kit:
// it hands in the keys, moves the player with what the kit asks for and plays the events by their names, which are the ones in the
// file of the agent (tools/extractor/Weapons/Weapon.Abilities.cs).
#pragma once
#include "game/player/movement.h"
#include "game/weapons/weapon_stats.h"
#include <algorithm>
#include <array>
#include <memory>
#include <string>
#include <vector>

enum AbilityKey { AbilityC, AbilityQ, AbilityE, AbilityX, kAbilities };

struct AbilitySlot {
    int charges = 0, most = 1;
    bool ready = false;  // can be used now, or is being used
    bool held = false;   // what is in the hands
};

struct AbilityInput {
    std::array<bool, kAbilities> down{}, clicked{};
    bool fire = false, burst = false;  // the two buttons of the mouse
    bool leaves = false;  // a weapon was asked for
    Vec3 eye, look{1, 0, 0};
    Command moves;  // what the feet were asked to do
    float missing = 0;  // health, without the armor, that the player lost
};

// What sight does not go through, and bullets do.
struct SmokeCloud {
    int id = 0;
    Vec3 center;
    float age = 0;
    float radius() const;
    float left() const;  // seconds until it starts to vanish
    bool gone() const;
};

// Something thrown that is still in the air.
struct Thrown {
    int id = 0;
    Vec3 pos, before, vel;
    float age = 0;
    float yawing = 0, pitching = 0;  // how much it has been turning; from 1 on it sounds the same
    float joins = 0;  // seconds in which it is seen going from the left hand to where it is; 0: it is seen where it is
};

// Shots of an ability that hits as a bullet does. More than one: the first in the middle and the others in a ring around it.
struct AbilityShot {
    AbilityKey key = AbilityX;  // whose they are: who dies by them shows its icon
    Damage damage;
    float range = 0;
    int count = 1;
    float spread = 0;  // degrees, from the middle to the ring
    Vec3 from, dir;
    int first = 0;  // which of what is held left first: the hands may already have something else
};

struct AbilityEvent {
    std::string name;
    int id = 0;  // of the thing it is about
    Vec3 at;
    float strength = 1;  // of its sounds
    bool loud = false;  // the bots hear where the player is
};

class AbilityKit {
public:
    virtual ~AbilityKit() = default;
    virtual const char* name() const = 0;  // the one the game shows
    std::string file() const { return std::string(name()) + ".abilities"; }  // of what is seen and heard of it
    std::string killer(AbilityKey key) const { return std::string(name()) + ':' + "CQEX"[key]; }  // its icon where the one of a weapon goes
    virtual void refill() = 0;  // another round: everything is back
    virtual void drop() = 0;    // the player died: what was in the hands is lost
    // Before a step of the movement: what the abilities do to it. It changes nothing, because the camera asks for it between two steps.
    virtual void push(Command& c, const Player& player, const World& world, float dt) const = 0;
    virtual void step(const AbilityInput& in, const Player& player, const World& world, float dt) = 0;  // after it
    virtual void killed(bool byAbility) = 0;
    virtual void fell(const Vec3&) {}  // one of the enemies the player killed, and the middle of its body
    virtual void hurt() {}  // the player was hit
    // What is left of a hit for the life and the armor. That the extra life goes first is a choice of ours.
    float absorb(float damage) {
        hurt();
        const float takes = std::min(extra, damage);
        extra -= takes;
        return damage - takes;
    }
    virtual bool takesHands() const = 0;  // the weapon is away
    virtual bool blocksWeapons() const = 0;  // and cannot be asked for
    virtual float weaponFactor() const { return 1; }  // of the speed, while it takes the hands

    bool endless = false;  // nothing is spent. In a match it always is, and only the round and the kills give it back
    std::array<AbilitySlot, kAbilities> slots;
    struct Points { int now = 0, most = 0; bool active = false; } ultimate;
    struct Kills { int now = 0, needed = 0; AbilityKey key = AbilityE; } recharge;  // of the ability that comes back with kills; needed 0: none
    struct Timer { float left = 0, whole = 0; const char* text = ""; } timer;  // of the bar over the abilities; whole 0: none
    struct Notice { const char* text = ""; float left = 0; } notice;  // why nothing happened, and for how many seconds it still shows
    float mends = 0;  // health given since it was last read; whoever reads it empties it
    float extra = 0;  // life over the most
    bool untouchable = false, unseen = false;  // nothing hurts the player; the bots do not see who plays
    // Times the fire rate and how fast the aim recovers, and times how long taking a weapon out and reloading take.
    struct Stim { float fires = 1, settles = 1, equips = 1, reloads = 1; } stim;
    std::vector<Vec3> glares;  // who looks at one of these sees only what is near
    float turning = 0;  // from 0, looking straight ahead, to 1, turning: the air sounds different
    AbilityKey counts = AbilityX;  // what is in the hands, while there is ammo
    int ammo = -1, magazine = 0;  // of it; -1: nothing that is counted
    std::vector<SmokeCloud> clouds;
    std::vector<Thrown> thrown;
    std::vector<AbilityEvent> events;  // whoever reads them empties the list
    std::vector<AbilityShot> shots;    // the same
};

std::unique_ptr<AbilityKit> kitOf(const std::string& agent);  // by the name of its file; null: none yet
std::vector<std::string> agentsWithKit();

// A piece of a curve of the game: two points with their slopes.
float curvePiece(float t, float t0, float v0, float s0, float t1, float v1, float s1);
