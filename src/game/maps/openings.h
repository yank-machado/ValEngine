// Where an angle opens: from the eyes of whoever plays, the places where the head of an enemy who walks out of cover is first seen. Each
// is the pixel to have the crosshair on before going any farther. Looked for a few rays at a time, over the floor that Ways walked.
#pragma once
#include "game/maps/ways.h"
#include <vector>

struct Opening {
    Vec3 head;  // of the enemy, just as it comes into view
    Vec3 cover;  // what hid it until then, in the same line
    float away = 0;  // cm, from the eyes to the head
    bool toLeft = false;  // it comes out moving to the left of the image
};

class Openings {
public:
    static constexpr float kHead = 165;  // cm, from the feet of who stands
    static constexpr float kNear = 200, kFar = 5000;
    static constexpr size_t kMost = 24;  // the closest ones

    // Goes on with the search, for about that many rays. From the start again once the eyes moved, or asked to.
    void step(const World& world, const Ways& ways, const Vec3& eye, int rays);
    bool busy() const { return stage_ != Stage::Done; }
    void again() { if (stage_ == Stage::Done) stage_ = Stage::Start; }  // a door may have moved
    void clear() { *this = {}; }
    const std::vector<Opening>& found() const { return found_; }  // of the last whole search
private:
    enum class Stage { Start, Look, Edges, Done };
    static constexpr float kMoved = 15;  // cm: less than this is the same place
    void start(const Ways& ways, const Vec3& eye);
    void leaveSmall(const Ways& ways);
    int edge(const World& world, const Ways& ways, int hidden);  // how many rays it took
    void finish();

    Stage stage_ = Stage::Start;
    Vec3 eye_;
    size_t next_ = 0;
    std::vector<int> near_;  // points of the floor
    std::vector<char> state_;  // of every point of the floor
    std::vector<Opening> all_, found_;
};
