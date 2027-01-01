// What is seen while a place opens, with the layout of the game's own (MapIntroV3): its picture, its name and what will be played there.
#include "app/app.h"
#include <imgui_impl_dx11.h>
#include <algorithm>
#include <cctype>
#include <chrono>
#include <cmath>
#include <utility>

namespace {
    std::string upper(std::string t) {
        for (char& c : t) c = char(std::toupper(static_cast<unsigned char>(c)));
        return t;
    }
}

// done: how much of it is ready, from 0 to 1
void App::loadingPicture(float done, float alpha) {
    HudArt& art = gameHud.art;
    const std::string map = textOf(level.name);
    const HudImage* image = art.find("loading:" + map);
    if (!image) image = art.find("mode:" + map);
    const float wide = art.width();
    art.rect({0, 0}, {wide, 1080}, HudColor{0, 0, 0, alpha});
    art.cover(image, {0, 0}, {wide, 1080}, HudColor{1, 1, 1, alpha});
    // darker where the letters are
    const HudColor none = MenuKit::dark(0), full = MenuKit::dark(.72f * alpha);
    kit.skewed(0, wide, 0, 460, 0, {full, full, none, none});
    kit.skewed(0, wide, 820, 1080, 0, {none, none, full, full});

    std::string title = "VALENGINE", what;
    if (!level.isMenu) {
        title = level.hasMap || !level.file.empty() ? mapTitle(level.name) : upper(textOf(level.name));
        if (level.isSkinsRange) title = "SKINS RANGE";
        DrillPlan plan;
        if (!options.drill.empty() && loadPlan(plan, options.drill)) what = plan.fullTitle();
        if (options.horde) what = "Horde";
        what = upper(what);
    }
    const HudColor cream = MenuKit::cream(.95f * alpha), pale = HudColor{1, 1, 1, .75f * alpha}, faint = HudColor{1, 1, 1, .5f * alpha};
    art.text(HudArt::Title, 120, {69, 36}, title, cream);
    float y = 212;
    if (!what.empty()) {
        art.text(HudArt::Medium, 15, {76, y}, what, pale, {0, 0, 0, 0}, 1, 4);
        y += 36;
    }
    art.rect({76, y + 6}, {76, 2}, faint);
    art.rect({76, y + 20}, {10, 10}, faint);
    art.rect({76, y + 38}, {2, 2}, faint);
    art.rect({76, y + 43}, {2, 2}, faint);

    art.text(HudArt::Medium, 11, {76, 996}, "LOADING", pale, {0, 0, 0, 0}, 1, 4);
    const float line = wide - 152;
    art.rect({76, 1026}, {line, 2}, HudColor{1, 1, 1, .2f * alpha});
    art.rect({76, 1025}, {line * std::clamp(done, 0.f, 1.f), 4}, MenuKit::green(alpha));
}

// Does the jobs, each one in its thread, while the window goes on being drawn.
void App::whileLoading(const std::vector<std::function<void()>>& jobs) {
    std::vector<std::future<void>> going;
    for (const auto& job : jobs) going.push_back(std::async(std::launch::async, job));
    const auto working = [&] {
        return std::any_of(going.begin(), going.end(), [](const auto& f) { return f.wait_for(std::chrono::seconds(0)) != std::future_status::ready; });
    };
    double before = now();
    do {
        MSG m;
        while (PeekMessageW(&m, nullptr, 0, 0, PM_REMOVE)) {
            TranslateMessage(&m);
            DispatchMessageW(&m);
        }
        const double t = now();
        drawLoading(float(std::min(t - std::exchange(before, t), .05)));
        limiter.waitFor(settings.menuFps > 0 ? settings.menuFps : 240);
    } while (working());
    for (auto& f : going) f.get();
    if (test.on && gameHud.art.ready()) renderer.saveBmp((test.folder / L"loading.bmp").wstring());
}

// The bar never stops nor jumps: it goes after what is already done and, between one thing and the next, a little farther.
void App::drawLoading(float gap) {
    if (!gameHud.art.ready()) return;
    const float ahead = std::min(loadingDone + .12f, .96f);
    loadingShown += std::max(0.f, ahead - loadingShown) * (1 - std::exp(-gap * 5));
    beginInterface();
    ImGui::NewFrame();
    gameHud.art.begin(ImGui::GetIO().DisplaySize);
    loadingPicture(loadingShown, 1);
    ImGui::Render();
    renderer.targets();
    renderer.close(1);
    ImGui_ImplDX11_RenderDrawData(ImGui::GetDrawData());
    renderer.present();
    loadingLeft = 1;
}

// The bar fills up and the picture goes away over the place, already open.
void App::leaveLoading() {
    if (loadingLeft <= 0 || !gameHud.art.ready()) return;
    constexpr float kFills = .3f, kLeaves = .35f;  // seconds, from nothing to full
    const float step = std::min(dt, .034f);  // the first frames are slow
    if (loadingShown < 1) loadingShown = std::min(1.f, loadingShown + step / kFills);
    else loadingLeft -= step / kLeaves;
    const float left = std::max(loadingLeft, 0.f);
    gameHud.art.onto(ImGui::GetForegroundDrawList());
    loadingPicture(loadingShown, left * left * (3 - 2 * left));
    gameHud.art.onto(nullptr);
}
