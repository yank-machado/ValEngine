#include "game/maps/openings.h"
#include <algorithm>
#include <cmath>

namespace {
    enum : char { Unknown, Seen, Hidden, Small };
    constexpr float kLevels = 900;  // cm: what is farther than this up or down is another floor
    constexpr size_t kRoom = 4;  // points of floor: where fewer are hidden nobody hides
    constexpr float kOver = 15;  // cm: a head hidden by less than this comes up over something, and not from its side
    constexpr float kBody = 60;  // cm: what is narrower than this, such as a pole, hides nobody
    constexpr float kCrack = 8;  // cm: an opening narrower than this shows no head
    constexpr float kSame = 2.5f * .0174532925f;  // two that open this close in the image are one
    constexpr Vec3 kHeadUp{0, 0, Openings::kHead};

    float length(const Vec3& v) { return std::sqrt(dot(v, v)); }
    float bearing(const Vec3& v) { return std::atan2(v.y, v.x); }
    float turn(float from, float to) { return std::remainder(to - from, 6.28318531f); }
}

void Openings::start(const Ways& ways, const Vec3& eye) {
    eye_ = eye;
    near_.clear();
    all_.clear();
    state_.assign(ways.size(), Unknown);
    for (int i = 0; i < int(ways.size()); i++) {
        const Vec3 d = ways.at(i) + kHeadUp - eye;
        if (std::fabs(d.z) < kLevels && d.x * d.x + d.y * d.y < kFar * kFar) near_.push_back(i);
    }
    next_ = 0;
    stage_ = Stage::Look;
}

void Openings::step(const World& world, const Ways& ways, const Vec3& eye, int rays) {
    // the search under way ends first: who never stops walking would never see it end
    if (stage_ == Stage::Done && length(eye - eye_) > kMoved) stage_ = Stage::Start;
    if (stage_ == Stage::Start || state_.size() != ways.size()) start(ways, eye);
    for (; stage_ == Stage::Look && rays > 0; rays--) {
        if (next_ == near_.size()) {
            leaveSmall(ways);
            next_ = 0;
            stage_ = Stage::Edges;
            break;
        }
        const int i = near_[next_++];
        state_[size_t(i)] = world.raycast(eye_, ways.at(i) + kHeadUp).found ? Hidden : Seen;
    }
    while (stage_ == Stage::Edges && rays > 0) {
        if (next_ == near_.size()) {
            finish();
            break;
        }
        const int i = near_[next_++];
        if (state_[size_t(i)] == Hidden) rays -= edge(world, ways, i);
    }
}

// What is hidden in a place where nobody fits does not count.
void Openings::leaveSmall(const Ways& ways) {
    std::vector<char> counted(state_.size());
    std::vector<int> group;
    for (const int first : near_) {
        if (state_[size_t(first)] != Hidden || counted[size_t(first)]) continue;
        group.assign(1, first);
        counted[size_t(first)] = 1;
        for (size_t k = 0; k < group.size(); k++)
            for (const int to : ways.around(group[k]))
                if (state_[size_t(to)] == Hidden && !counted[size_t(to)]) counted[size_t(to)] = 1, group.push_back(to);
        if (group.size() < kRoom)
            for (const int i : group) state_[size_t(i)] = Small;
    }
}

int Openings::edge(const World& world, const Ways& ways, int hidden) {
    int rays = 1;
    for (const int to : ways.around(hidden)) {
        if (state_[size_t(to)] != Seen) continue;
        // by halves, until about 2 cm
        Vec3 behind = ways.at(hidden) + kHeadUp, out = ways.at(to) + kHeadUp;
        for (int k = 0; k < 5; k++, rays++) {
            const Vec3 middle = (behind + out) * .5f;
            (world.raycast(eye_, middle).found ? behind : out) = middle;
        }
        const float away = length(out - eye_);
        if (away < kNear || away > kFar) continue;
        const Vec3 line = behind - eye_;
        const bool toLeft = turn(bearing(line), bearing(out - eye_)) < 0;  // y grows to the right in the game, and so does the bearing
        const Vec3 deeper = Vec3{-line.y, line.x, 0} * ((toLeft ? kBody : -kBody) / std::max(1.f, std::hypot(line.x, line.y)));
        rays += 4;
        // seen through a crack between two pieces of a wall, which is not in the image, is not seen
        if (world.raycast(eye_, out - deeper * (kCrack / kBody)).found) continue;
        if (!world.raycast(eye_, behind + Vec3{0, 0, kOver}).found || !world.raycast(eye_, behind + deeper).found) continue;
        const RayHit cover = world.raycast(eye_, behind);
        all_.push_back({out, eye_ + line * cover.t, away, toLeft});
    }
    return rays;
}

// The edge of a wall hides a whole line of floor: of all that opens there, the closest one is the danger.
void Openings::finish() {
    std::sort(all_.begin(), all_.end(), [](const Opening& a, const Opening& b) { return a.away < b.away; });
    found_.clear();
    for (const Opening& o : all_) {
        if (found_.size() == kMost) break;
        const float at = bearing(o.head - eye_);
        if (std::none_of(found_.begin(), found_.end(), [&](const Opening& f) { return std::fabs(turn(at, bearing(f.head - eye_))) < kSame; })) found_.push_back(o);
    }
    stage_ = Stage::Done;
}
