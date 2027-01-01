#include "app/app.h"
#include "app/hud_style.h"
#include "engine/render/shader.h"
#include <algorithm>
#include <random>
#include <utility>
#include <cctype>
#include <imgui_impl_dx11.h>
#include <imgui_impl_win32.h>
#include <psapi.h>
#include <timeapi.h>

static GameReader& extractorOf(Program& p, const std::filesystem::path& data) {
    if (!p.extractor) p.extractor = std::make_unique<GameReader>(data, L"extraction.log");
    return *p.extractor;
}

static Refresher& refresherOf(Program& p, const std::filesystem::path& data) {
    if (!p.refresher) p.refresher = std::make_unique<Refresher>(data);
    return *p.refresher;
}

App::App(Options o, Program& p)
    : options(std::move(o)), test(options.test), program(p), renderer(p.renderer), dataFolder(std::filesystem::path(options.map).parent_path()),
      reader(dataFolder), extractor(extractorOf(p, dataFolder)), readings(dataFolder), extraction(p.extraction), extracting(p.extracting),
      refresher(refresherOf(p, dataFolder)), impactsFile(dataPath(dataFolder, GameData::Impacts)), spikeFile(dataPath(dataFolder, GameData::Spike)),
      surfacesFolder(dataPath(dataFolder, GameData::Surfaces)), narrator(dataPath(dataFolder, GameData::Voices)),
      statsFile(dataPath(dataFolder, GameData::Stats)), bannersFolder(dataPath(dataFolder, GameData::Banners)), hudFile(dataPath(dataFolder, GameData::Hud)),
      handsFolder(dataPath(dataFolder, GameData::Hands)) {}

void App::message(const std::string& text, const char* title, UINT icon) const {
    if (!test.on) MessageBoxA(window, text.c_str(), title, icon);
}

int App::run(HINSTANCE instance) {
    const double asked = now();
    if (test.on) {
        ui.unattended = true;
        // a crash ends the test instead of opening a Windows dialog; and whoever is using the computer comes first
        SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX);
        _set_abort_behavior(0, _WRITE_ABORT_MSG | _CALL_REPORTFAULT);
        SetPriorityClass(GetCurrentProcess(), BELOW_NORMAL_PRIORITY_CLASS);
    }
    settingsFile = (options.exe.parent_path() / "settings.ini").string();
    if (!test.on) loadSettings(settings, settingsFile);
    else {
        settings.gameFps = settings.menuFps = test.fps;
        settings.resolutionWidth = test.resolution[0];
        settings.resolutionHeight = test.resolution[1];
        settings.renderScale = test.renderScale;
        settings.trueStretch = test.trueStretch;
    }
    keepShaders(dataFolder / L"shaders");
    if (!openWindow(instance)) return 1;
    showScreen();
    if (hasCurrent(dataFolder, GameData::Hud)) loadHud();
    buildLevel(level, options.map);
    if (!setup()) {
        close();
        return 0;
    }
    if (!gameHud.art.ready() && hasCurrent(dataFolder, GameData::Hud)) loadHud();
    hasSound = sound.init(soundError);
    bool isOpen = false;
    whileLoading({[&] { isOpen = loadLevel(); }, [&] { startGear(); }});
    if (!isOpen || !startRhythm()) return 1;
    // it uses the video: never in the threads above, while the window is being drawn with it
    if (level.hasMap && !level.isBackdrop) parts.init();
    mode = makeGameMode(level);
    kit.say = [this](MenuKit::Cue cue) { say(cue); };
    pictures.init(renderer.dev(), dataFolder / L"icons");
    if (rhythm || level.isMenu) ui.menuOpen = true;  // to pick a song, or where to go
    backToStart();
    if (!level.isMenu) startBots();
    if (test.on) testSettings();
    startTraining();
    restartBots();
    if (test.on && !test.drill.empty()) {
        const auto file = drillsFolder() / (test.drill + ".drill");
        placeCamera();
        test.editor ? editDrill(file) : playDrill(file);
    }
    if (!options.drill.empty() && level.hasMap) {
        placeCamera();
        playDrill(options.drill);
    }
    if (options.horde && level.hasMap) {
        placeCamera();
        playHorde(false);
    }
    startReaders();
    connectCombat();
    hands = !test.on || !test.keys.empty() || test.mouse || test.mouseDown;
    startClock();
    startChat();
    measures.openingMs = (now() - asked) * 1000;
    while (!ui.quit)
        if (!frame()) break;
    close();
    return 0;
}

bool App::openWindow(HINSTANCE instance) {
    timeBeginPeriod(1);
    const bool isFirst = !program.window;
    if (isFirst) {
        SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
        ui.renderer = &renderer;
        window = program.window = createWindow(instance, !test.on || test.fullscreen);
        if (!window || !renderer.init(window)) {
            message(renderer.error(), "Video error", MB_ICONERROR);
            return false;
        }
        const RAWINPUTDEVICE rd{1, 2, 0, window};
        RegisterRawInputDevices(&rd, 1, sizeof rd);
    } else {
        window = program.window;
        ui.quit = ui.menuOpen = ui.shopOpen = ui.holdsEscape = false;
        ui.captureAction = -1;
        Weapon::match = {};
    }
    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    ImGui::GetIO().IniFilename = nullptr;
    dpi = float(GetDpiForWindow(window)) / 96;
    MenuKit::style(dpi);
    ImGui::GetIO().Fonts->AddFontFromFileTTF("C:\\Windows\\Fonts\\segoeui.ttf", 16);
    hud::mergeSymbols(16);  // names of songs
    hud::loadFonts();
    ImGui_ImplWin32_Init(window);
    ImGui_ImplDX11_Init(renderer.dev(), renderer.ctx());
    if (ui.unattended) {
        static std::string ours;  // the one of the computer stays as it is
        ours = test.clipboard;
        ImGui::GetPlatformIO().Platform_SetClipboardTextFn = [](ImGuiContext*, const char* text) { ours = text; };
        ImGui::GetPlatformIO().Platform_GetClipboardTextFn = [](ImGuiContext*) { return ours.c_str(); };
    }
    ui.ready = true;
    if (isFirst && (!test.on || test.visible)) ShowWindow(window, test.on ? SW_SHOWNOACTIVATE : SW_SHOW);
    if (isFirst && !test.on) SetForegroundWindow(window);
    return true;
}

// Not in the thread of the window: nothing here can draw or use the interface.
bool App::loadLevel() {
    const Vec3 sky = level.skyColor.value_or(Vec3{.45f, .6f, .78f});
    renderer.sky[0] = sky.x;
    renderer.sky[1] = sky.y;
    renderer.sky[2] = sky.z;
    if (level.sign) {
        std::string e;
        if (!sign.init(renderer.dev(), level.sign->text, level.sign->center, level.sign->width, level.sign->relief, e) && test.on)
            std::ofstream(test.folder / L"sign.txt") << e;
    }
    if (std::string e; !level.glass.empty() && !glass.init(renderer.dev(), level.glass, e) && test.on)
        std::ofstream(test.folder / L"glass.txt") << e;
    if (level.isBackdrop) openBackdrop();
    else if (!level.file.empty()) {
        std::string error;
        const bool isRead = loadLevelFile(level, error);
        loadingDone = loadingDone + .4f;
        if (!isRead || !scene.init(renderer, level.map, error)) {
            level.hasMap = false;
            if (test.on) std::ofstream(test.folder / L"measurement.txt") << "ERROR " << error << '\n';
            message(error, "Map not loaded", MB_ICONERROR);
            if (test.on) return false;
        }
        if (level.hasMap) {
            startFromMap(level);
            findWays();
        }
        dropDrawnMap();
    }
    if (test.hasPosition) {
        level.start.pos = test.position;
        level.startYaw = test.yaw;
    }
    return true;
}

// The weapons, the hands and the bots.
void App::startGear() {
    startWeapons();
    startKnife();
    startHands();
    loadingDone = loadingDone + .15f;
    if (hasWeapons && hasCurrent(dataFolder, GameData::Impacts)) impactsRead = impacts.init(renderer, impactsFile.wstring(), impactsError);
    if (!level.isMenu) readBots();
    loadingDone = loadingDone + .2f;
}

// The songs use the interface, which belongs to the thread of the window.
bool App::startRhythm() {
    if (!level.screen) return true;
    std::string e;
    rhythm = std::make_unique<RhythmStage>();
    if (!rhythm->init(renderer, *level.screen, dataFolder.parent_path() / L"beatmaps", window, e)) {
        message(e, "Rhythm mode not loaded", MB_ICONERROR);
        return false;
    }
    if (!test.song.empty()) rhythm->openForTest(test.song, test.songFrom, test.menu && test.editor, test.newSong);
    return true;
}

// Walking the whole map takes a moment: it goes on behind, over a copy, since the pieces of the map move meanwhile.
void App::findWays() {
    ways = std::async(std::launch::async, [world = level.world(), start = level.start.pos]() -> std::shared_ptr<const Ways> {
        auto r = std::make_shared<Ways>();
        r->find(world, {start});
        return r;
    }).share();
}

// What the scene already has does not stay in memory twice.
void App::dropDrawnMap() {
    level.map.textures.clear();
    level.map.meshes.clear();
    level.map.pieces.clear();
}

// The place works without its sky, which is read from the game in the background the first time.
void App::openBackdrop() {
    std::string error;
    if (!loadLevelFile(level, error) || !scene.init(renderer, level.map, error)) {
        level.hasMap = false;
        if (!skyRead) readings.startWith(GameData::Sky, {infoOf(GameData::Sky).command, textOf(level.file)});
    }
    dropDrawnMap();
}

void App::startClock() {
    time = previousTime = startTime = infoAt = now();
    record.log.startAt(time);
    previousHand = hand;
}

void App::advanceClock() {
    time = test.fixedStep > 0 ? previousTime + test.fixedStep : now();
    frameGap = time - previousTime;
    dt = float(std::min(frameGap, 0.1));
    previousTime = time;
    measures.frames++;
    durations.push_back(dt);
    if (time - startTime > 1) measures.longestFrame = std::max(measures.longestFrame, dt * 1000);
    if (time - infoAt < 0.5) return;
    float sum = 0;
    for (float x : durations) sum += x;
    std::sort(durations.begin(), durations.end());
    averageFps = durations.size() / sum;
    worstFps = 1 / durations[size_t(durations.size() * .99)];
    const double n = double(durations.size());
    cost = {costSum.game / n, costSum.render / n, costSum.gpu / n};
    costSum = {};
    PROCESS_MEMORY_COUNTERS memory{};
    if (GetProcessMemoryInfo(GetCurrentProcess(), &memory, sizeof memory)) memoryMb = float(memory.WorkingSetSize) / (1024 * 1024);
    durations.clear();
    infoAt = time;
}

void App::showScreen() {
    UINT w = UINT(settings.resolutionWidth), h = UINT(settings.resolutionHeight);
    // chosen on a larger monitor
    if (float(w) > renderer.windowWidth() || float(h) > renderer.windowHeight()) w = h = 0;
    renderer.show(w, h, settings.renderScale / 100, settings.trueStretch > 0);
}

void App::beginInterface() {
    ImGui_ImplDX11_NewFrame();
    ImGui_ImplWin32_NewFrame();
    ImGuiIO& io = ImGui::GetIO();
    io.DisplaySize = {renderer.screenWidth(), renderer.screenHeight()};
    dpi = float(GetDpiForWindow(window)) / 96 * renderer.screenHeight() / renderer.windowHeight();
    ImGui::GetStyle().FontScaleDpi = dpi;
    // Windows only says where the mouse is when it moves; ImGui asks by itself the rest of the time, and thinks of the window
    POINT p;
    if (renderer.isStretched() && !ui.unattended && GetForegroundWindow() == window && GetCursorPos(&p) && ScreenToClient(window, &p))
        io.AddMousePosEvent(float(p.x) * renderer.screenWidth() / renderer.windowWidth(), float(p.y) * renderer.screenHeight() / renderer.windowHeight());
}

bool App::frame() {
    limiter.waitFor(ui.menuOpen ? settings.menuFps : settings.gameFps);
    frameStart = now();
    MSG m;
    while (PeekMessageW(&m, nullptr, 0, 0, PM_REMOVE)) {
        TranslateMessage(&m);
        DispatchMessageW(&m);
    }
    if (test.on) {
        ui.menuOpen = test.menu;
        ui.shopOpen = test.shop;
    }
    // the main menu never closes: Esc goes back to its first page
    if (level.isMenu && !ui.menuOpen) {
        ui.menuOpen = true;
        page = MatchPage;
    }
    showScreen();
    advanceClock();
    pollReaders();
    pollUpdater();
    pollSpike();
    pollAbilities();
    pollWeapons();
    // in a drill, the end of the round is what brings the player back
    if (playing() && (drill ? drill->over() : life <= 0 && time - diedAt > mode->respawnDelay())) respawn();
    alive = life > 0;
    // The menus change what is open during the frame; the decisions of this frame use what was open at its start.
    const bool isPlaying = playing();
    inputAt = now();
    readKeys();
    drillKeys();
    if (rhythm) {
        rhythm->update(dt, isPlaying && !ui.shopOpen, test.on ? test.volume : settings.musicVolume, settings);
        if (isPlaying && !ui.shopOpen && clicked[ActReload]) rhythm->restart();
        if (isPlaying && !ui.shopOpen && rhythm->isCounting()) countdown.update(sound, rhythm->wait());
        else countdown.reset();
        // Esc in the editor goes back to the menu, not to the game
        if (rhythm->isEditing() && !ui.menuOpen) {
            rhythm->closeEditor();
            ui.menuOpen = true;
        }
    }
    if (drill) {
        if (isPlaying) {
            if (clicked[ActRestart]) restartDrill();
            roundSounds();
            countdown.update(sound, drill->wait());
        } else countdown.reset();
    }
    if (isPlaying && !editor && !(drill && drill->wait() > 0)) matchTime += dt;
    // the game goes on behind the buy menu, as in a round of the game, and the player walks with it open
    if (editor) isPlaying ? editorFrame() : editor->release();
    else if (isPlaying) simulate();
    else jumpRequested = false;
    placeCamera();
    if (isPlaying && !editor) updateWeapons();
    else triggerReleased = false;  // the click on "Resume" does not become a shot
    if (isPlaying) updatePixels();
    seeSpike(isPlaying && drill && drill->wait() <= 0);
    if (rhythm) rhythmKills();
    if (drill) drillKills();
    if (isPlaying && (drill || !ui.shopOpen)) narrate();
    if (test.on) testSequence();
    updateChat();
    sound.update(test.on ? test.volume : settings.volume);
    menuSounds();
    if (test.on) testSound();

    beginInterface();
    if (test.on) testClicks();
    ImGui::NewFrame();
    if (!level.isMenu && !ui.menuOpen) drawHud();
    if (!chatShows() && !ui.menuOpen) drawReading();  // the chat says it too
    if (ui.shopOpen && !ui.menuOpen && hasWeapons) drawShop();
    if (rhythm && rhythm->isEditing()) {
        if (rhythm->drawEditor(renderer, kit, settings)) ui.menuOpen = false;
    } else if (ui.menuOpen) drawMenu();
    ui.holdsEscape = ImGui::IsPopupOpen(nullptr, ImGuiPopupFlags_AnyPopup) || ImGui::GetIO().WantTextInput;
    leaveLoading();
    if (rhythm) rhythm->buildCanvas();
    ImGui::Render();
    const double drawStart = now();
    gpuTimer.begin(renderer.dev(), renderer.ctx());
    renderWorld(isPlaying);
    ImGui_ImplDX11_RenderDrawData(ImGui::GetDrawData());
    gpuTimer.end(renderer.ctx());
    measures.drawMs = (now() - drawStart) * 1000;
    costSum.game += (drawStart - frameStart) * 1000;
    costSum.render += measures.drawMs;
    costSum.gpu += gpuTimer.ms();
    if (test.on) {
        testMatch();
        testStrip();
        testFinish();
    }
    if (!record.picture.empty()) renderer.saveBmp(std::exchange(record.picture, {}).wstring());
    if (renderer.present()) {
        record.latency = (now() - inputAt) * 1000;
        return true;
    }
    message(renderer.error(), "Video error", MB_ICONERROR);
    return false;
}

void App::close() {
    if (ui.ready) chatMatch();
    keepTraining();
    endLog();
    sound.muteAll();
    if (!ui.unattended) ClipCursor(nullptr);
    const bool saved = test.on || saveSettings(settings, settingsFile);
    if (!saved) MessageBoxW(window, L"Could not save the settings.", L"ValEngine", MB_ICONWARNING);
    ui.ready = false;
    rhythm.reset();  // its canvas uses the interface
    ImGui_ImplDX11_Shutdown();
    ImGui_ImplWin32_Shutdown();
    ImGui::DestroyContext();
    timeEndPeriod(1);
}
