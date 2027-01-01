// What is seen and heard of the abilities of the player: the hands and what they hold, the effects and the sounds. It plays the events of
// an AbilityKit by their names; what each one does comes from the file of the agent (tools/extractor/Weapons/Weapon.Abilities.cs).
#pragma once
#include "engine/audio/sound.h"
#include "engine/render/ball_paint.h"
#include "game/abilities/ability_kit.h"
#include "game/spike/spike_view.h"
#include "game/weapons/look_spring.h"
#include <filesystem>
#include <memory>

class AbilityView {
public:
    static constexpr const char* kVersion = "TRJ4";
    using Ear = SpikeView::Ear;
    using Frame = SpikeView::Frame;
    bool init(Renderer& v, const std::filesystem::path& file, std::string& error);
    bool isReady() const { return data_ != nullptr; }
    void forget();  // another agent

    // Once per frame. sound: null without any. alpha: between the last two steps
    void update(AbilityKit& kit, Sound* sound, const Ear& ear, float alpha);
    void quiet(Sound* sound);  // stops what goes on, and forgets what was happening
    void play(const std::string& event, Sound* sound, const Ear& ear, int id = 0, const Vec3& at = {}, float strength = 1,
        const Vec3& way = {});  // way: of what was thrown
    void flies(int which, const Vec3& to, bool sticks);  // what was held goes there, and stays when it hits a wall

    // What the agent says of its abilities, and how the game lets it be heard.
    struct Line {
        std::shared_ptr<SoundEvent> sound;
        int priority = 0;
        float delay = 0, patience = 0;  // seconds: before it, and waiting for the mouth to be free
    };
    std::vector<Line> said;  // whoever reads them empties the list

    void draw(Renderer& v, const Frame& f, const AbilityKit& kit, const Vec3& feet);  // in the world
    // pace: the share of the speed of how the player moves; walks: slowly or crouched
    void drawHands(Renderer& v, const Frame& f, const Hands& hands, const AbilityKit& kit, float pace, bool walks, bool onGround);
    void drawOver(Renderer& v, const Frame& f);  // on the eyes of the player, over the hands
    std::string list() const;  // for the tests: what is playing
private:
    struct Clip;
    struct Data;
    const Clip* clip(const std::string& name) const;
    void start(const Clip* c);
    void effect(const std::string& name, int id, const Vec3& at, const Vec3& eye, const Vec3& way);
    void shape(const AbilityKit& kit, Sound& sound);
    void turnOff(const std::string& name, int id);
    void frame(Renderer& v, const Frame& f, const Camera& lens, float fov);
    bool fog(Renderer& v, const Frame& f, const AbilityKit& kit);
    std::shared_ptr<Data> data_;
    Painter pi_;
    Particles world_, mine_, held_;
    HandsPose handsPose_;
    std::unique_ptr<BallPaint> fog_;
    const Clip *now_ = nullptr, *next_ = nullptr;
    float t_ = 0;
    // What the hands do besides: how the player moves and how the camera turns.
    enum Going { Still, Jumping, Landing, Walking, Running, Ways };
    struct Sway {
        LookSpring springs[2];
        float weight[2][2][4]{};  // of each pose, on the arms and on what they hold
        float looked[2]{};
        float still = 0, steps = 0, inAir = 0, sinceGround = 99, air = 0, moves = 0, slow = 0;
        bool off = false;  // the ground
        int way = Still;
        float ways[Ways]{1}, waysFrom[Ways]{1}, sinceWay = 99;  // of what is held
    } sway_;
    bool drawn_ = false, newSway_ = true;
    float pace_ = 0;
    const char* holding(const AbilityKit& kit) const;  // the first word of the clips of what is in the hands
    void moves(const Frame& f, const AbilityKit& kit, float pace, bool walks, bool onGround);
    void besides(const AbilityKit& kit, std::vector<Bone>& arms, std::vector<Bone>& things) const;
    std::vector<Bone> armsFrom_, arms_, heldFrom_, heldPose_;  // from: what they were when the clip began
    std::vector<Matrix> places_;  // of each thing that is held, in the world
    int shown_ = 0;  // the last one thrown
    Vec3 left_;      // from where, seen from the eye
    struct Flight { int which; Vec3 from, to; float t = 0; bool launched = false, sticks = false; };
    std::vector<Flight> flights_;
    struct Sounding { int sound, id; Vec3 at; };
    std::vector<Sounding> sounding_;  // what goes on in the world
    struct Aside { int id; Vec3 off; };
    std::vector<Aside> asides_;  // what was thrown, and how far from it the left hand was
    Vec3 leftHand_;              // as the world sees it, in the last image
    struct Facing { int id; Vec3 at; };
    std::vector<Facing> facings_;  // what turns to who looks at it
};
