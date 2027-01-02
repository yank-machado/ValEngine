// The way to the spike from anywhere near it, for the bots who leave their places: nobody marks it. The floor around the spike is walked
// once, from it outwards, until it gets to every place a bot may leave from. The same floor says where to hold the spike from.
#pragma once
#include "game/maps/ways.h"
#include <cstdint>
#include <unordered_map>
#include <vector>

class SpikeRoutes {
public:
    static constexpr float kBeside = 70;  // cm from the spike, where the way ends
    // Where one holds the spike from: near something to stand by, with the spike in sight and the aim on where one of the ways to it
    // comes into view.
    struct Post {
        Vec3 at, look;
        int way;  // which of the ways it watches
    };
    void find(const World& world, const Vec3& spike, const std::vector<Vec3>& wanted, const Ways* ways = nullptr);  // ways: those of the map, for its portals and ropes
    const std::vector<Post>& posts() const { return posts_; }  // the best one of each way, then the second best...
    std::vector<Vec3> to(const Vec3& feet, const Vec3& place) const;  // from anywhere to one of them; empty when there is no way
    std::vector<Vec3> from(const Vec3& feet) const;  // the corners of it, one after the other; empty when there is none
    float length(const Vec3& feet) const;  // cm; below 0 when there is none
private:
    static constexpr float kStep = 60, kFloor = 80;  // kFloor: closer than this in height, it is the same floor
    struct Point {
        Vec3 at;
        int next;  // the one after it, on the way to the spike
        float left;  // cm to the spike, walking
    };
    static int64_t cell(int x, int y) { return (int64_t(x) << 32) ^ uint32_t(y); }
    void walk(const std::vector<Vec3>& wanted);
    void findPosts();
    std::vector<int> chain(int i) const;  // from that point to the spike
    std::vector<Vec3> corners(const std::vector<Vec3>& all) const;  // only the points where the way turns
    int known(int x, int y, float z) const;
    int nearest(const Vec3& feet) const;
    bool stands(const Vec3& feet) const;
    bool straight(const Vec3& a, const Vec3& b) const;  // walks from one to the other without going around anything
    // By a portal or a rope, when it is worth it; empty when it is not.
    std::vector<Vec3> shorter(const Vec3& feet, const Vec3& place, float byFoot, float* length = nullptr) const;
    const World* world_ = nullptr;
    const Ways* ways_ = nullptr;
    Vec3 spike_;
    std::vector<Point> points_;
    std::vector<Post> posts_;
    std::unordered_map<int64_t, std::vector<int>> cells_;
};
