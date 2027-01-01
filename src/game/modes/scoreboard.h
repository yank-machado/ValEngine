// Counts what the player does: kills, accuracy, headshots. Bots and maps know nothing about it.
#pragma once
#include "game/bots/bots.h"
#include <vector>

// killTime: sum, from the first bullet that hits until death
struct Scoreboard {
    int kills = 0, headshotKills = 0, shots = 0, hits = 0, head = 0;
    float killTime = 0;
    std::vector<float> reactions;  // seconds, from ReactionClock

    // isNew: false for another bullet of the same shot (shotguns), which does not count as a new one
    void shot(const Hit& h, bool isNew) {
        if (isNew) {
            shots++;
            counted_ = countedHead_ = false;
        }
        if (!h.found) return;
        hits += !std::exchange(counted_, true);
        if (h.region == Head) head += !std::exchange(countedHead_, true);
        kill(h);
    }

    void kill(const Hit& h) {
        if (!h.killed) return;
        kills++;
        headshotKills += h.region == Head;
        killTime += h.lasted;
    }
private:
    bool counted_ = false, countedHead_ = false;
};
