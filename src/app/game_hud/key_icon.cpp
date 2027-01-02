#include "app/game_hud/key_icon.h"
#include "game/settings/keys.h"
#include "game/ui/language.h"
#include <algorithm>
#include <cctype>
#include <cmath>
#include <windows.h>

namespace {
    constexpr HudColor kLetters{.0573f, .0573f, .0573f}, kPressed{.0976f, .7231f, .552f};
    constexpr float kPoints = 15, kSides = 9;

    // the part of the mouse that is lit; null for a key
    const char* mousePart(int key) {
        switch (key) {
        case VK_LBUTTON: return "mouse_left";
        case VK_RBUTTON: return "mouse_right";
        case VK_MBUTTON:
        case kWheelUp:
        case kWheelDown: return "mouse_wheel";
        default: return nullptr;
        }
    }

    // short, as on the key itself
    std::string label(int key) {
        switch (key) {
        case VK_ESCAPE: return "ESC";
        case VK_SPACE: return inEnglish() ? "SPACE" : upperCase(tr("Space Bar"));
        case VK_LSHIFT:
        case VK_RSHIFT: return "SHIFT";
        case VK_LCONTROL:
        case VK_RCONTROL: return "CTRL";
        case VK_LMENU:
        case VK_RMENU: return "ALT";
        case VK_XBUTTON1: return "M4";
        case VK_XBUTTON2: return "M5";
        }
        return upperCase(tr(keyName(key)));
    }
}

float keyIcon::width(const HudArt& art, int key) {
    return mousePart(key) ? kHeight : std::max(kHeight, std::ceil(art.measure(HudArt::Medium, kPoints, label(key)).x) + 2 * kSides);
}

void keyIcon::boxed(HudArt& art, int key, ImVec2 at, float k) {
    constexpr float kKey = 14, kRoom = 5;
    const float side = kHeight * k;
    art.smooth(at, {side, side}, HudColor{1, 1, 1, .2f});
    art.smooth(at, {side, k}, {});
    art.smooth({at.x, at.y + side - k}, {side, k}, {});
    art.smooth({at.x, at.y + k}, {k, side - 2 * k}, {});
    art.smooth({at.x + side - k, at.y + k}, {k, side - 2 * k}, {});
    if (const char* part = mousePart(key)) {
        art.image("mouse", at, {side, side});
        art.image(part, at, {side, side}, kPressed);
        return;
    }
    const std::string letters = label(key);
    const float points = kKey * k * std::min(1.f, (kHeight - 2 * kRoom) * k / std::max(1.f, art.measure(HudArt::Medium, kKey * k, letters).x));
    art.centered(HudArt::Medium, points, {at.x + side / 2, at.y + side / 2}, letters, {});
}

void keyIcon::draw(HudArt& art, int key, ImVec2 at, float alpha) {
    if (const char* part = mousePart(key)) {
        // the picture of the mouse leaves a wide border around it
        constexpr float kGrown = 5;
        const ImVec2 from{at.x - kGrown, at.y - kGrown}, size{kHeight + 2 * kGrown, kHeight + 2 * kGrown};
        art.image("mouse", from, size, HudColor{1, 1, 1, alpha});
        art.image(part, from, size, kPressed.faded(alpha));
        return;
    }
    const float w = width(art, key);
    art.stretched("key", at, {w, kHeight}, HudColor{1, 1, 1, alpha});
    art.centered(HudArt::Medium, kPoints, {at.x + w / 2, at.y + kHeight / 2}, label(key), kLetters.faded(alpha));
}
