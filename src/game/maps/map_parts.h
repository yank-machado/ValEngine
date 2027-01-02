// The doors, the glass and the plates of a map: what opens or turns with a switch, what falls when something else breaks, and what breaks.
// Each round starts with the doors open, as in the game. Only rules and collision: whoever draws and plays reads the places and the news.
#pragma once
#include "engine/assets/map_file.h"
#include <vector>

class MapParts {
public:
    enum What { Starts, Arrives, Breaks };
    struct Body {  // standing
        Vec3 feet;
        float radius = 0, height = 0;
        bool falls = false;  // in the air
    };

    struct Hand {  // the switch somebody has at hand
        int part = -1, which = 0;
    };

    struct News {
        What what;
        int part;
        bool opening = true;
    };

    struct State {
        float open = 1, life = 0, wait = 0;  // open: 0 closed, 1 open; wait: seconds until the switch works
        float lever = 0;  // of the switch, from 0 to 1
        bool passed = false;  // something thrown is there
        float alone = 0, rest = 0;  // of a door that opens by itself: seconds with nobody near, and until it may open
        float turned = 0;  // of a door that turns: where its last turn started, radians
        bool opening = true, gone = false, pulled = false;
    };

    void init(MapCpu& map);
    void reset();
    // The player, and everyone alive, who the doors that open by themselves wait for.
    void step(float dt, const Vec3& feet, float radius, float height, const std::vector<Body>& alive = {});
    void passes(const Vec3& thrown);  // what any ability throws, once per step: the doors open for it too, and close on it
    Hand atHand(const Vec3& eye) const;  // part -1: none
    bool turning(int part) const { return at(part).turns != 0 && states_[size_t(part)].open < 1; }
    float angle(int part) const;  // radians, from where it is in the file
    std::vector<size_t> takeCrushed() { return std::exchange(crushed_, {}); }  // of the ones given to step, who was under what fell
    void use(int part);
    void damage(int part, float amount);
    Vec3 moved(int part) const;  // from closed
    Box box(int part) const;  // where it is now, with some room
    const PartCpu& at(int part) const { return map_->parts[size_t(part)]; }
    bool opens(int part) const { return states_[size_t(part)].opening; }  // open, or on its way
    bool broken(int part) const { return states_[size_t(part)].gone; }
    float lever(int part) const { return states_[size_t(part)].lever; }
    float life(int part) const;  // from 0 to 1
    Vec3 glow(int part) const;  // of what shows its life
    Vec3 lamp(int part) const;  // of the switch: green when it works
    float wait(int part) const { return states_[size_t(part)].wait; }
    size_t count() const { return states_.size(); }
    std::vector<News> takeNews() { return std::exchange(news_, {}); }
private:
    void place(size_t k);
    void close(size_t k);
    void crush(size_t k, const std::vector<Body>& alive);
    float done(int part) const;  // of its movement
    void watch(size_t k, float dt, const std::vector<Body>& alive);
    MapCpu* map_ = nullptr;
    std::vector<State> states_;
    std::vector<News> news_;
    std::vector<size_t> crushed_;
};
