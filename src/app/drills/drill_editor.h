// The editor of drills, inside the map: the player flies, points at the floor and clicks. The bots marked are there, with their
// weapons, and the marks around them say where they look and where they come out. Every change is saved at once.
#pragma once
#include "app/game_hud/game_hud.h"
#include "engine/render/renderer.h"
#include "game/drills/attack_drill.h"
#include <array>
#include <filesystem>
#include <functional>
#include <vector>

class DrillEditor {
public:
    DrillEditor(DrillPlan plan, std::filesystem::path file) : plan(std::move(plan)), file(std::move(file)), rehearsal(this->plan.spots, this->plan.defense) {}
    DrillEditor(const DrillEditor&) = delete;

    DrillPlan plan;
    const std::filesystem::path file;
    Rehearsal rehearsal;
    Vec3 eye;
    const MapCpu* map = nullptr;
    bool failed = false;  // could not save
    std::optional<std::vector<BombSite>> sites;  // of this map, once they are known
    bool onSite(const Vec3& ground) const;

    struct Input {
        float dt = 0, yaw = 0, pitch = 0;
        float forward = 0, side = 0, up = 0;
        bool fast = false;
        std::function<bool(int)> isDown;  // by the code of the key, as in keys.h
    };
    void update(const Input& input, const World& world);
    void release() { wasDown_.fill(true), drag_ = Drag::None; }  // coming back from a menu: what is held does not count
    void save() { failed = !savePlan(plan, file); }
    struct Keys { int play, fast, up, down; };
    void draw(GameHud& hud, const Camera& view, float aspect, const Keys& keys) const;  // in drill_editor_view.cpp
private:
    static constexpr float kRing = 46;  // cm, of the mark of a bot
    void drawMarks(HudArt& art, const Camera& view, float aspect) const;
    void drawTitle(GameHud& hud) const;
    void drawCard(GameHud& hud) const;  // of the bot chosen, or how to begin
    void drawKeys(GameHud& hud, const Keys& keys) const;
    enum class Drag { None, New, Move, Look, Step };  // Step: a point of the path of the one chosen
    struct Aim {
        bool found = false, fits = false, low = false;  // low: only crouched
        Vec3 at, ground;
        int spot = -1;
    };
    Aim look(const Vec3& dir, const World& world) const;
    int stepAt(const Vec3& ground) const;  // of the path of the one chosen; -1: none there
    void checkPaths(const World& world);
    void remember();  // before a change
    void undo();
    DrillSpot* chosen() { return selected_ >= 0 && size_t(selected_) < plan.spots.size() ? &plan.spots[size_t(selected_)] : nullptr; }

    void refuse(const char* why) { refused_ = why, sinceRefused_ = 0; }
    std::string refused_;  // why the spike was not planted there
    float sinceRefused_ = 9;
    Aim aim_;
    int selected_ = -1, step_ = -1;
    Drag drag_ = Drag::None;
    bool moved_ = false;  // this drag already changed something
    Vec3 grabbed_, speed_;
    std::vector<DrillPlan> past_;
    std::array<bool, 260> wasDown_{};
    std::vector<float> shown_;  // of each mark: 1 in sight, less behind something
    std::vector<char> inSight_;
    size_t next_ = 0;
    struct Checked {
        DrillSpot as;  // when it was walked
        Vec3 start;
        std::optional<size_t> blocked;
    };
    std::vector<Checked> paths_;
};
