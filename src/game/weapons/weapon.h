// First person weapon and arms: skinned model, animations, firing, aiming, reloading and weapon swap.
#pragma once
#include "engine/render/skin_points.h"
#include "engine/assets/data_names.h"
#include <ostream>
#include "engine/render/model.h"
#include "game/weapons/hands.h"
#include "game/weapons/look_spring.h"
#include "game/weapons/penetration.h"
#include "game/weapons/recoil.h"
#include "game/weapons/trigger.h"
#include "game/weapons/effects.h"
#include <array>
#include <chrono>
#include <functional>
#include <future>
#include <map>
#include <memory>

// path: the walls it crosses and where it stops. hitAt: distance to who it hit.
struct Bullet {
    Vec3 from, dir;
    BulletPath path;
    bool didHit = false;
    float hitAt = 0;
    int who = -1;          // place in Bots::list of who was hit
    float times = 1;       // the damage
    bool through = false;  // no wall stops it
};

// toggle: one click turns it on, another turns it off
struct WeaponButtons { bool shoot = false, aim = false, reload = false, inspect = false, toggleAim = false, toggleScope = true; };

class Weapon {
public:
    bool init(Renderer& v, std::string& error);  // drawing resources; after this, request
    // Reads the weapon in the background; the current one stays in hand until the new one is ready. Empty skin: standard look.
    // side: which of the side pieces the skin carries, when it has several (Recon)
    void ask(Renderer& v, const std::string& name, const std::wstring& file, const std::wstring& skin, unsigned side = 0);
    int receive(Sound& sound, std::string& error, bool waitFor = false);  // -1 nothing, 0 reading, 1 swapped, 2 failed
    void reset();
    void forget(const std::string& name);  // its file is another one now: the next ask reads it again
    void refill(const std::string& name) { ammo_.erase(name); }  // refill: bought again, comes back with full ammo

    // Pulls out the one already loaded. instant: the short draw of a weapon that comes back by itself; it also counts for one that
    // is still being read.
    enum class Draw { Normal, Quick, Instant };  // EEquipSpeed

    void unholster(Draw draw = Draw::Normal) {
        draw_ = draw;
        if (item_ && !(draw != Draw::Normal && leaving_)) {
            swing_ = -1;
            next_ = 0;
            tSwing_ = knifeWait_ = 0;
            away_ = false;
            putOut();
            startAction(drawing());
        }
    }

    // Where the rolls of the bullets start: without it, they are the same each time the program opens.
    void seed(unsigned from) { seed_ = from; }

    // One frame out of the hand. The game keeps the moment of the next shot as an instant (FiringStateComponent, CanFire), and the
    // scope that waits for it too: the bolt of the Operator goes on through a dash instead of standing still until it ends.
    void rest(float dt) {
        trigger_.rest(dt);
        closes_ = std::max(0.f, closes_ - dt);
    }

    // leaves the hand: stops aiming, forgets the burst and silences what its actions were playing
    void store(Sound& sound);
    void update(float dt, const WeaponButtons& b, ShotState state, const Vec3& eye, float yaw, float tilt, const World& world,
        Sound& sound);
    float aiming() const { return aim_; }  // 0 released, 1 aiming

    float zoom() const {
        return item_ && !num().zoom.empty() ? 1 + (num().zoom[size_t(level_)].magnification - 1) * openness() : 1.f;
    }

    // how much of the zoom is already in: in scopes the image only zooms in the final part of the opening
    float openness() const {
        const WeaponInfo* i = lens() ? findWeapon(item_->name) : nullptr;
        const float from = i ? i->zoomOf : 0;
        return std::clamp((aim_ - from) / (1 - from), 0.f, 1.f);
    }

    // the weapon vanishes and the scope border stays
    bool scope() const {
        if (!item_ || num().zoom.empty() || aim_ <= 0 || !lens()) return false;
        const WeaponInfo* i = findWeapon(item_->name);
        return aim_ >= (i ? i->lensAt : 1.f);
    }

    bool hasScope() const { return item_ && lens(); }  // on the others the crosshair stays, as in the game
    float speed() const { return item_ ? num().speed * (1 + (num().zoomSpeed - 1) * (aim_ > 0)) : .8f; }
    Deviation camera() const { const Deviation d = recoil_.camera(); return {d.vertical * recoils, d.lateral * recoils}; }
    Deviation recoil(const ShotState& e) const { if (!item_) return {}; const Deviation d = recoil_.recoil(e); return {d.vertical * recoils, d.lateral * recoils}; }  // where the next bullet goes, in degrees
    const Recoil::Roll& lastRoll() const { return recoil_.lastRoll(); }  // of the last shot, and how the player was in it
    const ShotState& lastState() const { return state_; }
    float stillError() const { return item_ ? recoil_.stillError(state_) : 0; }

    // Error in degrees for the crosshair. minimum: first shot standing still; sinceShot in seconds.
    struct AimError { float shot = 0, movement = 0, minimum = 0, sinceShot = 99, fireRate = 10; };

    AimError aimError() const {
        if (!item_) return {};
        const auto e = recoil_.errors(state_);
        return {e[0], e[1], recoil_.stillError(state_), tShot_, num().shot.fireRate};
    }

    Deviation beyondCamera() const { if (!item_) return {}; const Deviation d = recoil_.weapon(aim_); return {d.vertical * recoils, d.lateral * recoils}; }
    float rates = 1, recoils = 1, spreads = 1, reloads = 1;  // times what the weapon has: a mod changes them
    bool mutesShots = false;
    std::function<void(std::vector<Bullet>&, bool isNew)> onLeave;  // before they meet anything: what is in the list is what leaves
    std::map<std::string, std::map<std::string, float>> changes;    // the numbers of each weapon that are other ones (changeStats)
    void renumber();  // after changing them
    void shootFrom(std::vector<Bullet>& bs, float range, const Damage& d, const World& world) { if (item_) fly(bs, range, d, false, world); }  // not by the hands
    // Where the gun was drawn in the last image, with the horizontal field of view of the hands.
    struct Drawn { Matrix place; float fov; };
    std::optional<Drawn> drawn;
    void unseen() { flights_.clear(); requestedFx_.clear(); eject_.clear(); }  // it is not drawn: what the shots left does not wait
    // beyondCamera: while aiming, the crosshair follows the recoil (AdsCrosshairFollows). noScopeDot: whoever draws the scope dot
    // and the crosshair
    bool noScopeDot = false;
    bool tracers = true;  // what the bullets leave in the air
    float crosshairOpacity() const { return recoil_.crosshairOpacity(); }
    void draw(Renderer& v, const Camera& cam, const Light& light, const Vec3& air, float sunVisible, const Vec3& sun);

    // The weapon by itself in front of a camera that looks along x: nobody holds it, and it does nothing but its idle.
    struct Display {
        float x = 0, y = 0;            // where its middle shows, from -1 to 1 on the screen
        float wide = .5f, tall = .5f;  // the most it takes, as a part of half of the screen
        float turn = 0, lift = 0;      // radians
    };
    void display(Renderer& v, const Camera& cam, const Light& light, const Vec3& air, const Vec3& sun, const Display& d, float dt,
        float sunVisible = 1);

    // Lying in the map. at: takes the side view, whose middle is the origin, to the map.
    void lay(Renderer& v, const Camera& cam, const Light& light, const Vec3& air, float sunVisible, const Vec3& sun, const Matrix& at, float dt);

    // What it is made of when at is that same place, to make it again out of pieces: only with cell, the size of each, set before asking for it.
    struct Look {
        std::vector<SkinPoint> points;
        std::vector<MaterialCpu> mat;
        std::vector<P<ID3D11ShaderResourceView>> tex;
    };
    Look surface(Renderer& v, const Matrix& at);
    float cell = 0;
    void forget();  // lets go of everything that was loaded
    size_t keeps = 5;  // the last ones used, which come back at once
    bool silent = false;  // it is only displayed: no sound of it ever plays
    ID3D11ShaderResourceView* reflection() const { return item_ ? item_->base->reflection.Get() : nullptr; }
    // Called on every shot with all its bullets. The receiver marks those that hit someone. false: fragments of the same shot.
    std::function<void(std::vector<Bullet>&, const Damage&, bool isNew)> onShoot;
    // The faces each bullet crossed before stopping or hitting someone; when connected, the simple mark is not used.
    std::function<void(const Bullet&, const Touch&)> onImpact;
    // How the weapon in hand goes through walls; without it the first one stops the bullet.
    std::function<BulletPath(const World&, const Vec3& from, const Vec3& dir, float range)> crosses;

    // Knife: called at the instant the swing lands. which: place in KnifeStats::swings. True when it touched
    // something.
    std::function<void(const KnifeSwing&, int which)> onSwing;
    void struck();  // the knife hit something: heats up what the skin heats up
    std::string hitSound() const;  // event the knife plays where it hits
    long swings = 0;
    std::ostream* traceOut = nullptr;
    bool shortTrace = false;
    float target_[3]{};  // aim point seen from the camera, before the adjustment (measurement)
    int bullets = 0, reserve = 0;
    long shots = 0;
    Vec3 walking{};  // player velocity in the world: tilts and lowers the weapon
    bool slowly = false;  // with the walk key
    float pace = 0;       // the speed over the most that running, walking, crouching or aiming allows now
    // Tells whoever draws the kill banner: kill number in the round, headshot and the skin's roll. True when it already played
    // this kill's sound.
    std::function<bool(int turn, bool head, int state)> onKill;
    std::function<void(std::shared_ptr<SoundEvent> line, int priority)> onSpeak;  // the skin has something to say; see VoiceLine
    const WeaponEffects* skinEffects() const { return item_ && item_->skinPack ? &item_->skinPack->fx : nullptr; }
    std::string skinColor() const;  // skinColor: name of the color in use; empty, common weapon
    bool speaks() const { return item_ && item_->skinPack && !item_->skinPack->voice.empty(); }  // the skin says its own lines on a kill
    void silentKill();  // only the counter and the effects of the skin: no sound, voice or banner
    // one sound per consecutive kill, the skin's if it has one. plain: something else killed, and it is the common one
    void killSound(Sound& sound, bool head = false, bool plain = false);

    // Match state that skins query. In the game it comes from the server; here the pause menu turns each thing on.
    // One for the player, not for each weapon: the knife shows the kills made with the gun.
    // mvp: leads in kills, only by the choice in the menu; last: the next kill ends the round; started: the round has started
    struct Match {
        bool mvp = false, last = false, started = false;
        bool loops = false;  // after the fifth kill, the ace, the next one is the first again
        int total = 0, inRound = 0;
        P<ID3D11ShaderResourceView> victim;  // portrait of the agent of who died last
    };
    static Match match;

    bool hasVariants() const { return item_ && item_->skinPack && item_->skinPack->fx.varies(); }
    void clearKills();
    std::shared_ptr<const Hands> hands;  // the agent's; without it, the arms of the weapon file
    bool leftHanded = false;
    bool infiniteReserve = false;
    // Times the fire rate and how fast the aim recovers, and times how long taking it out and reloading take.
    struct Stim { float fires = 1, settles = 1, equips = 1, reloads = 1; } stim;
    bool noEffects = false;  // test: compare with and without
    std::string effectsList() const { return fx_.list() + flying_.list(); }
    size_t liveEffects() const { return fx_.count(); }
    size_t liveParticles() const { return fx_.particles(); }

    std::string paints() const {
        if (!item_) return "-";
        std::string r;
        for (const Package* p : {item_->base.get(), item_->skinPack.get()})
            if (p) {
                r += std::to_string(std::count_if(p->pin.begin(), p->pin.end(), [](const Paint& q) {
                    return q.exists;
                })) + "/" + std::to_string(p->pin.size()) + " ";
            }
        return r;
    }

    double readMs() const { return readMs_; }  // last swap: time until ready (measurement)
    bool ready() const { return item_ != nullptr; }
    bool reloading() const { return action_.starts_with(names::kReload); }
    bool equipping() const { return action_ == names::kEquip || action_ == names::kFastEquip; }
    const char* drawing() const;  // the draw that comes next
    // The firing state lasts the whole interval of the weapon: with a fixed time, the effects of the slow ones left it and came
    // back between two shots.
    bool firing() const {
        const float rate = shotAnim_ == names::kShootAlt && num().alt.exists ? num().alt.fireRate : num().shot.fireRate;
        return tShot_ < std::max(.12f, 1 / std::max(.5f, rate));
    }
    std::string currentAction() const { return action_; }
    void test(const char* a) { startAction(a); }
    float actionTime() const { return action_.empty() ? 99.f : tAction_; }  // tests only

    const std::string& name() const {
        static const std::string n;
        return item_ ? item_->name : n;
    }

    const WeaponStats& num() const { return num_; }
private:
    struct Package;

    // in and out: montage blend, in seconds. loop: where time returns at the end, or -1
    struct Anim {
        Package* owner = nullptr;
        std::map<std::string, float> parts;

        struct Banner {
            float t = 0;
            int type = 0, valid = 0, end = 0;
        };

        std::vector<Banner> banners;
        std::vector<std::pair<float, int>> sounds;
        int additive = 0;
        float dur = 0, loop = -1, enters = 0, exits = 0;
        float leaves = 0;  // it starts to leave this long before the end, when that is earlier than its blend needs
        // How much of it is left at this time as it leaves, 1 to 0. least: the shortest blend accepted.
        float left(float t, float least) const {
            const float out = std::max(exits, least);
            return loop >= 0 ? 1.f : std::clamp((dur - t - std::max(0.f, leaves - out)) / out, 0.f, 1.f);
        }
        std::vector<std::vector<Bone>> q;
        // knife: the free hand, out of view, is somewhere else in the next pose; there is nothing between the two to show
        size_t jump = 0;
        std::vector<char> jumps;  // the bones that do
    };

    // type 0: sight or scope, 1: silencer. clip: open, close and idle. strokes: scope reticle
    struct Piece {
        int type = 0;
        std::string bone;
        float scale = 1;
        Model m;

        struct Clip {
            float dur = 0;
            std::vector<std::vector<Bone>> q;
        } clip[3];

        bool hasScopeFrame = false;
        Model scopeFrame;

        struct Trace {
            int mat = 0;
            float l = 0, a = 0;
            P<ID3D11VertexShader> vs;
        };

        std::vector<Trace> traces;
    };

    // piece that trails the movement (KawaiiPhysics)
    struct Loose {
        std::string bone;
        float loses = 0, recovery = 0, worldPos = 0, worldSpin = 0, limit = 0, weight = 0;
    };

    // piece that spins by itself, in degrees per second
    // recovery -1: spins at the "shooting" speed as long as the hits keep it hot (the drill whose ice broke), around the model's X
    struct Spin {
        std::string bone;
        float still = 0, start = 0, shooting = 0, rises = 0, loose = 0, descends = 0, recovery = 0;
    };

    // sight that moves during an action
    struct LiveSight {
        std::string action;
        float dur = 0;
        std::vector<std::vector<Bone>> q;
    };

    // piece the skin attaches to the weapon, such as the RGX counter
    struct Extra {
        std::string point;
        int option = 0, options = 0;  // one of several for the same place; options 0: it always shows
        Bone local;
        Model m;
        std::string action;
        float dur = 0;
        std::vector<std::vector<Bone>> q;
    };

    // Another weapon of a melee skin, on another place of the arms. follows: copies the bones of the main weapon.
    struct Other {
        std::string slot, point;
        Bone local;
        bool follows = false;
        Model m;
        std::vector<FxPoint> points;
        std::vector<Extra> extras;
        std::map<std::string, Anim> anims;
    };

    // what the weapon ejects: casing or magazine
    struct Ejects {
        bool found = false, inherits = false, hasModel = false;
        std::string point;
        float min = 0, max = 0, coneH = 0, coneV = 0, life = 0, spin = 0;
        Vec3 dir;
        Model m;
    };

    // second: 1 always visible, 2 only while reloading
    struct Ammo {
        int second = 0;
        bool hasSecond = false, hasBullet = false, shows = true, hidesOnShot = false;
        int count = 0;
        std::string point;
        Model seg, bullet;
        Ejects released[2];
        int onShot[3]{};
    };

    struct ActionSound {
        std::string action;
        int sound = 0;
        float lag = 0;
        bool tail = true;  // cut in the middle, it still plays to its end
    };

    // sounds of a skin state (ORA)
    struct Line {
        int shot = -1;
        std::vector<ActionSound> actions;
        std::vector<int> kills;
    };

    struct Package {
        Ammo mun;
        std::vector<ActionSound> ofEffect, voice;
        std::vector<Line> voiceLines;
        std::vector<Extra> extras;
        std::vector<Other> others;
        std::vector<LiveSight> liveSights;
        bool hasJoined = false;
        Model joined;
        std::vector<Spin> spins;
        std::vector<Loose> looseParts;
        Model mod[3];
        bool hasMagazine = false;
        std::vector<Piece> pieces;
        std::vector<float> attachment;
        WeaponEffects fx;
        std::vector<SoundEvent> events;
        std::map<std::pair<std::string, int>, Anim> anims;
        std::vector<MaterialCpu> mat, noGlass;
        std::vector<P<ID3D11ShaderResourceView>> tex;
        std::vector<Paint> pin;
        int portrait = -1;  // texture that shows the agent of who died (Phaseguard)
        void show(const P<ID3D11ShaderResourceView>& victim);
        P<ID3D11ShaderResourceView> reflection;
        int shot[3] = {-1, -1, -1};
        std::vector<int> kills;
        int combo = 3;  // knife swings before the sequence starts over

        // Knives with two forms: when each action changes to the other one, and whether that brings another model.
        struct Turn {
            std::string action;
            float at = 0;
        };

        std::vector<Turn> turns;
        bool reshapes = false;
        std::map<std::string, float> lives;  // knives: how long the effect of each action lasts if nothing interrupts it
        WeaponStats num;
    };

    struct Item {
        std::string name;
        std::wstring skin;
        std::shared_ptr<Package> base, skinPack;
        std::shared_ptr<Package> other;   // the knife's other form; the two trade places
        std::shared_ptr<Package> acting;  // the form that started the running action, already traded for the one in skinPack
        bool turned = false;  // same model: only the action still belongs to the old form, and they trade when it ends
    };

    void putOut();  // nothing the weapon had lit crosses the time it spent out of the hand
    void changeForm();
    void settleForm();

    const Line* line() const;
    static std::shared_ptr<Package> read(ID3D11Device* d, const std::wstring& file, const Package* base);
    const Package& package(int m) const { return m && item_->skinPack ? *item_->skinPack : *item_->base; }
    const Model& model(int m) const { return package(m).mod[m]; }

    const std::vector<Piece>& pieces(const Package*& owner) const {
        owner = item_->skinPack && !item_->skinPack->pieces.empty() ? item_->skinPack.get() : item_->base.get();
        return owner->pieces;
    }

    const Piece* lens() const {
        const Package* d;
        for (const Piece& p : pieces(d))
            if (p.hasScopeFrame) return &p;
        return nullptr;
    }

    std::vector<Bone> aimPose(const Piece& p, bool opened) const;
    const Anim* anim(const std::string& n, int model) const;
    std::vector<Bone> sample(const Anim& a, float t, bool repeats) const;
    std::vector<Bone> pose(int model, bool noShot = false) const;
    std::vector<Bone> layer(int im, bool noShot = false) const;
    mutable std::vector<Quat> recovery_[3];
    mutable float recoveryTime_[3]{99, 99, 99};
    mutable std::string actionLoop_[3];  // which way each bone goes from idle to the action
    std::vector<Bone> core(int im, bool noShot, const Anim*& shot) const;  // idle, aim, shot and action, before the additives

    // Splice (Inertialization, the root of the game's animation program): whatever changes at once starts from the pose on
    // screen, and the difference fades over duration.
    struct Splice {
        std::vector<Bone> dif;
        std::vector<Bone> from;  // instead of the difference: the pose the new one fades over, as between two montages
        float t = 1, dur = 0;
        void clear() { dif.clear(); from.clear(); }
        bool fades() const { return !from.empty() && t < dur; }
        bool ofShot = false;  // the end of a shot: seen on the weapon, but the aim is centered without it, as without the shot
    } splice_[3];

    // What each of the other weapons shows, and the same splice when its animation changes.
    struct OtherState {
        std::vector<Bone> pose;
        Splice splice;
        std::string action;
        float t = 0;
        std::vector<Matrix> g;
        Matrix world{};
    };

    std::vector<OtherState> others_;
    const void* ofOthers_ = nullptr;
    std::string actionStep(const std::map<std::string, Anim>& anims) const;
    void poseOthers(float dt, const std::vector<Matrix>& arms, const std::vector<Matrix>& weapon, const Matrix& worldB);

    // Of the weapon on display: how it is turned to be seen from the side, and half of what it takes that way.
    struct SideView {
        Matrix turned{};
        Vec3 half;
    };
    struct OnIt {
        const Model* m;
        std::vector<Matrix> g;
    };
    static SideView sideOf(const Model& m, const std::vector<Matrix>& g, int muzzle, const std::vector<OnIt>& onIt = {});  // onIt: silencer, scope
    std::vector<SideView> sides_;  // the weapon and the others of its skin
    Vec3 seen_;                    // half of what all of them take
    const Package* seenOf_ = nullptr;
    const Display* display_ = nullptr;
    const Matrix* lies_ = nullptr;  // on display, but in the map
    Look* gathers_ = nullptr;       // nothing is drawn: only its points are wanted
    void seeSide(const std::vector<Matrix>& ga);
    Matrix onDisplay(const Camera& cam, float aspect) const;

    using PoseSnapshot = std::array<std::vector<Bone>, 3>;
    PoseSnapshot snapshot() const;
    void stitch(const PoseSnapshot& before, float dur, int whichOnes = 7, float jump = 1e9f);
    static void spliced(const Splice& e, std::vector<Bone>& r);
    void spliced(int im, std::vector<Bone>& r) const { spliced(splice_[im], r); }
    void cut(bool stop);
    void add(const Model& m, std::vector<Bone>& r, const Anim* a, float t, bool repeats, float weight) const;
    std::vector<Matrix> globals(const Model& m, const std::vector<Bone>& p) const;
    void startAction(const char* n);
    const Reload& reload() const { return action_ == names::kReloadEmpty ? num().empty : num().reload; }
    float time(const Anim& a) const;  // clip instant for the current moment of the action
    void fire(const Trigger::Shot& how, const ShotState& e, const Vec3& eye, float yaw, float tilt, const World& world, Sound& sound);
    int swing_ = -1, next_ = 0;
    float tSwing_ = 0, knifeWait_ = 0;
    bool didHit_ = false;
    void knifeStep(float dt, const WeaponButtons& b, bool clickedInspect, bool attachedTo, Sound& sound);
    int addKill();
    WeaponStats num_;  // of item_, with the changes
    void fly(std::vector<Bullet>& bs, float range, const Damage& d, bool isNew, const World& world);
    void bulletsInWorld(std::vector<Bullet>& bs, float range, const Damage& d, bool isNew, const World& world);
    HandsPose handsPose_;
    const Hands* fxHands_ = nullptr;  // whose effects are on
    std::shared_ptr<Item> item_;
    std::vector<std::shared_ptr<Item>> stored_, retired_;  // retired: forgotten, until the next one is in the hand
    std::future<std::shared_ptr<Item>> reading_;
    std::string requestedName_;
    std::wstring requestedFile_, requestedSkin_;
    unsigned requestedSide_ = 0, side_ = 0;
    ID3D11Device* dev_ = nullptr;
    bool other_ = false;  // request made during another read
    void launch();
    double readMs_ = 0;
    std::chrono::steady_clock::time_point tRequest_{};
    Painter pi_;
    P<ID3D11VertexShader> vsM_;
    P<ID3D11PixelShader> psM_;
    P<ID3D11DepthStencilState> dsM_;
    P<ID3D11BlendState> bl_;
    P<ID3D11VertexShader> vsC_;
    P<ID3D11PixelShader> psC_;
    P<ID3D11BlendState> blSum_;  // muzzle flash
    int fxVariant_ = 0;
    void effect(const std::string& action, const std::array<float, 3>& errors = {});
    Particles fx_;
    // Tracers: they live in the world, apart from the weapon, and leave from where the muzzle shows on the screen.
    Particles flying_;
    struct Flight {
        Vec3 to;
        bool alt;
        int shot;
    };
    std::vector<Flight> flights_;
    void launchFlights(const Particles::WhereIs& where, const Camera& cam, float fov);
    void drawAir(Renderer& v, const Camera& cam, const Light& light, const Vec3& air, float sunVisible, const Vec3& sun);
    std::vector<std::pair<std::string, std::array<float, 3>>> requestedFx_;
    std::map<std::string, float> livesFx_;  // effects still living their own time, and how much of it is left
    std::string actionFx_;
    float dtFx_ = 0, smokes_ = 0;
    bool smoking_ = false, newFx_ = true, finishedFx_ = false;
    int killFx_ = 1;  // kill number in the round, for its effect
    Recoil recoil_;
    ShotState state_;
    float aim_ = 0, tSight_ = 99;
    SightWay way_;
    float view_ = 0;  // where the weapon is in that way: 0 at the hip, 1 at the eye
    bool opens_ = false;
    P<ID3D11Buffer> cbTrace_;
    int level_ = 0, wanted_ = 0;
    unsigned seed_ = 0;

    struct Plumb {
        Vec3 d{0, 0, -1}, v, p, vp;
        bool isNew = true;
    } plumb_;

    void hang(float dt, const Matrix& bone, const Matrix& world, float (&exits)[2]);
    struct Spring : LookSpring { float weight[2][4]{}; } springs_[2];
    float looked_[2]{};
    bool newSpring_ = true, inAir_ = false;
    float tAir_ = 0, tGround_ = 99, air_ = 0, walks_ = 0, moves_ = 0, incl_[4]{};
    void applySway(float dt, float yaw, float tilt, bool onGround);
    void move(std::vector<Bone>& r) const;
    void hold(std::vector<Bone>& r, const std::vector<Bone>& clean) const;
    int carrier() const;  // bone of the arms the weapon follows
    bool twoHands() const;
    mutable const Package* ofHands_ = nullptr;
    mutable bool twoHands_ = false;
    float turnsOff(int type) const;
public:
    Vec3 hand() const;
private:
    float sightSwap() const;
    static float inLoop(const Anim& a, float t);
    bool wasCut_ = false;
    std::vector<SoundEvent*> attached_;
    int inspects_ = 0;  // presses of the inspection since the last swing: some knives change with each one
    std::string action_, shotAnim_ = names::kShoot, armShot_ = names::kShoot;
    bool aimingShot_ = false;
    int phase_ = 0;
    Trigger trigger_;
    bool slowed_ = false;  // the sight opened whole and has not closed whole yet
    float tAction_ = 0, tSound_ = 0, tShot_ = 99, tArmShot_ = 99, tStep_ = 0, tRest_ = 0, tIdle_ = 0, weight_ = 0, closes_ = 0,
        tStart_ = 0;
    bool full_ = false, wasFirePressed_ = false, wasAimPressed_ = false, wasInspectPressed_ = false;
    struct Running { float factor = 0, vel = 0, ang = 0; };
    std::vector<Running> running_;
    void run(float dt);
    struct Pendulum { std::vector<Vec3> where, before; };
    std::vector<Pendulum> pendulums_;
    Matrix previousOwner_{};
    const void* pendingOwner_ = nullptr;
    std::vector<float> turned_;
    void release(std::vector<Matrix>& g, const Matrix& world, float dt);

    // Visible bullets and magazines, and the ones that already left the weapon.
    struct Falling {
        int type = 0;
        Matrix m;
        Vec3 vel, axis;
        float rotates = 0, life = 0, t = 0;
        const Package* owner = nullptr;
    };

    std::vector<Falling> falling_;
    std::vector<int> eject_;
    // Another one was asked for: this one is already out of the hand. It neither acts nor sounds, so the new one always goes through
    // its whole equip before the first shot.
    Draw draw_ = Draw::Normal;  // the next one
    bool quick_ = false;  // the one being made: its time runs at its own pace
    bool leaving_ = false, away_ = false;  // away_: stored, not drawn until it is pulled out again
    void quiet(Sound& sound);
    int unseen_ = 0;  // pieces that only show up later, already drawn once with no size (see Particles::prepare)
    int shownBullets_ = 99;
    bool shownMagazine_ = true, shownHold_ = true;
    float tBanner_ = -1, tBannerShot_ = -1;
    std::string ofAction_;
    Matrix previousMagazine_{};
    bool hasPrevious_ = false;
    void notify(const std::string& action, float from, float until, bool end);
    void fall(float dt, const Matrix& space, const std::vector<Matrix>& ga, const Matrix& worldA, float smallest);
    bool transformPoint(const std::string& n, const std::vector<Matrix>& ga, Matrix& m) const;
    struct Sounding { SoundEvent* e; bool tail; };
    std::vector<Sounding> sounding_;
    std::vector<SoundEvent*> tails_;  // of actions that are over; only leaving the hand stops them
    void leaveTail(Sound& sound, SoundEvent& e);
    void zero();
    std::map<std::string, std::pair<int, int>> ammo_;  // ammo of each weapon already used in this life
    struct Mark { Vec3 p, n; };
    std::vector<Mark> marks_;
    size_t nextMark_ = 0;
};
