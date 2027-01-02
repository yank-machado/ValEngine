#include "app/rhythm/rhythm_stage.h"
#include "game/ui/language.h"
#include "app/file_picker.h"
#include "app/hud_style.h"
#include "app/window.h"
#include "game/ui/countdown.h"
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <tuple>
#include <utility>
#include <shellapi.h>
#include <imgui_impl_dx11.h>

namespace {
    constexpr double kWait = Countdown::kSeconds;  // countdown before the song and after a pause
    constexpr double kLandedLast = .25;
    constexpr double kFadeIn = .3, kFadeOut = .25;  // of the orbs
    constexpr float kW = float(Screen::kWidth), kH = float(Screen::kHeight);
    constexpr wchar_t kExtension[] = L".beatmap";
    // Music videos are usually recorded as loud as possible: at full volume they would cover the weapon and distort with it.
    constexpr float kMusicGain = .5f;

    float musicGain(float slider) { return kMusicGain * slider * slider; }
}

bool RhythmStage::init(Renderer& renderer, const WallScreen& wall, const std::filesystem::path& folder, HWND window,
    std::string& error) {
    wall_ = wall;
    folder_ = folder;
    window_ = window;
    canvas_ = std::make_unique<ImDrawList>(ImGui::GetDrawListSharedData());
    listSongs();
    return screen_.init(renderer.dev(), {wall.center, wall.width}, {wall.videoCenter, wall.videoWidth}, error) && space_.init(renderer, wall, error)
        && video_.init(renderer.dev(), error);
}

void RhythmStage::listSongs() {
    listedAt_ = ImGui::GetTime();
    std::vector<Song> fresh;
    std::error_code e;
    for (std::filesystem::recursive_directory_iterator f(folder_, std::filesystem::directory_options::skip_permission_denied, e), end;
        !e && f != end; f.increment(e)) {
        if (f->path().extension() != kExtension) continue;
        std::error_code gone;
        const auto changed = f->last_write_time(gone);
        if (gone) continue;
        const auto old = std::find_if(songs_.begin(), songs_.end(), [&](const Song& s) { return s.file == f->path() && s.changed == changed; });
        if (old != songs_.end() && old->hasVideo) {
            fresh.push_back(*old);
            continue;
        }
        Song s;
        s.file = f->path();
        s.changed = changed;
        s.title = textOf(s.file.stem());
        if (Beatmap m; loadBeatmap(s.file, m, s.error)) {
            s.title = m.title;
            s.orbs = m.played().orbs.size();
            s.video = m.video;
            s.hasVideo = std::filesystem::exists(m.video, gone);
        }
        fresh.push_back(std::move(s));
    }
    std::sort(fresh.begin(), fresh.end(), [](const Song& a, const Song& b) { return std::tie(a.title, a.file) < std::tie(b.title, b.file); });
    songs_ = std::move(fresh);
}

bool RhythmStage::open(const std::filesystem::path& file) {
    Beatmap m;
    if (!loadBeatmap(file, m, notice_)) return false;
    notice_.clear();
    // the same video stays open: opening it again would take a moment
    if (m.video != map_.video || !video_.isReady()) video_.open(m.video, !showsVideo_);
    map_ = std::move(m);
    file_ = file;
    return true;
}

void RhythmStage::begin(double from) {
    if (phase_ == Phase::Empty) return;
    map_ = map_.played();
    hear(map_.video);
    if (!map_.plays(from)) from = map_.start;
    from_ = from;
    phase_ = Phase::Loading;
    landed_.clear();
    video_.pause();
    video_.setRate(1);
    video_.seek(from);
    clock_.restart(from);
    time_ = from - kWait;
    wait_ = kWait;
    game_.start(map_, from);
    started_ = true;
    told_ = 0;
}

RhythmStage::News RhythmStage::takeNews() {
    const int perfects = game_.count(Judgement::Perfect);
    return {std::exchange(started_, false), perfects - std::exchange(told_, perfects)};
}

// Measures the sound for the equalizer without making the song wait.
void RhythmStage::hear(const std::filesystem::path& video) {
    if (video == heard_) return;
    heard_ = video;
    spectrum_ = {};
    if (hearing_.valid()) dropped_.push_back(std::move(hearing_));
    hearing_ = std::async(std::launch::async, [video] {
        SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL);  // the game comes first
        return measureSpectrum(readSoundTrack(video));
    });
}

// The bars rise at once and fall slowly.
void RhythmStage::followMusic(float dt) {
    const auto isDone = [](const std::future<Spectrum>& f) { return f.wait_for(std::chrono::seconds(0)) == std::future_status::ready; };
    std::erase_if(dropped_, isDone);
    if (hearing_.valid() && isDone(hearing_)) spectrum_ = hearing_.get();
    const Spectrum::Levels now = video_.isPlaying() ? spectrum_.at(clock_.time) : Spectrum::Levels{};
    for (size_t b = 0; b < now.size(); b++)
        music_[b] = now[b] > music_[b] ? music_[b] + (now[b] - music_[b]) * std::min(1.f, dt * 35) : std::max(now[b], music_[b] - dt * 1.9f);
}

void RhythmStage::update(float dt, bool playing, float volume, const Settings& settings) {
    if (!forTest_.song.empty()) {
        const auto t = std::exchange(forTest_, {});
        if (open(t.song)) {
            phase_ = Phase::Loading;
            begin(t.from);
            if (t.edit) {
                edit(t.song, t.isNew);
                if (t.from > 0) editor_->goTo(t.from);
            }
        }
    }
    video_.setVolume(musicGain(volume));
    showsVideo_ = settings.musicVideo > 0;
    video_.update(editor_ ? settings.editorVideo > 0 : showsVideo_);
    if (const auto chosen = picker_.poll(); !chosen.empty()) {
        if (editor_) editor_->changeVideo(chosen);
        else createSong(chosen);
    }
    if (editor_) return editor_->update(dt);
    followMusic(dt);
    counting_ = false;
    offset_ = settings.musicOffset / 1000;
    if (phase_ != Phase::Empty && video_.isOnlySound() == showsVideo_) {
        // the choice of seeing the video changed, or the editor closed
        const double at = phase_ == Phase::Playing ? video_.time() : from_;
        video_.open(map_.video, !showsVideo_);
        video_.seek(at);
        clock_.restart(at);
        if (phase_ == Phase::Playing) wait_ = kWait;
    }
    if (!video_.error().empty()) notice_ = video_.error();
    if (!playing || phase_ == Phase::Empty || phase_ == Phase::Ended) {
        if (video_.isPlaying()) {
            video_.pause();
            clock_.restart(video_.time());
            wait_ = kWait;
        } else if (wait_ > 0) wait_ = kWait;  // stopped in the middle of the countdown
        return;
    }
    if (phase_ == Phase::Loading) {
        if (!video_.isReady() || video_.isSeeking()) return;
        phase_ = Phase::Countdown;
    }
    if (phase_ == Phase::Closing) {
        time_ += dt;
        closing_ -= dt;
        if (closing_ <= 0) {
            time_ += 60;
            phase_ = Phase::Ended;
        }
    } else if (wait_ > 0) {
        wait_ -= dt;
        counting_ = true;
        // before the song the time already runs, so its first orbs also have their preparation
        if (phase_ == Phase::Countdown) time_ = from_ - std::max(wait_, 0.) - offset_;
        if (wait_ <= 0) {
            phase_ = Phase::Playing;
            video_.play();
        }
    } else {
        clock_.update(dt, video_.time());
        time_ = std::max(time_, clock_.time - offset_);
        if (video_.hasEnded()) {
            time_ += 60;  // closes what was still open
            phase_ = Phase::Ended;
        } else if (map_.end > 0 && clock_.time >= map_.end) {
            // cut before the end of the video: the last orb still has its time
            video_.pause();
            closing_ = map_.late / 1000 + offset_;
            phase_ = Phase::Closing;
        }
    }
    game_.update(time_);
}

Vec3 RhythmStage::placeOf(const Orb& o) const {
    return {wall_.center.x, wall_.center.y + (o.x - .5f) * wall_.width, wall_.center.z - (o.y - .5f) * wall_.width / kVideoAspect};
}

Judgement RhythmStage::shoot(std::vector<Bullet>& bullets, double interval) {
    const float height = wall_.width / kVideoAspect, radius = map_.size * height;
    const bool counts = phase_ == Phase::Countdown || phase_ == Phase::Closing || (phase_ == Phase::Playing && wait_ <= 0);
    bool done = false;
    Judgement result = Judgement::None;
    for (Bullet& b : bullets) {
        if (b.dir.x <= 1e-4f) continue;
        // one shot starts one orb, however many pellets it has
        if (counts && !done)
            result = game_.shoot(time_, [&](const Orb& o) {
                const Vec3 to = placeOf(o) - b.from;
                const float along = dot(to, b.dir) / dot(b.dir, b.dir);
                const Vec3 miss = to - b.dir * along;
                return along > 0 && dot(miss, miss) <= radius * radius;
            }, interval, &done);
        const Vec3 p = b.from + b.dir * ((wall_.center.x - b.from.x) / b.dir.x);
        const float x = (p.y - wall_.center.y) / wall_.width + .5f, y = .5f - (p.z - wall_.center.z) / height;
        if (x < 0 || x > 1 || y < 0 || y > 1) continue;
        b.didHit = true;
        landed_.push_back({x, y, time_});
    }
    return result;
}

// Each song gets a folder of its own, where other beatmaps of the same video can live too.
void RhythmStage::createSong(const std::filesystem::path& video) {
    std::filesystem::path home = folder_ / video.stem();
    std::error_code e;
    for (int n = 2; std::filesystem::exists(home, e); n++) home = folder_ / (video.stem().wstring() + L" " + std::to_wstring(n));
    Beatmap m;
    m.title = textOf(home.filename());
    m.video = video;
    const auto file = home / (home.filename().wstring() + kExtension);
    if (!saveBeatmap(file, m)) {
        notice_ = tr("The beatmap could not be saved in ") + textOf(folder_);
        return;
    }
    listSongs();
    edit(file, true);
}

void RhythmStage::copySong(const std::filesystem::path& file) {
    Beatmap m;
    if (!loadBeatmap(file, m, notice_)) return;
    std::error_code e;
    std::filesystem::path fresh;
    int n = 2;
    do fresh = file.parent_path() / (file.stem().wstring() + L" " + std::to_wstring(n++) + kExtension);
    while (std::filesystem::exists(fresh, e));
    m.title += " " + std::to_string(n - 1);
    if (!saveBeatmap(fresh, m)) notice_ = tr("The copy could not be saved");
    listSongs();
}

bool RhythmStage::ownsVideo(const Song& song) const {
    if (!song.hasVideo) return false;
    const auto inside = song.video.lexically_normal().lexically_relative(folder_.lexically_normal());
    return !inside.empty() && *inside.begin() != L".." && std::none_of(songs_.begin(), songs_.end(), [&](const Song& s) {
        std::error_code e;
        return s.file != song.file && (s.video == song.video || std::filesystem::equivalent(s.video, song.video, e));
    });
}

void RhythmStage::deleteSong() {
    notice_.clear();
    const bool withVideo = deletesVideo_ && ownsVideo(toDelete_);
    if (toDelete_.file == file_ || (withVideo && toDelete_.video == map_.video)) {
        // it is the one on the screen
        video_.close();
        phase_ = Phase::Empty;
        map_ = {};
        file_.clear();
    }
    if (!recycle(toDelete_.file)) notice_ = tr("The beatmap could not be deleted");
    else {
        if (withVideo && !recycle(toDelete_.video)) notice_ = tr("The video could not be deleted");
        std::error_code e;  // the folder of the song only goes away when nothing is left in it
        const auto home = toDelete_.file.parent_path();
        if (home != folder_) std::filesystem::remove(home, e);
    }
    listSongs();
}

void RhythmStage::edit(const std::filesystem::path& file, bool isNew) {
    if (!open(file)) return;
    if (video_.isOnlySound()) video_.open(map_.video);  // the editor always needs the image
    video_.pause();
    phase_ = Phase::Loading;
    editor_ = std::make_unique<RhythmEditor>(file_, map_, isNew, video_, picker_, window_);
}

void RhythmStage::closeEditor() {
    if (!editor_) return;
    editor_->finish();
    map_ = editor_->map();
    editor_.reset();
    listSongs();
    begin(0);
}

bool RhythmStage::drawEditor(Renderer& renderer, MenuKit& kit, Settings& settings) {
    const RhythmEditor::Exit exit = editor_->draw(kit, settings, settings.editorVideo > 0 ? nullptr : space_.still(renderer.ctx()));
    if (exit == RhythmEditor::Exit::None) return false;
    const double from = editor_->time();
    closeEditor();
    if (exit == RhythmEditor::Exit::Menu) return false;
    if (exit == RhythmEditor::Exit::PlayFromHere) begin(from);
    return true;
}

bool RhythmStage::drawSongs(MenuKit& kit, Settings& settings) {
    // files put in the folder by hand show up by themselves
    if (ImGui::GetTime() - listedAt_ > 2 && !ImGui::IsAnyItemActive()) listSongs();
    if (kit.side(tr("NEW SONG FROM A VIDEO"))) picker_.open(window_);
    if (kit.side(tr("OPEN THE FOLDER"))) {
        std::error_code e;
        std::filesystem::create_directories(folder_, e);
        if (!ui.unattended) ShellExecuteW(nullptr, L"open", folder_.c_str(), nullptr, nullptr, SW_SHOW);
    }
    kit.sideSearch(filter_, sizeof filter_);
    if (!notice_.empty()) kit.sideText(notice_);
    std::filesystem::path toPlay, toEdit, toCopy;
    const ImGuiTextFilter filter(filter_);
    kit.beginList("songs", MenuKit::kUnderSubtabs);
    kit.section(tr("SONGS"));
    if (songs_.empty()) kit.note(tr("No songs yet. Choose an MP4 video and place the orbs over it, or put .beatmap files in the folder."));
    for (const Song& s : songs_) {
        const std::string where = textOf(s.file.lexically_relative(folder_));
        if (!filter.PassFilter((s.title + " " + where).c_str())) continue;
        ImGui::PushID(where.c_str());
        const std::string detail = !s.error.empty() ? tr("cannot be read") : !s.hasVideo ? tr("video not found") : std::to_string(s.orbs) + tr(" orbs");
        const unsigned off = !s.error.empty() ? 7 : !s.hasVideo ? 1 : 0;
        switch (kit.actions(s.title, detail, {tr("PLAY"), tr("EDIT"), tr("COPY"), tr("DELETE")}, off)) {
            case 0: toPlay = s.file; break;
            case 1: toEdit = s.file; break;
            case 2: toCopy = s.file; break;
            case 3:
                toDelete_ = s;
                deletesVideo_ = false;
                kit.ask("delete song");
        }
        ImGui::PopID();
    }
    kit.section(tr("WHILE PLAYING"));
    kit.onOff(tr("Show the Video"), settings.musicVideo);
    kit.onOff(tr("Kill Banner on Each Perfect"), settings.musicBanner);
    kit.endList();
    const bool owns = !toDelete_.file.empty() && ownsVideo(toDelete_);
    if (kit.confirm("delete song", tr("DELETE SONG"), tr("Delete \"") + toDelete_.title + tr("\"? It goes to the Recycle Bin.") + (owns ? "" : tr(" The video file is kept.")), tr("DELETE"),
        owns ? tr("Delete its video in the beatmaps folder too") : nullptr, &deletesVideo_)) deleteSong();
    if (!toCopy.empty()) copySong(toCopy);
    if (!toEdit.empty()) edit(toEdit);
    if (toPlay.empty() || !open(toPlay)) return false;
    phase_ = Phase::Loading;
    begin(0);
    return true;
}

void RhythmStage::buildCanvas() {
    ImDrawList* dl = canvas_.get();
    dl->_ResetForNewFrame();
    dl->_SetPixelDensity(1);
    dl->PushTexture(ImGui::GetIO().Fonts->TexRef);
    dl->PushClipRect({0, 0}, {kW, kH});
    if (editor_) return;  // the editor covers the whole window
    const VideoArea area{{0, 0}, {kW, kH}};
    if (phase_ == Phase::Empty || phase_ == Phase::Ended) return;
    for (size_t i = 0; i < map_.orbs.size() && i < game_.states().size(); i++)
        drawPoints(dl, area, map_.orbs[i], game_.states()[i], time_);
    std::erase_if(landed_, [&](const Landed& l) { return time_ - l.at > kLandedLast || time_ < l.at; });
    for (const Landed& l : landed_) {
        const int alpha = int(230 * (1 - (time_ - l.at) / kLandedLast));
        dl->AddCircleFilled(area.at(l.x, l.y), kH * .0045f, IM_COL32(255, 255, 255, alpha));
    }
}

void RhythmStage::renderCanvas(Renderer& renderer) {
    ImDrawData data;
    data.Valid = true;
    data.DisplaySize = {kW, kH};
    data.FramebufferScale = {1, 1};
    data.Textures = &ImGui::GetPlatformIO().Textures;
    canvas_->_PopUnusedDrawCmd();
    data.AddDrawList(canvas_.get());
    screen_.openCanvas(renderer.ctx());
    ImGui_ImplDX11_RenderDrawData(&data);
    screen_.closeCanvas(renderer.ctx());
}

std::vector<SpaceScene::Ball> RhythmStage::balls() const {
    std::vector<SpaceScene::Ball> all;
    if (phase_ == Phase::Empty || phase_ == Phase::Ended) return all;
    const double approach = map_.approach / 1000;
    for (size_t i = 0; i < map_.orbs.size() && i < game_.states().size() && all.size() < SpaceScene::kMaxBalls; i++) {
        const Orb& o = map_.orbs[i];
        const OrbState& s = game_.states()[i];
        const double appears = o.time - approach;
        if (time_ < appears) break;
        if (s.skipped) continue;
        SpaceScene::Ball b;
        b.center = placeOf(o);
        b.radius = map_.size * wall_.width / kVideoAspect;
        b.isHold = o.type == OrbType::Hold;
        b.opacity = float(std::clamp((time_ - appears) / std::min(kFadeIn, approach * .5), 0., 1.));
        if (s.result == Judgement::Miss) {
            // nobody broke it: fades away
            b.isMissed = true;
            b.opacity = float(1 - (time_ - s.doneAt) / kFadeOut);
            b.left = 0;
            if (b.opacity <= 0) continue;
        } else if (s.result != Judgement::None) {
            b.brokenFor = float(std::max(0., time_ - s.doneAt));
            if (b.brokenFor > SpaceScene::kBreakLasts) continue;
        } else if (s.holding()) {
            b.isHeld = true;
            b.isCovered = time_ <= s.coveredUntil;
            b.left = float(std::clamp(1 - (time_ - s.hitAt) / (o.hold / 1000), 0., 1.));
        } else if (time_ < o.time) b.ring = float((o.time - time_) / approach);
        all.push_back(b);
    }
    std::reverse(all.begin(), all.end());  // the next one to shoot stays on top
    return all;
}

void RhythmStage::draw(Renderer& renderer, const Camera& view, float exposure) {
    if (editor_) return;  // the editor covers the whole window
    const bool hasCanvas = !canvas_->VtxBuffer.empty();
    if (hasCanvas) renderCanvas(renderer);
    if (!renderer.targets()) return;
    const double now = ImGui::GetTime();
    space_.drawPlace(renderer, view, exposure, now, music_);
    if (showsVideo_ && phase_ != Phase::Empty) {
        const ImVec2 cut = videoCut(video_);
        screen_.drawImage(renderer, view, exposure, video_.image(), cut.x, cut.y);
    }
    space_.drawBalls(renderer, view, exposure, now, balls());
    if (hasCanvas) screen_.drawCanvas(renderer, view, exposure);
}

// Points with the accuracy beside them.
void RhythmStage::drawScore(ImVec2 center, float size) const {
    char accuracy[24];
    std::snprintf(accuracy, sizeof accuracy, "%.1f%%", game_.accuracy() * 100);
    hud::drawPair(center, size, std::to_string(game_.score), accuracy);
}

// The end of the song.
void RhythmStage::drawResults(float dpi) const {
    const ImVec2 screen = ImGui::GetIO().DisplaySize;
    const float middle = screen.x / 2, top = std::max(screen.y * .5f - 240 * dpi, screen.y * .133f + 50 * dpi);
    drawScore({middle, top}, 84 * dpi);
    const auto count = [&](Judgement j) { return std::to_string(game_.count(j)); };
    hud::drawStats({middle, top + 100 * dpi}, {{std::to_string(game_.bestCombo), tr("Best combo"), hud::kRed},
        {count(Judgement::Perfect), tr("Perfect"), hud::kGold}, {count(Judgement::Ok), tr("Ok"), hud::kBlue},
        {count(Judgement::Miss), tr("Miss"), hud::kLilac}}, 44 * dpi, 130 * dpi, 17 * dpi);
    hud::draw(hud::Font::Text, {middle, top + 196 * dpi}, 17 * dpi, hud::kPale, tr("Reload key: play again     Esc: songs"));
}

RhythmStage::Standing RhythmStage::standing() const {
    const double end = map_.end > 0 ? map_.end : video_.duration();
    const bool counting = phase_ != Phase::Closing && phase_ != Phase::Loading && wait_ > 0;
    const double left = phase_ == Phase::Empty || phase_ == Phase::Ended ? 0 : counting ? wait_ : std::max(end - std::max(time_, map_.start), 0.);
    return {map_.title, left, game_.accuracy(),
        game_.score, game_.combo, game_.bestCombo, game_.count(Judgement::Perfect), game_.count(Judgement::Ok), game_.count(Judgement::Miss)};
}

// What only this mode says, below the top of the screen; the combo, while there is one, at the bottom.
void RhythmStage::drawHud(float dpi) {
    using hud::Font;
    const ImVec2 screen = ImGui::GetIO().DisplaySize;
    const float middle = screen.x / 2;
    const ImVec2 under{middle, screen.y * .17f};
    if (ui.menuOpen) return;
    if (phase_ == Phase::Empty) return hud::draw(Font::Text, under, 22 * dpi, hud::kPale, tr("Press Esc and choose a song"));
    if (phase_ == Phase::Loading)
        hud::draw(Font::Text, under, 19 * dpi, hud::kPale, notice_.empty() ? tr("Loading...") : notice_.c_str());
    if (phase_ == Phase::Ended) return drawResults(dpi);
    if (game_.combo != std::exchange(shownCombo_, game_.combo)) comboAt_ = ImGui::GetTime();
    if (game_.combo <= 0) return;
    const float jump = 1 + .28f * float(std::exp(-(ImGui::GetTime() - comboAt_) * 14));
    hud::draw(Font::Number, {middle, screen.y - 118 * dpi}, 84 * dpi * jump, hud::kRed, std::to_string(game_.combo).c_str());
}

void RhythmStage::openForTest(const std::filesystem::path& song, double from, bool edit, bool isNew) {
    forTest_ = {song, from, edit, isNew};
}

const Orb* RhythmStage::nextOrb() const {
    for (size_t i = 0; i < map_.orbs.size() && i < game_.states().size(); i++)
        if (!game_.states()[i].skipped && game_.states()[i].result == Judgement::None) return &map_.orbs[i];
    return nullptr;
}

bool RhythmStage::nextTarget(Vec3& p) const {
    const Orb* o = nextOrb();
    if (!o) return false;
    p = placeOf(*o);
    return true;
}

bool RhythmStage::wantsShot() const {
    const Orb* o = nextOrb();
    return o && (phase_ == Phase::Playing || phase_ == Phase::Closing) && time_ >= o->time;
}

std::string RhythmStage::summary() const {
    char b[256];
    std::snprintf(b, sizeof b, "phase %d time %.3f video %.3f score %d combo %d perfect %d ok %d miss %d notice %s", int(phase_), time_,
        video_.time(), game_.score, game_.combo, game_.count(Judgement::Perfect), game_.count(Judgement::Ok),
        game_.count(Judgement::Miss), notice_.c_str());
    return b;
}
