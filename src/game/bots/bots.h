// Bots: where they spawn, how they move, where each bullet hits and how much life it takes. Independent of window and video.
#pragma once
#include "game/bots/bot_pose.h"
#include "game/maps/map_use.h"
#include "game/player/footsteps.h"
#include "game/weapons/penetration.h"
#include "game/weapons/weapon_stats.h"
#include <functional>
#include <map>
#include <optional>
#include <random>
#include <utility>
#include <vector>

// Mixed rolls one of the others on each spawn, in the proportion given in bots.cpp.
enum BotsMode { Blended, StandStill, MoveAfterShooting, BackAndForth, Peeking };

// What a bot holds, in the order of catalog().
enum class BotGun { Classic, Shorty, Frenzy, Ghost, Bandit, Sheriff, Stinger, Spectre, Bucky, Judge, Bulldog, Guardian, Phantom, Vandal, Warden,
    Marshal, Outlaw, Operator, Ares, Odin };
inline constexpr int kBotGuns = 20;
const char* gunName(BotGun g);
bool isSniper(BotGun g);

// seconds, degrees on the first aim, fractions
struct BotRules {
    int living = 5;
    BotsMode mode = Blended;
    bool armor = true;
    float distMin = 600, distMax = 3500, respawn = 1;
    bool shootBack = true;
    float reaction = .585f, error = 6.5f, head = .22f, control = .61f;
    float settle = .3f, finalError = .5f;  // seconds to close the aim in, and the degrees left at the end
    float slower = 1, misses = 1;  // of the sniper rifles: times the reaction, and times the shots that miss
    bool hears = true;  // turns to the shots of the player nearby
    bool knowsPlayer = false;  // attack drills and tests: always knows where the player is, without having to notice
    bool lifelike = false;  // drills: gets ready while it still moves, and shoots sooner and closer when its aim was already there
    float corpse = 2.5f;  // seconds a dead one stays on the ground
    bool everyone = false;  // deathmatch: each one for itself. They look for each other as they do for the player, and keep their agents
    bool playerOut = false;  // with everyone: the player is dead, and nobody looks for them
    float pace = 1;  // times the speed of each one
    float health = 1;  // times what each one begins with
    std::vector<BotGun> guns{BotGun::Vandal};  // each one that appears rolls one of these; a pilot may give another
};

// Points of the map where one can stand, found from the player's spawn.
std::vector<Vec3> walkablePoints(const World& m, Vec3 start, size_t maximum = 12000);

struct Bot {
    static constexpr int kPlayer = -1, kNobody = -2;
    Player j, ant;
    int foe = kPlayer;  // who it fights: a place in Bots::list, or one of the above. What is said of the player below is of this one
    float safe = 0;  // seconds in which nothing hurts it
    float yaw = 0, life = 0, side = 0, tSwap = 0, tDeath = 0, tFirst = -1;
    bool alive = false, exists = false;
    BotMotion motion, before;  // of this step and of the previous one
    Footsteps feet;
    int agent = -1, body = 0;  // place in Bots::agents, or -1 without any; which body it moves
    bool aware = false;  // noticed the player
    bool knew = false;  // saw it for long enough to go on shooting at where it went
    Vec3 guess, guessWay;  // where the player was last seen, or must be now behind the wall; and its speed there
    float guesses = 0, guessIn = 0;  // seconds it goes on shooting through that wall, and until it starts
    bool fights() const { return aware && (seesPlayer || guesses > 0); }
    float tLost = 0, tCalled = 0;  // tCalled: turns to a noise
    float gaze = 0;  // where it looks
    // Of a player that looks like a thing: seconds it still spends on it, of them how many only staring, and until it may wonder again.
    float doubts = 0, stares = 0, trusts = 0;
    bool again = false;  // it may look once more after this time
    int magazine = 25;
    bool seesPlayer = false, aimsAtHead = false, blocked = false, shooting = false;
    float nearsighted = 0;  // seconds it is still near-sighted
    float tSees = 0, error = 0, wait = 0, tFlash = 9;
    int nShot = 0;
    float pulls = 0;  // bot aim
    BotsMode mode = StandStill;
    bool crouched = false, going = true;
    Vec3 pointA, pointB;
    float holds = 0;
    BotGun gun = BotGun::Vandal;
    std::optional<BotGun> loaded;  // the one the magazine is of
    float tReload = 99;
    // what a pilot decides
    bool holdsFire = false, zoomed = false, dozes = false;  // dozes: notices nobody
    bool defuses = false;  // the spike, with the device in its hands
    bool busy = false;  // on a rope, or with a door in the way: it is not stuck
    float tBreaks = 0;  // seconds until its next shot at that door
    float nods = 0;  // while it looks where the pilot says, how far up or down
    float ready = 1;  // lifelike: times the reaction, by how far off the aim was when it saw the player
    bool dissolves = false;  // killed by the explosion of the spike
    float dazed = 0;  // seconds it neither aims nor shoots, and walks slowly
    std::optional<float> faces;  // looks there and not at the player; one that has to notice the player looks there again after losing it
    float reaction = 0, accuracy = 1;  // with a sniper rifle: seconds until the shot, and how many of them hit
    std::optional<float> lean;  // of a dead one: how much it turns up or down to lie on the ground, once that is known
    Vec3 falls;  // to where, on the map
    // what a mod asked of this one, until it dies (BotOrders)
    bool asked = false, ordered = false;  // asked: appeared because of a mod, and does not come back
    std::optional<Vec3> watches;  // looks at this point, whoever is there
    std::optional<Vec3> pinned;   // is exactly there after this step
    float pace = 1;               // times its speed
    bool sprays = false;          // shoots straight ahead, at nobody
    int trips = 0;  // moves between A and B; a peeking bot hides at A and shows up at B
};

struct Hit {
    bool found = false, killed = false, backstab = false;
    int region = Body;
    float damage = 0, dist = 0;
    float lasted = 0;  // of a kill, since the first bullet that hit
    int agent = -1;  // of who was hit, as in Bot
    int who = -1, bone = 0;  // place in Bots::list and bone that was hit
};

// zero damage: missed
struct BotShot {
    Vec3 from;
    float dist = 0, damage = 0;
    int region = Body;
    int who = 0, agent = -1;  // place in Bots::list; as in Bot
    BotGun gun = BotGun::Vandal;
    Vec3 dir;
    int part = -1;  // shot at this part of the map, which was in its way, and not at the player
    bool wall = false, blind = false;  // hit through a wall; shot at who it does not see
    int foe = Bot::kPlayer;  // who it was meant for, as in Bot
    Vec3 struck;  // with hits: where it reached another bot
    int hits = -1;  // that bot
    int regionHit = Body;  // and where it was hit
    bool kills = false;
};

// One bot killed by another.
struct BotKill {
    int by = 0, who = 0;  // places in Bots::list
    BotGun gun = BotGun::Vandal;
    bool head = false, wall = false;
};

struct BotStep {
    Vec3 at;
    Foot foot = Foot::None;
    int agent = -1;  // as in Bot
};

// A mode that moves the bots its own way. which: position in Bots::list; eye: of the player.
class BotPilot {
public:
    virtual ~BotPilot() = default;
    virtual void tick(float dt) = 0;  // once per step
    virtual std::optional<Vec3> appear(size_t which, const std::vector<Bot>& list, const Vec3& eye) = 0;  // empty: not now
    virtual void prepare(size_t, Bot&, float) {}  // once per step, before it looks and shoots
    virtual Command drive(size_t which, const Bot& b, float dt) = 0;
    virtual bool arrived(size_t which, const Bot& b) = 0;  // true: it vanishes, to appear somewhere else
    virtual void died(size_t which) = 0;
    virtual void slain(size_t which, int) { died(which); }  // the second one: who did it, as in Bot::foe
    virtual void heard(const Vec3&) {}  // a shot of the player, from there
    virtual void noise(const Vec3&) {}  // a door or a portal that the player used, there
};

class Bots {
public:
    void init(BotSkeleton e, std::vector<Vec3> points);
    void arm(const std::map<std::string, WeaponStats>& stats);  // the numbers of the weapons; without them, those of the Vandal and the Operator
    float head(const Bot& b) const;  // height of the model's head above the feet, standing or crouched

    void reset(unsigned seed) {
        rng_.seed(seed);
        list.clear();
        shots.clear();
        steps.clear();
        crossings.clear();
        kills.clear();
        time_ = 0;
    }

    std::vector<OtherBody> bodies(const Bot* less = nullptr) const;  // living bots, minus one: who blocks the way
    void step(const World& m, const Player& player, const MovementSettings& mov, float dt = kStep);
    // k same as in drawing: hits what is on screen.
    // the bot in front of the ray: body part and distance, without firing
    Hit aimAt(const Vec3& from, const Vec3& dir, float until, float k = 1, size_t* which = nullptr) const;
    // walls: what the bullet crossed, which takes from the damage of who is behind; pellet: one of many of the same shot
    Hit shoot(const Vec3& from, const Vec3& dir, float until, const Damage& damage = {}, float k = 1, const BulletPath* walls = nullptr,
        bool pellet = false);
    // knife: sphere sweeping in front of the eye; where: point of the body it touched. region: always the body, the knife has no
    // multiplier
    Hit strike(const Vec3& from, const Vec3& dir, const KnifeSwing& g, const World& m, Vec3& where, float k = 1);
    std::vector<Matrix> bones(const Bot& b, float k = 1) const;  // in the world; k interpolates between the last two steps
    std::vector<Vec3> blast(const Vec3& center, float radius);  // kills whoever is within it, and says where each one was
    std::vector<BotShot> shots;  // shots fired by the bots since the last read; the reader empties it
    std::vector<BotStep> steps;  // the same for the feet that made noise
    std::vector<BotKill> kills;  // and for the bots that others killed
    float pace = .3f, landing = 105;  // as in Footsteps
    bool overlooks = false;  // the player looks like a thing of the map: nobody sees it, but who saw it change, or passes close, may shoot to make sure
    int doubting() const;  // how many bots are wondering about that thing now
    float fixedYaw = 0;  // where the bots of fixedSpots face
    std::vector<Vec3> fixedSpots;  // place of each bot, in order; empty: rolls on the map
    std::vector<Bot> list;
    // The body the player leaves when it dies. dir: of the bullet; body: as in Bot. It falls until rise.
    void fall(const Player& player, float yaw, float pitch, BotGun gun, int region, const Vec3& dir, int agent, int body);
    void stepFallen(const World& m, const Player& player, float dt);
    void rise() { fallen.reset(); }
    std::optional<Bot> fallen;
    std::vector<Vec3> glares;  // what leaves near-sighted whoever looks at it
    bool hidden = false;  // no bot sees the player
    // The body of the player, standing, when it is seen from outside. Once per frame.
    void stand(const Player& player, float yaw, float pitch, BotGun gun, int agent, int body, float dt);
    std::optional<Bot> standing;
    // That body sitting on something, or holding on to it, with nothing in the hands.
    struct Held { Matrix place; BotPose::Ride how; };
    std::optional<Held> held;
    std::optional<float> bare;  // or standing with nothing in the hands; the value: how much it is in the air, from 0 to 1
    bool unseen = false;        // that body is not drawn
    void emptyHands(std::vector<Matrix>& bones, float yaw, float air) const;  // the arms down, and swinging with the steps
    Hit harm(size_t which, float damage, const Vec3& dir);  // of what is not a bullet, and of what nobody is asked about
    // Before anything takes from the life of one: it may change the damage, and with found as false nothing happened.
    std::function<void(const Bot&, Hit&)> onHurt;
    // After each one decided where to go and before it moves. Whoever gives orders changes that.
    std::function<void(size_t, Bot&, Command&, float dt)> orders;
    // One more now, out of the count of the rules, which does not come back. -1: there is no place for it. Not with a pilot.
    static constexpr size_t kCrowd = 32;
    int call(const Vec3& at, std::optional<float> yaw, std::optional<BotGun> gun, float life, const Player& player);
    void dismiss(size_t which);  // it vanishes, as if it had never been there
    Vec3 waist(const Bot& b, float k = 1) const;
    std::vector<int> agents;  // body of each agent ready to appear, -1 for an empty place
    BotRules rules;
    // How each weapon goes through walls; without it the first one stops the bullet.
    std::function<BulletPath(const World&, const Vec3& from, const Vec3& dir, float range, BotGun)> crosses;
    struct Crossing { const PortalCpu* portal; Vec3 out; float yaw; };
    std::vector<Crossing> crossings;  // the same for the portals that took one
    MapUse* uses = nullptr;  // of the map they are in
    BotPilot* pilot = nullptr;  // empty: they move by the rules
    BotSkeleton skeleton;
    size_t points() const { return points_.size(); }
private:
    void hurt(Bot& target, Hit& a, const Vec3& dir, int by = Bot::kPlayer, bool asks = true);
    bool mayFight(const Bot& b, int who, const Player& player) const;
    Player bodyOf(int who, const Player& player) const;
    void chooseFoe(Bot& b, const World& m, const Player& player);
    void appear(Bot& b, const Vec3& p, const Vec3& eye);
    void spray(Bot& b, const World& m, float dt);
    void walk(Bot& b, const World& m, const Vec3& eye, bool looks, float dt, Command& c);
    bool hideout(Bot& b, const World& m, const Vec3& eye, const Vec3& p);
    bool glared(const Bot& b, const World& m) const;
    void watch(Bot& b, const Vec3& eye, float dt);
    void animate(Bot& b, float dt);
    void lie(Bot& b, const World& m) const;
    void dress(Bot& b);
    void aim(Bot& b, const World& m, const Player& player, float dt);
    void snipe(Bot& b, const World& m, const Player& player, float dt);
    bool reaches(const World& m, const Vec3& from, const Vec3& dir, float away, BotGun gun) const;
    Vec3 exposed(const World& m, const Vec3& from, const Player& player, BotGun gun) const;
    void wonder(Bot& b, const World& m, const Vec3& eye, float dt);
    void suspect(Bot& b, const World& m, const Player& player, float dt);
    void reload(Bot& b);
    float reloadTime(BotGun g) const;  // seconds until it shoots again
    float reloadClipTime(const Bot& b) const;  // where the clip of the reload is
    void fire(Bot& b, const World& m, const Vec3& from, const Vec3& dir, float away);
    Player you_;  // the real one, in this step: who a bot aims at may be another bot
    void breakIn(Bot& b, const MapUse::Did& did, float dt);
    bool spawn(Bot& b, const World& m, const Player& player);
    BotPose pose_;
    size_t head_ = 0, waist_ = 0;  // bones
    std::array<WeaponStats, kBotGuns> guns_;
    struct Loading { float clip = 0, from = 0, until = 0; };  // length of the clip, and the part of it that repeats for each bullet
    std::array<Loading, kBotGuns> loading_;
    std::vector<Vec3> points_;
    bool overlooked_ = false;  // in the last step
    std::mt19937 rng_{1};
    float time_ = 0, standingHead_ = 155, crouchedHead_ = 115;
    unsigned step_ = 0;
};

float capsuleRadius(const Vec3& from, const Vec3& dir, const Vec3& a, const Vec3& b, float r);  // distance to entry, or -1
