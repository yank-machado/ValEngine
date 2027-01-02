// The doors, the glass and the plates of the map as the player meets them: the key, the bullets, and what is seen and heard. Their rules
// are in game/maps/map_parts.h.
#pragma once
#include "app/game_hud/game_hud.h"
#include "engine/audio/sound.h"
#include "engine/render/scene.h"
#include "game/maps/map_parts.h"
#include "game/player/movement.h"
#include "game/weapons/impacts.h"
#include "game/weapons/weapon.h"
#include <functional>
#include <string>
#include <utility>
#include <vector>

class MapPartsPlay {
public:
    MapPartsPlay(Renderer& renderer, Scene& scene, Sound& sound, Impacts& impacts, MapCpu& map)
        : renderer_(renderer), scene_(scene), sound_(sound), impacts_(impacts), map_(map) {}

    // Who plays, in this frame.
    struct Who {
        const Player& player;
        Vec3 eye;
        float radius = 0;
        bool alive = true, uses = false;  // uses: the key was pressed now
        std::function<float(const Vec3& from)> side;  // from -1 (left) to 1 (right)
        std::function<void(const std::string& name, const Vec3& at)> onSound;  // of the tests
    };

    void init();  // after the map was read and its scene made
    void reset();
    struct Outcome {
        std::vector<size_t> crushed;  // of the ones given to step, who was under what fell
        std::vector<Vec3> noises;  // where something moved or broke
    };
    // there: everyone alive, who the doors that open by themselves wait for.
    Outcome step(const Who& who, const std::vector<MapParts::Body>& there, float dt);
    void follow(const Vec3& eye, const std::function<float(const Vec3& from)>& side);  // what sounds, as the player walks and turns
    Vec3 heardAt(int part, const Vec3& eye) const;
    void hit(const std::vector<Bullet>& bullets, const Damage& damage);
    void damage(int part, float amount) { rules_.damage(part, amount); }
    // view: what is on the screen; eye: of the player; key: the one that uses a switch. False when no switch is at hand.
    bool draw(GameHud& hud, const Player& player, const Vec3& eye, const Camera& view, int key) const;
    const MapParts& rules() const { return rules_; }
    MapParts& rules() { return rules_; }
private:
    void place();
    void play(const std::string& name, int part, const Who& who, bool stops);

    Renderer& renderer_;
    Scene& scene_;
    Sound& sound_;
    Impacts& impacts_;
    MapCpu& map_;
    MapParts rules_;
    std::vector<std::pair<int, size_t>> heard_;  // a part of the map and one of its sounds
};
