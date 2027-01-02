#include "app/rhythm/rhythm_editor.h"
#include "game/ui/language.h"
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <utility>

namespace {
    constexpr int kPeaksPerSecond = 200;
    constexpr double kFrame = 1. / 30;
    constexpr size_t kMaxUndo = 200;
    constexpr ImU32 kTapColor = IM_COL32(255, 255, 255, 255), kHoldColor = IM_COL32(255, 214, 92, 255),
        kSelectedColor = IM_COL32(90, 190, 255, 255), kCutColor = IM_COL32(120, 220, 140, 255), kCutShade = IM_COL32(0, 0, 0, 150);

    constexpr char kListening[] = "Listening to the music to place the first orbs...";

    constexpr float kSide = 44, kPanelWide = 440, kTopY = 112, kBottomY = 770;  // of the video and of the panel next to it

    std::string clockText(double t) {
        char b[32];
        std::snprintf(b, sizeof b, "%d:%06.3f", int(t) / 60, t - int(t) / 60 * 60);
        return b;
    }
}

RhythmEditor::RhythmEditor(const std::filesystem::path& file, const Beatmap& map, bool isNew, VideoPlayer& video, FilePicker& picker,
    HWND window)
    : file_(file), map_(map), saved_(map), video_(video), picker_(picker), window_(window) {
    reading_ = std::async(std::launch::async, readAudioPeaks, map.video, kPeaksPerSecond);
    if (isNew) listen();
    video_.setRate(rate_);
    goTo(map_.start);
}

void RhythmEditor::listen() {
    listening_ = std::async(std::launch::async, [look = map_] { return listenToSong(readSoundTrack(look.video), look); });
}

void RhythmEditor::placeFirstOrbs(const AutoMap& found) {
    commit();
    if (!map_.orbs.empty()) return;  // the person was faster
    if (const Beatmap untouched; found.bpm > 0 && map_.bpm == untouched.bpm && map_.firstBeat == untouched.firstBeat) {
        map_.bpm = found.bpm;
        map_.firstBeat = found.firstBeat;
    }
    for (const Orb& o : found.orbs) map_.add(o);
    commit();
    if (found.orbs.empty()) placed_ = tr("No music was found to place the first orbs");
    else {
        const char* format = tr("%d orbs placed from the music, %.4g BPM. Undo removes them");
        const int count = int(found.orbs.size());
        const int bytes = std::snprintf(nullptr, 0, format, count, map_.bpm);
        placed_.clear();
        if (bytes > 0) {
            placed_.resize(size_t(bytes));
            std::snprintf(placed_.data(), placed_.size() + 1, format, count, map_.bpm);
        }
    }
    placedAt_ = undo_.size();
}

void RhythmEditor::finish() {
    if (copying_.valid())
        if (const auto fresh = copying_.get(); !fresh.empty()) map_.video = fresh;
    if (listening_.valid()) placeFirstOrbs(listening_.get());
    commit();
    video_.pause();
}

void RhythmEditor::changeVideo(const std::filesystem::path& video) {
    playing_ = false;
    if (video != map_.video) map_.start = map_.end = 0;  // the cut was made for the other one
    map_.video = video;
    video_.open(video);
    if (reading_.valid()) reading_.wait();
    peaks_.clear();
    reading_ = std::async(std::launch::async, readAudioPeaks, video, kPeaksPerSecond);
    if (listening_.valid()) listen();
    goTo(map_.start);
}

void RhythmEditor::goTo(double time) {
    const double lasts = video_.duration();
    time_ = std::max(0., lasts > 0 ? std::min(time, lasts) : time);
    mustSeek_ = true;
}

void RhythmEditor::togglePlay() {
    if (playing_) {
        video_.pause();
        goTo(time_);  // the image of exactly this instant
    } else if (video_.isReady()) {
        if (video_.duration() > 0 && (time_ >= video_.duration() - .05 || std::fabs(time_ - end()) < .05)) goTo(map_.start);
        if (std::exchange(mustSeek_, false)) video_.seek(time_);
        clock_.restart(time_);
        video_.setRate(rate_);
        video_.play();
    } else return;
    playing_ = !playing_;
}

void RhythmEditor::update(float dt) {
    if (reading_.valid() && reading_.wait_for(std::chrono::seconds(0)) == std::future_status::ready) peaks_ = reading_.get();
    if (listening_.valid() && listening_.wait_for(std::chrono::seconds(0)) == std::future_status::ready) placeFirstOrbs(listening_.get());
    // dragging asks for many instants: only the newest matters
    if (mustSeek_ && video_.isReady() && !video_.isSeeking()) {
        mustSeek_ = false;
        video_.seek(time_);
        if (playing_) clock_.restart(time_);
    }
    if (!playing_ || mustSeek_ || video_.isSeeking()) return;
    clock_.update(dt, video_.time(), rate_);
    const double before = std::exchange(time_, clock_.time);
    if (video_.hasEnded()) playing_ = false;
    else if (map_.end > 0 && before < map_.end && time_ >= map_.end) {
        togglePlay();
        goTo(map_.end);
    }
}

void RhythmEditor::commit() {
    if (map_ == saved_) return;
    undo_.push_back(saved_);
    if (undo_.size() > kMaxUndo) undo_.erase(undo_.begin());
    redo_.clear();
    saved_ = map_;
    saveFailed_ = !saveBeatmap(file_, map_);
}

void RhythmEditor::undo(std::vector<Beatmap>& from, std::vector<Beatmap>& to) {
    if (from.empty()) return;
    to.push_back(map_);
    const bool sameVideo = from.back().video == map_.video;
    map_ = saved_ = from.back();
    from.pop_back();
    if (!sameVideo) changeVideo(map_.video);
    saveFailed_ = !saveBeatmap(file_, map_);
}

void RhythmEditor::addOrb(float x, float y) {
    Orb o;
    o.type = tool_;
    o.time = snapped(time_);
    o.x = x;
    o.y = y;
    o.hold = newHold_;
    map_.add(o);
    for (const Orb& q : map_.orbs) selected_ = std::max(selected_, q.id);  // the new one has the largest id
}

void RhythmEditor::removeOrb(unsigned id) {
    std::erase_if(map_.orbs, [&](const Orb& o) { return o.id == id; });
    if (selected_ == id) selected_ = 0;
}

// Following the beat with a key finds the BPM and where the grid starts.
void RhythmEditor::tapBeat() {
    if (!playing_) return;
    if (!beats_.empty() && (time_ - beats_.back() > 2.5 || time_ <= beats_.back())) beats_.clear();
    beats_.push_back(time_);
    if (beats_.size() < 5) return;
    const double beat = (beats_.back() - beats_.front()) / double(beats_.size() - 1);
    double phase = 0;
    for (size_t i = 0; i < beats_.size(); i++) phase += (beats_[i] - double(i) * beat) / double(beats_.size());
    map_.bpm = std::clamp(float(60 / beat), 20.f, 400.f);
    map_.firstBeat = float(std::fmod(std::max(0., phase), beat));
}

void RhythmEditor::shortcuts() {
    const ImGuiIO& io = ImGui::GetIO();
    if (io.WantTextInput) return;
    const auto key = [](ImGuiKey k, bool repeat = false) { return ImGui::IsKeyPressed(k, repeat); };
    if (io.KeyCtrl) {
        if (key(ImGuiKey_Z, true)) undo(undo_, redo_);
        if (key(ImGuiKey_Y, true)) undo(redo_, undo_);
        if (Orb* o = map_.find(selected_); o && key(ImGuiKey_D)) {
            Orb copy = *o;
            copy.time = snapped(time_);
            map_.add(copy);
            for (const Orb& q : map_.orbs) selected_ = std::max(selected_, q.id);
        }
        return;
    }
    if (key(ImGuiKey_Space)) togglePlay();
    if (key(ImGuiKey_1)) tool_ = OrbType::Tap;
    if (key(ImGuiKey_2)) tool_ = OrbType::Hold;
    if (key(ImGuiKey_B)) tapBeat();
    if (key(ImGuiKey_Delete) && selected_) removeOrb(selected_);
    const double step = snap_ ? 60. / map_.bpm / map_.division : .1;
    if (key(ImGuiKey_LeftArrow, true)) goTo(snapped(time_ - step));
    if (key(ImGuiKey_RightArrow, true)) goTo(snapped(time_ + step));
    if (key(ImGuiKey_Comma, true)) goTo(time_ - kFrame);
    if (key(ImGuiKey_Period, true)) goTo(time_ + kFrame);
    if (key(ImGuiKey_Home)) goTo(map_.start);
    if (key(ImGuiKey_End)) goTo(end());
    if (key(ImGuiKey_I)) map_.startAt(time_);
    if (key(ImGuiKey_O)) map_.endAt(time_);
}

RhythmEditor::Exit RhythmEditor::draw(MenuKit& kit, Settings& settings, ID3D11ShaderResourceView* place) {
    const ImGuiIO& io = ImGui::GetIO();
    snap_ = (settings.editorSnap > 0) != io.KeyShift;  // Shift: the opposite while it is held
    kit.begin("beatmap editor", 1);
    unit_ = kit.art.unit();
    shortcuts();
    const Exit exit = toolbar(kit);
    const float panelX = kit.width() - kSide - kPanelWide, tall = kBottomY - kTopY;
    preview(kit, {kSide, kTopY}, {panelX - 28 - kSide, tall}, settings.editorVideo > 0 ? nullptr : place);
    panel(kit, {panelX, kTopY}, {kPanelWide, tall});
    transport(kit, settings, 790);
    songBar(kit, 850);
    timeline(kit, {kSide, 876}, {kit.width() - 2 * kSide, 180});
    // Alt + wheel: through the song, by the same distance on the timeline whatever its zoom
    if (io.KeyAlt && io.MouseWheel != 0 && (io.MousePos.x < panelX * unit_ || io.MousePos.y > kBottomY * unit_))
        goTo(time_ - io.MouseWheel * 80 * unit_ / pixelsPerSecond_);
    if (!ImGui::IsMouseDown(ImGuiMouseButton_Left) && !ImGui::IsAnyItemActive()) {
        drag_ = Drag::None;
        commit();
    }
    kit.end();
    return exit;
}

RhythmEditor::Exit RhythmEditor::toolbar(MenuKit& kit) {
    Exit exit = Exit::None;
    if (kit.back(tr("SONGS"))) exit = Exit::Menu;
    constexpr float kY = 42, kTall = 48, kGap = 8;
    float x = kit.width() - kSide - 200;
    if (kit.button(tr("PLAY THE SONG"), {x, kY}, {200, kTall}, MenuKit::Look::Main)) exit = Exit::Play;
    x -= 180 + kGap;
    if (kit.button(tr("PLAY FROM HERE"), {x, kY}, {180, kTall})) exit = Exit::PlayFromHere;
    x -= 90 + 3 * kGap;
    if (kit.button(tr("REDO"), {x, kY}, {90, kTall}, MenuKit::Look::Plain, !redo_.empty())) undo(redo_, undo_);
    kit.tip("Ctrl + Y");
    x -= 90 + kGap;
    if (kit.button(tr("UNDO"), {x, kY}, {90, kTall}, MenuKit::Look::Plain, !undo_.empty())) undo(undo_, redo_);
    kit.tip("Ctrl + Z");

    const bool wrong = saveFailed_ || !video_.error().empty();
    const std::string news = saveFailed_ ? tr("The file could not be saved") : wrong ? video_.error() : listening_.valid() ? tr(kListening)
        : !placed_.empty() && placedAt_ == undo_.size() ? placed_ : tr("Saved automatically");
    constexpr float kTextX = 190;
    const float room = x - kTextX - 24;
    kit.art.text(HudArt::Title, 22, {kTextX, 38}, kit.shortened(HudArt::Title, 22, map_.title, room), MenuKit::cream());
    kit.art.text(HudArt::Regular, 10.5f, {kTextX, 72}, kit.shortened(HudArt::Regular, 10.5f, news, room), wrong ? MenuKit::red() : MenuKit::cream(.6f));
    return exit;
}

// Click: new orb at this instant of the video. On an orb: select and drag. Right click: remove.
void RhythmEditor::preview(MenuKit& kit, ImVec2 at, ImVec2 room, ID3D11ShaderResourceView* place) {
    kit.art.rect(at, room, HudColor{0, 0, 0, .45f});
    ImVec2 size{room.x * unit_, room.x * unit_ / kVideoAspect};
    if (size.y > room.y * unit_) size = {room.y * unit_ * kVideoAspect, room.y * unit_};
    const ImVec2 pos{at.x * unit_ + (room.x * unit_ - size.x) / 2, at.y * unit_ + (room.y * unit_ - size.y) / 2};
    const VideoArea area{pos, size};
    ImGui::SetCursorScreenPos(pos);
    ImGui::InvisibleButton("area", size, ImGuiButtonFlags_MouseButtonLeft | ImGuiButtonFlags_MouseButtonRight);
    const bool hovered = ImGui::IsItemHovered();
    const ImVec2 mouse = ImGui::GetIO().MousePos;
    // the whole orb stays on the screen
    const float my = map_.size, mx = my / kVideoAspect;
    const float x = std::clamp((mouse.x - pos.x) / size.x, mx, 1 - mx), y = std::clamp((mouse.y - pos.y) / size.y, my, 1 - my);

    unsigned under = 0;
    for (const Orb& o : map_.orbs)
        if (!under && isVisible(map_, o, time_) && RhythmGame::isInside(map_, o, (mouse.x - pos.x) / size.x, (mouse.y - pos.y) / size.y))
            under = o.id;
    if (hovered && ImGui::IsMouseClicked(ImGuiMouseButton_Right) && under) removeOrb(under);
    else if (hovered && ImGui::IsMouseClicked(ImGuiMouseButton_Left) && video_.isReady()) {
        if (under && !playing_) {
            const Orb& o = *map_.find(selected_ = under);
            drag_ = Drag::Move;
            grab_ = {o.x - x, o.y - y};
        } else {
            addOrb(x, y);
            grab_ = {};
            grabTime_ = time_;
            drag_ = !playing_ ? Drag::Move : tool_ == OrbType::Hold ? Drag::Length : Drag::Place;
        }
    }
    if (Orb* o = map_.find(selected_)) {
        if (drag_ == Drag::Move && ImGui::IsMouseDragging(ImGuiMouseButton_Left, 3)) {
            o->x = std::clamp(x + grab_.x, mx, 1 - mx);
            o->y = std::clamp(y + grab_.y, my, 1 - my);
        }
        // with the video running, a hold lasts while the button is down
        if (drag_ == Drag::Length) o->hold = newHold_ = std::max(200.f, float(snapped(time_) - o->time) * 1000);
    }

    ImDrawList* dl = ImGui::GetWindowDrawList();
    dl->PushClipRect(pos, area.at(1, 1), true);
    if (place) dl->AddImage(ImTextureID(reinterpret_cast<intptr_t>(place)), pos, area.at(1, 1));
    else drawVideo(dl, area, video_);
    drawOrbs(dl, area, map_, time_);
    if (const Orb* o = map_.find(selected_); o && isVisible(map_, *o, time_))
        dl->AddCircle(area.at(o->x, o->y), map_.size * size.y + 5 * unit_, kSelectedColor, 0, 2 * unit_);
    if (hovered && !under && drag_ == Drag::None)
        dl->AddCircle(area.at(x, y), map_.size * size.y, tool_ == OrbType::Hold ? IM_COL32(255, 214, 92, 110)
            : IM_COL32(255, 255, 255, 110), 0, 2 * unit_);
    const auto says = [&](float y, const std::string& text) {
        const ImVec2 p = area.at(.5f, y);
        kit.middle(HudArt::Medium, 13, {p.x / unit_, p.y / unit_}, text, HudColor{});
    };
    if (!video_.isReady())
        says(.5f, video_.error().empty() ? tr("Loading the video...") : video_.error());
    else if (map_.orbs.empty())
        says(.93f, listening_.valid() ? tr(kListening) : tr("Click to place an orb at this moment. With the video playing, click along with the music."));
    dl->PopClipRect();
}

void RhythmEditor::transport(MenuKit& kit, Settings& settings, float y) {
    constexpr float kTall = 40, kGap = 6, kApart = 20;
    float x = kSide;
    const auto place = [&](float wide, float after) { return ImVec2{std::exchange(x, x + wide + after), y}; };
    if (kit.button(playing_ ? tr("PAUSE##play") : tr("PLAY##play"), place(110, kGap), {110, kTall}, MenuKit::Look::Green)) togglePlay();
    kit.tip(tr("Space Bar"));
    if (kit.button("-1", place(48, kGap), {48, kTall})) goTo(time_ - kFrame);
    kit.tip(tr("One frame back. Comma does the same, and the arrows move by the beat grid"));
    if (kit.button("+1", place(48, kApart), {48, kTall})) goTo(time_ + kFrame);
    kit.tip(tr("One frame ahead. Period does the same, and the arrows move by the beat grid"));
    kit.art.text(HudArt::Medium, 12, {x, y + 11}, clockText(time_), MenuKit::cream());
    kit.art.text(HudArt::Medium, 12, {x + 84, y + 11}, "/ " + clockText(video_.duration()), MenuKit::cream(.5f));
    x += 190;
    for (const float r : {.25f, .5f, .75f, 1.f})
        if (kit.lit((std::to_string(int(r * 100)) + "%").c_str(), place(58, r == 1 ? kApart : 4), {58, kTall}, rate_ == r)) {
            rate_ = r;
            video_.setRate(r);
        }
    if (kit.lit(tr("SNAP TO THE BEAT"), place(170, 4), {170, kTall}, snap_)) settings.editorSnap = settings.editorSnap > 0 ? 0.f : 1.f;
    kit.tip(tr("On: orbs stick to the lines of the grid. Off: they go exactly where you put them. Hold Shift for the opposite"));
    static constexpr int kDivisions[] = {1, 2, 3, 4, 6, 8};
    std::vector<std::string> names;
    int now = -1;
    for (const int d : kDivisions) {
        if (d == map_.division) now = int(names.size());
        names.push_back("1/" + std::to_string(d));
    }
    if (kit.choice("division", place(90, kApart), {90, kTall}, now, names)) map_.division = kDivisions[now];
    if (kit.lit(tr("VIDEO"), place(90, kApart), {90, kTall}, settings.editorVideo > 0)) {
        settings.editorVideo = settings.editorVideo > 0 ? 0.f : 1.f;
        goTo(time_);  // brings the image of this instant
    }
    kit.tip(tr("Off: shows the place where the song is played, seen from the front"));
    // the volume takes what is left
    constexpr float kBox = 76;
    const std::string name = tr("MUSIC");
    kit.art.text(HudArt::Medium, 10.5f, {x, y + 12}, name, MenuKit::cream(.7f));
    x += kit.art.measure(HudArt::Medium, 10.5f, name).x + 22;
    float percent = std::round(settings.musicVolume * 100);
    if (kit.measure("music", {x, y + kTall / 2}, std::min(kit.width() - kSide - kBox - 30 - x, 300.f), kBox, percent, 0, 100, 0, nullptr, "%")) settings.musicVolume = percent / 100;
}

// The whole song, with what is cut from it darker. Click or drag: go there.
void RhythmEditor::songBar(MenuKit& kit, float y) {
    const ImVec2 at{kSide, y}, size{kit.width() - 2 * kSide, 10};
    const double lasts = std::max(.001, video_.duration());
    kit.zone("song", {at.x, at.y - 6}, {size.x, size.y + 12}, nullptr, HudArt::Silent, HudArt::Silent);
    const float w = kit.warm();
    if (ImGui::IsItemActive()) {
        const double t = std::clamp((ImGui::GetIO().MousePos.x / unit_ - at.x) / size.x, 0.f, 1.f) * lasts;
        if (std::fabs(t - time_) / lasts * size.x * unit_ >= 1) goTo(t);
    }
    const auto x = [&](double t) { return at.x + size.x * float(std::clamp(t / lasts, 0., 1.)); };
    kit.art.rect(at, size, MenuKit::cream(.12f + .06f * w));
    kit.art.rect({x(map_.start), at.y}, {x(end()) - x(map_.start), size.y}, MenuKit::cream(.16f));
    const float from = std::min(x(map_.start), x(time_));
    kit.art.rect({from, at.y}, {x(time_) - from, size.y}, MenuKit::green(.55f));
    kit.art.rect({x(time_) - 2, at.y - 4}, {4, size.y + 8}, MenuKit::cream());
}

// Sound, beat grid and orbs. Click: go there. Dragging an orb changes its time, and the end of a hold its duration.
void RhythmEditor::timeline(MenuKit& kit, ImVec2 at, ImVec2 room) {
    const ImVec2 pos{at.x * unit_, at.y * unit_}, size{room.x * unit_, room.y * unit_};
    ImGui::SetCursorScreenPos(pos);
    if (pixelsPerSecond_ <= 0) pixelsPerSecond_ = 160 * unit_;
    ImGui::InvisibleButton("timeline", size, ImGuiButtonFlags_MouseButtonLeft | ImGuiButtonFlags_MouseButtonRight);
    ImGui::SetItemKeyOwner(ImGuiKey_MouseWheelY);
    const bool hovered = ImGui::IsItemHovered();
    const ImGuiIO& io = ImGui::GetIO();
    if (hovered && io.MouseWheel != 0 && !io.KeyAlt)
        pixelsPerSecond_ = std::clamp(pixelsPerSecond_ * std::pow(1.2f, io.MouseWheel), 20 * unit_, 1200 * unit_);
    const bool dragging = drag_ == Drag::Seek || drag_ == Drag::Time || drag_ == Drag::End || drag_ == Drag::CutStart || drag_ == Drag::CutEnd;
    if (!dragging) viewStart_ = time_ - size.x * .4 / pixelsPerSecond_;
    else if (io.MousePos.x < pos.x + 20 * unit_ || io.MousePos.x > pos.x + size.x - 20 * unit_)
        viewStart_ += (io.MousePos.x < pos.x + 20 * unit_ ? -1 : 1) * io.DeltaTime * 400 * unit_ / pixelsPerSecond_;
    const auto toX = [&](double t) { return pos.x + float((t - viewStart_) * pixelsPerSecond_); };
    const double mouseTime = viewStart_ + (io.MousePos.x - pos.x) / pixelsPerSecond_;
    const float laneY = pos.y + size.y * .74f, r = std::min(11 * unit_, size.y * .16f);

    unsigned under = 0;
    bool onEnd = false;
    if (hovered && std::fabs(io.MousePos.y - laneY) < r + 4 * unit_)
        for (const Orb& o : map_.orbs) {
            const bool end = o.type == OrbType::Hold && std::fabs(io.MousePos.x - toX(o.end())) < 6 * unit_;
            if (!end && std::fabs(io.MousePos.x - toX(o.time)) > r) continue;
            under = o.id;
            onEnd = end;
        }
    // the ends of the part that is played, by the tabs at the top
    const float tab = 14 * unit_;
    const bool onTabs = hovered && !under && io.MousePos.y < pos.y + tab && video_.duration() > 0;
    const bool onCutStart = onTabs && io.MousePos.x >= toX(map_.start) - 2 * unit_ && io.MousePos.x < toX(map_.start) + tab;
    const bool onCutEnd = onTabs && !onCutStart && io.MousePos.x > toX(this->end()) - tab && io.MousePos.x <= toX(this->end()) + 2 * unit_;
    if (onCutStart || onCutEnd) kit.tip(onCutStart ? tr("The song starts here") : tr("The song ends here"));
    if (onEnd || drag_ == Drag::End || onCutStart || onCutEnd || drag_ == Drag::CutStart || drag_ == Drag::CutEnd)
        ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeEW);
    if (hovered && ImGui::IsMouseClicked(ImGuiMouseButton_Right) && under) removeOrb(under);
    if (hovered && ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {
        drag_ = onCutStart ? Drag::CutStart : onCutEnd ? Drag::CutEnd : !under ? Drag::Seek : onEnd ? Drag::End : Drag::Time;
        if (under) grabTime_ = map_.find(selected_ = under)->time - mouseTime;
    }
    if (drag_ == Drag::Seek) {
        if (std::fabs(mouseTime - time_) * pixelsPerSecond_ >= 1) goTo(mouseTime);
    } else if (drag_ == Drag::CutStart || drag_ == Drag::CutEnd) {
        if (ImGui::IsMouseDragging(ImGuiMouseButton_Left, 3)) {
            const double lasts = video_.duration(), t = snapped(mouseTime);
            if (drag_ == Drag::CutStart) map_.startAt(std::min(t, this->end() - 1));
            else if (t >= lasts - .05) map_.end = 0;
            else map_.endAt(std::max(t, map_.start + 1));
            kit.bubble(clockText(drag_ == Drag::CutStart ? map_.start : this->end()));
        }
    } else if (Orb* o = map_.find(selected_); o && ImGui::IsMouseDragging(ImGuiMouseButton_Left, 3)) {
        if (drag_ == Drag::Time) {
            o->time = std::max(0., snapped(mouseTime + grabTime_));
            map_.sort();
        } else if (drag_ == Drag::End)
            o->hold = newHold_ = std::max(100.f, float(snapped(mouseTime) - o->time) * 1000);
        if (drag_ == Drag::Time) kit.bubble(clockText(o->time));
        else if (drag_ == Drag::End) kit.bubble(std::to_string(int(std::lround(o->hold))) + " ms");
    }

    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ImVec2 end{pos.x + size.x, pos.y + size.y};
    dl->PushClipRect(pos, end, true);
    dl->AddRectFilled(pos, end, IM_COL32(9, 15, 21, 255));
    const float waveY = pos.y + size.y * .32f, waveH = size.y * .28f;
    if (!peaks_.empty())
        for (float x = 0; x < size.x; x++) {
            const double from = (viewStart_ + x / pixelsPerSecond_) * kPeaksPerSecond, to = from + kPeaksPerSecond / pixelsPerSecond_;
            float p = 0;
            for (auto k = ptrdiff_t(std::max(0., from)); k <= ptrdiff_t(to) && k < ptrdiff_t(peaks_.size()); k++)
                p = std::max(p, peaks_[size_t(k)]);
            if (to > 0 && p > 0)
                dl->AddRectFilled({pos.x + x, waveY - p * waveH}, {pos.x + x + 1, waveY + p * waveH}, IM_COL32(98, 122, 140, 255));
        }
    else if (reading_.valid())
        kit.art.text(HudArt::Regular, 11, {at.x + 12, at.y + 8}, tr("Reading the sound..."), MenuKit::cream(.6f));
    // grid: strong on the beat, weak on its parts while there is room
    const double part = 60. / map_.bpm / map_.division;
    const int skip = part * pixelsPerSecond_ >= 7 * unit_ ? 1 : map_.division;
    if (part * skip * pixelsPerSecond_ >= 5 * unit_)
        for (auto k = std::max(0LL, (long long)(std::ceil((viewStart_ - map_.firstBeat) / part / skip)) * skip);; k += skip) {
            const double t = map_.firstBeat + double(k) * part;
            if (toX(t) > end.x) break;
            const bool beat = k % map_.division == 0;
            dl->AddLine({toX(t), pos.y}, {toX(t), end.y}, beat ? IM_COL32(255, 255, 255, 60) : IM_COL32(255, 255, 255, 22));
        }
    for (const Orb& o : map_.orbs) {
        if (toX(o.end()) < pos.x - r || toX(o.time) > end.x + r) continue;
        const ImU32 color = o.id == selected_ ? kSelectedColor : o.type == OrbType::Hold ? kHoldColor : kTapColor;
        if (o.type == OrbType::Hold) {
            dl->AddRectFilled({toX(o.time), laneY - r * .45f}, {toX(o.end()), laneY + r * .45f}, (color & 0x00FFFFFF) | 0x80000000);
            dl->AddRectFilled({toX(o.end()) - 2 * unit_, laneY - r * .8f}, {toX(o.end()) + 2 * unit_, laneY + r * .8f}, color);
        }
        dl->AddCircleFilled({toX(o.time), laneY}, r, IM_COL32(9, 15, 21, 255));
        dl->AddCircle({toX(o.time), laneY}, r, color, 0, 2.5f * unit_);
    }
    if (video_.duration() > 0) {
        const float from = toX(map_.start), to = toX(this->end());
        if (from > pos.x) dl->AddRectFilled(pos, {from, end.y}, kCutShade);
        if (to < end.x) dl->AddRectFilled({to, pos.y}, end, kCutShade);
        dl->AddRectFilled({from - unit_, pos.y}, {from + unit_, end.y}, kCutColor);
        dl->AddRectFilled({to - unit_, pos.y}, {to + unit_, end.y}, kCutColor);
        dl->AddTriangleFilled({from, pos.y}, {from + tab, pos.y}, {from, pos.y + tab}, kCutColor);
        dl->AddTriangleFilled({to, pos.y}, {to, pos.y + tab}, {to - tab, pos.y}, kCutColor);
    }
    dl->AddRectFilled({toX(time_) - unit_, pos.y}, {toX(time_) + unit_, end.y}, IM_COL32(255, 90, 80, 255));
    dl->PopClipRect();
}

// Two pages: the orbs and the song.
void RhythmEditor::panel(MenuKit& kit, ImVec2 at, ImVec2 size) {
    constexpr float kTab = 44;
    const float half = (size.x - 6) / 2;
    if (kit.lit(tr("ORBS"), at, {half, kTab}, !showsSong_)) showsSong_ = false;
    if (kit.lit(tr("SONG"), {at.x + half + 6, at.y}, {half, kTab}, showsSong_)) showsSong_ = true;
    at.y += kTab + 14;
    size.y -= kTab + 14;
    if (showsSong_) return songRows(kit, at, size);
    const float end = orbRows(kit, at, size) + 8;
    orbList(kit, {at.x, end}, {size.x, at.y + size.y - end});
}

float RhythmEditor::orbRows(MenuKit& kit, ImVec2 at, ImVec2 size) {
    Orb* o = map_.find(selected_);
    const float tall = !o ? 180.f : o->type == OrbType::Hold ? 382.f : 334.f;
    kit.beginPanel("orb", at, {size.x, tall});
    float hold = float(tool_ == OrbType::Hold);
    if (kit.pair(tr("New Orbs"), hold, tr("Tap"), tr("Hold"), tr("What a click places. The keys 1 and 2 choose it too"))) tool_ = hold > 0 ? OrbType::Hold : OrbType::Tap;
    kit.section(tr("SELECTED ORB"));
    if (!o) kit.note(tr("Click an orb to change it. Right click removes it. Ctrl + D copies it to the current moment."));
    else {
        if (float type = float(o->type == OrbType::Hold); kit.pair(tr("Type"), type, tr("Tap"), tr("Hold"))) o->type = type > 0 ? OrbType::Hold : OrbType::Tap;
        if (float t = float(o->time); kit.stepper(tr("Time"), t, 0, float(std::max(1., video_.duration())), .01f, 3, nullptr, " s")) o->time = t;
        float x = o->x * 100, y = o->y * 100;
        if (kit.slider(tr("Across"), x, 0, 100, 1, nullptr, nullptr, "%")) o->x = x / 100;
        if (kit.slider(tr("Down"), y, 0, 100, 1, nullptr, nullptr, "%")) o->y = y / 100;
        if (o->type == OrbType::Hold && kit.stepper(tr("Lasts"), o->hold, 100, 60000, 10, 0, nullptr, " ms")) newHold_ = o->hold;
        const double time = o->time;
        const int pressed = kit.buttons({tr("GO TO IT"), tr("BRING IT HERE"), tr("REMOVE")}, {nullptr, tr("To the current moment"), tr("Delete, or a right click on it")});
        if (pressed == 0) goTo(time);
        if (pressed == 1) o->time = snapped(time_);
        map_.sort();
        if (pressed == 2) removeOrb(selected_);
    }
    kit.endList();
    return at.y + tall;
}

void RhythmEditor::orbList(MenuKit& kit, ImVec2 at, ImVec2 size) {
    constexpr float kHead = 38, kRow = 30;
    kit.art.text(HudArt::Title, 18, {at.x, at.y}, tr("ORDER"), MenuKit::cream());
    const std::string many = std::to_string(map_.orbs.size());
    kit.art.text(HudArt::Medium, 11, {at.x + size.x - kit.art.measure(HudArt::Medium, 11, many).x, at.y + 8}, many, MenuKit::cream(.6f));
    at.y += kHead;
    size.y -= kHead;
    kit.beginArea("order", at, size);
    for (size_t i = 0; i < map_.orbs.size(); i++) {
        const Orb& o = map_.orbs[i];
        const float y = kit.areaTop() + kRow * float(i);
        if (!kit.shows(y, kRow)) continue;
        ImGui::PushID(int(o.id));
        if (kit.zone("orb", {at.x, y}, {size.x, kRow}, nullptr, HudArt::SubtabHover)) {
            selected_ = o.id;
            goTo(o.time);
        }
        ImGui::PopID();
        const bool chosen = o.id == selected_, holds = o.type == OrbType::Hold;
        kit.art.rect({at.x, y}, {size.x, kRow - 2}, MenuKit::cream((chosen ? .24f : i % 2 ? .07f : .04f) + .1f * kit.warm()));
        if (chosen) kit.art.rect({at.x, y}, {3, kRow - 2}, MenuKit::green());
        const auto write = [&](float x, const std::string& text, float alpha) { kit.art.text(HudArt::Regular, 10.5f, {at.x + x, y + 6}, text, MenuKit::cream(alpha)); };
        write(14, std::to_string(i + 1), .5f);
        write(74, holds ? tr("Hold") : tr("Tap"), 1);
        write(164, clockText(o.time), 1);
        if (holds) write(310, std::to_string(int(std::lround(o.hold))) + " ms", .7f);
    }
    kit.endArea(kRow * float(map_.orbs.size()));
}

// With the video beside it, the folder of the song can be moved or given to someone else.
void RhythmEditor::videoCopy(MenuKit& kit) {
    if (copying_.valid()) {
        kit.note(tr("Copying the video..."));
        if (copying_.wait_for(std::chrono::seconds(0)) != std::future_status::ready) return;
        const auto fresh = copying_.get();
        copyFailed_ = fresh.empty();
        if (!copyFailed_) map_.video = fresh;  // the same images: the open one keeps playing
        return;
    }
    if (map_.video.parent_path() == file_.parent_path()) return;
    if (kit.buttons({tr("COPY THE VIDEO TO THE SONG FOLDER")}, {tr("To move the folder or give it to someone, with everything it needs")}) == 0)
        copying_ = std::async(std::launch::async, [from = map_.video, home = file_.parent_path()] {
            std::error_code e;
            std::filesystem::path to = home / from.filename();
            for (int n = 2; std::filesystem::exists(to, e); n++)
                to = home / (from.stem().wstring() + L" " + std::to_wstring(n) + from.extension().wstring());
            return std::filesystem::copy_file(from, to, e) ? to : std::filesystem::path{};
        });
    if (copyFailed_) kit.note(tr("The video could not be copied."));
}

void RhythmEditor::songRows(MenuKit& kit, ImVec2 at, ImVec2 size) {
    kit.beginPanel("song", at, size);
    char title[128]{};
    copyLabel(title, map_.title);
    if (kit.text(tr("Title"), title, sizeof title)) map_.title = title;
    if (kit.buttons({tr("CHANGE THE VIDEO")}, {}, copying_.valid()) == 0) picker_.open(window_);
    kit.note(kit.shortened(HudArt::Regular, 10.5f, textOf(map_.video.filename()), size.x - 10));
    videoCopy(kit);
    kit.slider(tr("Preparation"), map_.approach, 300, 2000, 0, tr("From the orb appearing to its timing"), nullptr, " ms");
    float across = map_.size * 100;
    if (kit.slider(tr("Orb Size"), across, 3, 20, 1, tr("Radius, compared to the height of the video"), nullptr, "%")) map_.size = across / 100;
    kit.slider(tr("Perfect Window"), map_.perfect, 20, 200, 0, tr("A hit farther from the timing than this, before or after, is an Ok"), nullptr, " ms");
    kit.slider(tr("Waits After"), map_.late, 50, 800, 0, tr("How long the orb stays after its timing before it is a miss"), nullptr, " ms");
    kit.section(tr("BEAT GRID"));
    kit.stepper("BPM", map_.bpm, 20, 400, 1, 2);
    kit.stepper(tr("First Beat"), map_.firstBeat, 0, 60, .005f, 3, tr("With the video playing, press B at least five times along with the music: it finds the BPM and the first beat"), " s");
    if (kit.buttons({tr("THE FIRST BEAT IS HERE")}) == 0) map_.firstBeat = float(time_);
    // the file of the video stays as it is
    kit.section(tr("CUT THE SONG"));
    const int cut = kit.buttons({tr("START HERE"), tr("END HERE"), tr("WHOLE SONG")}, {tr("Key I. The beatmap starts at this moment of the video. The video file does not change"),
        tr("Key O. The beatmap ends at this moment of the video. The video file does not change"), nullptr}, map_.start <= 0 && map_.end <= 0 ? 4 : 0);
    if (cut == 0) map_.startAt(time_);
    if (cut == 1) map_.endAt(time_);
    if (cut == 2) map_.start = map_.end = 0;
    std::string part = tr("From ") + clockText(map_.start) + tr(" to ") + clockText(end()) + ".";
    if (const size_t outside = map_.orbs.size() - map_.played().orbs.size()) part += " " + std::to_string(outside) + (outside == 1 ? tr(" orb is") : tr(" orbs are")) + tr(" outside: kept, but not played.");
    kit.note(part);
    kit.endList();
}
