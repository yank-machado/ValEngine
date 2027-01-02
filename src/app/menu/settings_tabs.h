// The pages of the settings: general, controls, video and audio. They only change the settings, and the key being chosen (ui).
#pragma once
#include "app/menu/menu_kit.h"
#include "engine/render/renderer.h"
#include "game/settings/settings.h"
#include <functional>
#include <string>

class SettingsTabs {
public:
    SettingsTabs(MenuKit& kit, Settings& settings, const Renderer& renderer) : kit_(kit), settings_(settings), renderer_(renderer) {}
    // skullChanged: of the default kill banner, which has to be told. notice: how the last import went, while it is news
    void general(const std::function<void()>& skullChanged, const std::function<void()>& importValorant, const std::string& notice);
    void controls(int subpage);
    void video();
    // error: why there is no sound. sample: plays the one of a perfect hit, as it was just chosen
    void audio(bool hasSound, const std::string& error, const std::function<void()>& sample);
private:
    void keyRow(Action action);
    void resolutionRow();

    MenuKit& kit_;
    Settings& settings_;
    const Renderer& renderer_;
};
