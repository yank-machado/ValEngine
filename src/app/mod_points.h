// The points that a mod asks for (world.points in docs/MODS.md), of the player, of a bot, an object of the map or a weapon, and what it
// draws with them. What moves the pieces is the code of the mod.
#pragma once
#include "engine/render/air_light.h"
#include "game/mods/map_props.h"
#include "game/mods/mod_script.h"
#include "game/mods/piece_view.h"
#include "game/weapons/weapon.h"
#include <memory>
#include <optional>

class App;
struct AgentBody;

class ModPoints {
public:
    explicit ModPoints(App& a) : app(a) {}
    MapProps objects;

    int make(const ModHost::PointSource& from, std::shared_ptr<ModHost::Points>& out);  // 1: done; 0: still being read; -1: it cannot
    bool posed(const ModHost::Points& p, float spread, std::vector<ModHost::Spot>& out);
    bool whole(const std::shared_ptr<ModHost::Points>& p, const Vec3& at);
    void newMap();  // after objects changed
    void forget();  // no mod runs any more

    // What was asked in this image.
    void clear() { pieces.clear(), wholes_.clear(), spread.reset(); }
    std::vector<ModHost::Pieces> pieces;
    std::optional<float> spread;  // the body of the player is followed: its hands are empty, and its arms are this open

    void beforeMap();  // an object drawn once more goes with the map
    void draw(const Camera& view, const Light& light, ID3D11ShaderResourceView* reflection, float dt);
private:
    struct Thing;
    int makeWeapon(const std::string& name, std::shared_ptr<ModHost::Points>& out);
    bool stillThere(const Thing& t) const;
    App& app;
    PieceView view_;
    bool asked3d_ = false;
    int map_ = 0, read_ = 0;  // which one is open, and how many weapons were read
    struct Whole { std::shared_ptr<Thing> what; Vec3 at; };
    std::vector<Whole> wholes_;
    Weapon weapon_;  // the last one read, with the skin it has in the loadout
    bool opened_ = false;
    std::string reads_;
    struct Sun { Vec3 from{1e9f, 0, 0}; float seen = 1, now = 1; };
    std::vector<Sun> suns_;  // of each call, in order
};
