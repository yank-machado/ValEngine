#include "engine/render/skin_points.h"
#include <algorithm>
#include <cmath>
#include <unordered_set>

static float norm(const Vec3& v) { return std::sqrt(dot(v, v)); }
static Vec3 unit(const Vec3& v) { const float n = norm(v); return n > 1e-5f ? v * (1 / n) : Vec3{0, 0, 1}; }

void SkinSampler::add(const SkinPoint& a, const SkinPoint& b, const SkinPoint& c) {
    const float area = norm(cross(b.p - a.p, c.p - a.p)) / 2;
    const bool up = (a.p.z + b.p.z + c.p.z) / 3 > high_;
    const float cell = up ? fine_ : cell_;
    const int many = std::clamp(int(area / (cell * cell) * 5) + 1, 1, 4000);
    for (int k = 0; k < many; k++) {
        // a sequence that covers the triangle evenly
        float u = many == 1 ? 1 / 3.f : std::fmod(.5f + .7548777f * float(k), 1.f), v = many == 1 ? 1 / 3.f : std::fmod(.5f + .5698403f * float(k), 1.f);
        if (u + v > 1) u = 1 - u, v = 1 - v;
        const float w = 1 - u - v;
        SkinPoint r = w >= u && w >= v ? a : u >= v ? b : c;  // the bones are those of the closest corner
        r.p = a.p * w + b.p * u + c.p * v;
        r.n = unit(a.n * w + b.n * u + c.n * v);
        r.u = a.u * w + b.u * u + c.u * v;
        r.v = a.v * w + b.v * u + c.v * v;
        r.size = cell;
        const auto at = [&](float x) { return uint64_t(int64_t(std::floor(x / cell)) + 2048) & 0xFFF; };
        found_.emplace_back(at(r.p.x) | at(r.p.y) << 12 | at(r.p.z) << 24 | uint64_t(r.material & 0xFF) << 36 | uint64_t(up) << 44, r);
    }
}

std::vector<SkinPoint> SkinSampler::take() {
    std::unordered_set<uint64_t> seen;
    std::vector<SkinPoint> r;
    for (auto& [key, p] : found_) {
        if (!seen.insert(key).second) continue;
        for (float* x : {&p.p.x, &p.p.y, &p.p.z}) *x = (std::floor(*x / p.size) + .5f) * p.size;
        r.push_back(p);
    }
    found_.clear();
    return r;
}

std::vector<SkinPoint> onePerCell(std::vector<SkinPoint> points) {
    std::unordered_set<uint64_t> seen;
    std::erase_if(points, [&](const SkinPoint& s) {
        const auto at = [&](float x) { return uint64_t(int64_t(std::floor(x / s.size)) + 2048) & 0xFFF; };
        return !seen.insert(at(s.p.x) | at(s.p.y) << 12 | at(s.p.z) << 24 | uint64_t(s.size < 2.5f) << 36).second;
    });
    std::stable_sort(points.begin(), points.end(), [](const SkinPoint& a, const SkinPoint& b) { return a.material < b.material; });
    return points;
}

std::vector<std::pair<Vec3, Quat>> onBones(const std::vector<SkinPoint>& points, const BoneMatrices& skin) {
    std::vector<Quat> turns(kMaxBones);
    std::vector<char> known(kMaxBones);
    std::vector<std::pair<Vec3, Quat>> r;
    r.reserve(points.size());
    for (const SkinPoint& s : points) {
        Vec3 p;
        size_t most = 0;
        float all = 0;
        for (size_t k = 0; k < 4; k++) {
            if (s.weight[k] <= 0 || s.bone[k] >= kMaxBones) continue;
            p = p + transformPoint(s.p, skin[s.bone[k]]) * s.weight[k];
            all += s.weight[k];
            if (s.weight[k] > s.weight[most]) most = k;
        }
        const size_t b = std::min<size_t>(s.bone[most], kMaxBones - 1);
        if (!known[b]) known[b] = 1, turns[b] = spinOf(skin[b]);
        r.emplace_back(all > .01f ? p * (1 / all) : transformPoint(s.p, skin[b]), turns[b]);
    }
    return r;
}
