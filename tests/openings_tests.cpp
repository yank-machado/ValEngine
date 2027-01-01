// Where an angle opens, and the pixels marked by whoever plays.
#include "game/maps/openings.h"
#include "game/maps/pixel_marks.h"
#include <chrono>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <string>
static int failures = 0;

static void verifies(const char* name, float v, float lo, float hi) {
    const bool ok = v >= lo && v <= hi;
    std::printf("%s %-58s %.3f (expected %.3f to %.3f)\n", ok ? "ok   " : "FAIL", name, v, lo, hi);
    failures += !ok;
}

static World place(std::initializer_list<Box> walls) {
    World m;
    m.add({{-3000, -3000, -50}, {3000, 3000, 0}});
    for (const Box& b : walls) m.add(b);
    m.prepare();
    return m;
}

static std::vector<Opening> search(const World& m, const Vec3& eye) {
    Ways w;
    w.find(m, {{-1000, 0, 1}});
    Openings o;
    for (int k = 0; k < 100000 && (k == 0 || o.busy()); k++) o.step(m, w, eye, 50);
    return o.found();
}

static float degrees(const Vec3& from, const Vec3& to) { return std::atan2(to.y - from.y, to.x - from.x) * 57.2957795f; }

int main() {
    const Vec3 eye{-1000, 0, 175};
    {
        // a wall across, open beyond y = 400
        const World m = place({{{0, -3000, 0}, {50, 400, 400}}});
        const auto all = search(m, eye);
        verifies("one corner, one opening", float(all.size()), 1, 1);
        if (!all.empty()) {
            // the line that touches the corner: the near side of the wall is the one that hides
            verifies("   in the line of the corner", degrees(eye, all[0].head), 21.0f, 22.3f);
            verifies("   it comes out to the right", float(all[0].toLeft), 0, 0);
            verifies("   at the height of a head", all[0].head.z, 160, 170);
            verifies("   the corner is what hides it", all[0].cover.y, 380, 402);
            verifies("   beyond the wall", all[0].head.x, 0, 400);
            verifies("   and it is seen", float(m.raycast(eye, all[0].head).found), 0, 0);
        }
        const auto closer = search(m, {-300, 0, 175});
        verifies("from closer the same corner opens farther aside", closer.empty() ? 0 : degrees({-300, 0, 0}, closer[0].head), 48, 54);
    }
    {
        // a passage: both sides
        const World m = place({{{0, -3000, 0}, {50, -200, 400}}, {{0, 200, 0}, {50, 3000, 400}}});
        const auto all = search(m, eye);
        verifies("a passage opens on both sides", float(all.size()), 2, 2);
        if (all.size() == 2) verifies("   each one to its side", float(all[0].toLeft != all[1].toLeft), 1, 1);
    }
    verifies("nothing opens in an empty place", float(search(place({}), eye).size()), 0, 0);
    verifies("nor over a box lower than a head", float(search(place({{{0, -300, 0}, {300, 300, 120}}}), eye).size()), 0, 0);
    verifies("nor behind a pole", float(search(place({{{500, -8, 0}, {516, 8, 400}}}), eye).size()), 0, 0);
    // the wall ends at one side, for the floor behind it to be known: that end is the only opening of its own
    const auto split = [&](float half) { return float(search(place({{{0, -2000, 0}, {50, -half, 400}}, {{0, half, 0}, {50, 3000, 400}}}), eye).size()); };
    verifies("nor through a crack in a wall", split(.5f), 1, 1);
    verifies("but it does through a gap for a head", split(20), 2, 3);
    verifies("a pillar opens on both sides", float(search(place({{{0, -150, 0}, {300, 150, 400}}}), eye).size()), 2, 2);
    {
        // it goes up 3 m: the heads come up over the edge, and not from a side
        World m;
        m.add({{-3000, -3000, -50}, {3000, 3000, 0}});
        m.add({{500, -3000, 0}, {3000, 3000, 300}});
        m.prepare();
        Ways w;
        w.find(m, {{-1000, 0, 1}, {1500, 0, 301}});
        Openings o;
        for (int k = 0; k < 100000 && (k == 0 || o.busy()); k++) o.step(m, w, eye, 50);
        verifies("nor over the edge of a higher floor", float(o.found().size()), 0, 0);
    }
    {
        const auto file = std::filesystem::temp_directory_path() / "valengine_openings_tests" / "Test.pixels";
        std::filesystem::remove_all(file.parent_path());
        using C = PixelMarks::Change;
        PixelMarks a;
        a.open(file);
        verifies("a map without marks", float(a.all().size()), 0, 0);
        const PixelMark one{{100, 200, 1}, {900, 200, 165}, false}, other{{100, 200, 1}, {900, 700, 165}, true};
        const Vec3 from{100, 200, 176};
        verifies("marks", float(a.toggle(one, from) == C::Added && a.toggle(other, from) == C::Added), 1, 1);
        PixelMarks b;
        b.open(file);
        verifies("they are in the file", float(b.all().size()), 2, 2);
        if (b.all().size() == 2) verifies("   whole", float(b.all()[1].aim.y == 700 && b.all()[1].crouched && !b.all()[0].crouched), 1, 1);
        PixelMark near = one;
        near.feet.x += 20, near.aim.y += 5;
        verifies("the same pixel again takes it out", float(b.toggle(near, from + Vec3{20, 0, 0}) == C::Removed), 1, 1);
        b.open(file);
        verifies("   and only it", b.all().size() == 1 ? b.all()[0].aim.y : 0, 700, 700);
        verifies("far from it one does not stand on it", float(PixelMarks::standsOn(one, {300, 200, 1})), 0, 0);
        std::ofstream(file) << "pixels 1\nmark 1 2 3 4 5 6 0\nsomething new\nmark 1 2\n";
        b.open(file);
        verifies("lines it does not know are skipped", float(b.all().size()), 1, 1);
        std::filesystem::remove_all(file.parent_path());
    }
    std::printf("%d failed\n", failures);
    return failures;
}
