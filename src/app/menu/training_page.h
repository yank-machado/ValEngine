// The page with the progress of the training: a chart of each measure along the last sessions, and the list of all of them.
#pragma once
#include "app/menu/menu_kit.h"
#include "game/modes/training.h"
#include <string>
#include <vector>

class TrainingPage {
public:
    explicit TrainingPage(MenuKit& k) : kit(k) {}
    static constexpr int kTaps = 2;  // the tab that TapPage draws
    void draw(const Training& training, int& tab);
private:
    using Sessions = std::vector<const TrainingSession*>;
    void charts(const Sessions& shown);
    void list(const Sessions& shown);
    Sessions choose(const std::vector<TrainingSession>& all, float left);
    MenuKit& kit;
    std::string chosen_;  // title of the sessions shown; empty: those of the last one
    bool all_ = false;
};
