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
    };

    void init();  // after the map was read and its scene made
    void reset();
    void step(const Who& who, float dt);
    void hit(const std::vector<Bullet>& bullets, const Damage& damage);
    void damage(int part, float amount) { rules_.damage(part, amount); }
    // view: what is on the screen; eye: of the player; key: the one that uses a switch
    void draw(GameHud& hud, const Player& player, const Vec3& eye, bool alive, const Camera& view, int key) const;
    const MapParts& rules() const { return rules_; }
private:
    void place();
    void play(const std::string& name, const Vec3& at, const Who& who, bool stops);

    Renderer& renderer_;
    Scene& scene_;
    Sound& sound_;
    Impacts& impacts_;
    MapCpu& map_;
    MapParts rules_;
};
