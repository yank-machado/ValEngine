// Points spread over the surface of a skinned model, to make it again out of something else. Independent of video.
#pragma once
#include "engine/physics/collision.h"
#include "engine/render/skeleton.h"
#include <cstdint>
#include <utility>
#include <vector>

// A place of the skin of a model, in the pose it was made in.
struct SkinPoint {
    Vec3 p, n;
    float u = 0, v = 0, size = 3;
    unsigned char bone[4]{};
    float weight[4]{};
    int material = 0;
};

// Points spread over triangles, one per cell of a grid and material. high: from there up (the face) the grid is finer.
class SkinSampler {
public:
    SkinSampler(float cell, float fine, float high) : cell_(cell), fine_(fine), high_(high) {}
    void add(const SkinPoint& a, const SkinPoint& b, const SkinPoint& c);
    std::vector<SkinPoint> take();
private:
    float cell_, fine_, high_;
    std::vector<std::pair<uint64_t, SkinPoint>> found_;
};

// Two materials in the same cell: only one of them. In the order of the materials.
std::vector<SkinPoint> onePerCell(std::vector<SkinPoint> points);
// Where each one is, and how it is turned, with the bones in these places.
std::vector<std::pair<Vec3, Quat>> onBones(const std::vector<SkinPoint>& points, const BoneMatrices& skin);
