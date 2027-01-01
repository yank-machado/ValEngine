// The settings: general, controls, video and audio. The crosshair has a file of its own.
#include "app/menu/settings_tabs.h"
#include "app/rhythm/hit_sounds.h"
#include "app/window.h"
#include <algorithm>
#include <cmath>
#include <vector>

void SettingsTabs::general(const std::function<void()>& skullChanged) {
    kit_.beginList("general", MenuKit::kTop);
    kit_.section("ACCESSIBILITY");
    kit_.onOff("Show Enemy Highlight", settings_.outline);
    kit_.inside(true);
    kit_.enabled(settings_.outline > 0);
    int color = int(settings_.outlineColor);
    // in the order of BotHighlight
    if (kit_.dropdown("Enemy Highlight Color", color, {"Red (Default)", "Purple (Tritanopia)", "Yellow (Deuteranopia)"})) settings_.outlineColor = float(color);
    kit_.enabled(true);
    kit_.inside(false);

    kit_.section("MOUSE");
    kit_.slider("Sensitivity: Aim", settings_.sens, .01f, 3, 3, "The same number as in VALORANT. Click the box to write it.");
    kit_.slider("Scoped Sensitivity Multiplier", settings_.scopeSens, .1f, 3, 3);
    kit_.slider("ADS Sensitivity Multiplier", settings_.adsSens, .1f, 3, 3);

    kit_.section("OTHER");
    kit_.pair("First Person Handedness", settings_.leftHanded, "Right", "Left", "The hand that holds the weapons, the knife and the abilities.");

    kit_.section("INTERFACE");
    kit_.onOff("Show HUD", settings_.showHud, "Off: only the crosshair and the kill banner stay.");
    const auto& chatKey = settings_.keys.t[ActChat];
    kit_.onOff("Show Chat", settings_.showChat, ("Off: no message comes up. " + keyName(chatKey[chatKey[0] ? 0 : 1]) + " still opens it.").c_str());
    kit_.onOff("Show Kill Banner", settings_.killBanner, "Off: no kill sound either.");
    kit_.inside(true);
    kit_.enabled(settings_.killBanner > 0);
    if (kit_.onOff("Show Skull in the Default Banner", settings_.skull)) skullChanged();
    kit_.enabled(true);
    kit_.inside(false);

    kit_.section("EFFECTS");
    kit_.onOff("Show Blood", settings_.blood, "Off: sparks.");
    kit_.onOff("Show Bullet Tracers", settings_.tracers);
    kit_.endList();
}

void SettingsTabs::keyRow(Action a) {
    auto& slots = settings_.keys.t[size_t(a)];
    const int box = kit_.keys(kActionInfos[size_t(a)].name, keyName(slots[0]), keyName(slots[1]), ui.captureAction == a ? ui.captureSlot : -1);
    if (box < 0 || ui.captureAction >= 0) return;
    if (box >= 2) slots[size_t(box - 2)] = 0;
    else {
        ui.captureAction = a;
        ui.captureSlot = box;
        ui.captureReleased = false;
    }
}

void SettingsTabs::controls(int subpage) {
    kit_.sideText("Click a box and press a key, a mouse button or the wheel. Esc cancels, and the right button clears it.");
    if (kit_.side("RESET KEY BINDINGS")) kit_.ask("reset keys");
    if (kit_.confirm("reset keys", "RESET KEY BINDINGS", "Every key of the three pages goes back to the default.", "RESET")) settings_.keys.standard();
    kit_.subtabs({"ACTIONS", "EQUIPMENT", "INTERFACE"}, subpage);
    kit_.beginList("controls", MenuKit::kUnderSubtabs);
    switch (subpage) {
        case 0:
            kit_.section("MOVEMENT");
            for (const Action a : {ActForward, ActBack, ActLeft, ActRight}) keyRow(a);
            keyRow(ActWalk);
            kit_.onOff("Toggle Walk", settings_.toggleWalk);
            keyRow(ActJump);
            keyRow(ActCrouch);
            kit_.onOff("Toggle Crouch", settings_.toggleCrouch);
            kit_.section("WORLD");
            keyRow(ActUse);
            keyRow(ActSpike);
            kit_.section("ABILITIES");
            for (const Action a : {ActAbilityC, ActAbilityQ, ActAbilityE, ActUltimate}) keyRow(a);
            break;
        case 1:
            kit_.section("WEAPONS");
            for (const Action a : {ActFire, ActAim}) keyRow(a);
            kit_.pair("Aim Down Sights", settings_.toggleAim, "Hold", "Toggle");
            kit_.pair("Sniper Rifle Aim", settings_.toggleScope, "Hold", "Toggle");
            for (const Action a : {ActReload, ActInspect}) keyRow(a);
            kit_.section("EQUIP");
            for (const Action a : {ActPrimary, ActSecondary, ActMelee}) keyRow(a);
            kit_.pair("Auto-Equip Prioritizes", settings_.autoEquip, "Most Recent", "Strongest", "Which weapon comes back after an ability or the spike.");
            break;
        default:
            kit_.section("INTERFACE");
            for (const Action a : {ActShop, ActScoreboard, ActChat, ActRestart}) keyRow(a);
            kit_.section("PIXELS");
            for (const Action a : {ActAngles, ActMarkPixel}) keyRow(a);
    }
    kit_.endList();
}

// The window always covers the monitor: what changes is the size of what is drawn, stretched to it.
void SettingsTabs::resolutionRow() {
    struct Shape { int w, h; const char* name; };
    static constexpr Shape kKnown[]{
        {2560, 1440, "16:9"}, {1920, 1080, "16:9"}, {1760, 990, "16:9"}, {1600, 900, "16:9"}, {1366, 768, "16:9"}, {1280, 720, "16:9"},
        {2560, 1600, "16:10"}, {1920, 1200, "16:10"}, {1728, 1080, "16:10"}, {1680, 1050, "16:10"}, {1440, 900, "16:10"}, {1280, 800, "16:10"},
        {1920, 1440, "4:3"}, {1600, 1200, "4:3"}, {1440, 1080, "4:3"}, {1400, 1050, "4:3"}, {1280, 960, "4:3"}, {1152, 864, "4:3"}, {1024, 768, "4:3"},
        {1350, 1080, "5:4"}, {1280, 1024, "5:4"}};
    const int w = int(renderer_.windowWidth()), h = int(renderer_.windowHeight());
    std::vector<Shape> all{{0, 0, "Monitor"}};
    for (const Shape& s : kKnown)
        if (s.w <= w && s.h <= h && (s.w != w || s.h != h)) all.push_back(s);
    std::vector<std::string> names;
    int current = 0;
    for (size_t k = 0; k < all.size(); k++) {
        names.push_back(std::to_string(k ? all[k].w : w) + " x " + std::to_string(k ? all[k].h : h) + " (" + all[k].name + ")");
        if (k && all[k].w == int(settings_.resolutionWidth) && all[k].h == int(settings_.resolutionHeight)) current = int(k);
    }
    if (!kit_.dropdown("Resolution", current, names, "Always stretched to the whole monitor.")) return;
    settings_.resolutionWidth = float(all[size_t(current)].w);
    settings_.resolutionHeight = float(all[size_t(current)].h);
}

void SettingsTabs::video() {
    const auto fps = [&](const char* name, float& v) {
        int n = int(v);
        if (kit_.slider(name, n, 0, 500, nullptr, "Unlimited")) v = n > 0 && n < 30 ? 30.f : float(n);
    };
    kit_.beginList("video", MenuKit::kTop);
    kit_.section("DISPLAY");
    resolutionRow();
    const bool changesShape = std::abs(renderer_.screenWidth() * renderer_.windowHeight() - renderer_.windowWidth() * renderer_.screenHeight())
        > .01f * renderer_.windowWidth() * renderer_.screenHeight();
    kit_.inside(true);
    kit_.enabled(changesShape);
    kit_.onOff("True Stretched Resolution", settings_.trueStretch, changesShape
        ? "On: the world and the bots are stretched too, and less is seen at the sides. Off: only the interface and the crosshair are."
        : "Choose a resolution with another shape, such as 4:3, to use it.");
    kit_.enabled(true);
    kit_.inside(false);
    int scale = int(settings_.renderScale);
    if (kit_.slider("Render Scale", scale, 50, 200, "Of the world only. Below 100: more FPS and less detail. Above it: smoother edges and fewer FPS.", nullptr, "%"))
        settings_.renderScale = float(scale);
    kit_.section("LIMIT FPS");
    fps("Max FPS in Game", settings_.gameFps);
    fps("Max FPS in Menus", settings_.menuFps);
    kit_.section("STATS");
    kit_.onOff("Show FPS and Speed", settings_.showInfo);
    kit_.endList();
}

void SettingsTabs::audio(bool hasSound, const std::string& error, const std::function<void()>& sample) {
    kit_.beginList("audio", MenuKit::kTop);
    kit_.section("GAME");
    const auto volume = [&](const char* name, float& v) {
        float hundred = v * 100;
        if (kit_.slider(name, hundred, 0, 100, 0)) v = hundred / 100;
    };
    volume("Overall Volume", settings_.volume);
    kit_.onOff("Announcer and Agent Voices", settings_.narration);
    if (!hasSound) kit_.note(error);
    kit_.section("RHYTHM");
    volume("Music Volume", settings_.musicVolume);
    volume("Hit Volume", settings_.hitVolume);
    if (kit_.settled()) sample();
    std::vector<std::string> sounds;
    for (int k = 0; k < HitSounds::count(); k++) sounds.push_back(HitSounds::name(k));
    int which = int(settings_.hitSound);
    if (kit_.dropdown("Hit Sound", which, sounds)) {
        settings_.hitSound = float(which);
        sample();
    }
    kit_.slider("Timing Offset", settings_.musicOffset, -300, 300, 0, "Raise it if your perfect shots count as late.", nullptr, " ms");
    kit_.endList();
}
