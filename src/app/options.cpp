#include "app/options.h"
#include "engine/assets/data_names.h"
#include "game/settings/keys.h"
#include <windows.h>
#include <cstdlib>
#include <fstream>
#include <sstream>
#include <shellapi.h>

namespace {
    std::string env(const char* name) {
        char b[8192]{};
        size_t n = 0;
        return getenv_s(&n, b, name) == 0 ? b : "";
    }

    double number(const char* name, double missing = 0) {
        const std::string v = env(name);
        return v.empty() ? missing : std::atof(v.c_str());
    }

    bool isOn(const char* name) { return env(name).starts_with('1'); }

    void readEnvironment(TestOptions& t) {
        t.language = env("VAL_LANGUAGE");
        t.visible = isOn("VAL_SHOW");
        t.fullscreen = isOn("VAL_FULLSCREEN");
        sscanf_s(env("VAL_RESOLUTION").c_str(), "%f %f", &t.resolution[0], &t.resolution[1]);
        t.renderScale = float(number("VAL_RENDER_SCALE", 100));
        t.trueStretch = isOn("VAL_TRUE_STRETCH") ? 1.f : 0.f;
        t.shop = isOn("VAL_SHOP");
        t.time = number("VAL_TIME", 3);
        t.limit = 180 + 2 * t.time;
        t.fixedStep = number("VAL_DT");
        t.volume = t.visible ? float(number("VAL_VOLUME")) : 0;
        if (const std::string eye = env("VAL_EYE"); !eye.empty()) {
            float yaw = 0, tilt = 0;
            sscanf_s(eye.c_str(), "bot %f %f", &t.botAway, &t.botSide);
            t.hasCamera = sscanf_s(eye.c_str(), "%f %f %f %f %f", &t.camera.eye.x, &t.camera.eye.y, &t.camera.eye.z, &yaw, &tilt)
                >= 3;
            t.camera.yaw = yaw * .0174532925f;
            t.camera.tilt = tilt * .0174532925f;
        }
        t.action = names::fromEnglish(env("VAL_ACTION"));
        t.weapon = env("VAL_WEAPON");
        t.swapTo = env("VAL_SWAP");
        t.skin = env("VAL_SKIN");
        t.hasPieces = sscanf_s(env("VAL_PIECES").c_str(), "%u %u", &t.grip, &t.side) == 2;
        t.request = env("VAL_REQUEST");
        t.trace = env("VAL_TRACE");
        t.hands = env("VAL_HANDS");
        t.dies = number("VAL_DIES", -1);
        t.agent = env("VAL_AGENT");  // all the bots are this one
        t.bots = env("VAL_BOTS");
        std::istringstream guns(env("VAL_BOTS_GUN"));
        for (std::string gun; guns >> gun;) t.botGuns.push_back(gun);
        t.botsReload = float(number("VAL_BOTS_RELOAD", -1));
        t.botsMode = env("VAL_BOTS_MODE");
        t.setup = !env("VAL_SETUP").empty();
        t.blood = env("VAL_BLOOD");
        t.voices = env("VAL_VOICES");
        t.tracers = env("VAL_TRACERS");
        t.left = env("VAL_LEFT");
        std::istringstream keys(env("VAL_KEYS"));
        for (FakeKey q; keys >> q.k >> q.from >> q.until;)
            if (q.k > 0 && q.k < kKeyCount) t.keys.push_back(q);
        std::istringstream clicks(env("VAL_CLICKS"));
        for (FakeClick c; clicks >> c.button >> c.from >> c.until >> c.x0 >> c.y0 >> c.x1 >> c.y1;)
            if (c.button >= 0 && c.button <= 2) t.clicks.push_back(c);
        sscanf_s(env("VAL_MOUSE").c_str(), "%ld %ld", &t.mouse, &t.mouseDown);
        sscanf_s(env("VAL_MOVE").c_str(), "%f %f %f %f %f", &t.move[0], &t.move[1], &t.move[2], &t.move[3], &t.move[4]);
        t.crosshairCode = env("VAL_CROSSHAIR");
        t.tab = int(number("VAL_TAB", -1));
        t.subtab = int(number("VAL_SUBTAB"));
        t.collection = env("VAL_COLLECTION");
        wchar_t query[192]{};
        const DWORD length = GetEnvironmentVariableW(L"VAL_SKIN_SEARCH", query, 192);
        if (length && length < 192) t.skinSearch = query;
        t.toggle = !env("VAL_TOGGLE").empty();
        t.update = isOn("VAL_UPDATE");
        t.updateFrom = env("VAL_UPDATE_FROM");
        t.refresh = isOn("VAL_REFRESH");
        t.shotAt = number("VAL_SHOT", 2.8);
        t.noEffects = isOn("VAL_NOFX");
        t.download = isOn("VAL_DOWNLOAD");
        t.bloom = float(number("VAL_BLOOM", -1));
        std::istringstream then(env("VAL_THEN"));
        std::string name;
        for (float at; then >> name >> at;) t.sequence.push_back({names::fromEnglish(name), at});
        t.strip = env("VAL_STRIP");
        t.match = env("VAL_MATCH");
        t.kills = int(number("VAL_KILLS"));
        const std::string song = env("VAL_SONG");
        t.song = std::filesystem::path(std::u8string(song.begin(), song.end())).wstring();
        t.songFrom = number("VAL_SONG_FROM");
        t.songVideo = isOn("VAL_SONG_VIDEO");
        t.editor = isOn("VAL_EDITOR");
        t.drill = env("VAL_DRILL");
        sscanf_s(env("VAL_DEATHMATCH").c_str(), "%d %d", &t.deathmatch, &t.deathmatchRank);
        t.clipboard = env("VAL_CLIPBOARD");
        t.newSong = isOn("VAL_NEW_SONG");
    }
}

Options readOptions() {
    Options o;
    int argc = 0;
    wchar_t** argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    TestOptions& t = o.test;
    t.on = argc >= 5 && std::wstring(argv[1]) == L"--test";
    if (t.on) {
        t.folder = argv[2];
        t.fps = float(_wtof(argv[3]));
        t.menu = _wtoi(argv[4]) != 0;
        if (argc >= 6) o.map = argv[5];
        t.hasPosition = argc >= 10;
        if (t.hasPosition) {
            t.position = {float(_wtof(argv[6])), float(_wtof(argv[7])), float(_wtof(argv[8]))};
            t.yaw = float(_wtof(argv[9])) * 0.0174532925f;
        }
        readEnvironment(t);
        o.horde = isOn("VAL_HORDE");
    } else if (argc >= 3 && std::wstring(argv[1]) == L"--map") {
        o.map = argv[2];
        if (argc >= 5 && std::wstring(argv[3]) == L"--drill") o.drill = argv[4];
    }
    o.preview = (argc == 2 && std::wstring(argv[1]) == L"--preview") || (t.on && o.map == L"--preview");
    if (o.preview) o.map.clear();  // use the same built-in room as a test without a map
    LocalFree(argv);
    wchar_t exe[MAX_PATH];
    GetModuleFileNameW(nullptr, exe, MAX_PATH);
    o.exe = exe;
    // the data is next to the folder of the application
    if (o.map.empty() && !t.on && !o.preview) o.map = (o.exe.parent_path().parent_path() / L"data" / L"Menu.map").wstring();
    std::ifstream(o.exe.parent_path() / "version.txt") >> o.version;
    return o;
}
