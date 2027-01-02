#include "engine/render/occlusion.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <emmintrin.h>
#include <execution>
#include <numeric>

namespace {
    constexpr float kNear = 5;  // the one of cameraMatrix
    constexpr float kSmallest = 1500;  // area of a triangle, in square centimeters, that is worth painting
    constexpr float kPieceSmallest = 40000;  // the same for all of the piece
    constexpr float kSeen = .002f;  // area of a triangle over the square of its distance, to paint it
    constexpr float kRoom = 1.003f;  // a wall never hides what touches it
}

void Occlusion::addPiece(const std::vector<Vec3>& corners) {
    std::vector<float> area(corners.size() / 3);
    for (size_t i = 0; i < area.size(); i++) {
        const Vec3 n = cross(corners[i * 3 + 1] - corners[i * 3], corners[i * 3 + 2] - corners[i * 3]);
        area[i] = std::sqrt(dot(n, n)) * .5f;
    }
    if (std::accumulate(area.begin(), area.end(), 0.f) >= kPieceSmallest) {
        std::vector<uint32_t> order;
        for (uint32_t i = 0; i < area.size(); i++)
            if (area[i] >= kSmallest) order.push_back(i);
        std::sort(order.begin(), order.end(), [&](uint32_t a, uint32_t b) { return area[a] > area[b]; });
        for (uint32_t i : order) {
            corners_.insert(corners_.end(), &corners[i * 3], &corners[i * 3] + 3);
            area_.push_back(area[i]);
        }
    }
    start_.push_back(uint32_t(area_.size()));
}

Occlusion::Corner Occlusion::project(const Vec3& p, float one) const {
    return {vp_[0] * p.x + vp_[1] * p.y + vp_[2] * p.z + vp_[3] * one, vp_[4] * p.x + vp_[5] * p.y + vp_[6] * p.z + vp_[7] * one,
        vp_[12] * p.x + vp_[13] * p.y + vp_[14] * p.z + vp_[15] * one};
}

void Occlusion::paint(const Vec3* corners, int first, int last) {
    Corner a[3], q[4];
    int inside = 0;
    for (int k = 0; k < 3; k++) {
        a[k] = project(corners[k], 1);
        inside += a[k].w >= kNear;
    }
    if (!inside) return;
    for (const float s : {1.f, -1.f}) {
        if (a[0].x * s > a[0].w && a[1].x * s > a[1].w && a[2].x * s > a[2].w) return;
        if (a[0].y * s > a[0].w && a[1].y * s > a[1].w && a[2].y * s > a[2].w) return;
    }
    int n = 0;
    for (int k = 0; k < 3; k++) {
        const Corner &b = a[k], &c = a[(k + 1) % 3];
        if (b.w >= kNear) q[n++] = b;
        if ((b.w >= kNear) != (c.w >= kNear)) {
            const float t = (kNear - b.w) / (c.w - b.w);
            q[n++] = {b.x + (c.x - b.x) * t, b.y + (c.y - b.y) * t, kNear};
        }
    }
    float x[4], y[4], z[4], top = 1e9f, bottom = -1e9f, nearest = 0;
    for (int k = 0; k < n; k++) {
        z[k] = kNear / q[k].w;
        x[k] = (q[k].x / q[k].w + 1) * .5f * kWide;
        y[k] = (1 - q[k].y / q[k].w) * .5f * kHigh;
        top = std::min(top, y[k]);
        bottom = std::max(bottom, y[k]);
        nearest = std::max(nearest, z[k]);
    }
    // the depth over the image is a plane, taken from the largest triangle of the corners
    float det = 0;
    int second = 1;
    for (int k = 1; k + 1 < n; k++)
        if (const float d = (x[k] - x[0]) * (y[k + 1] - y[0]) - (x[k + 1] - x[0]) * (y[k] - y[0]); std::fabs(d) > std::fabs(det)) {
            det = d;
            second = k;
        }
    if (std::fabs(det) < 6) return;  // three points of the image
    const float x1 = x[second] - x[0], y1 = y[second] - y[0], z1 = z[second] - z[0], x2 = x[second + 1] - x[0],
        y2 = y[second + 1] - y[0], z2 = z[second + 1] - z[0], zx = (z1 * y2 - z2 * y1) / det, zy = (x1 * z2 - x2 * z1) / det;
    // the farthest the triangle goes inside each point
    const float base = z[0] + zx * (.5f - x[0]) + zy * (.5f - y[0]) - (std::fabs(zx) + std::fabs(zy)) * .5f;
    const auto row = [](float v) { return int(std::ceil(std::clamp(v, -1.f, kHigh + 1.f) - .5f)); };
    const int r0 = std::max(row(top), first), r1 = std::min(row(bottom), last);
    if (r0 >= r1) return;
    // where each line of points starts and ends: it crosses two sides
    float lo[kHigh], hi[kHigh];
    std::fill(lo + r0, lo + r1, 1e9f);
    std::fill(hi + r0, hi + r1, -1e9f);
    for (int k = 0; k < n; k++) {
        const int o = (k + 1) % n, up = y[k] < y[o] ? k : o, down = up == k ? o : k;
        const int from = std::max(row(y[up]), r0), until = std::min(row(y[down]), r1);
        if (from >= until) continue;
        const float slope = (x[down] - x[up]) / (y[down] - y[up]), zero = x[up] + (.5f - y[up]) * slope;
        for (int r = from; r < until; r++) {
            const float at = zero + slope * float(r);
            lo[r] = std::min(lo[r], at);
            hi[r] = std::max(hi[r], at);
        }
    }
    const __m128 most = _mm_set1_ps(nearest), four = _mm_set1_ps(zx * 4), steps = _mm_mul_ps(_mm_set1_ps(zx), _mm_setr_ps(0, 1, 2, 3));
    for (int r = r0; r < r1; r++) {
        if (hi[r] < 0 || lo[r] > kWide) continue;
        const int c0 = int(std::max(lo[r], 0.f) + .5f), c1 = std::min(kWide, int(std::min(hi[r], float(kWide)) + .5f)) - 1;
        float* line = &depth_[size_t(r) * kWide];
        const float start = base + zy * float(r);
        int c = c0;
        __m128 at = _mm_add_ps(_mm_set1_ps(start + zx * float(c)), steps);
        for (; c + 3 <= c1; c += 4) {
            _mm_storeu_ps(line + c, _mm_max_ps(_mm_loadu_ps(line + c), _mm_min_ps(at, most)));
            at = _mm_add_ps(at, four);
        }
        for (; c <= c1; c++) line[c] = std::max(line[c], std::min(start + zx * float(c), nearest));
    }
}

bool Occlusion::isHidden(const TurnedBox& box, float width, int top, int bottom) const {
    const Corner o = project(box.center, 1), a = project(box.half[0], 0), b = project(box.half[1], 0), c = project(box.half[2], 0);
    const float closest = o.w - std::fabs(a.w) - std::fabs(b.w) - std::fabs(c.w);
    if (closest < kNear) return false;
    float x0 = 1e9f, x1 = -1e9f, y0 = 1e9f, y1 = -1e9f;
    for (int k = 0; k < 8; k++) {
        const float i = k & 1 ? 1.f : -1.f, j = k & 2 ? 1.f : -1.f, l = k & 4 ? 1.f : -1.f;
        const float w = 1 / (o.w + a.w * i + b.w * j + c.w * l), x = (o.x + a.x * i + b.x * j + c.x * l) * w, y = (o.y + a.y * i + b.y * j + c.y * l) * w;
        x0 = std::min(x0, x);
        x1 = std::max(x1, x);
        y0 = std::min(y0, y);
        y1 = std::max(y1, y);
    }
    if (x0 > 1 || x1 < -1 || y0 > 1 || y1 < -1) return true;
    // smaller than half a point of the real image
    if (std::max((x1 - x0), (y1 - y0) * kHigh / kWide) * .5f * width < .5f) return true;
    // one more point around: the walls are only right at the middle of each point
    const int c0 = std::max(0, int((x0 + 1) * .5f * kWide - 1)), c1 = std::min(kWide - 1, int((x1 + 1) * .5f * kWide + 1)),
        r0 = std::max(top, int((1 - y1) * .5f * kHigh - 1)), r1 = std::min(bottom - 1, int((1 - y0) * .5f * kHigh + 1));
    const float z = kNear / closest * kRoom;
    const __m128 all = _mm_set1_ps(z);
    for (int r = r0; r <= r1; r++) {
        const float* line = &depth_[size_t(r) * kWide];
        int c4 = c0;
        for (; c4 + 3 <= c1; c4 += 4)
            if (_mm_movemask_ps(_mm_cmplt_ps(_mm_loadu_ps(line + c4), all))) return false;
        for (; c4 <= c1; c4++)
            if (line[c4] < z) return false;
    }
    return true;
}

void Occlusion::hide(const float vp[16], const Vec3& eye, float width, const std::vector<TurnedBox>& boxes, std::vector<char>& shown) {
    std::copy(vp, vp + 16, vp_);
    // one point of room around the image, for what only shows at its border
    for (int i = 0; i < 4; i++) {
        vp_[i] *= 1 - 2.f / kWide;
        vp_[4 + i] *= 1 - 2.f / kHigh;
    }
    depth_.assign(size_t(kWide) * kHigh, 0.f);
    near_.clear();
    for (uint32_t i = 0; i + 1 < start_.size(); i++) {
        if (!shown[i] || start_[i] == start_[i + 1]) continue;
        const TurnedBox& b = boxes[i];
        const Vec3 d = b.center - eye, *h = b.half;
        const float away = std::max(0.f, std::sqrt(dot(d, d)) - std::sqrt(dot(h[0], h[0]) + dot(h[1], h[1]) + dot(h[2], h[2])));
        if (area_[start_[i]] >= away * away * kSeen) near_.push_back({away, i});
    }
    // from the nearest on: what is already covered neither shows nor covers anything new
    std::sort(near_.begin(), near_.end());
    std::array<int, kParts> parts;
    std::iota(parts.begin(), parts.end(), 0);
    std::for_each(std::execution::par, parts.begin(), parts.end(), [&](int part) {
        const int top = kHigh * part / kParts, bottom = kHigh * (part + 1) / kParts;
        for (const auto& [away, i] : near_) {
            if (away > 0 && isHidden(boxes[i], width, top, bottom)) continue;
            const float least = away * away * kSeen;
            for (uint32_t t = start_[i]; t < start_[i + 1] && area_[t] >= least; t++) {
                const Vec3 *a = &corners_[size_t(t) * 3], q = *a - eye;
                if (area_[t] >= dot(q, q) * kSeen && dot(cross(a[1] - a[0], a[2] - a[0]), q) > 0) paint(a, top, bottom);
            }
        }
    });
    std::for_each(std::execution::par, parts.begin(), parts.end(), [&](int part) {
        for (size_t i = shown.size() * size_t(part) / kParts; i < shown.size() * size_t(part + 1) / kParts; i++)
            if (shown[i] && isHidden(boxes[i], width)) shown[i] = 0;
    });
}
