// Keys of each action, with two slots per action. Codes: the Windows ones (1 to 254) and the mouse wheel.
#pragma once
#include <array>
#include <string>

enum Action {
    ActForward, ActBack, ActLeft, ActRight, ActJump, ActCrouch, ActWalk, ActPrimary, ActSecondary, ActMelee, ActLastWeapon, ActFire, ActAim,
        ActReload, ActInspect, ActUse, ActSpike, ActAbilityC, ActAbilityQ, ActAbilityE, ActUltimate, ActShop, ActScoreboard, ActChat, ActRestart, ActAngles, ActMarkPixel,
        kActionCount
};

inline constexpr int kWheelUp = 256, kWheelDown = 257, kKeyCount = 258;
inline bool isWheel(int key) { return key == kWheelUp || key == kWheelDown; }

// key: name in the settings file
struct ActionInfo {
    const char* lookupKey;
    const char* name;
    int standard;
};

extern const std::array<ActionInfo, kActionCount> kActionInfos;

struct Keys {
    std::array<std::array<int, 2>, kActionCount> t;
    Keys() { standard(); }
    void standard();
    void bind(int action, int place, int key);  // a key does a single action: it leaves where it was
};

std::string keyName(int key);

// Toggle or hold: returns whether the action applies now.
struct Toggle {
    bool on = false, before = false;

    bool step(bool pressed, bool toggle) {
        if (toggle) {
            if (pressed && !before) on = !on;
        } else on = pressed;
        before = pressed;
        return on;
    }
};
