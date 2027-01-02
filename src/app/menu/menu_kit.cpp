#include "app/menu/menu_kit.h"
#include "game/ui/language.h"
#include "app/hud_style.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <imgui_internal.h>
#include <utility>

namespace {
    constexpr float kLabel = 24, kRight = 20;  // what is left at the sides of a row of actions and of keys
    constexpr float kSideX = 44, kSideWide = 396, kBesideX = 476, kEdge = 76;  // the column on the left, and where the list starts next to it
    constexpr float kRowText = 11.5f, kFieldText = 11.5f;

    float linear(int v) {
        const float c = float(v) / 255;
        return c <= .04045f ? c / 12.92f : std::pow((c + .055f) / 1.055f, 2.4f);
    }
    HudColor hex(unsigned rgb, float alpha) { return {linear(rgb >> 16 & 255), linear(rgb >> 8 & 255), linear(rgb & 255), alpha}; }

    std::string written(float v, int decimals) {
        char b[32];
        std::snprintf(b, sizeof b, "%.*f", decimals, v);
        std::string s = b;
        if (s.find('.') != s.npos) {
            while (s.back() == '0') s.pop_back();
            if (s.back() == '.') s.pop_back();
        }
        return s;
    }
}

HudColor MenuKit::cream(float a) { return hex(0xECE8E1, a); }
HudColor MenuKit::dark(float a) { return hex(0x0F1923, a); }
HudColor MenuKit::green(float a) { return hex(0x1FE8AD, a); }
HudColor MenuKit::red(float a) { return hex(0xFF4655, a); }

void MenuKit::style(float dpi) {
    ImGuiStyle& s = ImGui::GetStyle();
    s.WindowRounding = s.FrameRounding = s.PopupRounding = 0;
    s.PopupBorderSize = 0;
    s.Colors[ImGuiCol_Text] = {.926f, .910f, .882f, 1};
    s.Colors[ImGuiCol_TextDisabled] = {.926f, .910f, .882f, .5f};
    s.Colors[ImGuiCol_TextSelectedBg] = {.122f, .910f, .678f, .35f};
    s.Colors[ImGuiCol_ModalWindowDimBg] = {};
    s.FontScaleDpi = dpi;
}

void MenuKit::begin(const char* name, float veil) {
    const ImVec2 screen = ImGui::GetIO().DisplaySize;
    art.begin(screen);
    ImGui::SetNextWindowPos({0, 0});
    ImGui::SetNextWindowSize(screen);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2{0, 0});
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0);
    ImGui::Begin(name, nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoBackground
        | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoBringToFrontOnFocus | ImGuiWindowFlags_NoScrollWithMouse);
    ImGui::PopStyleVar(2);
    art.onto(ImGui::GetWindowDrawList());
    art.rect({0, 0}, {width(), 1080}, dark(veil));
    side_ = kSideTop;
    dim_ = 1;
    inside_ = settled_ = false;
}

float MenuKit::listWide() const { return side_ > kSideTop ? width() - kEdge - kBesideX : std::min(1240.f, width() - 2 * kEdge); }
float MenuKit::listLeft() const { return side_ > kSideTop ? kBesideX : center() - listWide() / 2; }

void MenuKit::body(const std::string& key, bool grows, float leaves, bool keepsSubtabs) {
    const int frame = ImGui::GetFrameCount();
    const double now = ImGui::GetTime();
    if (key != bodyKey_ || frame > bodyFrame_ + 1) bodySince_ = now;
    bodyKey_ = key;
    bodyFrame_ = frame;
    grows_ = grows;
    leaves_ = leaves;
    keepsSubtabs_ = keepsSubtabs;
    picked_ = -1;
    // the buy menu takes the time it takes in the game
    const float left = 1 - std::clamp(float(now - bodySince_) / (grows ? .167f : .14f), 0.f, 1.f);
    arrived_ = 1 - left * left;
    parts_ = {{ImGui::GetWindowDrawList(), ImGui::GetWindowDrawList()->VtxBuffer.Size}};
}

void MenuKit::arrive(const Part& p, float part, const std::function<ImVec2(ImVec2)>& place) {
    for (int k = p.from; k < p.list->VtxBuffer.Size; k++) {
        ImDrawVert& v = p.list->VtxBuffer[k];
        v.pos = place(v.pos);
        const ImU32 alpha = ImU32(float(v.col >> IM_COL32_A_SHIFT & 255) * part + .5f);
        v.col = (v.col & ~IM_COL32_A_MASK) | alpha << IM_COL32_A_SHIFT;
    }
}

void MenuKit::end() {
    if ((arrived_ < 1 || faded_ < 1 || leaves_ > 0) && bodyFrame_ == ImGui::GetFrameCount()) {
        const float u = art.unit(), size = .95f + .05f * arrived_;
        const ImVec2 middle{center() * u, 540 * u};
        for (const Part& p : parts_)
            arrive(p, arrived_ * faded_ * (1 - leaves_), [&](ImVec2 v) {
                return grows_ ? ImVec2{middle.x + (v.x - middle.x) * size, middle.y + (v.y - middle.y) * size} : v;
            });
    }
    parts_.clear();
    faded_ = 1;
    ImGui::End();
    art.onto(nullptr);
}

float MenuKit::glide(const char* id, float target, float rate) {
    Glide& g = glides_[ImGui::GetID(id)];
    const int frame = ImGui::GetFrameCount();
    if (frame > g.frame + 1) g.now = target;
    g.frame = frame;
    g.now += (target - g.now) * (1 - std::exp(-rate * ImGui::GetIO().DeltaTime));
    if (std::abs(target - g.now) < .002f) g.now = target;
    return g.now;
}

bool MenuKit::zone(const char* id, ImVec2 at, ImVec2 size, bool* hovered, Cue hover, Cue press) {
    ImGui::SetCursorScreenPos(pixels(at));
    const bool clicked = ImGui::InvisibleButton(id, {std::max(size.x * art.unit(), 1.f), std::max(size.y * art.unit(), 1.f)});
    const bool over = ImGui::IsItemHovered(), holds = ImGui::IsItemActive();
    if (hovered) *hovered = over;
    Touch& t = touches_[ImGui::GetItemID()];
    const int frame = ImGui::GetFrameCount();
    if (frame > t.frame + 1) t = {};
    t.frame = frame;
    const ImGuiIO& io = ImGui::GetIO();
    // what a list brings under a still mouse makes no sound, nor what is crossed in a rush
    if (over && !t.isOver && hover != Cue::Silent && say && (io.MouseDelta.x != 0 || io.MouseDelta.y != 0) && ImGui::GetTime() - saidHover_ > .035) {
        saidHover_ = ImGui::GetTime();
        say(hover);
    }
    if (ImGui::IsItemActivated() && press != Cue::Silent && say) say(press);  // when it goes down: it answers at once
    t.isOver = over;
    const auto follow = [&](float& v, bool on, float rate) { v += (float(on) - v) * (1 - std::exp(-rate * io.DeltaTime)); };
    follow(t.over, over, over ? 28.f : 12.f);
    follow(t.held, holds && over, holds ? 45.f : 16.f);
    touch_ = t;
    return clicked;
}

void MenuKit::border(ImVec2 at, ImVec2 size, const HudColor& c) {
    const float line = 1 / art.unit();
    art.rect(at, {size.x, line}, c);
    art.rect({at.x, at.y + size.y - line}, {size.x, line}, c);
    art.rect({at.x, at.y + line}, {line, size.y - 2 * line}, c);
    art.rect({at.x + size.x - line, at.y + line}, {line, size.y - 2 * line}, c);
}

void MenuKit::cardEdge(ImVec2 at, ImVec2 size) {
    const float w = warm();
    const HudColor edge = cream(.26f + .2f * w);
    art.rect(at, {size.x, 2}, edge);
    art.rect({at.x, at.y + 2}, {2, size.y - 4}, edge);
    art.rect({at.x + size.x - 2, at.y + 2}, {2, size.y - 4}, edge);
    // the line under it is in three pieces
    const float y = at.y + size.y - 2, side = size.x * .247f, from = size.x * (.27f - .02f * w);
    art.rect({at.x, y}, {side, 2}, edge);
    art.rect({at.x + size.x - side, y}, {side, 2}, edge);
    art.rect({at.x + from, y}, {size.x - 2 * from, 2}, w > .01f ? green(.6f + .4f * w) : cream(.6f));
}

void MenuKit::skewed(float left, float right, float top, float bottom, float lean, const HudColor (&c)[4]) {
    ImDrawList* l = art.list();
    const ImVec2 p[4]{pixels({left + lean, top}), pixels({right + lean, top}), pixels({right, bottom}), pixels({left, bottom})};
    const ImVec2 uv = ImGui::GetFontTexUvWhitePixel();
    l->PrimReserve(6, 4);
    const ImDrawIdx first = ImDrawIdx(l->_VtxCurrentIdx);
    for (const int k : {0, 1, 2, 0, 2, 3}) l->PrimWriteIdx(ImDrawIdx(first + k));
    for (int k = 0; k < 4; k++) l->PrimWriteVtx(p[k], uv, c[k].packed());
}

void MenuKit::middle(HudArt::Face face, float points, ImVec2 at, const std::string& text, const HudColor& color, float spacing) {
    art.centered(face, points, at, text, color, {0, 0, 0, 0}, spacing);
}

float MenuKit::paragraph(HudArt::Face face, float points, ImVec2 at, float wide, const std::string& text, const HudColor& color) {
    ImFont* font = art.font(face);
    const float size = art.letterHeight(face, points) * art.unit(), wrap = wide * art.unit();
    return hud::paragraph(art.list(), font, size, pixels(at), wrap, text, color.packed()) / art.unit();
}

std::string MenuKit::shortened(HudArt::Face face, float points, std::string text, float wide) const {
    if (art.measure(face, points, text).x <= wide) return text;
    do {
        while (!text.empty() && (text.back() & 0xC0) == 0x80) text.pop_back();  // whole characters
        if (!text.empty()) text.pop_back();
    } while (!text.empty() && art.measure(face, points, text + "...").x > wide);
    return text + "...";
}

void MenuKit::fit(const HudImage* g, ImVec2 at, ImVec2 size, const HudColor& tint) {
    if (!g || g->w <= 0 || g->h <= 0) return;
    const float k = std::min(size.x / g->w, size.y / g->h), w = g->w * k, h = g->h * k;
    art.image(g, {at.x + (size.x - w) / 2, at.y + (size.y - h) / 2}, {w, h}, tint);
}

bool MenuKit::tabs(const std::vector<const char*>& names, int& current) {
    constexpr float kPoints = 12, kGap = 50, kTopY = 41, kBottomY = 75, kLean = 28;
    std::vector<float> wide;
    float all = kGap * float(names.size() - 1);
    for (const char* n : names) all += wide.emplace_back(art.measure(HudArt::Medium, kPoints, n).x);
    const float from = center() - all / 2;
    const HudColor back = hex(0x0B1118, .8f);
    skewed(from - 58, from + all + 30, kTopY, kBottomY, kLean, {back, back, back, back});
    bool changed = false;
    float x = from;
    for (size_t k = 0; k < names.size(); k++) {
        bool over = false;
        if (zone(names[k], {x - kGap / 2, kTopY - 6}, {wide[k] + kGap, kBottomY - kTopY + 12}, &over, Cue::MenuHover) && int(k) != current) {
            current = int(k);
            changed = true;
        }
        if (int(k) != current && warm() > .01f) {
            const float grown = wide[k] * .5f * warm();
            art.rect({x + wide[k] / 2 - grown, kBottomY - 2}, {2 * grown, 2}, cream(.55f * warm()));
        }
        x += wide[k] + kGap;
    }
    // the mark of the open one slides to it
    x = from;
    for (int k = 0; k < std::min(current, int(names.size())); k++) x += wide[size_t(k)] + kGap;
    const float markX = glide("mark", x), markWide = glide("mark size", current < int(wide.size()) ? wide[size_t(current)] : 0);
    skewed(markX - 38, markX + markWide + 12, kTopY, kBottomY, kLean, {cream(.10f), cream(.42f), cream(.24f), cream(.02f)});
    art.rect({markX - 38, kBottomY - 2}, {markWide + 50, 2}, cream());
    x = from;
    for (size_t k = 0; k < names.size(); k++) {
        middle(HudArt::Medium, kPoints, {x + wide[k] / 2, 59}, names[k], int(k) == current ? HudColor{} : cream(.85f));
        x += wide[k] + kGap;
    }
    return changed;
}

void MenuKit::subtabs(const std::vector<const char*>& names, int current) {
    constexpr float kPoints = 14, kPad = 14, kGap = 22;
    float all = -kGap;
    for (const char* n : names) all += art.measure(HudArt::Medium, kPoints, n).x + 2 * kPad + kGap;
    float x = center() - all / 2, markX = x, markWide = 0;
    for (size_t k = 0; k < names.size(); k++) {
        const float wide = art.measure(HudArt::Medium, kPoints, names[k]).x + 2 * kPad;
        bool over = false;
        if (zone((std::string("sub") + names[k]).c_str(), {x, 94}, {wide, 40}, &over, Cue::SubtabHover) && int(k) != current) picked_ = int(k);
        if (int(k) == current) markX = x, markWide = wide;
        art.rect({x, 131}, {wide, 1}, cream(warm(.35f, .8f)));
        middle(HudArt::Medium, kPoints, {x + wide / 2, 113}, names[k], int(k) == current || over ? HudColor{} : cream(.85f));
        x += wide + kGap;
    }
    markX = glide("submark", markX);
    art.rect({markX, 130}, {glide("submark size", markWide), 3}, green());
    if (keepsSubtabs_ && !parts_.empty()) parts_[0].from = ImGui::GetWindowDrawList()->VtxBuffer.Size;
}

bool MenuKit::back(const char* text) {
    const float wide = art.measure(HudArt::Medium, 12, text).x;
    bool over = false;
    const bool clicked = zone("back", {24, 44}, {wide + 60, 44}, &over);
    ImDrawList* l = ImGui::GetWindowDrawList();
    const HudColor c = over ? HudColor{} : cream();
    const float line = 4 * art.unit(), goes = 5 * warm();
    l->AddLine(pixels({40 - goes, 66}), pixels({57, 66}), c.packed(), line);
    const ImVec2 head[3]{pixels({48 - goes, 57}), pixels({39.5f - goes, 66}), pixels({48 - goes, 75})};
    l->AddPolyline(head, 3, c.packed(), 0, line);
    art.rect({65, 60}, {1, 12}, cream(.4f));
    middle(HudArt::Medium, 12, {73 + wide / 2, 66}, text, over ? HudColor{} : cream(.7f));
    return clicked;
}

bool MenuKit::button(const char* text, ImVec2 at, ImVec2 size, Look look, bool on, Cue press) {
    ImGui::BeginDisabled(!on);
    const bool clicked = zone(text, at, size, nullptr, Cue::MenuHover, press);
    ImGui::EndDisabled();
    const float dim = on ? dim_ : dim_ * .4f, in = 3 * held(), w = on ? warm() : 0;
    // it sinks under the mouse
    at = {at.x + in, at.y + in};
    size = {size.x - 2 * in, size.y - 2 * in};
    if (look == Look::Plain) {
        art.rect(at, size, cream((.13f + .11f * w + .12f * held()) * dim));
        border(at, size, cream((.25f + .5f * w) * dim));
        if (w > .01f) art.rect({at.x, at.y + size.y - 2}, {size.x * w, 2}, cream(w * dim));
    } else {
        // a thin frame apart from the button itself, which it reaches when the mouse comes
        const float apart = 5 - 3 * w;
        const HudColor c = look == Look::Main ? cream() : green();
        border(at, size, c.faded(.85f * dim));
        art.rect({at.x + apart, at.y + apart}, {size.x - 2 * apart, size.y - 2 * apart},
            HudColor{c.r + (1 - c.r) * w * .8f, c.g + (1 - c.g) * w * .8f, c.b + (1 - c.b) * w * .8f, dim * (1 - .15f * held())});
    }
    float points = std::clamp(size.y * .27f, 10.5f, 14.f);
    const std::string label = std::strstr(text, "##") ? std::string(text, std::strstr(text, "##")) : text;
    if (const float wide = art.measure(HudArt::Medium, points, label).x; wide > size.x - 20) points *= (size.x - 20) / wide;
    middle(HudArt::Medium, points, {at.x + size.x / 2, at.y + size.y / 2}, label, (look == Look::Plain ? cream() : dark()).faded(dim));
    return clicked;
}

bool MenuKit::bottom(const char* text, int place, Look look, bool on, Cue press) {
    return button(text, {center() - 110 + float(place) * 235, 988}, {220, 52}, look, on, press);
}

bool MenuKit::side(const char* text, Look look, bool on) {
    const float y = side_;
    side_ += 62;
    return button(text, {kSideX, y}, {kSideWide, 54}, look, on);
}

void MenuKit::sideTitle(const char* over, const std::string& big) {
    constexpr float kTall = 92;
    const HudColor top = cream(.15f), low = cream(.06f);
    skewed(kSideX, kSideX + kSideWide, side_, side_ + kTall, 0, {top, top, low, low});
    border({kSideX, side_}, {kSideWide, kTall}, cream(.25f));
    art.rect({kSideX, side_}, {5, kTall}, green());
    art.text(HudArt::Medium, 10, {kSideX + 26, side_ + 16}, over, cream(.6f));
    art.text(HudArt::Title, 25, {kSideX + 26, side_ + 38}, shortened(HudArt::Title, 25, big, kSideWide - 46), cream());
    side_ += kTall + 12;
}

void MenuKit::sideText(const std::string& text) { side_ += paragraph(HudArt::Regular, 11, {kSideX, side_ + 4}, kSideWide, text, cream(.65f)) + 18; }

void MenuKit::sideSearch(char* text, size_t size) {
    typing(text, size, tr("Search"), {kSideX, side_}, {kSideWide, 50}, 12, true);
    side_ += 62;
}

// Writes over the field of the menu with the text box of ImGui, without its colors.
bool MenuKit::typing(char* text, size_t size, const char* empty, ImVec2 at, ImVec2 room, float points, bool takesKeys) {
    const bool looks = takesKeys;
    field(at, room, false);
    if (looks) {
        ImDrawList* l = ImGui::GetWindowDrawList();
        l->AddCircle(pixels({at.x + 23, at.y + room.y / 2 - 2}), 7 * art.unit(), cream().packed(), 0, 2 * art.unit());
        l->AddLine(pixels({at.x + 28, at.y + room.y / 2 + 3}), pixels({at.x + 33, at.y + room.y / 2 + 9}), cream().packed(), 2.4f * art.unit());
    }
    const float letters = art.letterHeight(HudArt::Regular, points) * art.unit(), in = looks ? 45.f : 10.f;
    static bool toEnd = false;
    const ImGuiIO& io = ImGui::GetIO();
    if (takesKeys && !io.WantTextInput && !ImGui::IsAnyItemActive() && !io.KeyCtrl && !ImGui::IsPopupOpen(nullptr, ImGuiPopupFlags_AnyPopup)) {
        bool came = false;
        size_t n = std::strlen(text);
        for (const ImWchar c : io.InputQueueCharacters) {
            if (c < 32 || c == 127) continue;
            char bytes[5];
            const size_t count = size_t(ImTextCharToUtf8(bytes, c));
            if (n + count >= size) break;
            std::memcpy(text + n, bytes, count + 1);
            n += count;
            came = true;
        }
        if (came) {
            ImGui::SetKeyboardFocusHere();
            toEnd = true;
        }
    }
    ImGui::PushFont(art.font(HudArt::Regular), letters / ImGui::GetStyle().FontScaleDpi);
    for (const ImGuiCol k : {ImGuiCol_FrameBg, ImGuiCol_Border, ImGuiCol_FrameBgHovered, ImGuiCol_FrameBgActive}) ImGui::PushStyleColor(k, 0);
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2{0, std::max(0.f, (room.y * art.unit() - ImGui::GetFontSize()) / 2)});
    ImGui::PushStyleVar(ImGuiStyleVar_FrameBorderSize, 0);
    ImGui::SetCursorScreenPos(pixels({at.x + in, at.y}));
    ImGui::SetNextItemWidth((room.x - in - 8) * art.unit());
    ImGui::PushID(empty);
    const bool changed = ImGui::InputTextWithHint("##text", empty, text, size, ImGuiInputTextFlags_CallbackAlways, [](ImGuiInputTextCallbackData* d) {
        bool& f = *static_cast<bool*>(d->UserData);
        if (std::exchange(f, false)) d->CursorPos = d->SelectionStart = d->SelectionEnd = d->BufTextLen;
        return 0;
    }, &toEnd);
    ImGui::PopID();
    settled_ = ImGui::IsItemDeactivatedAfterEdit();
    if (ImGui::IsItemActive()) border(at, room, cream(.7f));
    ImGui::PopStyleVar(2);
    ImGui::PopStyleColor(4);
    ImGui::PopFont();
    return changed;
}

void MenuKit::beginArea(const char* id, ImVec2 at, ImVec2 size) {
    areaAt_ = at;
    areaSize_ = size;
    listTop_ = at.y;
    listTall_ = size.y;
    areaId_ = ImGui::GetID(id);
    if (dragged_ == areaId_ && wanted_ >= 0) ImGui::SetNextWindowScroll({0, wanted_ * art.unit()});
    ImGui::SetCursorScreenPos(pixels(at));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2{0, 0});
    ImGui::PushStyleColor(ImGuiCol_ChildBg, 0);
    ImGui::BeginChild(id, pixels(size), 0, ImGuiWindowFlags_NoScrollbar);
    ImGui::PopStyleColor();
    ImGui::PopStyleVar();
    scrolled_ = ImGui::GetScrollY() / art.unit();
    art.onto(ImGui::GetWindowDrawList());
    if (!parts_.empty()) parts_.push_back({ImGui::GetWindowDrawList(), ImGui::GetWindowDrawList()->VtxBuffer.Size});
}

void MenuKit::endArea(float height) {
    ImGui::SetCursorPos({0, 0});
    ImGui::Dummy({1, height * art.unit()});
    ImGui::EndChild();
    art.onto(ImGui::GetWindowDrawList());
    const float most = height - areaSize_.y;
    if (most <= 1) return;
    // the bar on the right, which can be dragged
    const float x = areaAt_.x + areaSize_.x + 6, thumb = std::max(areaSize_.y * areaSize_.y / height, 30.f), room = areaSize_.y - thumb;
    ImGui::PushID(int(areaId_));
    bool over = false;
    zone("bar", {x - 5, areaAt_.y}, {barWide_ + 10, areaSize_.y}, &over, Cue::Silent, Cue::Silent);
    const bool holds = ImGui::IsItemActive();
    ImGui::PopID();
    if (holds) {
        dragged_ = areaId_;
        wanted_ = std::clamp((ImGui::GetIO().MousePos.y / art.unit() - areaAt_.y - thumb / 2) / room, 0.f, 1.f) * most;
    } else if (dragged_ == areaId_) dragged_ = 0, wanted_ = -1;
    art.rect({x, areaAt_.y}, {barWide_, areaSize_.y}, cream(.11f));
    art.rect({x, areaAt_.y + room * std::clamp(scrolled_ / most, 0.f, 1.f)}, {barWide_, thumb}, cream(over || holds ? .85f : .56f));
}

void MenuKit::beginList(const char* id, float top, float bottom) {
    left_ = listLeft();
    wide_ = listWide();
    beginArea(id, {left_, top}, {wide_, bottom - top});
    y_ = 0;
}

void MenuKit::beginPanel(const char* id, ImVec2 at, ImVec2 size) {
    slim_ = true;
    left_ = at.x;
    wide_ = size.x;
    beginArea(id, at, size);
    y_ = 0;
}

void MenuKit::endList() {
    enabled(true);
    inside_ = slim_ = false;
    endArea(y_);
}

void MenuKit::enabled(bool on) {
    if (on == (dim_ == 1)) return;
    if (on) ImGui::EndDisabled();
    else ImGui::BeginDisabled();
    dim_ = on ? 1 : .35f;
}

void MenuKit::section(const char* name) {
    if (y_ > 0) y_ += slim_ ? 8 : 16;
    art.text(HudArt::Title, slim_ ? 18.f : 25.f, {left_, areaTop() + y_ + (slim_ ? 2.f : 6.f)}, name, cream());
    y_ += slim_ ? 36 : 54;
}

void MenuKit::note(const std::string& text) {
    y_ += paragraph(HudArt::Regular, slim_ ? 10.5f : kRowText, {left_ + 2, areaTop() + y_ + (slim_ ? 4.f : 9.f)}, wide_ - 4, text, cream(.6f)) + (slim_ ? 8.f : 20.f);
}

void MenuKit::info(ImVec2 at, const char* hint) {
    ImDrawList* l = ImGui::GetWindowDrawList();
    l->AddCircleFilled(pixels(at), 9 * art.unit(), shade(cream(.35f)).packed());
    middle(HudArt::Bold, 10, at, "i", shade(cream()));
    ImGui::PushID(hint);
    bool over = false;
    zone("info", {at.x - 11, at.y - 11}, {22, 22}, &over, Cue::Silent, Cue::Silent);
    ImGui::PopID();
    if (over) bubble(hint);
}

void MenuKit::tip(const char* text) {
    if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayShort)) bubble(text);
}

void MenuKit::bubble(const std::string& text) {
    constexpr float kMost = 420, kPoints = 11;
    const float u = art.unit(), size = art.letterHeight(HudArt::Regular, kPoints) * u;
    const ImVec2 t = art.font(HudArt::Regular)->CalcTextSizeA(size, 1e5f, kMost * u, text.c_str()), mouse = ImGui::GetIO().MousePos;
    const ImVec2 room{t.x / u + 26, t.y / u + 20};
    const ImVec2 at{std::clamp(mouse.x / u + 14, 6.f, std::max(6.f, width() - room.x - 6)), mouse.y / u + 22 + room.y > 1074 ? mouse.y / u - room.y - 10 : mouse.y / u + 22};
    ImDrawList* const before = art.list();
    art.onto(ImGui::GetForegroundDrawList());
    art.rect(at, room, hex(0x17212B, .98f));
    border(at, room, cream(.35f));
    paragraph(HudArt::Regular, kPoints, {at.x + 13, at.y + 10}, kMost, text, cream());
    art.onto(before);
}

// Behind a row: it lights up while the mouse is over it.
void MenuKit::plate(ImVec2 at, ImVec2 size, const char* name) {
    const bool over = dim_ == 1 && ImGui::IsWindowHovered(ImGuiHoveredFlags_AllowWhenBlockedByActiveItem) && ImGui::IsMouseHoveringRect(pixels(at), pixels({at.x + size.x, at.y + size.y}));
    const float w = glide(name, over ? 1.f : 0.f, over ? 26.f : 12.f);
    const HudColor top = cream((.10f + .05f * w) * dim_), low = cream(.055f * dim_);
    skewed(at.x, at.x + size.x, at.y, at.y + size.y, 0, {top, top, low, low});
    border(at, size, cream((.13f + .17f * w) * dim_));
    if (w > .01f) art.rect({at.x, at.y + size.y / 2 * (1 - w)}, {3, size.y * w}, green(w));
}

MenuKit::Row MenuKit::row(const char* name, const char* hint, float tall) {
    if (tall <= 0) tall = slim_ ? 44.f : 56.f;
    const float y = areaTop() + y_, half = y + tall / 2;
    y_ += tall + 4;
    float x = left_;
    if (inside_) {
        art.rect({x + 16, y - 4}, {1, tall / 2 + 4}, cream(.3f));
        art.rect({x + 16, half}, {18, 2}, cream(.6f));
        x += 34;
    }
    plate({x, y}, {left_ + wide_ - x, tall}, name);
    const std::string label(name, std::strstr(name, "##") ? std::strstr(name, "##") : name + std::strlen(name));
    float points = slim_ ? 10.5f : kRowText;
    const float in = slim_ ? 12 : kLabel, room = edge() - 376 - x - in - (hint ? 30 : 0);  // next to a pair of buttons
    ImVec2 size = art.measure(HudArt::Regular, points, label);
    if (!slim_ && size.x > room) {
        points *= room / size.x;
        size = art.measure(HudArt::Regular, points, label);
    }
    art.text(HudArt::Regular, points, {x + in, half - size.y / 2}, label, shade(cream()));
    if (hint) info({x + in + size.x + 13, half}, hint);
    settled_ = false;
    return {y, tall};
}

void MenuKit::field(ImVec2 at, ImVec2 size, bool over, bool lit) {
    art.rect(at, size, shade(cream(lit ? .28f : over ? .22f : .14f)));
    border(at, size, shade(cream(lit ? .53f : over ? .45f : .2f)));
}

bool MenuKit::choose(const char* first, const char* second, bool& isSecond, const Row& r) {
    bool changed = false;
    const float where = glide("choice", isSecond ? 1.f : 0.f, 24);  // the lit one slides from one to the other
    const ImVec2 size{slim_ ? 108.f : 180.f, high()};
    for (int k = 0; k < 2; k++) {
        const ImVec2 at{edge() - 2 * size.x - 4 + float(k) * (size.x + 4), r.y + (r.tall - size.y) / 2};
        bool over = false;
        if (zone(k ? "second" : "first", at, size, &over) && isSecond != (k == 1)) {
            isSecond = k == 1;
            changed = true;
        }
        const bool lit = isSecond == (k == 1);
        const float light = k ? where : 1 - where;
        art.rect(at, size, shade(cream(warm(.13f, .2f) + .15f * light * (1 - .4f * warm()) + .08f * held())));
        border(at, size, shade(cream(std::max(warm(.3f, .5f), .53f * light))));
        const char* name = k ? second : first;
        const float wide = art.measure(HudArt::Regular, kRowText, name).x;
        middle(HudArt::Regular, wide > size.x - 14 ? kRowText * (size.x - 14) / wide : kRowText, {at.x + size.x / 2, at.y + size.y / 2}, name, shade(cream(lit ? 1.f : .8f)));
    }
    settled_ = changed;
    return changed;
}

bool MenuKit::onOff(const char* name, bool& on, const char* hint) {
    const Row r = row(name, hint);
    ImGui::PushID(name);
    bool off = !on;
    const bool changed = choose(tr("On"), tr("Off"), off, r);
    on = !off;
    ImGui::PopID();
    return changed;
}

bool MenuKit::onOff(const char* name, float& on, const char* hint) {
    bool is = on > 0;
    if (!onOff(name, is, hint)) return false;
    on = is ? 1.f : 0.f;
    return true;
}

bool MenuKit::pair(const char* name, float& v, const char* zero, const char* one, const char* hint) {
    const Row r = row(name, hint);
    ImGui::PushID(name);
    bool second = v > 0;
    const bool changed = choose(zero, one, second, r);
    v = second ? 1.f : 0.f;
    ImGui::PopID();
    return changed;
}

bool MenuKit::track(ImVec2 at, float wide, float& part) {
    bool over = false;
    zone("track", {at.x - 9, at.y - 14}, {wide + 18, 28}, &over, Cue::SubtabHover, Cue::Silent);
    const bool holds = ImGui::IsItemActive();
    bool changed = false;
    if (holds) {
        const float next = std::clamp((ImGui::GetIO().MousePos.x / art.unit() - at.x) / wide, 0.f, 1.f);
        changed = next != part;
        part = next;
        moved_ |= changed;
    }
    if (ImGui::IsItemDeactivated()) {
        settled_ = std::exchange(moved_, false);
        if (settled_ && say) say(Cue::MenuClick);
    }
    ImDrawList* l = ImGui::GetWindowDrawList();
    const float u = art.unit();
    l->AddRectFilled(pixels({at.x - 3, at.y - 3}), pixels({at.x + wide + 3, at.y + 3}), hex(0x6B6F73, .75f * dim_).packed(), 3 * u);
    art.rect({at.x, at.y - 1}, {wide, 2}, shade(HudColor{}));
    const float x = at.x + wide * std::clamp(part, 0.f, 1.f), r = 9.5f + 1.5f * warm() + 1.5f * held();
    const ImVec2 p[4]{pixels({x, at.y - r}), pixels({x + r, at.y}), pixels({x, at.y + r}), pixels({x - r, at.y})};
    l->AddQuadFilled(p[0], p[1], p[2], p[3], hex(holds ? 0xFFFFFF : 0x101923, 1).packed());
    l->AddQuad(p[0], p[1], p[2], p[3], shade(HudColor{}).packed(), 1.6f * u);
    return changed;
}

// The box with the value: a click lets one write it.
bool MenuKit::number(ImVec2 at, ImVec2 size, float& v, float least, float most, int decimals, const char* zero, const char* unit) {
    const ImGuiID id = ImGui::GetID("number");
    bool over = false, changed = false;
    if (typed_ != id) {
        if (zone("box", at, size, &over, Cue::SubtabHover)) {
            typed_ = id;
            opens_ = true;
            std::snprintf(written_, sizeof written_, "%s", written(v, decimals).c_str());
        }
        art.rect(at, size, shade(cream(warm(.09f, .17f))));
        middle(HudArt::Medium, kRowText, {at.x + size.x / 2, at.y + size.y / 2}, zero && v == 0 ? std::string(zero) : written(v, decimals) + unit, shade(cream()));
        return false;
    }
    art.rect(at, size, cream(.16f));
    border(at, size, cream(.7f));
    ImGui::PushFont(art.font(HudArt::Medium), art.letterHeight(HudArt::Medium, kRowText) * art.unit() / ImGui::GetStyle().FontScaleDpi);
    for (const ImGuiCol k : {ImGuiCol_FrameBg, ImGuiCol_Border, ImGuiCol_FrameBgHovered, ImGuiCol_FrameBgActive}) ImGui::PushStyleColor(k, 0);
    const float wide = ImGui::CalcTextSize(written_).x;
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2{std::max(6.f, (size.x * art.unit() - wide) / 2), std::max(0.f, (size.y * art.unit() - ImGui::GetFontSize()) / 2)});
    ImGui::SetCursorScreenPos(pixels(at));
    ImGui::SetNextItemWidth(size.x * art.unit());
    const bool first = std::exchange(opens_, false);
    if (first) ImGui::SetKeyboardFocusHere();
    ImGui::InputText("##value", written_, sizeof written_, ImGuiInputTextFlags_AutoSelectAll | ImGuiInputTextFlags_CharsDecimal);
    if (ImGui::IsItemDeactivated() || (!first && !ImGui::IsItemActive() && !ImGui::IsItemFocused())) {
        typed_ = 0;
        std::string t = written_;
        std::replace(t.begin(), t.end(), ',', '.');
        char* rest = nullptr;
        const float n = std::strtof(t.c_str(), &rest);
        if (rest != t.c_str() && std::isfinite(n) && std::clamp(n, least, most) != v) {
            v = std::clamp(n, least, most);
            changed = settled_ = true;
        }
    }
    ImGui::PopStyleVar();
    ImGui::PopStyleColor(4);
    ImGui::PopFont();
    return changed;
}

bool MenuKit::measure(const char* id, ImVec2 at, float wide, float box, float& v, float least, float most, int decimals, const char* zero, const char* unit) {
    ImGui::PushID(id);
    float part = (v - least) / (most - least);
    const float step = std::pow(10.f, float(decimals)), tall = high();
    bool changed = track(at, wide, part);
    if (changed) {
        const float next = std::round((least + part * (most - least)) * step) / step;
        changed = next != v;
        v = next;
    }
    changed |= number({at.x + wide + (slim_ ? 14.f : 30.f), at.y - tall / 2}, {box, tall}, v, least, most, decimals, zero, unit);
    ImGui::PopID();
    return changed;
}

bool MenuKit::slider(const char* name, float& v, float least, float most, int decimals, const char* hint, const char* zero, const char* unit) {
    const Row r = row(name, hint);
    const float half = r.y + r.tall / 2;
    return slim_ ? measure(name, {edge() - 216, half}, 114, 88, v, least, most, decimals, zero, unit)
        : measure(name, {edge() - 580, half}, 350, 200, v, least, most, decimals, zero, unit);
}

bool MenuKit::stepper(const char* name, float& v, float least, float most, float step, int decimals, const char* hint, const char* unit) {
    const Row r = row(name, hint);
    const float tall = high(), box = slim_ ? 144.f : 200.f, y = r.y + (r.tall - tall) / 2, x = edge() - box - 2 * (tall + 4);
    ImGui::PushID(name);
    const float before = v;
    ImGui::PushItemFlag(ImGuiItemFlags_ButtonRepeat, true);
    if (button("-", {x, y}, {tall, tall})) v = std::max(least, v - step);
    if (button("+", {edge() - tall, y}, {tall, tall})) v = std::min(most, v + step);
    ImGui::PopItemFlag();
    number({x + tall + 4, y}, {box, tall}, v, least, most, decimals, nullptr, unit);
    ImGui::PopID();
    return v != before;
}

int MenuKit::buttons(const std::vector<const char*>& names, const std::vector<const char*>& hints, unsigned off) {
    constexpr float kGap = 6;
    const float y = areaTop() + y_, tall = slim_ ? 36.f : 46.f, wide = (wide_ - kGap * float(names.size() - 1)) / float(names.size());
    y_ += tall + 6;
    int pressed = -1;
    for (size_t k = 0; k < names.size(); k++) {
        if (button(names[k], {left_ + float(k) * (wide + kGap), y}, {wide, tall}, Look::Plain, !(off >> k & 1))) pressed = int(k);
        if (k < hints.size() && hints[k]) tip(hints[k]);
    }
    return pressed;
}

bool MenuKit::lit(const char* text, ImVec2 at, ImVec2 size, bool on) {
    const bool clicked = zone(text, at, size, nullptr, Cue::SubtabHover);
    const float w = warm();
    art.rect(at, size, cream(on ? .26f + .06f * w : .07f + .09f * w));
    border(at, size, cream(on ? .55f : .2f + .25f * w));
    if (on) art.rect({at.x, at.y + size.y - 2}, {size.x, 2}, green());
    middle(HudArt::Medium, 10.5f, {at.x + size.x / 2, at.y + size.y / 2}, text, cream(on ? 1.f : .7f));
    return clicked;
}

bool MenuKit::slider(const char* name, int& v, int least, int most, const char* hint, const char* zero, const char* unit) {
    float f = float(v);
    if (!slider(name, f, float(least), float(most), 0, hint, zero, unit)) return false;
    v = int(std::lround(f));
    return true;
}

bool MenuKit::dropdown(const char* name, int& current, const std::vector<std::string>& options, const char* hint, const std::vector<unsigned>& colors) {
    const Row r = row(name, hint);
    const ImVec2 size{slim_ ? 220.f : 420.f, high()};
    return choice(name, {edge() - size.x, r.y + (r.tall - size.y) / 2}, size, current, options, colors);
}

bool MenuKit::choice(const char* id, ImVec2 at, ImVec2 size, int& current, const std::vector<std::string>& options, const std::vector<unsigned>& colors) {
    ImGui::PushID(id);
    constexpr float kEach = 40;
    bool over = false, changed = false;
    if (zone("open", at, size, &over, Cue::MenuHover, Cue::ListOpen)) {
        ImGui::OpenPopup("options");
        listSince_ = ImGui::GetTime();
    }
    const auto option = [&](size_t k, ImVec2 p, float tall, const HudColor& c) {
        float x = p.x + 14;
        if (k < colors.size()) {
            art.rect({x, p.y + tall / 2 - 9}, {18, 18}, hex(colors[k], dim_));
            x += 28;
        }
        const ImVec2 t = art.measure(HudArt::Medium, kFieldText, options[k]);
        art.text(HudArt::Medium, kFieldText, {x, p.y + tall / 2 - t.y / 2}, options[k], c);
    };
    art.rect(at, size, shade(cream(warm(.26f, .36f))));
    if (current >= 0 && current < int(options.size())) option(size_t(current), at, size.y, shade(cream()));
    const ImVec2 tip{at.x + size.x - 14, at.y + size.y / 2 + 3};
    ImGui::GetWindowDrawList()->AddTriangleFilled(pixels({tip.x - 5, tip.y - 4}), pixels({tip.x + 5, tip.y - 4}), pixels(tip), shade(cream()).packed());

    const float tall = std::min(kEach * float(options.size()), kEach * 9), below = at.y + size.y + 2;
    const float y = below + tall > 1070 ? at.y - tall - 2 : below;
    ImGui::SetNextWindowPos(pixels({at.x, y}));
    ImGui::SetNextWindowSize(pixels({size.x, tall}));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2{0, 0});
    ImGui::PushStyleColor(ImGuiCol_PopupBg, hex(0x2A333C, .98f).packed());
    if (ImGui::BeginPopup("options", ImGuiWindowFlags_NoMove)) {
        ImDrawList* before = ImGui::GetWindowDrawList();
        art.onto(before);
        const float top = y - ImGui::GetScrollY() / art.unit();
        for (size_t k = 0; k < options.size(); k++) {
            const ImVec2 p{at.x, top + kEach * float(k)};
            ImGui::PushID(int(k));
            bool on = false;
            if (zone("option", p, {size.x, kEach}, &on, Cue::SubtabHover)) {
                changed = int(k) != current;
                current = int(k);
                ImGui::CloseCurrentPopup();
            }
            ImGui::PopID();
            art.rect(p, {size.x, kEach}, cream(warm(int(k) == current ? .1f : 0.f, .22f)));
            option(k, p, kEach, cream());
        }
        if (ImGui::IsWindowAppearing()) ImGui::SetScrollY(kEach * std::max(0.f, float(current) - 4) * art.unit());
        if (ImGui::IsKeyPressed(ImGuiKey_Escape)) ImGui::CloseCurrentPopup();
        // it unrolls from the box
        const float t = std::clamp(float(ImGui::GetTime() - listSince_) / .1f, 0.f, 1.f), from = (y < at.y ? at.y : at.y + size.y) * art.unit();
        if (t < 1) arrive({before, 0}, t, [&](ImVec2 v) { return ImVec2{v.x, from + (v.y - from) * (.6f + .4f * t)}; });
        ImGui::EndPopup();
        art.onto(ImGui::GetWindowDrawList());
    }
    ImGui::PopStyleColor();
    ImGui::PopStyleVar();
    ImGui::PopID();
    settled_ = changed;
    return changed;
}

bool MenuKit::text(const char* name, char* text, size_t size, const char* empty, const char* hint) {
    const Row r = row(name, hint);
    ImGui::PushID(name);
    const bool changed = typing(text, size, empty, {edge() - (slim_ ? wide_ - 80 : 580.f), r.y + (r.tall - high()) / 2}, {slim_ ? wide_ - 80 : 580.f, high()}, kFieldText);
    ImGui::PopID();
    return changed;
}

bool MenuKit::color(const char* name, unsigned& rgba) {
    const Row r = row(name, nullptr);
    ImGui::PushID(name);
    const ImVec2 at{left_ + wide_ - kRight - 200, r.y + r.tall / 2 - 20};
    bool over = false, changed = false;
    if (zone("sample", {at.x - 46, at.y}, {36, 40}, &over)) ImGui::OpenPopup("picker"), hue_ = -1;
    art.rect({at.x - 46, at.y}, {36, 40}, hex(rgba >> 8, dim_));
    border({at.x - 46, at.y}, {36, 40}, shade(cream(over ? .9f : .5f)));
    char code[16];
    std::snprintf(code, sizeof code, "#%06X", rgba >> 8);
    if (typing(code, sizeof code, "", at, {200, 40}, kFieldText)) {
        unsigned rgb = 0;
        const char* digits = code + (code[0] == '#');
        if (std::strlen(digits) == 6 && std::strspn(digits, "0123456789abcdefABCDEF") == 6 && sscanf_s(digits, "%x", &rgb) == 1) {
            rgba = rgb << 8 | 255;
            changed = true;
        }
    }
    changed |= picker({at.x - 46, at.y + 46}, rgba);
    ImGui::PopID();
    return changed;
}

// The square goes from gray to the color and from it to black; the bar next to it has the hues.
bool MenuKit::picker(ImVec2 at, unsigned& rgba) {
    constexpr float kIn = 14, kSquare = 220, kBar = 24;
    const ImVec2 size{3 * kIn + kSquare + kBar, 2 * kIn + kSquare};
    if (at.y + size.y > 1070) at.y -= size.y + 52;
    ImGui::SetNextWindowPos(pixels(at));
    ImGui::SetNextWindowSize(pixels(size));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2{0, 0});
    ImGui::PushStyleColor(ImGuiCol_PopupBg, hex(0x2A333C, .98f).packed());
    const bool open = ImGui::BeginPopup("picker", ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoScrollbar);
    ImGui::PopStyleColor();
    ImGui::PopStyleVar();
    if (!open) return false;
    ImDrawList* l = ImGui::GetWindowDrawList();
    art.onto(l);
    float h = 0, s = 0, v = 0;
    ImGui::ColorConvertRGBtoHSV(float(rgba >> 24) / 255, float(rgba >> 16 & 255) / 255, float(rgba >> 8 & 255) / 255, h, s, v);
    if (hue_ < 0 || (s > 0 && v > 0 && std::abs(h - hue_) > .01f && std::abs(h - hue_) < .99f)) hue_ = h;
    const ImVec2 p{at.x + kIn, at.y + kIn}, q{p.x + kSquare + kIn, p.y}, mouse{ImGui::GetIO().MousePos.x / art.unit(), ImGui::GetIO().MousePos.y / art.unit()};
    const auto part = [](float x, float from) { return std::clamp((x - from) / kSquare, 0.f, 1.f); };
    bool changed = false;
    zone("square", p, {kSquare, kSquare}, nullptr, Cue::Silent, Cue::Silent);
    if (ImGui::IsItemActive()) s = part(mouse.x, p.x), v = 1 - part(mouse.y, p.y), changed = true;
    zone("hue", q, {kBar, kSquare}, nullptr, Cue::Silent, Cue::Silent);
    if (ImGui::IsItemActive()) hue_ = std::min(part(mouse.y, q.y), .999f), changed = true;
    const ImU32 white = IM_COL32_WHITE, black = IM_COL32_BLACK, none = IM_COL32_BLACK_TRANS, full = ImColor::HSV(hue_, 1, 1);
    const ImVec2 end{p.x + kSquare, p.y + kSquare};
    l->AddRectFilledMultiColor(pixels(p), pixels(end), white, full, full, white);
    l->AddRectFilledMultiColor(pixels(p), pixels(end), none, none, black, black);
    for (int k = 0; k < 6; k++) {
        const ImU32 a = ImColor::HSV(float(k) / 6, 1, 1), b = ImColor::HSV(float((k + 1) % 6) / 6, 1, 1);
        l->AddRectFilledMultiColor(pixels({q.x, q.y + kSquare * float(k) / 6}), pixels({q.x + kBar, q.y + kSquare * float(k + 1) / 6}), a, a, b, b);
    }
    const ImVec2 spot = pixels({p.x + s * kSquare, p.y + (1 - v) * kSquare});
    l->AddCircle(spot, 7 * art.unit(), black, 0, 3.5f * art.unit());
    l->AddCircle(spot, 7 * art.unit(), white, 0, 1.6f * art.unit());
    border({q.x - 3, q.y + hue_ * kSquare - 3}, {kBar + 6, 6}, cream());
    if (changed) {
        float r = 0, g = 0, b = 0;
        ImGui::ColorConvertHSVtoRGB(hue_, s, v, r, g, b);
        rgba = unsigned(r * 255 + .5f) << 24 | unsigned(g * 255 + .5f) << 16 | unsigned(b * 255 + .5f) << 8 | 255;
    }
    if (ImGui::IsKeyPressed(ImGuiKey_Escape)) ImGui::CloseCurrentPopup();
    ImGui::EndPopup();
    art.onto(ImGui::GetWindowDrawList());
    return changed;
}

int MenuKit::keys(const char* name, const std::string& first, const std::string& second, int listening) {
    const Row r = row(name, nullptr, 58);
    ImGui::PushID(name);
    int clicked = -1;
    for (int k = 0; k < 2; k++) {
        const ImVec2 at{left_ + wide_ - kRight - 510 + float(k) * 260, r.y + 9}, size{250, 40};
        bool over = false;
        if (zone(k ? "second" : "first", at, size, &over)) clicked = k;
        if (over && ImGui::IsMouseClicked(ImGuiMouseButton_Right)) clicked = k + 2;
        const bool hears = listening == k;
        field(at, size, over, hears);
        middle(HudArt::Medium, kRowText, {at.x + size.x / 2, at.y + size.y / 2}, hears ? tr("Press a key") : k ? second : first, hears ? green() : shade(cream()));
    }
    ImGui::PopID();
    return clicked;
}

int MenuKit::actions(const std::string& name, const std::string& detail, const std::vector<const char*>& buttons, unsigned off) {
    constexpr float kButton = 116, kGap = 6;
    const float y = areaTop() + y_, tall = 56;
    y_ += tall + 4;
    if (!shows(y, tall)) return -1;
    plate({left_, y}, {wide_, tall}, (name + detail).c_str());
    const float from = left_ + wide_ - kRight - float(buttons.size()) * (kButton + kGap) + kGap, room = from - left_ - kLabel - 12;
    const float used = detail.empty() ? 0 : art.measure(HudArt::Regular, kRowText, detail).x + 14;
    const std::string shown = shortened(HudArt::Regular, kRowText, name, room - used);
    const ImVec2 t = art.measure(HudArt::Regular, kRowText, shown);
    art.text(HudArt::Regular, kRowText, {left_ + kLabel, y + tall / 2 - t.y / 2}, shown, cream());
    if (used) art.text(HudArt::Regular, kRowText, {from - used, y + tall / 2 - t.y / 2}, detail, cream(.5f));
    int pressed = -1;
    for (size_t k = 0; k < buttons.size(); k++)
        if (button(buttons[k], {from + float(k) * (kButton + kGap), y + 8}, {kButton, 40}, Look::Plain, !(off >> k & 1))) pressed = int(k);
    return pressed;
}

bool MenuKit::confirm(const char* id, const char* title, const std::string& text, const char* yes, const char* check, bool* checked) {
    if (asked_ == id) {
        asked_.clear();
        ImGui::OpenPopup(id);
        listSince_ = ImGui::GetTime();
        if (say) say(Cue::PanelOpen);
    }
    const ImVec2 screen = ImGui::GetIO().DisplaySize;
    ImGui::SetNextWindowPos({0, 0});
    ImGui::SetNextWindowSize(screen);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2{0, 0});
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0);
    const bool open = ImGui::BeginPopupModal(id, nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoBackground);
    ImGui::PopStyleVar(2);
    if (!open) return false;
    art.onto(ImGui::GetWindowDrawList());
    const float wide = 640, x = center() - wide / 2, y = 380, tall = check ? 300.f : 260.f;
    art.rect({0, 0}, {width(), 1080}, {0, 0, 0, .55f});
    art.rect({x, y}, {wide, tall}, hex(0x17212B, .97f));
    border({x, y}, {wide, tall}, cream(.3f));
    art.rect({x, y}, {wide, 3}, cream());
    middle(HudArt::Medium, 16, {center(), y + 42}, title, cream());
    paragraph(HudArt::Regular, 11, {x + 40, y + 78}, wide - 80, text, cream(.8f));
    if (check) {
        const ImVec2 at{x + 40, y + tall - 130};
        if (zone("check", at, {wide - 80, 28})) *checked = !*checked;
        border({at.x, at.y + 4}, {20, 20}, cream(.7f));
        if (*checked) art.rect({at.x + 4, at.y + 8}, {12, 12}, green());
        art.text(HudArt::Regular, 11, {at.x + 32, at.y + 4}, check, cream());
    }
    const bool said = button(yes, {center() - 230, y + tall - 76}, {220, 52}, Look::Main);
    if (button(tr("CANCEL"), {center() + 10, y + tall - 76}, {220, 52}, Look::Plain, true, Cue::PanelClose) || said || ImGui::IsKeyPressed(ImGuiKey_Escape)) ImGui::CloseCurrentPopup();
    if (const float t = std::clamp(float(ImGui::GetTime() - listSince_) / .15f, 0.f, 1.f); t < 1)
        arrive({ImGui::GetWindowDrawList(), 0}, t, [&](ImVec2 v) { return v; });
    ImGui::EndPopup();
    art.onto(ImGui::GetWindowDrawList());
    return said;
}
