// Collision of the player capsule with triangles, using a grid on the XY plane.
#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <utility>
#include <vector>

struct Vec3 { float x = 0, y = 0, z = 0; };
inline Vec3 operator+(Vec3 a, Vec3 b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
inline Vec3 operator-(Vec3 a, Vec3 b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
inline Vec3 operator*(Vec3 a, float s) { return {a.x * s, a.y * s, a.z * s}; }
inline float dot(Vec3 a, Vec3 b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
inline Vec3 cross(Vec3 a, Vec3 b) { return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x}; }

struct Box { Vec3 min, max; };

// Oriented box that sends whoever enters it back to spawn (PlayerKillVolume).
// axis[0..2] and offset map world space into the zone's normalized (-1, 1)^3 box.
struct FallZone {
    Vec3 axis[3]{};
    Vec3 offset{2, 2, 2};
    float minZ = 0;

    static FallZone fromBox(const Box& b) {
        FallZone z;
        z.minZ = b.min.z;
        const Vec3 c = (b.min + b.max) * .5f, h = (b.max - b.min) * .5f;
        if (h.x <= 1e-4f || h.y <= 1e-4f || h.z <= 1e-4f) return z;
        z.axis[0] = {1.f / h.x, 0, 0};
        z.axis[1] = {0, 1.f / h.y, 0};
        z.axis[2] = {0, 0, 1.f / h.z};
        z.offset = {-c.x / h.x, -c.y / h.y, -c.z / h.z};
        return z;
    }

    bool touches(const Vec3& feet, float height) const {
        const float a[3]{dot(axis[0], feet) + offset.x, dot(axis[1], feet) + offset.y, dot(axis[2], feet) + offset.z};
        const float d[3]{axis[0].z * height, axis[1].z * height, axis[2].z * height};
        float t0 = 0, t1 = 1;
        for (int i = 0; i < 3; i++) {
            if (std::fabs(d[i]) < 1e-6f) {
                if (a[i] <= -1.f || a[i] >= 1.f) return false;
            } else {
                float lo = (-1.f - a[i]) / d[i], hi = (1.f - a[i]) / d[i];
                if (lo > hi) std::swap(lo, hi);
                t0 = std::max(t0, lo);
                t1 = std::min(t1, hi);
                if (t0 >= t1) return false;
            }
        }
        return true;
    }
};

struct GroundContact {
    float background = 0;
    Vec3 n, point;
    float faceZ = 0;
    bool found = false;
};

// surface: the game's surface type (EAresSurfaceType)
struct RayHit {
    float t = 1;
    Vec3 n;
    bool found = false;
    int surface = 0;
    int part = -1;  // of the map, when it can move or break
};

// What a ray crosses of one solid, from 0 to 1. A sheet has only one side: it starts and ends at the same
// place.
struct Stretch {
    float in = 0, out = 0;
    Vec3 nIn, nOut;  // both looking out of the solid
    int surface = 0;
    bool sheet = false;
    int part = -1;
};

class World {
public:
    void add(const Box& c, int who = 0, int surface = 0);
    // corners clockwise seen from outside, as in the models of the game
    // part: which one of those that movePart moves; -1: it never does
    void add(const Vec3& a, const Vec3& b, const Vec3& c, int who = 0, int surface = 0, int part = -1);
    void expect(size_t more) { tri_.reserve(tri_.size() + more); }  // before adding many
    // What a line down finds first, of the surfaces that have a type (MapCpu::steps). untyped: it only found ones that have none.
    static constexpr int kUntyped = 255;
    RayHit stepUnder(Vec3 from, Vec3 until, int untyped) const;
    bool any() const { return !tri_.empty(); }
    void prepare();  // who: 0 blocks everything, 1 only the player (invisible wall), 2 only bullets and sight
    // call after the last add
    GroundContact deeper(Vec3 pes, float radius, float height) const;  // standing capsule
    // t from 0 to 1. Normal: what stops bullets and sight; withInvisible: what stops the player
    RayHit raycast(Vec3 from, Vec3 until, bool withInvisible = false) const;
    void partReaches(int part, const Vec3& way);  // the farthest it goes, before prepare; up and down needs no warning
    // by: from where its triangles were added, after turning (radians) around its hinge
    void movePart(int part, const Vec3& by, bool gone, float turn = 0);
    void partTurns(int part, const Vec3& hinge);  // it turns around the vertical line there, before prepare
    // A few solids that come and go at any time, apart from the grid. corners: as add(Box) numbers them, x, then y, then z. who: as in add
    void setLoose(int id, const std::array<Vec3, 8>& corners, int who, int surface = 0);
    void dropLoose(int id);
    size_t loose() const { return loose_.size(); }
    std::vector<Stretch> through(Vec3 from, Vec3 until) const;  // every solid that stops bullets, by the order of its start
    // What hides without stopping anything: smoke. Whoever is inside one, or looks into it, sees only a little way.
    struct Veil { Vec3 center; float radius = 0; };
    std::vector<Veil> veils;
    bool sees(Vec3 from, Vec3 until) const;
    size_t triangles() const { return tri_.size(); }
private:

    struct Tri {
        Vec3 a, b, c;
        float zmin, zmax, xmin, xmax, ymin, ymax;
        unsigned char who;
        unsigned char surface;
        unsigned char part = 0;  // plus one
        uint32_t body = 0;  // triangles joined by their corners are one solid
    };

    struct Part {
        Vec3 by, reach, hinge;
        bool gone = false, turns = false;
        float cos = 1, sin = 0;
        // from the map to where its triangles are, and back
        Vec3 inwards(const Vec3& d) const { return turns ? Vec3{d.x * cos + d.y * sin, d.y * cos - d.x * sin, d.z} : d; }
        Vec3 outwards(const Vec3& d) const { return turns ? Vec3{d.x * cos - d.y * sin, d.y * cos + d.x * sin, d.z} : d; }
        Vec3 inside(const Vec3& p) const { return turns ? inwards(p - by - hinge) + hinge : p - by; }
        Vec3 outside(const Vec3& p) const { return turns ? outwards(p - hinge) + hinge + by : p + by; }
    };

    struct Loose {
        int id = 0;
        Box around;
        std::vector<Tri> tri;
    };
    static Tri triangle(const Vec3& a, const Vec3& b, const Vec3& c, int who, int surface, int part);

    void joinBodies();
    template <class Visit> void along(const Vec3& from, const Vec3& d, bool withInvisible, float& until, Visit visit) const;

    static constexpr float kCell = 200;
    int cell(float v, float base, int n) const;
    std::vector<Tri> tri_;
    std::vector<Loose> loose_;
    std::vector<Part> parts_{1};  // the first is what never moves
    std::vector<uint32_t> start_, items_;
    float x0_ = 0, y0_ = 0;
    int nx_ = 0, ny_ = 0;
};
