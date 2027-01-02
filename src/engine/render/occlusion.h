// What is hidden behind the walls. The big triangles of the map are painted, by the processor, on a small depth image, and what is
// behind all of it does not need to be drawn. It is made for the camera of the frame itself: nothing appears late.
#pragma once
#include "engine/physics/collision.h"
#include <cstdint>
#include <utility>
#include <vector>

// A box turned any way: the center and half of each side.
struct TurnedBox { Vec3 center, half[3]; };

class Occlusion {
public:
    // The solid triangles of one piece, three corners each, turned as the ones of the map: who sees the back
    // of one sees through it. Call it once for each piece, in order, even with nothing.
    void addPiece(const std::vector<Vec3>& corners);
    // boxes: of each piece. shown: 1 for the pieces inside the view, and it leaves 0 for the hidden ones. width: of the real image
    void hide(const float vp[16], const Vec3& eye, float width, const std::vector<TurnedBox>& boxes, std::vector<char>& shown);
    size_t triangles() const { return area_.size(); }
private:
    static constexpr int kWide = 256, kHigh = 144, kParts = 4;

    struct Corner { float x, y, w; };

    // only in the lines from top until bottom, so that each part of the image has its own thread
    void paint(const Vec3* corners, int top, int bottom);
    bool isHidden(const TurnedBox& box, float width, int top = 0, int bottom = kHigh) const;
    Corner project(const Vec3& p, float one) const;

    std::vector<uint32_t> start_{0};  // of each piece, in triangles, the largest first
    std::vector<Vec3> corners_;
    std::vector<float> area_;
    std::vector<std::pair<float, uint32_t>> near_;  // distance and number of the pieces to paint
    std::vector<float> depth_;  // nearest wall of each point: 1 near, 0 far
    float vp_[16]{};
};
