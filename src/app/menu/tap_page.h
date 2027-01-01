// The page where the taps of key_tap.h are measured for a weapon and turned on.
#pragma once
#include "app/menu/menu_kit.h"
#include "game/settings/settings.h"
#include "game/training/tap_lab.h"
#include <future>
#include <map>
#include <string>

class TapPage {
public:
    TapPage(MenuKit& k, Settings& s) : kit(k), settings(s) {}
    void draw(const std::map<std::string, WeaponStats>& stats, const std::string& inHand);
private:
    void results(const WeaponStats& weapon, const TapReport& r);
    void rows(const WeaponStats& weapon);
    float fps() const { return settings.gameFps > 0 ? settings.gameFps : 240; }
    MenuKit& kit;
    Settings& settings;
    std::string chosen_, hand_;  // hand_: the weapon in the hand the last time; another one is shown at once
    std::string measured_, measuring_, now_;  // what each one is of: weapon and frames per second
    TapReport report_;
    std::future<TapReport> going_;  // it takes about a second
    StopResult stop_;  // with what is chosen now
    SprayResult spray_;
};
