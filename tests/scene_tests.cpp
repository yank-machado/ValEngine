#include "engine/render/occlusion.h"
#include <cmath>
#include <cstdio>
#include <random>
static int failures = 0;

static void verifies(const char* name, float v, float lo, float hi) {
    const bool ok = v >= lo && v <= hi;
    std::printf("%s %-52s %.3f (expected %.3f to %.3f)\n", ok ? "ok   " : "FAIL", name, v, lo, hi);
    failures += !ok;
}

static std::vector<Vec3> sheet(const TurnedBox& b) {
    // the two largest faces are enough: the thin side is the first
    std::vector<Vec3> r;
    const Vec3 a = b.center - b.half[1] - b.half[2], c = b.center + b.half[1] - b.half[2], d = b.center + b.half[1] + b.half[2],
        e = b.center - b.half[1] + b.half[2];
    for (const Vec3& p : {a, c, d, a, d, e, a, d, c, a, e, d}) r.push_back(p);  // from both sides
    return r;
}

static TurnedBox upright(const Vec3& center, float x, float y, float z) { return {center, {{x, 0, 0}, {0, y, 0}, {0, 0, z}}}; }

int main() {
    // at the origin, looking at +x, 90 degrees wide
    const float ratio = 16.f / 9, vp[16] = {0, 1, 0, 0, 0, 0, ratio, 0, 0, 0, 0, 5, 1, 0, 0, 0};
    const auto see = [&](const std::vector<TurnedBox>& boxes, const std::vector<bool>& solid) {
        Occlusion o;
        for (size_t i = 0; i < boxes.size(); i++) o.addPiece(solid[i] ? sheet(boxes[i]) : std::vector<Vec3>{});
        std::vector<char> shown(boxes.size(), 1);
        o.hide(vp, {}, 1920, boxes, shown);
        return shown;
    };
    const TurnedBox wall = upright({500, 0, 0}, 0, 200, 200);
    auto r = see({wall, upright({1000, 0, 0}, 50, 50, 50), upright({1000, 380, 0}, 50, 50, 50), upright({300, 0, 0}, 20, 20, 20),
        upright({500, 0, 0}, 0, 40, 40), upright({1000, 3000, 0}, 50, 50, 50), upright({3000, 1500, 0}, .2f, .2f, .2f)},
        {true, false, false, false, false, false, false});
    verifies("a wall does not hide itself", r[0], 1, 1);
    verifies("behind the wall", r[1], 0, 0);
    verifies("half out of the wall", r[2], 1, 1);
    verifies("in front of the wall", r[3], 1, 1);
    verifies("a drawing on the wall", r[4], 1, 1);
    verifies("out of the image", r[5], 0, 0);
    verifies("too small to be seen", r[6], 0, 0);
    // walls anywhere, even through the camera: whoever can be reached by a clear ray stays
    std::mt19937 rng(7);
    const auto any = [&](float a, float b) { return std::uniform_real_distribution<float>(a, b)(rng); };
    int wrong = 0, hidden = 0;
    for (int turn = 0; turn < 60; turn++) {
        std::vector<TurnedBox> boxes;
        std::vector<bool> solid;
        World world;
        for (int k = 0; k < 14; k++) {
            const float yaw = any(0, 3.14f), half = any(100, 500), high = any(100, 400);
            boxes.push_back({{any(-100, 2000), any(-1200, 1200), any(-200, 200)}, {{}, {std::cos(yaw) * half, std::sin(yaw) * half, 0}, {0, 0, high}}});
            solid.push_back(true);
            const auto s = sheet(boxes.back());
            for (size_t i = 0; i < s.size(); i += 3) world.add(s[i], s[i + 1], s[i + 2]);
        }
        world.prepare();
        for (int k = 0; k < 200; k++) {
            boxes.push_back(upright({any(200, 4000), any(-3000, 3000), any(-800, 800)}, any(5, 60), any(5, 60), any(5, 60)));
            solid.push_back(false);
        }
        const auto s = see(boxes, solid);
        for (size_t i = 14; i < boxes.size(); i++) {
            if (s[i]) continue;
            hidden++;
            const TurnedBox& b = boxes[i];
            for (int k = 0; k < 40; k++) {
                const Vec3 p = b.center + b.half[0] * any(-1, 1) + b.half[1] * any(-1, 1) + b.half[2] * any(-1, 1);
                if (std::fabs(p.y) > p.x * .999f || std::fabs(p.z) * ratio > p.x * .999f) continue;
                const float close = 5 / p.x;  // what is before the near plane is not drawn
                if (!world.raycast(p * close, p).found) {
                    wrong++;
                    break;
                }
            }
        }
    }
    verifies("hidden among the walls", float(hidden), 3000, 12000);
    // the only ones: seen through a slit thinner than one point of the small image
    verifies("hidden, but a clear ray reaches it", float(wrong), 0, 2);
    // steps: a floor that has no type gives way to the one under it, and is the default one when there is none
    World steps;
    const auto floor = [&](float x, float z, int surface) { steps.add({x, 0, z}, {x, 100, z}, {x + 100, 0, z}, 0, surface); };
    floor(0, 0, 5);
    floor(200, 0, 5);
    floor(200, 4, World::kUntyped);
    floor(400, 0, World::kUntyped);
    steps.prepare();
    const auto under = [&](float x) {
        const RayHit h = steps.stepUnder({x, 20, 20}, {x, 20, -120}, 10);
        return h.found ? float(h.surface) : -1.f;
    };
    verifies("a step on metal", under(20), 5, 5);
    verifies("on a floor with no type over metal", under(220), 5, 5);
    verifies("on a floor with no type alone", under(420), 10, 10);
    verifies("on nothing", under(620), -1, -1);
    std::printf(failures ? "%d FAILURES\n" : "all good\n", failures);
    return failures != 0;
}
