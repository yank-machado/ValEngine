// What is seen and heard of the packs of life of the deathmatch, and where people start on each map. Everything comes from Deathmatch.dm
// (format in tools/extractor/Weapons/Weapon.Deathmatch.cs).
#pragma once
#include "game/deathmatch/deathmatch.h"
#include "game/spike/spike_view.h"
#include <map>

class DeathmatchView {
public:
    static constexpr const char* kVersion = "TRD1";
    bool init(Renderer& v, const std::filesystem::path& file, std::string& error);
    bool isReady() const { return data_ != nullptr; }
    std::vector<FreeStart> starts(const std::string& map) const;  // empty: the game has no deathmatch there
    // Once per frame. took: the player walked over one of them. sound: null without any
    void update(const Deathmatch& game, bool took, Sound* sound, const SpikeView::Ear& ear);
    void clear(Sound* sound);
    void draw(Renderer& v, const SpikeView::Frame& f);
private:
    enum Sounds { Creation, Loop, Pickup, kSounds };
    struct Data;
    std::shared_ptr<Data> data_;
    Painter pi_;
    Particles fx_;
    std::map<int, Vec3> seen_;  // the packs of the last frame
};
