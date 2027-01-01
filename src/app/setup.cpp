#include "app/setup.h"
#include "app/app.h"
#include "app/hud_style.h"
#include <algorithm>
#include <imgui_impl_dx11.h>

Setup::Setup(const std::filesystem::path& data) : data_(data) {
    const auto add = [&](const char* name, std::vector<std::string> args, int parts = 1) {
        const std::wstring log = L"setup" + std::to_wstring(jobs.size() + 1) + L".log";
        jobs.push_back({name, "", std::move(args), parts, 0, Waiting, std::make_unique<GameReader>(data, log.c_str())});
    };
    const auto need = [&](const char* name, GameData what) {
        if (!hasCurrent(data, what)) add(name, commandOf(data, what));
    };
    need("Interface", GameData::Hud);
    need("Ascent", GameData::Ascent);
    need("Sky", GameData::Sky);
    std::error_code e;
    const std::filesystem::path icons = dataPath(data, GameData::Icons);
    bool pictures = hasVersion(SkinPictures::file(icons, App::kKnife), SkinPictures::kVersion);
    for (const auto& w : catalog()) pictures = pictures && hasVersion(SkinPictures::file(icons, w.name), SkinPictures::kVersion);
    pictures = pictures && hasVersion(SkinPictures::file(icons, SkinPictures::kWallpapers), SkinPictures::kVersion);
    if (!pictures) add("Collection", commandOf(data, GameData::Icons));
    need("Bots", GameData::Bot);
    need("Spike", GameData::Spike);
    for (const std::string& agent : agentsWithKit())
        if (const auto file = data / kitOf(agent)->file(); !hasVersion(file, AbilityView::kVersion))
            add("Abilities", {infoOf(GameData::Abilities).command, agent, textOf(file)});
    // in groups, because each reader takes one weapon at a time
    struct Group {
        const char* name;
        std::vector<std::string> weapons;
    } groups[] = {{"Sidearms", {}}, {"SMGs, shotguns and heavy weapons", {}}, {"Rifles, snipers and knife", {"Knife"}}};
    for (const auto& w : catalog()) {
        const std::string kind = w.category;
        groups[kind == "Sidearms" ? 0 : kind == "Rifles" || kind == "Sniper Rifles" ? 2 : 1].weapons.push_back(w.name);
    }
    for (const Group& g : groups) {
        std::vector<std::string> args{"weapons", textOf(data)};
        for (const std::string& name : g.weapons)
            if (!App::isCurrent(data / (name + ".weapon")) || !std::filesystem::exists(data / (name + ".skins"), e)) args.push_back(name);
        if (args.size() > 2) add(g.name, args, int(args.size()) - 2);
    }
}

void Setup::step(double time) {
    if (time - checked_ < .2) return;
    checked_ = time;
    constexpr int kTogether = 4;
    int reading = 0;
    for (Job& j : jobs) {
        if (j.state != Reading) continue;
        const int r = j.reader->check();
        const auto& log = j.reader->log();
        j.done = std::min(j.parts, int(std::count_if(log.begin(), log.end(), [](const auto& l) { return l.find("Skin list ready") != l.npos; })));
        for (size_t i = log.size(); i--;)
            if (const std::string l = screenLogLine(log[i]); !l.empty()) {
                const size_t from = l.starts_with("[") && l.find("] ") != l.npos ? l.find("] ") + 2 : 0;  // without the time
                j.now = l.substr(from, std::min(l.find(": ", from), l.size()) - from);  // the names of the files only matter in a failure
                break;
            }
        if (r == 2) j.now = j.reader->failure();
        if (r == 0) reading++;
        else j.state = r == 1 ? Ready : Failed;
        if (r == 1) j.done = j.parts;
    }
    for (Job& j : jobs) {
        if (j.state != Waiting || reading >= kTogether) continue;
        if (j.reader->init(j.args)) {
            j.state = Reading;
            reading++;
        } else {
            j.state = Failed;
            j.now = j.reader->available() ? "Could not start the reader. Is there space left on the disk?"
                : "The reader was not built. See Build in README.md";
        }
    }
}

void Setup::retry() {
    for (Job& j : jobs)
        if (j.state == Failed) j.state = Waiting;
}

bool Setup::finished() const {
    return std::all_of(jobs.begin(), jobs.end(), [](const Job& j) { return j.state == Ready; });
}

bool Setup::failed() const {
    bool any = false;
    for (const Job& j : jobs) {
        if (j.state == Waiting || j.state == Reading) return false;
        any |= j.state == Failed;
    }
    return any;
}

float Setup::progress() const {
    int all = 0, done = 0;
    for (const Job& j : jobs) {
        all += j.parts;
        done += j.done;
    }
    return all ? float(done) / float(all) : 1;
}

static void drawSetup(const Setup& s, double seconds) {
    using hud::Font;
    const ImVec2 screen = ImGui::GetIO().DisplaySize;
    const float u = screen.y / 1080, x = screen.x / 2 - 422 * u, right = screen.x / 2 + 422 * u;
    ImDrawList* dl = ImGui::GetBackgroundDrawList();
    dl->AddRectFilled({0, 0}, screen, IM_COL32(12, 14, 20, 255));
    const auto last = [&](float y, float size, ImU32 color, const std::string& text) {
        hud::drawLeft(Font::Text, {right - ImGui::GetFont()->CalcTextSizeA(size, 1e6f, 0, text.c_str()).x, y}, size, color, text.c_str());
    };
    float y = 260 * u;
    hud::drawLeft(Font::Number, {x, y}, 54 * u, hud::kWhite, s.failed() ? "SOMETHING IS MISSING" : "GETTING THE GAME READY");
    hud::drawLeft(Font::Text, {x, y += 62 * u}, 24 * u, hud::kPale,
        s.failed() ? "The game is read from your installed VALORANT, and part of it could not be." : "Reading the maps, the weapons and the sounds from your installed VALORANT.");
    hud::drawLeft(Font::Text, {x, y += 34 * u}, 24 * u, hud::kPale,
        s.failed() ? "What is ready stays ready. README.md says what is needed, in Play." : "This happens only once and takes a few minutes. Your VALORANT is never changed.");
    y += 60 * u;
    dl->AddRectFilled({x, y}, {right, y + 4 * u}, IM_COL32(255, 255, 255, 40));
    dl->AddRectFilled({x, y}, {x + (right - x) * s.progress(), y + 4 * u}, hud::kWhite);
    y += 24 * u;
    for (const Setup::Job& j : s.jobs) {
        y += 44 * u;
        const bool failed = j.state == Setup::Failed, waits = j.state == Setup::Waiting;
        hud::drawLeft(Font::Text, {x, y}, 28 * u, waits ? IM_COL32(236, 230, 255, 110) : hud::kWhite, j.name.c_str());
        std::string now = waits ? "waiting" : j.state == Setup::Ready ? "ready" : hud::shortened(j.now.empty() ? "starting" : j.now, 22 * u, 560 * u);
        if (j.state == Setup::Reading && j.parts > 1) now = std::to_string(j.done) + " of " + std::to_string(j.parts);
        last(y, 22 * u, failed ? hud::kRed : hud::kLilac, now);
    }
    y += 70 * u;
    if (s.failed()) hud::drawLeft(Font::Text, {x, y}, 24 * u, hud::kWhite, "Enter tries again. Esc closes.");
    else hud::drawLeft(Font::Text, {x, y}, 22 * u, hud::kLilac, "The agents, the voices and the banners come later, while you already play.");
    if (!s.failed()) last(y, 22 * u, hud::kLilac, std::to_string(int(seconds) / 60) + ":" + (int(seconds) % 60 < 10 ? "0" : "") + std::to_string(int(seconds) % 60));
}

// Before the map opens. False: closed by the player.
bool App::setup() {
    if (options.map.empty() || (test.on && !test.setup)) return true;
    std::error_code e;
    std::filesystem::create_directories(dataFolder, e);
    Setup s(dataFolder);
    if (!s.needed()) return true;
    const double start = now();
    double saved = start;
    int shots = 0;
    while (!s.finished()) {
        MSG m;
        while (PeekMessageW(&m, nullptr, 0, 0, PM_REMOVE)) {
            TranslateMessage(&m);
            DispatchMessageW(&m);
        }
        if (ui.quit) return false;
        s.step(now());
        beginInterface();
        ImGui::NewFrame();
        drawSetup(s, now() - start);
        ImGui::Render();
        renderer.targets();
        renderer.close(1);
        ImGui_ImplDX11_RenderDrawData(ImGui::GetDrawData());
        if (test.on && now() - saved > 5) {
            saved = now();
            renderer.saveBmp((test.folder / (L"setup" + std::to_wstring(shots++) + L".bmp")).wstring());
            if (s.failed()) return false;
        }
        if (!renderer.present()) return false;
        if (s.failed()) {
            if (ImGui::IsKeyPressed(ImGuiKey_Enter)) s.retry();
            if (ImGui::IsKeyPressed(ImGuiKey_Escape)) return false;
        }
        Sleep(15);
    }
    ui.menuOpen = false;  // Esc may have been pressed while waiting
    return true;
}

// What is still being read while one plays, so that nobody wonders why something is missing.
std::string App::readingLine() const {
    const std::string all = readings.names(), again = refresher.news();
    return !all.empty() ? "Still reading from your VALORANT: " + all : !again.empty() ? "Updating what comes from your VALORANT: " + again : "";
}

void App::drawReading() {
    const std::string all = readingLine();
    if (all.empty()) return;
    const float u = ImGui::GetIO().DisplaySize.y / 1080;
    hud::drawLeft(hud::Font::Text, {24 * u, 1080 * u - 24 * u}, 22 * u, hud::kPale, all.c_str());
}
