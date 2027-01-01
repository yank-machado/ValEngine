// The pixels of a map, over the image: where the angles around the player open, found by themselves, and the ones the player marked, with
// the place to stand and the point to aim at. The search is in game/maps/openings.h and the file in game/maps/pixel_marks.h.
#pragma once
#include "app/game_hud/hud_art.h"
#include "engine/render/renderer.h"
#include "game/maps/openings.h"
#include "game/maps/pixel_marks.h"
#include "game/player/movement.h"
#include <optional>
#include <string>
#include <vector>

class PixelsPlay {
public:
    void open(const std::filesystem::path& file) { marks_.open(file); }
    // The search goes on for a moment of the frame. ways: null while they are not known yet
    void look(const World& world, const Ways* ways, const Vec3& eye, double time);
    void forget() { openings_.clear(); }
    // What happened, to tell the player; good: false when nothing was marked.
    struct Told {
        std::string text;
        bool good = true;
    };
    Told mark(const World& world, const Player& player, const Camera& view);
    void draw(HudArt& art, const World& world, const Camera& view, float aspect, const Vec3& feet, bool opens, bool marked);
    size_t found() const { return openings_.found().size(); }
private:
    Openings openings_;
    PixelMarks marks_;
    double looked_ = 0;
};
