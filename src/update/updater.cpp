#include "update/updater.h"
#include "game/ui/language.h"  // only for trLater: the game translates them when it shows them
#include <windows.h>
#include <algorithm>
#include <fstream>
#include <map>
#include <mutex>
#include <sstream>
#include <stdexcept>
#include <thread>

namespace fs = std::filesystem;

namespace update {

struct Updater::State {
    fs::path play;
    std::optional<Version> mine;
    Source source;
    mutable std::mutex lock;  // of view and offer
    View view;
    std::optional<Offer> offer;
    std::atomic<bool> cancel = false;

    void prepare();
    void stop() const { if (cancel) throw std::runtime_error(""); }
};

namespace {
    // tar.exe comes with Windows and opens .zip. It runs inside the folder and only receives plain names.
    bool runTar(const fs::path& folder, std::wstring arguments, const wchar_t* output) {
        wchar_t system[MAX_PATH];
        if (!GetSystemDirectoryW(system, MAX_PATH)) return false;
        const fs::path tar = fs::path(system) / L"tar.exe";
        SECURITY_ATTRIBUTES inherits{sizeof inherits, nullptr, TRUE};
        const HANDLE out = CreateFileW((folder / output).c_str(), GENERIC_WRITE, FILE_SHARE_READ, &inherits, CREATE_ALWAYS, 0, nullptr);
        if (out == INVALID_HANDLE_VALUE) return false;
        STARTUPINFOW si{};
        si.cb = sizeof si;
        si.dwFlags = STARTF_USESTDHANDLES;
        si.hStdOutput = out;
        PROCESS_INFORMATION pi{};
        arguments = L"\"" + tar.wstring() + L"\" " + arguments;
        const BOOL ran = CreateProcessW(tar.c_str(), arguments.data(), nullptr, nullptr, TRUE, CREATE_NO_WINDOW | BELOW_NORMAL_PRIORITY_CLASS, nullptr, folder.c_str(), &si, &pi);
        CloseHandle(out);
        if (!ran) return false;
        CloseHandle(pi.hThread);
        DWORD code = 1;
        if (WaitForSingleObject(pi.hProcess, 5 * 60 * 1000) == WAIT_OBJECT_0) GetExitCodeProcess(pi.hProcess, &code);
        else TerminateProcess(pi.hProcess, 1);
        CloseHandle(pi.hProcess);
        return code == 0;
    }

    std::string firstLine(const fs::path& file) {
        std::string l;
        std::getline(std::ifstream(file), l);
        while (!l.empty() && std::isspace(static_cast<unsigned char>(l.back()))) l.pop_back();
        return l;
    }

    // On the disk, even if the power goes out right after.
    bool settle(const fs::path& file) {
        const HANDLE h = CreateFileW(file.c_str(), GENERIC_WRITE, 0, nullptr, OPEN_EXISTING, 0, nullptr);
        if (h == INVALID_HANDLE_VALUE) return false;
        const bool good = FlushFileBuffers(h);
        CloseHandle(h);
        return good;
    }
}

Updater::Updater(fs::path play, const std::string& version, Source source) : state_(std::make_shared<State>()) {
    state_->play = std::move(play);
    state_->mine = readVersion(version);
    state_->source = std::move(source);
}

Updater::~Updater() { state_->cancel = true; }

Updater::View Updater::view() const {
    const std::lock_guard hold(state_->lock);
    return state_->view;
}

void Updater::check() {
    if (!state_->mine) return;
    std::thread([s = state_] {
        try {
            const fs::path folder = s->play / L"update", file = folder / L"offer.txt";
            std::error_code e;
            fs::remove_all(folder, e);  // of a download that did not end
            fs::create_directories(folder, e);
            const bool came = download(s->source, "/latest/download/update.txt", 1 << 16, file, s->cancel, [](uint64_t) {});
            std::stringstream text;
            if (came) text << std::ifstream(file, std::ios::binary).rdbuf();
            fs::remove_all(folder, e);
            const auto offer = came ? readOffer(text.str()) : std::nullopt;
            if (!offer || offer->version <= *s->mine) return;
            const std::lock_guard hold(s->lock);
            s->offer = offer;
            s->view = {Offered, shortVersion(offer->version), "", 0, 0};
        } catch (const std::exception&) {}  // the game goes on as it is
    }).detach();
}

void Updater::start() {
    {
        const std::lock_guard hold(state_->lock);
        View& v = state_->view;
        if (!state_->offer || (v.stage != Offered && v.stage != Failed)) return;
        v = {Downloading, v.version, "", 0, 0};
        state_->cancel = false;
    }
    std::thread([s = state_] {
        Stage end = Ready;
        std::string error;
        try { s->prepare(); } catch (const std::exception& x) {
            end = s->cancel ? Offered : Failed;
            error = s->cancel ? "" : x.what();
        }
        std::error_code e;
        fs::remove_all(s->play / L"update", e);
        const std::lock_guard hold(s->lock);
        s->view = {end, s->view.version, error, 0, 0};
    }).detach();
}

void Updater::cancel() {
    const std::lock_guard hold(state_->lock);
    if (state_->view.stage != Downloading && state_->view.stage != Preparing) return;
    state_->view.stage = Cancelling;
    state_->cancel = true;
}

void Updater::State::prepare() {
    const Offer o = *offer;
    const fs::path folder = play / L"update", file = folder / L"package.zip", next = play / L"next";
    std::error_code e;
    if (fs::exists(next, e)) throw std::runtime_error(trLater("Another update is already waiting."));
    fs::remove_all(folder, e);
    if (!fs::create_directories(folder / L"opened", e)) throw std::runtime_error(trLater("The folder of the game cannot be written to."));

    // .NET only comes when it is not the one that is here
    const Package& package = firstLine(play / L"extractor" / L"runtime.txt") == o.runtime ? o.programs : o.whole;
    {
        const std::lock_guard hold(lock);
        view.total = package.size;
    }
    if (const auto room = fs::space(play, e); !e && room.available < package.size * 5) throw std::runtime_error(trLater("There is not enough space on the disk."));
    const bool came = download(source, "/download/v" + shortVersion(o.version) + "/" + package.name, package.size, file, cancel, [&](uint64_t done) {
        const std::lock_guard hold(lock);
        view.done = done;
    });
    stop();
    if (!came || fs::file_size(file, e) != package.size) throw std::runtime_error(trLater("The download did not finish. Check your internet and try again."));
    {
        const std::lock_guard hold(lock);
        if (view.stage == Downloading) view.stage = Preparing;
    }
    if (sha256Of(file) != package.sha256) throw std::runtime_error(trLater("The file that came is not the right one, and was not used."));
    stop();

    // every name is looked at before anything is opened
    const char* const bad = trLater("The package is not as expected, and was not used.");
    if (!runTar(folder, L"-tf package.zip", L"list.txt")) throw std::runtime_error(bad);
    std::ifstream list(folder / L"list.txt");
    for (std::string entry; std::getline(list, entry);) {
        if (!entry.empty() && entry.back() == '\r') entry.pop_back();
        if (!placeOf(entry)) throw std::runtime_error(bad);
    }
    list.close();
    stop();
    if (!runTar(folder, L"-xf package.zip -C opened", L"log.txt")) throw std::runtime_error(trLater("The package could not be opened. Is there space on the disk?"));
    const fs::path opened = folder / L"opened", ready = folder / L"ready";
    std::map<std::string, fs::path> files;  // by where each one goes
    for (const auto& f : fs::recursive_directory_iterator(opened)) {
        if (GetFileAttributesW(f.path().c_str()) & FILE_ATTRIBUTE_REPARSE_POINT) throw std::runtime_error(bad);  // a link to another place
        if (f.is_directory()) continue;
        const auto place = placeOf(f.path().lexically_relative(opened).generic_string());
        if (!place) throw std::runtime_error(bad);
        if (!place->empty()) files[*place] = f.path();
    }
    if (!files.contains("app/ValEngine.exe") || !files.contains("app/version.txt") || !files.contains("root/ValEngine.exe")
        || firstLine(files["app/version.txt"]) != o.versionText) throw std::runtime_error(bad);
    for (const auto& [place, from] : files) {
        stop();
        fs::create_directories((ready / place).parent_path());
        fs::rename(from, ready / place);
        if (!settle(ready / place)) throw std::runtime_error(trLater("The update could not be written to the disk."));
    }

    // from here on it is installed, now or the next time the game opens
    const std::lock_guard hold(lock);
    stop();
    if (!MoveFileExW(ready.c_str(), next.c_str(), MOVEFILE_WRITE_THROUGH)) throw std::runtime_error(trLater("The update could not be put in its place."));
    fs::remove_all(folder, e);
    view.stage = Ready;  // too late to cancel
}

}
