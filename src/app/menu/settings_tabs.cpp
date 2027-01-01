// The settings: general, controls, video and audio. The crosshair has a file of its own.
#include "app/app.h"
#include <algorithm>
#include <cmath>

void App::generalPage() {
    kit.beginList("general", MenuKit::kTop);
    kit.section("ACCESSIBILITY");
    kit.onOff("Show Enemy Highlight", settings.outline);
    kit.inside(true);
    kit.enabled(settings.outline > 0);
    int color = int(settings.outlineColor);
    // in the order of BotHighlight
    if (kit.dropdown("Enemy Highlight Color", color, {"Red (Default)", "Purple (Tritanopia)", "Yellow (Deuteranopia)"})) settings.outlineColor = float(color);
    kit.enabled(true);
    kit.inside(false);

    kit.section("MOUSE");
    kit.slider("Sensitivity: Aim", settings.sens, .01f, 3, 3, "The same number as in VALORANT. Click the box to write it.");
    kit.slider("Scoped Sensitivity Multiplier", settings.scopeSens, .1f, 3, 3);
    kit.slider("ADS Sensitivity Multiplier", settings.adsSens, .1f, 3, 3);

    kit.section("OTHER");
    kit.pair("First Person Handedness", settings.leftHanded, "Right", "Left", "The hand that holds the weapons, the knife and the abilities.");

    kit.section("INTERFACE");
    kit.onOff("Show HUD", settings.showHud, "Off: only the crosshair and the kill banner stay.");
    const auto& chatKey = settings.keys.t[ActChat];
    kit.onOff("Show Chat", settings.showChat, ("Off: no message comes up. " + keyName(chatKey[chatKey[0] ? 0 : 1]) + " still opens it.").c_str());
    kit.onOff("Show Kill Banner", settings.killBanner, "Off: no kill sound either.");
    kit.inside(true);
    kit.enabled(settings.killBanner > 0);
    if (kit.onOff("Show Skull in the Default Banner", settings.skull)) banner.skull(settings.skull > 0);
    kit.enabled(true);
    kit.inside(false);

    kit.section("EFFECTS");
    kit.onOff("Show Blood", settings.blood, "Off: sparks.");
    kit.onOff("Show Bullet Tracers", settings.tracers);
    kit.endList();
}

void App::keyRow(Action a) {
    auto& slots = settings.keys.t[size_t(a)];
    const int box = kit.keys(kActionInfos[size_t(a)].name, keyName(slots[0]), keyName(slots[1]), ui.captureAction == a ? ui.captureSlot : -1);
    if (box < 0 || ui.captureAction >= 0) return;
    if (box >= 2) slots[size_t(box - 2)] = 0;
    else {
        ui.captureAction = a;
        ui.captureSlot = box;
        ui.captureReleased = false;
    }
}

void App::controlsPage() {
    kit.sideText("Click a box and press a key, a mouse button or the wheel. Esc cancels, and the right button clears it.");
    if (kit.side("RESET KEY BINDINGS")) kit.ask("reset keys");
    if (kit.confirm("reset keys", "RESET KEY BINDINGS", "Every key of the three pages goes back to the default.", "RESET")) settings.keys.standard();
    kit.subtabs({"ACTIONS", "EQUIPMENT", "INTERFACE"}, subpage[ControlsPage]);
    kit.beginList("controls", MenuKit::kUnderSubtabs);
    switch (subpage[ControlsPage]) {
        case 0:
            kit.section("MOVEMENT");
            for (const Action a : {ActForward, ActBack, ActLeft, ActRight}) keyRow(a);
            keyRow(ActWalk);
            kit.onOff("Toggle Walk", settings.toggleWalk);
            keyRow(ActJump);
            keyRow(ActCrouch);
            kit.onOff("Toggle Crouch", settings.toggleCrouch);
            kit.section("WORLD");
            keyRow(ActUse);
            keyRow(ActSpike);
            kit.section("ABILITIES");
            for (const Action a : {ActAbilityC, ActAbilityQ, ActAbilityE, ActUltimate}) keyRow(a);
            break;
        case 1:
            kit.section("WEAPONS");
            for (const Action a : {ActFire, ActAim}) keyRow(a);
            kit.pair("Aim Down Sights", settings.toggleAim, "Hold", "Toggle");
            kit.pair("Sniper Rifle Aim", settings.toggleScope, "Hold", "Toggle");
            for (const Action a : {ActReload, ActInspect}) keyRow(a);
            kit.section("EQUIP");
            for (const Action a : {ActPrimary, ActSecondary, ActMelee}) keyRow(a);
            kit.pair("Auto-Equip Prioritizes", settings.autoEquip, "Most Recent", "Strongest", "Which weapon comes back after an ability or the spike.");
            break;
        default:
            kit.section("INTERFACE");
            for (const Action a : {ActShop, ActScoreboard, ActChat, ActRestart}) keyRow(a);
            kit.section("PIXELS");
            for (const Action a : {ActAngles, ActMarkPixel}) keyRow(a);
    }
    kit.endList();
}

// The window always covers the monitor: what changes is the size of what is drawn, stretched to it.
void App::resolutionRow() {
    struct Shape { int w, h; const char* name; };
    static constexpr Shape kKnown[]{
        {2560, 1440, "16:9"}, {1920, 1080, "16:9"}, {1760, 990, "16:9"}, {1600, 900, "16:9"}, {1366, 768, "16:9"}, {1280, 720, "16:9"},
        {2560, 1600, "16:10"}, {1920, 1200, "16:10"}, {1728, 1080, "16:10"}, {1680, 1050, "16:10"}, {1440, 900, "16:10"}, {1280, 800, "16:10"},
        {1920, 1440, "4:3"}, {1600, 1200, "4:3"}, {1440, 1080, "4:3"}, {1400, 1050, "4:3"}, {1280, 960, "4:3"}, {1152, 864, "4:3"}, {1024, 768, "4:3"},
        {1350, 1080, "5:4"}, {1280, 1024, "5:4"}};
    const int w = int(renderer.windowWidth()), h = int(renderer.windowHeight());
    std::vector<Shape> all{{0, 0, "Monitor"}};
    for (const Shape& s : kKnown)
        if (s.w <= w && s.h <= h && (s.w != w || s.h != h)) all.push_back(s);
    std::vector<std::string> names;
    int current = 0;
    for (size_t k = 0; k < all.size(); k++) {
        names.push_back(std::to_string(k ? all[k].w : w) + " x " + std::to_string(k ? all[k].h : h) + " (" + all[k].name + ")");
        if (k && all[k].w == int(settings.resolutionWidth) && all[k].h == int(settings.resolutionHeight)) current = int(k);
    }
    if (!kit.dropdown("Resolution", current, names, "Always stretched to the whole monitor.")) return;
    settings.resolutionWidth = float(all[size_t(current)].w);
    settings.resolutionHeight = float(all[size_t(current)].h);
}

void App::videoPage() {
    const auto fps = [&](const char* name, float& v) {
        int n = int(v);
        if (kit.slider(name, n, 0, 500, nullptr, "Unlimited")) v = n > 0 && n < 30 ? 30.f : float(n);
    };
    kit.beginList("video", MenuKit::kTop);
    kit.section("DISPLAY");
    resolutionRow();
    const bool changesShape = std::abs(renderer.screenWidth() * renderer.windowHeight() - renderer.windowWidth() * renderer.screenHeight())
        > .01f * renderer.windowWidth() * renderer.screenHeight();
    kit.inside(true);
    kit.enabled(changesShape);
    kit.onOff("True Stretched Resolution", settings.trueStretch, changesShape
        ? "On: the world and the bots are stretched too, and less is seen at the sides. Off: only the interface and the crosshair are."
        : "Choose a resolution with another shape, such as 4:3, to use it.");
    kit.enabled(true);
    kit.inside(false);
    int scale = int(settings.renderScale);
    if (kit.slider("Render Scale", scale, 50, 200, "Of the world only. Below 100: more FPS and less detail. Above it: smoother edges and fewer FPS.", nullptr, "%"))
        settings.renderScale = float(scale);
    kit.section("LIMIT FPS");
    fps("Max FPS in Game", settings.gameFps);
    fps("Max FPS in Menus", settings.menuFps);
    kit.section("STATS");
    kit.onOff("Show FPS and Speed", settings.showInfo);
    kit.endList();
}

void App::audioPage() {
    kit.beginList("audio", MenuKit::kTop);
    kit.section("GAME");
    const auto volume = [&](const char* name, float& v) {
        float hundred = v * 100;
        if (kit.slider(name, hundred, 0, 100, 0)) v = hundred / 100;
    };
    volume("Overall Volume", settings.volume);
    kit.onOff("Announcer and Agent Voices", settings.narration);
    if (!hasSound) kit.note(soundError);
    kit.section("RHYTHM");
    volume("Music Volume", settings.musicVolume);
    volume("Hit Volume", settings.hitVolume);
    if (kit.settled()) hitSound(Judgement::Perfect);
    std::vector<std::string> sounds;
    for (int k = 0; k < HitSounds::count(); k++) sounds.push_back(HitSounds::name(k));
    int which = int(settings.hitSound);
    if (kit.dropdown("Hit Sound", which, sounds)) {
        settings.hitSound = float(which);
        hitSound(Judgement::Perfect);
    }
    kit.slider("Timing Offset", settings.musicOffset, -300, 300, 0, "Raise it if your perfect shots count as late.", nullptr, " ms");
    kit.endList();
}
