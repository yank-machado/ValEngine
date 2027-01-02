// Weapon particle effects: reads what the extractor took from the game, simulates each emitter and draws with the original
// paints.
#pragma once
#include "engine/assets/data_names.h"
#include "engine/core/file_reader.h"
#include "engine/render/paint.h"
#include <chrono>
#include <functional>
#include <map>
#include <memory>
#include <random>

// Value that changes over time, as a ready table. Op: 1 fixed or curve, 2 roll between two limits, 3 roll of one of the two
// limits, 4 one value for each shot of a burst (tracers).
struct FxCurve {
    int op = 0, n = 0, step = 1, sub = 0, gate = 0;
    float scale = 0, base = 0;
    std::vector<float> v;
};

struct FxModule {
    enum Type {
        Nothing, Life, Size, SizeOverLife, SizeScale, SizeBySpeed, Color, ColorOverLife, ColorScale, SkinColor, Place, Sphere,
            Cylinder, FxBone, Speed, VelocityOverLife, Acceleration, ConstantAcceleration, Drag, Spin, SpinRate, SpinRateOverLife,
            ModelSpin, ModelSpinRate, ModelSpinRateOverLife, SubImage, Parameters, Offset, Pivot, Axis, Orbit, Cone, OfEmitter,
            InheritVelocity, SubFilm, DirectPlace, AccelerationOverLife, Attractor, SpinOverLife, ModelSpinRateSum, FollowsSource,
            WorldPlace
    } type = Nothing;

    // Number the skin's logic writes on the effect from the start of a state, or from its end ("-"), 40 per second.
    struct Driven {
        size_t which;
        std::string state;
        std::vector<float> values;
    };

    std::vector<FxCurve> c;
    std::vector<float> f;
    std::vector<std::string> t;
    std::vector<Driven> driven;
};

struct FxEmitter {
    std::string name;
    int model = -1;
    std::vector<int> parts;
    std::vector<FxModule> mods;
    FxCurve rate, rateScale, burstScale;

    struct Burst {
        int n, min;
        float t;
    };

    std::vector<Burst> bursts;

    // Messages between emitters of the same effect: one reports that a particle was born, died or came out in a burst and another
    // releases its own there.
    enum When { Any, Spawns, Dies, Bumps, Burst1 };

    struct Notifies {
        int when = 0, each = 0;
        bool first = false, last = false;
        std::string name;
    };

    struct Listens {
        int when = 0;
        bool inSystem = false, slays = false, to = false;
        std::string name;
        FxCurve count;
    };

    std::vector<Notifies> notifies;
    std::vector<Listens> listens;
    float duration = 1, lag = 0, minDuration = -1, minDelay = -1, perDistance = 50;
    FxCurve distanceRate;
    bool delayFirstOnly = false, invisible = false, noRate = false;
    Vec3 modelPivot;
    int faces = -1, axisLock = 0, order = 0;
    // faces: how the model turns to the camera, in the game's order; 20 to 22 are the old modes
    bool facesDirection = false, spinsOnAxis = false;
    int laps = 0, alignment = 0, interpolate = 0, columns = 1, lines = 1, turns = 0, axis = 0;
    bool local = false, killEnd = false, killTurnsOff = false;
    Vec3 origin, spin, rpy;
    FxCurve rpyRange;
    bool lyingPanel = false;
    float pivot[2] = {0, 0};
    bool ribbon = false;
    float ribbonStep = 0;
    // ribbon: a continuous strip through all the particles. ribbonStep: distance at which the texture repeats (0: once along the
    // whole length); ribbonAxis: 0 facing the camera, 1 piece height, 2 world height
    int ribbonAxis = 0;
    bool beam = false;  // ribbon with a single stretch, between the two ends of a tracer
    float ballEdge = 0;  // above 0: paints what is inside a ball instead of its model; see BallPaint
};

struct FxSystem {
    std::string name;
    std::vector<FxEmitter> emitters;
};

struct FxModel {
    Microsoft::WRL::ComPtr<ID3D11Buffer> vb, ib;
    struct Part { int mat, start, total; };
    std::vector<Part> parts;
    Vec3 middle, half;  // box around it
};

struct FxPlace {
    std::string action, point;
    int system = 0, zoom = -1, errorType = 0, vanishes = 0, order = 0, group = 0;
    float lag = 0;
    bool inCamera = false;
    Bone local;
    bool unmirrored = false;  // stays as it is in the left hand
    float pace = 1;  // times how fast it goes
    float minError = 0, maxError = 360;
};

// an endless particle stays until the action ends, even after the emitter finishes its laps (the flames of the Ayakashi
// inspection)
inline bool lasts(const std::string& action) {
    return action == names::kEquip || action == names::kReload || action == names::kInspect;
}

// on until someone turns it off
inline bool continuous(const std::string& action) {
    return action == names::kAlways || action == names::kSight || action == names::kAimIdle || action == names::kSmoke
        || action == names::kOfHands;
}

// entry: 1 only when leading in kills (MVP), 2 only while aiming, 4 both; 0 the common one. Numbers of the material (where 0) or
// of a set of global values it uses (1 to 4) at each step of the action. turn: result of the roll it belongs to; cut: frame where
// the new color enters; end: numbers that stay afterwards; exits: the path to them when the action ends; moves: which numbers the
// action writes (1), and 2 for digits, which jump from one value to the next; kills: from how many kills in the round this
// recording of the action applies ("action@kills" in the file)
struct FxGlow {
    std::string action;
    int mat = 0, where = 0, turn = 0, times = 1, cuts = -1, frames = 0, tam = 0;
    float step = 1;
    std::vector<float> n, end, exits;
    std::vector<unsigned char> moves, tints;
    int output = 0, entry = 0, kills = 0;
    // A number of the recording rises little by little and goes back at once: the sweep that draws a pattern.
    static constexpr float kJump = .5f;
    bool sweeps = false;
    void findSweep();
    bool rolled() const { return times == 20 && action == names::kEquip; }
};

struct FxPoint {
    std::string name, bone;
    Bone local;
};

struct WeaponEffects {
    std::vector<FxPoint> points;
    std::vector<FxModel> models;
    std::vector<FxSystem> systems;
    std::vector<FxPlace> places;
    std::vector<std::string> replaced;
    std::vector<FxGlow> glows;

    struct Remap {
        std::string action;
        int state = -1;
        float from = 0, until = 0;
        int mat = 0, per = 0;
    };

    std::vector<Remap> remaps;
    int states = 1;
    std::vector<int> wears;
    float elapsed = 0, tLoop = 0, smoothCount = 0;
    // material that takes another's place: always, in a skin state or during part of an action
    std::map<std::tuple<std::string, int, int>, int> cases;
    void dress(size_t materials, const std::string& action, float t, const std::string& shot, float tShot);
    void read(FileReader& l, ID3D11Device* d, size_t materials, bool skin);
    bool swap(const std::string& action) const;
    // Skin with variants (ORA): the kill that ends the round and each inspection move to another. The old one takes swapAt
    // seconds to leave (read from the game's timeline). tKill: seconds since the last kill.
    int state = 0, isNew = 0;
    float swapAt = .5f;
    float tSwap = 99, tKill = 99, tCrown = 99;
    bool aimedKill = false;  // the last kill was made with the sight open
    bool varies() const { return states > 1 && swap_; }
    bool swap_ = false, rolled_ = false;
    int picks = 0;  /* 1: new paint for each weapon; 2: also 0.2 s after starting the inspection (Popmonz prize) */
    void rollPaint(unsigned n) { if (picks && states > 1) state = isNew = (state + 1 + int(n % unsigned(states - 1))) % states; }

    // byKill: the sign takes the new color at once and the paint 0.5 s later; in the inspection the two go together.
    bool byKill_ = false, undoing_ = false;
    void change(int e, bool byKill = false) {
        if (!varies()) return;
        byKill_ = byKill;
        undoing_ = false;
        isNew = playerVariant = e % states;
        tSwap = 0;
    }

    // Inspection cut before the old variant left: it stays, and what had already come off returns. Our choice: this way a shot
    // or a kill right after inspecting never looks like what swapped the variant.
    void inspectionCut() {
        if (!varies() || byKill_ || undoing_ || state == isNew || tSwap >= swapAt) return;
        isNew = playerVariant = state;
        undoing_ = true;
    }

    // The variant belongs to the player, not to the weapon: it survives deaths and new rounds and is the same in every weapon of
    // the collection, as in the component the game leaves on the player.
    static inline int playerVariant = 0;
    void wearPlayerVariant() {
        if (!varies()) return;
        state = isNew = playerVariant % states;
        tSwap = 99;
        undoing_ = false;
    }

    void walk(float dt) {
        tSwap = std::min(99.f, undoing_ ? tSwap - dt : tSwap + dt);
        if (tSwap < 0) {
            tSwap = 99;
            undoing_ = false;
        }
        tKill = std::min(99.f, tKill + dt);
        tCrown = std::min(99.f, tCrown + dt);
        if (tSwap >= swapAt) state = isNew;
    }

    void zero() {
        if (!picks) state = isNew = 0;
        wearPlayerVariant();
        tSwap = tKill = tCrown = 99;
    }

    // Rolled color: "color" is the one on the weapon, "turn" the one the current inspection will bring.
    int color = -1, turn = 0, drawTurn = 0, phrase = -1;
    float tKillBefore = 99;
    std::string player;
    static inline std::map<std::string, int> playerColor;
    void pick(unsigned n);
    void applyGlows(ID3D11DeviceContext* x, std::vector<Paint>& pin, const std::string& action, float t, const std::string& shot,
        float tShot, int kills, float interval);
    // Recording of an action that applies with this many kills: chosen when it starts, a kill halfway does not swap it.
    int recordedKills(const std::string& action, int kills) const;
    int actionKills = 0;
    bool byKills = false;
    int killed = 0;
    float hangs[2]{};
    float shotError = 0;  // 0 to 1: how open the cone was on the last shot; stays until the next one, as in the game
    bool mvp = false, sight = false;  // mvp: the player leads in kills; sight: while aiming
    bool valid(const FxGlow& b) const;  // kills of whoever holds the weapon: some pieces only appear after the first
    // Burst heat (lava, fire, meter): rises while firing and descends later, each through its own recording. heat: 1 rising, 2
    // descending; qHeat: frame of the recording; heatWait: full time before starting to descend.
    int heat = 0;
    float qHeat = 0, heatWait = 0;
    float tHit = 99;   // since the knife last hit something, which heats it up as a shot heats a gun
    float heated = 0;  // 1 right after heating up, back to 0 as it cools

    // Numbers that stay in the material between one action and the next, as in the game: nothing returns to factory by itself.
    struct Stays {
        std::vector<float> v;
        const FxGlow* exits = nullptr;
        float t = 0;
        std::vector<float> from;
    };

    // Equip and reload: the game's effect outlives the animation (bForceOneShotEffect). After it, the timeline goes on from here
    // until it ends or until another action, or a shot with glows of its own.
    std::map<std::pair<int, int>, Stays> stays;
    std::string remaining;
    int killsNow = 0;  // the match's, for the permanent effects that change with them
    bool lives = false;  // knives: every action's timeline goes on after its animation, not only the equip
    bool rested = false;  // the weapon was out of the hand: what its last action was still finishing already finished
    float tRemaining = 0;
    // On an action change, the difference from what was on screen fades quickly, like the bone splice. The time is our choice.
    // Materials drawn by a sweep change at once, as in the game: sliding, the sweep crossed the whole weapon again.
    std::map<std::pair<int, int>, std::vector<float>> shows, deviation;
    float tDeviation = 99, deviationDuration = .15f;
    std::string previousAction;
    float tBefore = 0, tPreviousShot = 99;
    std::chrono::steady_clock::time_point clock{};
};

class Particles {
public:
    using WhereIs = std::function<bool(const std::string& point, Matrix& m)>;  // bone or socket, already in the world
    void init(ID3D11Device* d);
    void clear() { living_.clear(); }
    // Starts the effects of an action. owner: who keeps the data and the paints; must stay alive while there is any effect of its
    // own.
    void bind(std::shared_ptr<const void> owner, const WeaponEffects& e, const std::vector<Paint>& pin, const std::string& action,
        bool aiming, const std::array<float, 3>& errors);
    // at a fixed place in the world, only once unless it stays, until turned off
    void release(std::shared_ptr<const void> owner, const WeaponEffects& e, const std::vector<Paint>& pin,
        const std::string& action, const Matrix& where, int rider = -1, bool stays = false);
    // Moves what was released on a body along with it. rider: the number given to release; false: it is gone and the effect stays.
    using Carrier = std::function<bool(int rider, Matrix& m)>;
    void carry(const Carrier& where);
    // What a bullet leaves in the air on its way. shot: how far into the burst.
    void trace(std::shared_ptr<const void> owner, const WeaponEffects& e, const std::vector<Paint>& pin, const FxPlace& place,
        const Vec3& from, const Vec3& to, int shot);
    // What is alive of the action has who turns it off: its endless particles stay until then.
    void keep(const std::string& action);
    void turnOff(const std::string& action);  // stops emitting; what is already in the air finishes
    void turnOff(int rider);  // the same, for what was released with that number
    void destroy(const std::string& action) { std::erase_if(living_, [&](const Alive& v) { return v.place->action.starts_with(action); }); }
    bool has(const std::string& action) const;  // whether some effect of the action is still emitting
    void finishUp(const std::string& action);  // the animation ended by itself: what repeats endlessly stops; the rest runs to its end
    void step(float dt, int state, const WhereIs& where, const Matrix& camera);
    // Transparent parts of the owner that share one piece and one priority. They go in the same queue as the effects: first the lowest
    // priority and, when equal, what is farther from the camera, as in Unreal.
    struct Layer {
        int priority;
        float distance;
        bool bends;
        std::function<void()> draw;
    };
    // between: after the opaque ones and before the others; it leaves the card ready to go on
    void draw(Renderer& v, Paints& pi, const Camera& cam, const std::vector<Layer>& model = {}, const std::function<void()>& between = {});
    // The video driver finishes a program, and sends its images to the card, on the first draw that uses it: an effect seen for
    // the first time held the frame of the first shot for up to 95 ms. Draws each one of these beforehand, with no size, a few
    // per frame; the effects of the shot come first.
    void prepare(std::shared_ptr<const void> owner, const WeaponEffects& e, const std::vector<Paint>& pin);
    void forget() { unseen_.clear(); }  // what was still waiting belongs to a weapon that left the hand
    void warm(ID3D11DeviceContext* x, Paints& pi);
    bool isWarm() const { return unseen_.empty(); }
    size_t count() const { return living_.size(); }

    size_t particles() const {
        size_t n = 0;
        for (const auto& i : living_)
            for (const auto& e : i.at) n += e.ps.size();
        return n;
    }

    std::string list() const;  // what is in the air now, for checking
private:

    struct P1 {
        Vec3 pos, before, vel, baseVel, rpy, tam, baseSize, accel, spinM, rateM, baseRateM, orb, orbSpin, orbRate;
        Vec3 deviation;
        float baseOffset, film;
        float color[4], baseColor[4], din[4], distant, t, perLife, spin, rate, baseRate, drag, offset, sub, turnsX, turnsY;
        Quat inherited;
        std::string bone;
    };

    struct Alive1 {
        float time = 0, leftover = 0, wait = 0, dur = 1, walked = 0, distant = 0;
        Vec3 last;
        int recovery = 0, tally = 0, banners = 0;
        bool end = false;
        std::vector<char> went;
        std::vector<P1> ps;
    };

    // still: a weapon state turned off the permanent effect; it restarts in the next state
    struct Alive {
        // tracer: the way of the bullet, the stretch of it that shows now and the shot of the burst
        struct Way {
            bool on = false;
            Vec3 from, dir;
            float length = 0, tail = 0, head = 0, t = 0;
            int shot = 0;
        } way;
        float heats = 0;
        std::shared_ptr<const void> owner;
        const WeaponEffects* e;
        const std::vector<Paint>* pin;
        const FxPlace* place;
        std::vector<Alive1> at;
        Matrix m{}, inCam{};
        Vec3 where, ownerVel;
        bool hasPlace = false, held = false;
        int rider = -1;
        Matrix onRider{};  // held: place on what it follows
        bool justOnce = false;
        bool loose = false, off = false, hidden = false, still = false, kept = false;
    };

    float luck() { return std::uniform_real_distribution<float>(0, 1)(rng_); }
    float one(const FxCurve& c, float t, float lacking);
    Vec3 three(const FxCurve& c, float t, float lacking);
    void finish(Alive& v, bool all = false);
    static void stop(Alive& v);
    void follow(float dt, int state);  // counts the time since each weapon state began and ended
    void drive(const FxModule& q, P1& p, bool born) const;
    void begin(const FxEmitter& e, Alive1& v, float extra);
    static bool fly(Alive& i, float dt);  // false: the tracer is over
    void spawn(const FxEmitter& e, Alive1& v, const Alive& i, const WhereIs& where, const Vec3* there = nullptr);
    void change(const FxEmitter& e, const Alive1& v, P1& p, float dt, const Alive& i);
    struct Unseen {
        std::shared_ptr<const void> owner;
        const Paint* paint;
        const FxModel* model;  // null: flat particle or ribbon
        int part;
        bool ribbon;
    };

    std::vector<Unseen> unseen_;  // the last one goes first
    std::vector<Alive> living_;
    std::map<std::string, float> since_;
    std::string state_;
    int shot_ = 0;  // of the tracer being stepped
    std::mt19937 rng_{7};
    std::shared_ptr<class BallPaint> balls_;  // only with effects that have one
    void paintBalls(Renderer& v, const Camera& cam) const;
    Microsoft::WRL::ComPtr<ID3D11Buffer> corner_, data_, nothing_;
    UINT fits_ = 0;
};
