// What is seen and heard of the spike: the model on the ground with its lights, the effects while it charges and when it explodes, and
// the device in the hands of whoever defuses it. Everything comes from Spike.spike (format in tools/extractor/Weapons/Weapon.Spike.cs).
#pragma once
#include "engine/audio/sound.h"
#include "game/bots/bot_renderer.h"
#include "game/spike/defuse.h"
#include "game/spike/spike.h"
#include "game/weapons/effects.h"
#include "game/weapons/hands.h"
#include <filesystem>
#include <functional>
#include <memory>

class SpikeView {
public:
    static constexpr const char* kVersion = "TRS2";
    bool init(Renderer& v, const std::filesystem::path& file, std::string& error);
    bool isReady() const { return data_ != nullptr; }
    BotRenderer::Held defuser() const;  // as the others see it
    std::vector<BombSite> sites(const std::string& map) const;

    struct Ear {
        Vec3 at;
        std::function<float(const Vec3& from)> side;  // from -1 (left) to 1 (right)
        float dt = 0;  // of the frame
    };
    // Once per frame. runs: false while its time stands still (countdown and menus), when it makes no sound. sound: null without any.
    void update(const Spike* spike, bool runs, Sound* sound, const Ear& ear);
    void show(const SpikeSpot& at);  // only the model: the editor
    void kills(Sound* sound, const Ear& ear, const std::vector<Vec3>& bots);  // the explosion; the middle of each one
    void killsPlayer(Sound* sound);

    struct Frame {
        const Camera& cam;
        const Light& light;
        Vec3 air;
        float sunVisible = 1;
        Vec3 sun;
        ID3D11ShaderResourceView* reflection = nullptr;
        float dt = 0;  // 0 while it is stopped
        bool leftHanded = false;
    };
    void draw(Renderer& v, const Frame& f);
    // The hands of the player on it. t: seconds since it began; leaves: seconds since it let go, or below 0
    static constexpr float kLeaves = Defuse::kLeaves;
    void drawHands(Renderer& v, const Frame& f, const Hands& hands, float t, float leaves, float progress);
    void lowerHands() { inHands_.clear(); }
private:
    enum Sounds { Beep, LongBeep, Stage1, Stage5 = Stage1 + 4, Charge, Explosion, Ring, DefuseStart, ShutDown, KillsPlayer, KillsBot, kSounds };
    struct Data;
    std::shared_ptr<Data> data_;
    Painter pi_;
    Particles fx_, inHands_;
    HandsPose handsPose_;
    void again();  // everything from the start
    void turnOff();
    std::vector<Bone> pose() const;
    void quiet(Sound* sound);
    void effect(Particles& where, const std::string& action);
    void frame(Renderer& v, const Frame& f, const Camera& lens, float fov);
    float distance(const Ear& ear) const;

    bool shown_ = false, sounding_ = false, red_ = false;
    Vec3 pos_;
    float yaw_ = 0;
    Spike::State state_ = Spike::Planted;
    float left_ = 0, defused_ = 0, idle_ = 0, pulse_ = 0, every_ = 1, sinceBeep_ = 9, sinceEnd_ = 0;
    int beeps_ = 0, stage_ = -1, holder_ = Spike::kNobody;
    bool longBeep_ = false;
    std::string beep_;  // the effect of the last one
};
