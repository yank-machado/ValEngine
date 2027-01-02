// Local VALORANT settings importer: RiotUserSettings.ini, SavedCrosshairProfileData and BackupKeybinds.json.
#define NOMINMAX
#define WIN32_LEAN_AND_MEAN
#include "game/settings/valorant_config.h"
#include <windows.h>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <fstream>

static int failures = 0;

static void verifies(const char* name, bool ok) {
    std::printf("%s %s\n", ok ? "ok   " : "FAIL", name);
    failures += !ok;
}

static bool nearby(float a, float b, float e = 1e-3f) { return std::fabs(a - b) < e; }

static void writeFile(const std::filesystem::path& p, const std::string& content) {
    std::filesystem::create_directories(p.parent_path());
    std::ofstream out(p, std::ios::binary | std::ios::trunc);
    out << content;
}

int main() {
    const auto tempRoot = std::filesystem::temp_directory_path() / L"valengine_valorant_config_tests";
    std::error_code ec;
    std::filesystem::remove_all(tempRoot, ec);
    std::filesystem::create_directories(tempRoot, ec);

    // 1. Empty folder returns error and leaves settings untouched.
    {
        Settings s;
        s.sens = .55f;
        ValorantImport res;
        std::string err;
        const bool ok = importLatestValorantConfig(s, res, err, tempRoot);
        verifies("empty folder fails cleanly", !ok && !err.empty() && nearby(s.sens, .55f));
    }

    // 2. Older account vs newer account: picks the most recently modified RiotUserSettings.ini.
    const auto oldAcct = tempRoot / L"account-older-na";
    const auto newAcct = tempRoot / L"account-newer-eu";
    writeFile(oldAcct / L"Windows" / L"RiotUserSettings.ini",
        "[Settings]\n"
        "EAresFloatSettingName::MouseSensitivity=0.95\n");

    const std::string escapedProfiles =
        "\"{\\\"currentProfile\\\":1,\\\"profiles\\\":["
        "{\\\"profileName\\\":\\\"Cyan\\\\tMain\\\",\\\"bUsePrimaryCrosshairForADS\\\":true,\\\"bUseAdvancedOptions\\\":true,"
        "\\\"primary\\\":{\\\"color\\\":{\\\"r\\\":0,\\\"g\\\":255,\\\"b\\\":255,\\\"a\\\":255},\\\"bUseCustomColor\\\":false,"
        "\\\"bHasOutline\\\":true,\\\"outlineThickness\\\":1,\\\"outlineOpacity\\\":0,\\\"bDisplayCenterDot\\\":false,"
        "\\\"bFadeCrosshairWithFiringError\\\":false,\\\"bFixMinErrorAcrossWeapons\\\":true,"
        "\\\"innerLines\\\":{\\\"bShowLines\\\":true,\\\"lineThickness\\\":2,\\\"lineLength\\\":4,\\\"lineLengthVertical\\\":4,"
        "\\\"bAllowVertScaling\\\":false,\\\"lineOffset\\\":2,\\\"opacity\\\":1,\\\"bShowMovementError\\\":false,\\\"bShowShootingError\\\":false},"
        "\\\"outerLines\\\":{\\\"bShowLines\\\":false}},"
        "\\\"sniper\\\":{\\\"centerDotColor\\\":{\\\"r\\\":0,\\\"g\\\":255,\\\"b\\\":0,\\\"a\\\":255},\\\"bUseCustomCenterDotColor\\\":false,"
        "\\\"bDisplayCenterDot\\\":true,\\\"centerDotSize\\\":1.00001,\\\"centerDotOpacity\\\":1}},"
        "{\\\"profileName\\\":\\\"Custom ADS\\\",\\\"bUsePrimaryCrosshairForADS\\\":false,\\\"bUseAdvancedOptions\\\":true,"
        "\\\"primary\\\":{\\\"bUseCustomColor\\\":true,\\\"colorCustom\\\":{\\\"r\\\":16,\\\"g\\\":170,\\\"b\\\":255,\\\"a\\\":255},"
        "\\\"bHasOutline\\\":false,\\\"bDisplayCenterDot\\\":true,\\\"centerDotSize\\\":3,\\\"centerDotOpacity\\\":1,"
        "\\\"innerLines\\\":{\\\"bShowLines\\\":false},\\\"outerLines\\\":{\\\"bShowLines\\\":false}},"
        "\\\"aDS\\\":{\\\"color\\\":{\\\"r\\\":255,\\\"g\\\":255,\\\"b\\\":0,\\\"a\\\":255},\\\"bUseCustomColor\\\":false,"
        "\\\"bHasOutline\\\":true,\\\"bDisplayCenterDot\\\":true,\\\"centerDotSize\\\":2,\\\"centerDotOpacity\\\":0.8,"
        "\\\"innerLines\\\":{\\\"bShowLines\\\":false},\\\"outerLines\\\":{\\\"bShowLines\\\":false}},"
        "\\\"sniper\\\":{\\\"bUseCustomCenterDotColor\\\":true,\\\"centerDotColorCustom\\\":{\\\"r\\\":255,\\\"g\\\":0,\\\"b\\\":128,\\\"a\\\":255},"
        "\\\"bDisplayCenterDot\\\":true,\\\"centerDotSize\\\":0.75,\\\"centerDotOpacity\\\":0.9}}"
        "]}\"";

    writeFile(newAcct / L"Windows" / L"RiotUserSettings.ini",
        "[Settings]\n"
        "EAresFloatSettingName::MouseSensitivity=0.180000007\n"
        "EAresFloatSettingName::MouseSensitivityADS=1.00008011\n"
        "EAresFloatSettingName::MouseSensitivityZoomed=0.850000024\n"
        "EAresBoolSettingName::HoldInputForADS=True\n"
        "EAresBoolSettingName::HoldInputForSniperScopes=True\n"
        "EAresBoolSettingName::ToggleCrouch=True\n"
        "EAresBoolSettingName::LeftHanded=True\n"
        "EAresBoolSettingName::ShowBulletTracers=False\n"
        "EAresIntSettingName::ColorBlindMode=2\n"
        "EAresStringSettingName::SavedCrosshairProfileData=" + escapedProfiles + "\n");

    writeFile(newAcct / L"WindowsClient" / L"BackupKeybinds.json",
        "{\n"
        "  \"actionMappings\": [\n"
        "    {\"name\": \"Jump\", \"bindIndex\": 1, \"key\": \"MouseScrollDown\"},\n"
        "    {\"name\": \"EquipLastUsed\", \"bindIndex\": 0, \"key\": \"MouseScrollUp\"},\n"
        "    {\"name\": \"Activate_Level\", \"bindIndex\": 0, \"key\": \"G\"},\n"
        "    {\"name\": \"UseAlternateObject\", \"bindIndex\": 1, \"key\": \"ThumbMouseButton\"},\n"
        "    {\"name\": \"Activate_GrenadeAbility\", \"bindIndex\": 0, \"key\": \"T\"},\n"
        "    {\"name\": \"ToggleShop\", \"bindIndex\": 0, \"key\": \"N\"},\n"
        "    {\"name\": \"ShowScoreboard\", \"bindIndex\": 0, \"key\": \"CapsLock\"},\n"
        "    {\"name\": \"TeamChat\", \"bindIndex\": 0, \"key\": \"U\"},\n"
        "    {\"name\": \"Walk\", \"bindIndex\": 0, \"key\": \"O\", \"shift\": true},\n"
        "    {\"name\": \"Activate_Ability1\", \"bindIndex\": 0, \"key\": \"ThumbMouseButton2\"},\n"
        "    {\"name\": \"Inspect\", \"bindIndex\": 0, \"key\": \"None\", \"characterName\": \"None\"},\n"
        "    {\"name\": \"Reload\", \"bindIndex\": 0, \"key\": \"P\", \"characterName\": \"Wushu\"},\n"
        "    {\"name\": \"UnknownAction\", \"bindIndex\": 0, \"key\": \"F9\"}\n"
        "  ],\n"
        "  \"axisMappings\": [\n"
        "    {\"name\": \"MoveForward\", \"bindIndex\": 0, \"key\": \"Z\", \"scale\": 1.0}\n"
        "  ]\n"
        "}\n");

    const auto now = std::filesystem::file_time_type::clock::now();
    std::filesystem::last_write_time(oldAcct / L"Windows" / L"RiotUserSettings.ini", now - std::chrono::hours(2), ec);
    std::filesystem::last_write_time(newAcct / L"Windows" / L"RiotUserSettings.ini", now, ec);

    {
        const auto accounts = valorantAccounts(tempRoot);
        verifies("accounts sorted newest first", accounts.size() == 2 && accounts[0].filename() == L"account-newer-eu");

        Settings s;
        s.keys.bind(ActRestart, 0, VK_F6);
        ValorantImport res;
        std::string err;
        const bool ok = importLatestValorantConfig(s, res, err, tempRoot);
        verifies("imports latest account", ok && err.empty() && res.account == "account-newer-eu");
        verifies("sensitivity and multipliers", res.sens && nearby(s.sens, .18f) && nearby(s.adsSens, 1.f) && nearby(s.scopeSens, .85f));
        verifies("hold/toggle and accessibility",
            s.toggleAim == 0.f && s.toggleScope == 0.f && s.toggleCrouch == 1.f && s.leftHanded == 1.f
            && s.tracers == 0.f && s.outlineColor == 2.f);
        verifies("crosshair profiles and active index",
            res.crosshairs == 2 && s.crosshairs.size() == 2 && s.currentCrosshair == 1.f
            && s.crosshairs[0].name == "Cyan Main" && s.crosshairs[1].name == "Custom ADS");
        verifies("preset cyan crosshair parsed",
            !s.crosshairs[0].primary.customColor && s.crosshairs[0].primary.color == 5
            && s.crosshairs[0].primary.inside.length == 4 && s.crosshairs[0].primary.inside.offset == 2
            && !s.crosshairs[0].primary.outside.shows && s.crosshairs[0].primary.noMinError
            && !s.crosshairs[0].fadeOnShot && s.crosshairs[0].scope.color == 1);
        verifies("custom RGBA + separate ADS + sniper color parsed",
            !s.crosshairs[1].primaryWhenAiming && s.crosshairs[1].primary.customColor
            && s.crosshairs[1].primary.rgba == 0x10AAFFFFu && s.crosshairs[1].sight.color == 4
            && s.crosshairs[1].scope.customColor && s.crosshairs[1].scope.rgba == 0xFF0080FFu
            && nearby(s.crosshairs[1].scope.size, .75f));

        // Round-trip every imported crosshair through writeCode -> parseCode to prove full compatibility.
        bool roundTripOk = true;
        for (const Crosshair& ch : s.crosshairs) {
            Crosshair check;
            std::string parseErr;
            const std::string code = writeCode(ch);
            if (!parseCode(code, check, parseErr) || writeCode(check) != code) roundTripOk = false;
        }
        verifies("imported crosshairs round-trip through writeCode/parseCode", roundTripOk);

        verifies("keybinds mapped (wheel, mouse4/5, unbind, axis)",
            res.keys >= 5 && s.keys.t[ActJump][0] == VK_SPACE && s.keys.t[ActJump][1] == kWheelDown
            && s.keys.t[ActLastWeapon][0] == kWheelUp
            && s.keys.t[ActSpike][0] == '4' && s.keys.t[ActSpike][1] == VK_XBUTTON1
            && s.keys.t[ActAbilityQ][0] == VK_XBUTTON2 && s.keys.t[ActInspect][0] == 0
            && s.keys.t[ActForward][0] == 'Z');
        verifies("the key of a single agent is left out", s.keys.t[ActReload][0] == 'R');
        verifies("names of the game: ability C, shop, scoreboard and chat", s.keys.t[ActAbilityC][0] == 'T' && s.keys.t[ActShop][0] == 'N'
            && s.keys.t[ActScoreboard][0] == VK_CAPITAL && s.keys.t[ActChat][0] == 'U');
        verifies("a key with Shift is left out", s.keys.t[ActWalk][0] == VK_LSHIFT);
        verifies("the key to restart a drill stays", s.keys.t[ActRestart][0] == VK_F6);
    }

    // What is not in the file is the standard of VALORANT, and no longer what was here.
    {
        Settings s;
        s.adsSens = s.scopeSens = .5f;
        s.toggleAim = s.toggleScope = s.tracers = s.blood = 0;
        s.toggleCrouch = s.toggleWalk = s.leftHanded = s.autoEquip = s.outlineColor = 1;
        s.crosshairs[0].name = "KeepMe";
        ValorantImport res;
        std::string err;
        verifies("what is missing is the standard of the game", importValorantConfig(s, oldAcct, res, err) && nearby(s.sens, .95f)
            && s.adsSens == 1 && s.scopeSens == 1 && s.toggleAim == 1 && s.toggleScope == 1 && s.tracers == 1 && s.blood == 1
            && s.toggleCrouch == 0 && s.toggleWalk == 0 && s.leftHanded == 0 && s.autoEquip == 0 && s.outlineColor == 0);
        verifies("no saved crosshair and no keys: the ones here stay", s.crosshairs[0].name == "KeepMe" && res.crosshairs == 0 && res.keys == 0);

        writeFile(oldAcct / L"WindowsClient" / L"BackupKeybinds.json", "{}");
        std::filesystem::last_write_time(oldAcct / L"WindowsClient" / L"BackupKeybinds.json", now + std::chrono::hours(1), ec);
        verifies("the last account used comes first, even without new settings", valorantAccounts(tempRoot).front() == oldAcct);

        writeFile(tempRoot / L"account-empty" / L"Windows" / L"RiotUserSettings.ini", "");
        s.sens = .55f;
        verifies("an empty file changes nothing", !importValorantConfig(s, tempRoot / L"account-empty", res, err) && nearby(s.sens, .55f));
    }

    // 3. Corrupt JSON in crosshairs and keybinds does not crash or corrupt existing crosshairs.
    {
        const auto badAcct = tempRoot / L"account-bad-json";
        writeFile(badAcct / L"Windows" / L"RiotUserSettings.ini",
            "EAresFloatSettingName::MouseSensitivity=0.25\n"
            "EAresStringSettingName::SavedCrosshairProfileData={not valid json\n");
        writeFile(badAcct / L"WindowsClient" / L"BackupKeybinds.json", "{broken");
        Settings s;
        s.crosshairs[0].name = "KeepMe";
        ValorantImport res;
        std::string err;
        const bool ok = importValorantConfig(s, badAcct, res, err);
        verifies("malformed JSON keeps existing crosshairs and still imports sens",
            ok && nearby(s.sens, .25f) && res.crosshairs == 0 && s.crosshairs[0].name == "KeepMe");
    }

    std::filesystem::remove_all(tempRoot, ec);
    return failures ? 1 : 0;
}
