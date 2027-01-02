// New versions, as the player sees them: what is there, the button and how the download goes. The work is in src/update.
#include "app/app.h"
#include "game/ui/language.h"
#include "update/install.h"
#include <algorithm>
#include <cstdio>
#include <shellapi.h>
#include <utility>

using Stage = update::Updater::Stage;

// Only asks whether there is a new version. Once, when the game opens.
void App::startUpdater() {
    const auto play = options.exe.parent_path();
    if (program.updater || play.filename() != L"play" || (test.on && test.updateFrom.empty())) return;
    program.notOpened = update::opened(play);
    program.updater = std::make_unique<update::Updater>(play, options.version, test.on ? update::Source{test.updateFrom, true} : update::Source{});
    program.updater->check();
}

void App::pollUpdater() {
    if (!program.updater) {
        if (measures.frames > 3) startUpdater();  // it opened: this version stays
        return;
    }
    const auto view = program.updater->view();
    if (view.stage == Stage::Offered && !updateReady() && chat.isNews("version", view.version))
        chat.say(ChatLog::Channel::System, tr("Version ") + view.version + tr(" is available: Esc, then Update"), time);
    if (const std::string& failed = program.notOpened; !failed.empty() && chat.isNews("not opened", failed))
        chat.say(ChatLog::Channel::Warning, tr("The new version did not open, and this one came back"), time);
    // the press of the button goes as far as opening the new version, but never in the middle of a fight
    if (view.stage == Stage::Ready && ui.menuOpen && !std::exchange(program.restarted, true)) openUpdate(level.name);
}

bool App::updateReady() {
    static double checked = -10;
    static bool ready = false;
    if (time - checked < 1) return ready;
    checked = time;
    std::error_code e;
    const auto folder = options.exe.parent_path();
    return ready = folder.filename() == L"play" && std::filesystem::exists(folder / L"next", e);
}

void App::updateButton(bool isSide) {
    const auto view = program.updater ? program.updater->view() : update::Updater::View{};
    const char* label = nullptr;
    std::string text;
    const auto megabytes = [](uint64_t b) { return std::to_string((b + (1 << 19)) >> 20); };
    bool on = true;
    if (updateReady()) label = "UPDATE AND RESTART";
    else if (view.stage == Stage::Offered) label = "UPDATE", text = tr("Version ") + view.version + tr(" is available");
    else if (view.stage == Stage::Downloading) label = "CANCEL", text = tr("Downloading ") + megabytes(view.done) + tr(" of ") + megabytes(view.total) + " MB";
    else if (view.stage == Stage::Preparing) label = "CANCEL", text = tr("Preparing version ") + view.version;
    else if (view.stage == Stage::Cancelling) label = "CANCEL", text = tr("Cancelling"), on = false;
    else if (view.stage == Stage::Failed) label = "TRY AGAIN", text = tr(view.error);
    if (!program.notOpened.empty() && (!label || view.stage == Stage::Offered))
        text = tr("The new version did not open, and this one came back.") + (label ? " " + text : "");
    if (!label && text.empty()) return;

    const bool cancels = label && std::string(label) == "CANCEL";
    const auto look = cancels ? MenuKit::Look::Plain : MenuKit::Look::Green;
    bool pressed = false;
    if (isSide) {
        if (label) pressed = kit.side(tr(label), look, on);
        if (!text.empty()) kit.sideText(text);
    } else {
        if (!text.empty()) kit.middle(HudArt::Regular, 10, {kit.center(), 970}, text, view.stage == Stage::Failed ? MenuKit::red() : MenuKit::cream(.75f));
        if (label) pressed = kit.bottom(tr(label), 0, look, on);
        if (cancels && view.total) {
            const float part = float(double(view.done) / double(view.total));
            kit.art.rect({kit.center() - 110, 1046}, {220, 3}, MenuKit::cream(.2f));
            kit.art.rect({kit.center() - 110, 1046}, {220 * std::min(part, 1.f), 3}, MenuKit::green());
        }
    }
    if (test.update && !cancels && elapsed() > 2 && !std::exchange(program.pressed, true)) pressed = true;
    if (!pressed) return;
    if (updateReady()) openUpdate(level.name);
    else if (cancels) program.updater->cancel();
    else {
        program.notOpened.clear();
        program.updater->start();
    }
}

void App::openUpdate(const std::wstring& map) {
    if (ui.quit || (ui.unattended && !test.update)) return;
    const auto launcher = options.exe.parent_path().parent_path() / L"ValEngine.exe";
    AllowSetForegroundWindow(ASFW_ANY);  // the new window comes to the front, as this one was
    if (INT_PTR(ShellExecuteW(nullptr, L"open", launcher.c_str(), (L"\"" + map + L"\" wait").c_str(), nullptr, SW_SHOWNORMAL)) > 32) ui.quit = true;
}
