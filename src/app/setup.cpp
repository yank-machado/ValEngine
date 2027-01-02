#include "app/setup.h"
#include "game/ui/language.h"
#include "app/app.h"
#include "app/hud_style.h"
#include <algorithm>
#include <cctype>
#include <cstring>
#include <imgui_impl_dx11.h>

Setup::Setup(const std::filesystem::path& data, bool ascentComes) : data_(data) {
    const auto add = [&](const char* name, std::vector<std::string> args, int parts = 1) {
        const std::wstring log = L"setup" + std::to_wstring(jobs.size() + 1) + L".log";
        jobs.push_back({name, "", std::move(args), parts, 0, Waiting, std::make_unique<GameReader>(data, log.c_str())});
    };
    const auto need = [&](const char* name, GameData what) {
        if (!hasCurrent(data, what)) add(name, commandOf(data, what));
    };
    need("Interface", GameData::Hud);
    // one that can still be read is read again while playing, if it is old (Refresher)
    const auto opens = [&](GameData what) {
        return std::any_of(std::begin(kMapVersions), std::end(kMapVersions), [&](const char* v) { return hasVersion(dataPath(data, what), v); });
    };
    if (!ascentComes && !opens(GameData::Ascent)) add("Ascent", commandOf(data, GameData::Ascent));
    if (!opens(GameData::Sky)) add("Sky", commandOf(data, GameData::Sky));
    std::error_code e;
    const std::filesystem::path icons = dataPath(data, GameData::Icons);
    bool pictures = hasVersion(SkinPictures::file(icons, App::kKnife), SkinPictures::kVersion);
    for (const auto& w : catalog()) pictures = pictures && hasVersion(SkinPictures::file(icons, w.name), SkinPictures::kVersion);
    pictures = pictures && hasVersion(SkinPictures::file(icons, SkinPictures::kWallpapers), SkinPictures::kVersion);
    if (!pictures) add("Collection", commandOf(data, GameData::Icons));
    need("Bots", GameData::Bot);
    need("Spike", GameData::Spike);
    need("Deathmatch", GameData::Deathmatch);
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
    // Every reader opens the game in the same way. Until one of them gets there the others wait: if it does not, they would all say the same.
    const auto fail = [&](Job& j) {
        j.state = Failed;
        if (!opened_) blocked_ = j.now;
    };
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
        opened_ = opened_ || r == 1 || std::any_of(log.begin(), log.end(), [](const auto& l) { return l.find("] Packages open") != l.npos; });
        if (r == 0) reading++;
        else if (r == 1) {
            j.state = Ready;
            j.done = j.parts;
        } else fail(j);
    }
    const int together = opened_ ? 4 : 1;
    for (Job& j : jobs) {
        if (blocked_) return;
        if (j.state != Waiting || reading >= together) continue;
        if (j.reader->init(j.args)) {
            j.state = Reading;
            reading++;
        } else {
            // Keep the source label until the error is displayed.
            j.now = j.reader->available() ? "Could not start the reader. Is there space left on the disk?"
                : "The reader was not built. See Build in README.md";
            fail(j);
        }
    }
}

void Setup::retry() {
    blocked_.reset();
    for (Job& j : jobs)
        if (j.state == Failed) j.state = Waiting;
}

bool Setup::finished() const {
    return std::all_of(jobs.begin(), jobs.end(), [](const Job& j) { return j.state == Ready; });
}

bool Setup::failed() const {
    if (blocked_) return true;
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

// Nothing can be read: why, in full, and what to do when it is the key or the mappings. y: where the title is.
static void drawBlocked(const std::string& why, float x, float y, float width, float u) {
    using hud::Font;
    constexpr const char* kSettings = "Check the .env file: ";  // Program.cs, in the extractor
    const bool isSettings = why.starts_with(kSettings);
    std::string text = isSettings ? why.substr(std::strlen(kSettings)) : tr(why);
    if (text.empty()) text = tr("The reader stopped without saying why. The logs of the setup, in the data folder, may say more.");
    text[0] = char(std::toupper(static_cast<unsigned char>(text[0])));
    hud::drawLeft(Font::Number, {x, y}, 54 * u, hud::kWhite, tr("SOMETHING IS MISSING"));
    const auto line = [&](const std::string& value, float size, ImU32 color) {
        y += hud::paragraph(ImGui::GetBackgroundDrawList(), ImGui::GetFont(), size * u, {x, y}, width, value, color) + 16 * u;
    };
    y += 46 * u;
    line(tr("The game is read from your installed VALORANT, and it could not be read:"), 24, hud::kPale);
    if (isSettings && text.starts_with("No .env file:")) text = tr("Missing .env file.");
    line(hud::shortened(text, 28 * u, width * 3.5f), 28, hud::kRed);
    y += 24 * u;
    if (isSettings) {
        for (const char* step : {tr("1.  Next to ValEngine.exe, copy .env.example to a file called .env"),
                 tr("2.  In it, after VAL_AES_KEY=, write the key of the VALORANT you have installed"),
                 tr("3.  Put the type mappings of the same version in the folder local, as valorant.usmap")}) {
            line(step, 26, hud::kWhite);
        }
        line(tr("ValEngine comes with neither of them. README.md says more, in Play."), 22, hud::kLilac);
        y += 24 * u;
    }
    line(tr("Enter tries again. Esc closes."), 24, hud::kWhite);
}

static void drawSetup(const Setup& s, double seconds) {
    using hud::Font;
    const ImVec2 screen = ImGui::GetIO().DisplaySize;
    const float u = screen.y / 1080, half = std::min(screen.x * .45f, 560 * u);
    const float x = screen.x / 2 - half, right = screen.x / 2 + half;
    ImDrawList* dl = ImGui::GetBackgroundDrawList();
    dl->AddRectFilled({0, 0}, screen, IM_COL32(12, 14, 20, 255));
    const auto last = [&](float y, float size, ImU32 color, const std::string& text) {
        hud::drawLeft(Font::Text, {right - ImGui::GetFont()->CalcTextSizeA(size, 1e6f, 0, text.c_str()).x, y}, size, color, text.c_str());
    };
    float y = 200 * u;
    if (s.blocked()) return drawBlocked(*s.blocked(), x, y, right - x, u);
    hud::drawLeft(Font::Number, {x, y}, 54 * u, hud::kWhite, s.failed() ? tr("SOMETHING IS MISSING") : tr("GETTING THE GAME READY"));
    y += 46 * u;
    for (const char* line : {
             s.failed() ? tr("The game is read from your installed VALORANT, and part of it could not be.") : tr("Reading the maps, the weapons and the sounds from your installed VALORANT."),
             s.failed() ? tr("What is ready stays ready. README.md says what is needed, in Play.") : tr("This happens only once and takes a few minutes. Your VALORANT is never changed.")})
        y += hud::paragraph(dl, ImGui::GetFont(), 24 * u, {x, y}, right - x, line, hud::kPale) + 10 * u;
    y += 22 * u;
    dl->AddRectFilled({x, y}, {right, y + 4 * u}, IM_COL32(255, 255, 255, 40));
    dl->AddRectFilled({x, y}, {x + (right - x) * s.progress(), y + 4 * u}, hud::kWhite);
    y += 24 * u;
    for (const Setup::Job& j : s.jobs) {
        y += 44 * u;
        const bool failed = j.state == Setup::Failed, waits = j.state == Setup::Waiting;
        hud::drawLeft(Font::Text, {x, y}, 28 * u, waits ? IM_COL32(236, 230, 255, 110) : hud::kWhite, tr(j.name.c_str()));
        const float room = right - x - ImGui::GetFont()->CalcTextSizeA(28 * u, 1e6f, 0, tr(j.name.c_str())).x - 24 * u;  // beside the name
        std::string now = waits ? tr("waiting") : j.state == Setup::Ready ? tr("ready")
            : hud::shortened(j.now.empty() ? tr("starting") : tr(j.now), 22 * u, std::min(560 * u, room));
        if (j.state == Setup::Reading && j.parts > 1) now = std::to_string(j.done) + tr(" of ") + std::to_string(j.parts);
        last(y, 22 * u, failed ? hud::kRed : hud::kLilac, now);
    }
    y += 70 * u;
    if (s.failed()) hud::drawLeft(Font::Text, {x, y}, 24 * u, hud::kWhite, tr("Enter tries again. Esc closes."));
    else hud::drawLeft(Font::Text, {x, y}, 22 * u, hud::kLilac, tr("The agents, the voices and the banners come later, while you already play."));
    if (!s.failed()) last(y, 22 * u, hud::kLilac, std::to_string(int(seconds) / 60) + ":" + (int(seconds) % 60 < 10 ? "0" : "") + std::to_string(int(seconds) % 60));
}

// Before the map opens. False: closed by the player.
bool App::setup() {
    if (options.map.empty() || (test.on && !test.setup)) return true;
    std::error_code e;
    std::filesystem::create_directories(dataFolder, e);
    Setup s(dataFolder, mapReads.of(L"Ascent") != MapReads::State::None && level.name != L"Ascent");
    if (!s.needed()) return true;
    const double start = now();
    double saved = start;
    int shots = 0;
    while (!s.finished()) {
        ui.menuOpen = true;  // the window only gives the keys to the interface with a menu open, and Esc closes it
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
    return !all.empty() ? tr("Still reading from your VALORANT: ") + all : !again.empty() ? tr("Updating what comes from your VALORANT: ") + again : "";
}

void App::drawReading() {
    const std::string all = readingLine();
    if (all.empty()) return;
    const float u = ImGui::GetIO().DisplaySize.y / 1080;
    hud::drawLeft(hud::Font::Text, {24 * u, 1080 * u - 24 * u}, 22 * u, hud::kPale, all.c_str());
}
