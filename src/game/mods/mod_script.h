// The code of a mod, running. Each one has a Lua of its own, which cannot open files, run programs or use the network, and with a limit of
// time and of memory: when it breaks, or takes too long, it stops alone and the game goes on. What it can do to the game is in ModHost,
// which the application answers, and nothing else.
#pragma once
#include "engine/physics/collision.h"
#include "engine/render/skeleton.h"
#include "engine/render/skin_points.h"
#include "game/mods/mod_file.h"
#include <array>
#include <deque>
#include <functional>
#include <map>
#include <memory>

struct lua_State;

struct ModPaint {
    unsigned color = 0xFFFFFFFF;  // 0xRRGGBBAA
    unsigned color2 = 0;      // of the bottom of a rect; 0: the same
    float round = 0, angle = 0;  // corners of a rect; degrees an image is turned
    bool through = false;     // in the world: also seen behind walls
    float size = 14, thick = 0;   // thick: of a line; 0: filled
    int align = 0;                // 0 left, 1 center, 2 right
    std::string font = "regular";
};

// What a mod can change in how the game works, by its name in rules.set. With several mods, the ones that multiply go one over the other.
struct ModRule {
    enum Kind { Times, Switch, Number } kind;
    const char* name;
    float standard, least, most;
};
enum ModRuleId { RuleSpeed, RuleGravity, RuleJump, RuleDamage, RuleHeadshot, RuleFireRate, RuleRecoil, RuleSpread, RuleReload, RuleHurt, RuleTime, RuleFov, RuleBotSpeed,
    RuleBotReaction, RuleBotSpread, RuleBotRespawn, RuleInfiniteAmmo, RuleInfiniteReserve, RuleInvincible, RuleNoHud, RuleNoCrosshair, RuleNoWeapon, RulePeaceful, RuleBots,
    RuleThirdPerson, RuleOwnMovement, RuleNoFire, RuleCrouchHeight, RuleCrouchSpeed, RuleOverlooked, RuleNoBody, RuleAcceleration, RuleFriction,
    RuleAirControl, RuleBotHealth, RuleMuteWeapon, RuleNoBanner, kModRules };
extern const std::array<ModRule, kModRules> kModRuleInfos;
using ModRules = std::array<float, kModRules>;
ModRules standardRules();
void joinRules(ModRules& all, const ModRules& one);

// How a 3D model of a mod is drawn.
struct ModLook {
    std::string part;                // empty: all of it
    Vec3 tint{1, 1, 1};
    std::vector<std::pair<std::string, float>> glow;  // how much each material that has light of its own gives; the others, as they are
    enum On { Map, Eyes, Weapon } on = Map;  // the place goes over the eyes of the body of the player, or over the weapon in the hands
};

// The body of the player sitting or holding on to something, in the place it is given with.
struct ModPose {
    Vec3 seat, hand[2], along[2], foot[2];  // the left one first; along: what each hand closes around, away from the middle
    float bend = .6f, side = 0, look = 0, nod = 0;  // radians: the back to the front, the body to the right, the head to the right and up
};

class ModHost {
public:
    virtual ~ModHost() = default;
    struct Player {
        Vec3 pos, vel, drawn;  // drawn: where it is in this image, between two steps
        float health = 0, yaw = 0, pitch = 0, eye = 0;  // eye: its height on the map
        float recoilYaw = 0, recoilPitch = 0;  // degrees the next bullet goes away from the view
        float spread = 0;  // and how far from there it may fall
        bool alive = false, onGround = false;
        bool crouched = false, reloading = false;
        float aiming = 0;
        std::string weapon;
        int ammo = 0, magazine = 0, reserve = 0;
    };
    struct Bot {
        int id = 0;
        Vec3 pos, head, vel;
        float health = 0, yaw = 0;
        std::string name, weapon;
        bool sees = false, arrived = false;  // arrived: where it was told to go
    };
    struct Score {
        int kills = 0, deaths = 0, shots = 0, hits = 0, headshots = 0;
        double seconds = 0;
    };

    virtual double time() = 0;
    virtual std::string map() = 0;
    virtual float fps() = 0;
    virtual void restart() = 0;
    virtual void send(const ModFile& who, const std::string& name, const ModValue& value) = 0;  // to on_message of every mod
    virtual Score score() = 0;
    virtual void say(const ModFile& who, const std::string& text) = 0;

    virtual Player player() = 0;
    virtual void setHealth(float health) = 0;
    virtual void hurt(float damage) = 0;  // the player, who may die of it
    virtual void push(const Vec3& speed) = 0;
    virtual void teleport(const Vec3& to) = 0;
    virtual void look(float yaw, float pitch) = 0;  // radians
    virtual void drive(const Vec3& pos, const Vec3& vel, bool onGround) = 0;  // where it is after this step, with the rule own_movement
    virtual float between() = 0;  // the part of a step that has passed since the last one, for who draws
    virtual void pose(const Matrix& place, const ModPose& p) = 0;  // in this image

    virtual std::string mesh(const ModFile& who, const std::string& name, const std::filesystem::path& file, const Matrix& place, const ModLook& look) = 0;  // why not, or empty
    virtual void shadow(const Matrix& place, float dark) = 0;

    // Points over the surface of a thing, and many little blocks in one image: in its colors, or in any other.
    struct PointSource {
        enum Kind { Player, Bot, Object, Weapon } kind = Player;
        int id = 0;         // of the bot or of the object
        std::string name;   // of the weapon
    };
    struct Points {
        std::vector<SkinPoint> list;
        Vec3 size;
        virtual ~Points() = default;
    };
    struct Spot { Vec3 p; Quat q; };
    struct Piece { Vec3 p; float size = 1; Quat q; float u = 0, v = 0, glow = 0, shade = 1; Vec3 color{1, 1, 1}; float unused = 0; };
    struct Pieces {
        std::shared_ptr<Points> model;  // whose colors they have; null: only theirs. One piece for each point, in the same order
        std::vector<Piece> list;
        bool glass = false;
        Vec3 light{.25f, .8f, 1};  // the color of the glow
        float strong = 0, clear = 0;  // of the glass; how close to the eye nothing is drawn
    };
    virtual int points(const ModFile& who, const PointSource& from, std::shared_ptr<Points>& out) = 0;  // 1: done; 0: ask again in the next frame; -1: it cannot
    virtual bool onBody(const Points& p, float spread, std::vector<Spot>& out) = 0;  // on the body of the player, from its feet. false: it has no bones
    virtual void pieces(Pieces&& p) = 0;
    virtual bool whole(const std::shared_ptr<Points>& p, const Vec3& at) = 0;  // the thing itself
    struct Object { int id = -1; Vec3 at, size; };  // at: the middle of its underside
    virtual Object object(const Vec3& from, const Vec3& to) = 0;  // the loose one of the map that a line meets first
    virtual int doubting() = 0;  // the bots that stare at what overlooked hides

    virtual std::vector<Bot> bots() = 0;
    virtual void hurtBot(int id, float damage) = 0;
    virtual bool setBotHealth(int id, float health) = 0;
    virtual void pushBot(int id, const Vec3& speed) = 0;
    virtual void teleportBot(int id, const Vec3& to) = 0;
    virtual void stunBot(int id, float seconds) = 0;
    virtual int aimedBot(float& distance) = 0;  // -1: none
    struct Call { Vec3 at; std::optional<float> yaw; std::string weapon; float health = 0; };  // empty and 0: as the others
    virtual int callBot(const Call& c) = 0;  // its id; -1: there is no place for it, or the drill has its own
    virtual void dismissBot(int id) = 0;
    virtual bool armBot(int id, const std::string& weapon) = 0;
    struct Order {
        std::optional<Vec3> go, at, look;  // go: on foot, around the walls; at: exactly there, now
        float forward = 0, side = 0, speed = 1;  // without go: -1 to 1, from where it looks
        bool still = false, crouch = false, walk = false, jump = false;
        enum { AsItWants, Never, Always } fire = AsItWants;
    };
    virtual bool order(int id, const Order* o) = 0;  // null: on its own again. false: it is not there, or there is no way
    virtual std::vector<std::string> bones() = 0;
    virtual std::optional<Matrix> bone(int id, const std::string& name) = 0;

    virtual std::vector<std::string> weapons() = 0;
    virtual bool giveWeapon(const std::string& name) = 0;  // false: it was not read from the game yet, or there is no such weapon
    virtual void setAmmo(int magazine, int reserve) = 0;   // -1: as it is
    using Numbers = std::map<std::string, float>;
    virtual Numbers stats(const std::string& weapon) = 0;  // empty: nobody knows it
    virtual bool changesStat(const std::string& name) = 0;
    virtual void changeStats(const ModFile& who, const std::string& weapon, const Numbers& to) = 0;  // all it changes in that one
    struct Shot { Vec3 from, dir; std::string weapon; float damage = 1; bool through = false; };  // damage: times the one of the weapon
    virtual bool shoot(const Shot& s) = 0;  // false: nobody knows that weapon

    // A solid box of the map, until its mod goes.
    struct Block {
        Matrix place{1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};  // of the middle of its underside
        Vec3 size{100, 100, 100}, color{.5f, .5f, .5f};
        float glow = 0;
        bool hidden = false;
        enum { Everything = 0, People = 1, Bullets = 2, Nothing = 3 } stops = Everything;
    };
    static constexpr int kBlocks = 512;
    virtual int block(const ModFile& who, int id, const Block& b) = 0;  // id 0: a new one. 0: there are too many
    virtual const Block* blockOf(const ModFile& who, int id) = 0;
    virtual void dropBlock(const ModFile& who, int id) = 0;

    struct Ray { bool found = false; Vec3 at, normal; };
    virtual Ray ray(const Vec3& from, const Vec3& to, bool solid) = 0;  // solid: what stops a person, also when it is not seen
    struct Touch { bool found = false; float depth = 0; Vec3 normal; };
    virtual Touch touch(const Vec3& feet, float radius, float height) = 0;  // the deepest thing inside a standing capsule
    virtual void effect(bool blood, const Vec3& at) = 0;
    virtual bool soundAt(const ModFile& who, const std::filesystem::path& file, const Vec3& at, float volume) = 0;

    struct View { Vec3 eye; float yaw = 0, pitch = 0, fov = 0; };  // fov: degrees across; 0: the one of the game
    virtual View view() = 0;
    virtual void setView(const View* v) = 0;  // null: the one of the player again
    virtual void shake(float strength) = 0;

    virtual bool clear(const Vec3& from, const Vec3& to) = 0;  // nothing of the map between them
    virtual bool onScreen(const Vec3& at, float& x, float& y) = 0;

    virtual bool down(const std::string& action) = 0;  // one of the game, such as "fire"
    virtual bool rawDown(int key) = 0;
    virtual std::string keyOf(const std::string& action) = 0;  // what the player has to press for it
    virtual void press(const std::string& action) = 0;  // as if the player did, in this frame
    virtual void stop(const std::string& action) = 0;   // in this frame the game does not see it
    virtual void mouse(float& x, float& y, int& wheel) = 0;

    virtual bool sound(const ModFile& who, const std::filesystem::path& file, float volume) = 0;
    virtual int loop(const ModFile& who, const std::filesystem::path& file) = 0;  // silent, until it is shaped; 0: it cannot be played
    virtual void shapeLoop(const ModFile& who, int id, float volume, float pitch) = 0;
    virtual void endLoop(const ModFile& who, int id) = 0;
    struct Music { bool plays = false, ended = false; double time = 0, duration = 0; float beat = 0; std::string error; };
    virtual void playMusic(const ModFile& who, const std::filesystem::path& file) = 0;  // empty: none
    virtual void shapeMusic(const ModFile& who, float volume, bool paused) = 0;
    virtual Music music(const ModFile& who) = 0;
    virtual bool cue(const std::string& name) = 0;  // a sound of the menus

    virtual float width() = 0;
    virtual float textWidth(const std::string& text, const ModPaint& p) = 0;
    virtual void text(const std::string& text, float x, float y, const ModPaint& p) = 0;
    virtual void rect(float x, float y, float w, float h, const ModPaint& p) = 0;
    virtual void circle(float x, float y, float r, const ModPaint& p) = 0;
    virtual void polygon(const std::vector<float>& xy, const ModPaint& p) = 0;
    virtual void arc(float x, float y, float r, float from, float to, const ModPaint& p) = 0;  // degrees, from the top and to the right
    virtual void line(float x1, float y1, float x2, float y2, const ModPaint& p) = 0;
    virtual bool image(const ModFile& who, const std::string& name, const std::filesystem::path& file, float x, float y, float w, float h, const ModPaint& p) = 0;
};

class ModScript {
public:
    static constexpr size_t kMemory = 64 << 20, kSaved = 200, kTextSaved = 32768;
    static constexpr int kPaints = 5000, kMeshes = 200, kPieces = 16384, kManyPieces = 65536;  // in each image; kPieces: in each call
    double limit = .25;  // seconds each call can take

    ModScript(ModFile file, ModHost& host, ModChoices& choices);
    ~ModScript();
    ModScript(const ModScript&) = delete;

    bool start();  // runs main.lua and on_start
    bool check();  // only reads main.lua, to know if it is well written
    bool runs() const { return running_; }
    using Fields = std::vector<std::pair<const char*, ModValue>>;
    void event(const char* name, const std::vector<ModValue>& values = {}, const Fields& table = {});  // table: one more value, when it is not empty
    // Before something happens. The function may change what is in the table, and the list called many inside it, whose new lines begin as blank;
    // false when it says that it does not happen.
    struct Question { Fields table; const char* many = nullptr; std::vector<Fields> list; Fields blank; };
    static constexpr size_t kList = 64;
    bool ask(const char* name, Question& q);
    void update(float dt);  // the timers and on_update
    void draw();            // on_draw
    void press(const std::string& key, bool down);  // one of its keys
    void release();  // the game stopped: on_pause, and it holds nothing anymore

    const ModFile file;
    std::string error;  // why it stopped
    std::deque<std::string> log;  // what it printed
    ModRules rules = standardRules();
    bool grabs = false;   // the mouse and the buttons of the weapon are its own
    bool keeps = false;   // it asked to save something: whoever owns the choices writes them

private:
    friend struct ModApi;
    bool open();
    bool call(int values, int results = 0);  // the function and its values are on the stack
    void fail(const std::string& why);
    struct Timer { int id; double at, every; int function; };
    ModHost& host_;
    ModChoices& choices_;
    void* heap_ = nullptr;  // all the memory of the mod, and nothing else
    lua_State* l_ = nullptr;
    size_t memory_ = 0;
    double until_ = 0, clock_ = 0;
    bool running_ = false, drawing_ = false;
    bool views_ = false;  // the camera is where it put it
    bool cursor_ = false, wasFire_ = false, clicks_ = false, holds_ = false;  // of the windows of the mod
    float cursorX_ = 960, cursorY_ = 540;
    std::string slides_;  // the slider being held
    int paints_ = 0, meshes_ = 0, pieces_ = 0, nextTimer_ = 1, depth_ = 0;
    std::map<int, std::shared_ptr<ModHost::Points>> points_;  // what its code still holds
    int nextPoints_ = 1;
    std::vector<Timer> timers_;
    std::map<std::string, bool> keys_;
};
