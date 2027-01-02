#include "game/mods/map_props.h"
#include <algorithm>
#include <cmath>
#include <map>

namespace {
    float norm(const Vec3& v) { return std::sqrt(dot(v, v)); }
    Vec3 placed(const float* k, const Vec3& p) {
        return {p.x * k[0] + p.y * k[4] + p.z * k[8] + k[12], p.x * k[1] + p.y * k[5] + p.z * k[9] + k[13], p.x * k[2] + p.y * k[6] + p.z * k[10] + k[14]};
    }
    // What can be held in the eye as one thing: not a wall, not a sheet, not a screw.
    bool isObject(const Vec3& size) {
        float s[3]{size.x, size.y, size.z};
        std::sort(s, s + 3);
        return s[0] >= 4 && s[1] >= 12 && s[2] >= 18 && s[2] <= 420 && s[1] <= 300;
    }
}

void MapProps::take(const MapCpu& map) {
    list.clear();
    corners_.clear();
    materials = map.materials;
    for (MaterialCpu& a : materials)
        for (float& t : a.tint) t *= 3.2f * std::clamp(a.x[4], 0.f, 4.f) * (1 - std::clamp(a.x[5], 0.f, .9f));
    std::vector<bool> moves(map.pieces.size());
    for (const PartCpu& p : map.parts) {
        for (const PartCpu::Piece& i : p.pieces) moves[size_t(i.index)] = true;
        for (const PartCpu::Switch& s : p.switches)
            for (const int i : {s.lamp, s.lever})
                if (i >= 0) moves[size_t(i)] = true;
    }
    struct Bounds { Vec3 low, high; };
    std::vector<Bounds> bounds;
    for (const MeshCpu& a : map.meshes) {
        Bounds b{{1e9f, 1e9f, 1e9f}, {-1e9f, -1e9f, -1e9f}};
        for (const Vertex& v : a.v) {
            b.low = {std::min(b.low.x, v.p.x), std::min(b.low.y, v.p.y), std::min(b.low.z, v.p.z)};
            b.high = {std::max(b.high.x, v.p.x), std::max(b.high.y, v.p.y), std::max(b.high.z, v.p.z)};
        }
        bounds.push_back(b);
    }
    for (size_t i = 0; i < map.pieces.size(); i++) {
        const PieceCpu& p = map.pieces[i];
        const MeshCpu& a = map.meshes[size_t(p.mesh)];
        if (moves[i] || a.v.empty() || a.i.empty() || a.i.size() > 90000) continue;
        const auto shows = [&](int material) {
            if (material < 0 || size_t(material) >= p.materials.size()) return false;
            const int mode = materials[size_t(p.materials[size_t(material)])].mode;
            return mode == 1 || mode == 2;
        };
        const auto hasEffect = std::any_of(p.materials.begin(), p.materials.end(), [&](int k) { return materials[size_t(k)].mode >= 4; });
        if (hasEffect || std::none_of(a.s.begin(), a.s.end(), [&](const SectionCpu& s) { return shows(s.material); })) continue;
        const Bounds& b = bounds[size_t(p.mesh)];
        Prop q;
        q.low = {1e9f, 1e9f, 1e9f}, q.high = {-1e9f, -1e9f, -1e9f};
        for (int k = 0; k < 8; k++) {
            const Vec3 c = placed(p.m, {k & 1 ? b.high.x : b.low.x, k & 2 ? b.high.y : b.low.y, k & 4 ? b.high.z : b.low.z});
            q.low = {std::min(q.low.x, c.x), std::min(q.low.y, c.y), std::min(q.low.z, c.z)};
            q.high = {std::max(q.high.x, c.x), std::max(q.high.y, c.y), std::max(q.high.z, c.z)};
        }
        if (!isObject(q.high - q.low)) continue;
        q.piece = int(i);
        q.mesh = p.mesh;
        std::copy(p.m, p.m + 16, q.m);
        q.materials = p.materials;
        q.middle = (q.low + q.high) * .5f;
        q.radius = norm(q.high - q.low) * .5f;
        q.name = a.name;
        list.push_back(std::move(q));
    }
}

const std::vector<SkinPoint>& MapProps::corners(const Prop& p) {
    const auto [at, isNew] = corners_.try_emplace(p.mesh);
    if (isNew && read) at->second = read(p.piece);
    return at->second;
}

int MapProps::aim(const Vec3& from, const Vec3& dir, float& until) {
    int found = -1;
    for (size_t i = 0; i < list.size(); i++) {
        const Prop& p = list[i];
        const Vec3 d = p.middle - from;
        const float along = dot(d, dir);
        if (along < -p.radius || along - p.radius > until || dot(d, d) - along * along > p.radius * p.radius) continue;
        const std::vector<SkinPoint>& c = corners(p);
        for (size_t k = 0; k + 2 < c.size(); k += 3) {
            const Vec3 a = placed(p.m, c[k].p), e = placed(p.m, c[k + 1].p) - a, f = placed(p.m, c[k + 2].p) - a, h = cross(dir, f);
            const float det = dot(e, h);
            if (std::fabs(det) < 1e-6f) continue;
            const Vec3 s = from - a, q = cross(s, e);
            const float u = dot(s, h) / det, v = dot(dir, q) / det, t = dot(f, q) / det;
            if (u < 0 || v < 0 || u + v > 1 || t < 1 || t >= until) continue;
            until = t;
            found = int(i);
        }
    }
    return found;
}

Vec3 MapProps::base(int which) const {
    const Prop& p = list[size_t(which)];
    return {p.middle.x, p.middle.y, p.low.z};
}

std::vector<SkinPoint> MapProps::points(int which) {
    const Prop& p = list[size_t(which)];
    const Vec3 from = base(which);
    std::vector<SkinPoint> all = corners(p);
    std::vector<SkinPoint> corners;
    float area = 0;
    for (size_t k = 0; k + 2 < all.size(); k += 3) {
        const int m = all[k].material;
        if (m < 0 || size_t(m) >= p.materials.size()) continue;
        const int global = p.materials[size_t(m)], mode = materials[size_t(global)].mode;
        if (mode != 1 && mode != 2) continue;
        for (size_t e = k; e < k + 3; e++) {
            all[e].p = placed(p.m, all[e].p) - from;
            all[e].material = global;
            corners.push_back(all[e]);
        }
        area += norm(cross(all[k + 1].p - all[k].p, all[k + 2].p - all[k].p)) / 2;
    }
    const float cell = std::clamp(std::sqrt(area / 8000), 1.2f, 9.f);
    SkinSampler sampler(cell, cell, 1e9f);
    for (size_t k = 0; k + 2 < corners.size(); k += 3) sampler.add(corners[k], corners[k + 1], corners[k + 2]);
    return sampler.take();
}
