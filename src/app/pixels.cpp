#include "app/pixels.h"
#include "app/frame_clock.h"
#include <algorithm>
#include <cmath>

namespace {
    // the orange of what comes out, as in the editor of drills, and the yellow of what is of the player
    constexpr HudColor kOpens{1, .3916f, 0}, kMine{.7991f, .8388f, .1845f}, kShade{0, 0, 0, .6f};
    constexpr double kEachFrame = .0004, kAgain = .5;  // s: of a frame for the search; until what moved in the map is noticed
    constexpr float kSeenFrom = 3000;  // cm: a place to stand is not shown from farther away

    ImU32 faded(const HudColor& c, float k) { return c.faded(k).packed(); }

    struct Painter {
        ImDrawList* dl;
        ImVec2 screen;
        float unit, mv[16];

        bool at(const Vec3& p, ImVec2& s) const {
            const float w = mv[12] * p.x + mv[13] * p.y + mv[14] * p.z + mv[15];
            if (w < 10) return false;
            s = {(1 + (mv[0] * p.x + mv[1] * p.y + mv[2] * p.z + mv[3]) / w) * screen.x / 2,
                (1 - (mv[4] * p.x + mv[5] * p.y + mv[6] * p.z + mv[7]) / w) * screen.y / 2};
            return true;
        }
        // dark around it, to be seen over any wall
        void line(ImVec2 a, ImVec2 b, const HudColor& color, float k, float width) const {
            dl->AddLine(a, b, faded(kShade, k), (width + 2) * unit);
            dl->AddLine(a, b, faded(color, k), width * unit);
        }
        void ring(const Vec3& c, float radius, const HudColor& color, float k, float width) const {
            constexpr int kSides = 32;
            ImVec2 a, b;
            for (int i = 0; i < kSides; i++) {
                const float p = 6.2831853f * float(i) / kSides, q = 6.2831853f * float(i + 1) / kSides;
                if (at(c + Vec3{std::cos(p), std::sin(p), 0} * radius, a) && at(c + Vec3{std::cos(q), std::sin(q), 0} * radius, b)) line(a, b, color, k, width);
            }
        }
    };
}

void PixelsPlay::look(const World& world, const Ways* ways, const Vec3& eye, double time) {
    if (!ways || ways->empty()) return;
    if (!openings_.busy() && time - looked_ > kAgain) openings_.again();
    if (openings_.busy()) looked_ = time;
    constexpr int kAtOnce = 16;  // rays between two looks at the clock
    const double began = now();
    do openings_.step(world, *ways, eye, kAtOnce);
    while (openings_.busy() && now() - began < kEachFrame);
}

PixelsPlay::Told PixelsPlay::mark(const World& world, const Player& player, const Camera& view) {
    constexpr float kFar = 15000, kNothing = 3000;  // kNothing: how far the point is when the crosshair is on the sky
    if (!player.onGround) return {"Stand on the floor to mark a pixel", false};
    const Vec3 dir{std::cos(view.yaw) * std::cos(view.tilt), std::sin(view.yaw) * std::cos(view.tilt), std::sin(view.tilt)};
    const RayHit hit = world.raycast(view.eye, view.eye + dir * kFar);
    const auto many = [&] { return " (" + std::to_string(marks_.all().size()) + " on this map)"; };
    switch (marks_.toggle({player.pos, view.eye + dir * (hit.found ? kFar * hit.t : kNothing), player.height < MovementSettings{}.height - 1}, view.eye)) {
        case PixelMarks::Change::Added: return {"Pixel marked" + many()};
        case PixelMarks::Change::Removed: return {"Pixel taken out" + many()};
        case PixelMarks::Change::Full: return {"This map has too many pixels: take one out first", false};
        default: return {"Could not save the pixel in the pixels folder", false};
    }
}

void PixelsPlay::draw(HudArt& art, const World& world, const Camera& view, float aspect, const Vec3& feet, bool opens, bool marked) {
    const ImVec2 screen = ImGui::GetIO().DisplaySize;
    Painter p{art.list(), screen, screen.y / 1080, {}};
    cameraMatrix(view, aspect, p.mv);
    const auto label = [&](ImVec2 at, const std::string& text, const HudColor& color, float k) {
        art.centered(HudArt::Medium, 10, {at.x / p.unit, at.y / p.unit}, text, color.faded(k), kShade.faded(k));
    };
    if (opens)
        for (const Opening& o : openings_.found()) {
            ImVec2 head, top, low;
            if (!p.at(o.head, head) || !p.at(o.head + Vec3{0, 0, 22}, top) || !p.at(o.head - Vec3{0, 0, 45}, low)) continue;
            // the far ones are as small as a head is from there, but never too small to be seen
            const float k = std::clamp(1.15f - o.away / Openings::kFar, .35f, 1.f), least = 7 * p.unit;
            top.y = std::min(top.y, head.y - least), low.y = std::max(low.y, head.y + least);
            p.line(top, low, kOpens, k, 2);
            // the tick is at the height of the head, on the side it comes out to
            const float tick = std::max(8 * p.unit, (low.y - top.y) * .35f);
            p.line(head, {head.x + (o.toLeft ? -tick : tick), head.y}, kOpens, k, 2);
            label({head.x, top.y - 10 * p.unit}, std::to_string(int(std::lround(o.away / 100))) + " m", kOpens, k);
        }
    if (!marked) return;
    for (const PixelMark& m : marks_.all()) {
        const Vec3 floor = m.feet + Vec3{0, 0, 3}, apart = floor - view.eye;
        const float away = std::sqrt(dot(apart, apart));
        const bool stands = PixelMarks::standsOn(m, feet);
        if (!stands && (away > kSeenFrom || world.raycast(view.eye, floor + Vec3{0, 0, 10}).found)) continue;
        const float k = stands ? 1.f : std::clamp(1.1f - away / kSeenFrom, .3f, .8f);
        p.ring(floor, PixelMarks::kStand * .6f, kMine, k, 1.6f);
        ImVec2 s;
        if (!stands) {
            if (p.at(m.feet + Vec3{0, 0, 60}, s)) label(s, "PIXEL", kMine, k);
            continue;
        }
        if (!p.at(m.aim, s)) continue;
        const float r = 9 * p.unit;
        p.line({s.x, s.y - r * 2.4f}, {s.x, s.y - r}, kMine, 1, 2);
        p.line({s.x, s.y + r}, {s.x, s.y + r * 2.4f}, kMine, 1, 2);
        art.diamond({s.x / p.unit, s.y / p.unit}, 9, kShade, false);
        art.diamond({s.x / p.unit, s.y / p.unit}, 8, kMine, false);
        if (m.crouched) label({s.x, s.y + r * 3.4f}, "CROUCHED", kMine, 1);
    }
}
