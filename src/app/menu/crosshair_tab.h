// The page of the crosshair: its profiles, the preview and every option of each one. It only changes the settings.
#pragma once
#include "app/menu/menu_kit.h"
#include "game/settings/settings.h"
#include <string>

class CrosshairTab {
public:
    CrosshairTab(MenuKit& kit, Settings& settings) : kit_(kit), settings_(settings) {}
    void draw(int subpage);
private:
    void preview(const Crosshair& profile);
    void profiles();

    MenuKit& kit_;
    Settings& settings_;
    std::string notice_;  // how the last copy or import went
};
