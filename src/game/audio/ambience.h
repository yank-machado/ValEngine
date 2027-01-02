// What a map sounds like with nobody in it: the tone of the room one is in, and what sounds in one place. The sounds and the numbers are
// the ones of the game (Map.Ambience.cs); how long a room takes to give way to the next one is ours.
#pragma once
#include <functional>
#include <future>
#include <memory>
#include <random>
#include <string>
#include <vector>
#include "engine/audio/sound.h"
#include "engine/physics/collision.h"

class Ambience {
public:
    void open(const std::wstring& file);  // reads in the background; without the file there is silence
    void update(Sound& sound, bool on, const Vec3& ear, const std::function<float(const Vec3&)>& side, double time, float dt);
    void startRound(double time);  // they are counted as in a match: the 25th is the first of the next one
    std::string list() const;  // what sounds now, for the tests
private:
    struct Voice {
        float gain, centMin, centMax, lag;
        int kind;  // 0 once, 1 around without end, 2 again after a pause
        float pause, longest;
        std::vector<int> waves;
        std::vector<float> curve;
    };
    struct Room {
        int sound;
        float priority;
        std::vector<float> sides;  // a normal and a distance each
        bool has(const Vec3& p) const;
    };
    struct Place {
        int sound;
        float reach, delay;
        std::vector<int> rounds;  // the ones it sounds in, once in each, this long after it begins; none: it has nothing to do with them
        std::vector<Vec3> at;
    };
    struct Data {
        std::vector<PackedWave> waves;
        std::vector<std::vector<Voice>> sounds;
        std::vector<Room> rooms;
        std::vector<Place> places;
    };
    // one voice of a room or of a place
    struct Playing {
        int id = 0;  // of Sound; 0: silent
        double again = 0;
        int last = -1;
    };
    struct Source {
        int sound;
        float level = 0;  // of a room: 0 to 1, as one comes in and leaves
        std::vector<Playing> voices;
        bool stale = false;  // another round began
    };
    static std::shared_ptr<Data> read(const std::wstring& file);
    void step(Sound& sound, Source& s, float dist, float side, float level, double time);
    void quiet(Sound& sound, Source& s);
    std::shared_future<std::shared_ptr<Data>> reading_;
    std::shared_ptr<Data> data_;
    std::vector<Source> tones_, spots_;  // a tone for each sound of the rooms, since several rooms share it; one for each place
    static constexpr int kRounds = 24;
    int round_ = 0;
    double roundAt_ = 0;
    std::mt19937 rnd_{std::random_device{}()};
};
