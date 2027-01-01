// The room of the Collection and the skin being looked at in it. One that was already read is shown as its model, which can be turned
// with the mouse and goes back to its pose as if a magnet held it; until then, there is its picture.
#include "app/menu/showcase.h"
#include <algorithm>
#include <cmath>
#include <utility>

namespace {
    constexpr float kFov = 28, kSway = .34f, kLift = .1f;  // how far it turns by itself, in radians
    constexpr float kMostTurn = 3.7f, kMostLift = 1.5f;  // where the pull of the mouse would end, in radians

    // The further it is, the harder it is to pull.
    float reached(float pull, float most) { return most * pull / (most + std::abs(pull)); }
    float pullFor(float at, float most) { return at / (1 - std::min(std::abs(at) / most, .95f)); }

    void spring(float& at, float& speed, float target, float rate, float damping, float dt) {
        speed += (rate * rate * (target - at) - 2 * damping * rate * speed) * dt;
        at += speed * dt;
    }
}

// Follows the hand with some weight; let go, it is pulled back, passes its pose a little and stops there.
void Showcase::swing(float dt) {
    const ImVec2 target = held_ ? ImVec2{reached(pull_.x, kMostTurn), reached(pull_.y, kMostLift)} : ImVec2{0, 0};
    const float rate = held_ ? 20.f : 8.5f, damping = held_ ? 1.f : .5f;
    constexpr float kSlice = 1 / 240.f;
    for (float left = std::min(dt, .1f); left > 0; left -= kSlice) {
        const float step = std::min(left, kSlice);
        spring(turned_.x, speed_.x, target.x, rate, damping, step);
        spring(turned_.y, speed_.y, target.y, rate, damping, step);
    }
    const float goes = held_ ? 1.f : 0.f;
    open_ += (goes - open_) * (1 - std::exp(-(held_ ? 11.f : 6.f) * dt));
    if (std::abs(goes - open_) < .002f) open_ = goes;
}

void Showcase::empty() {
    coverWanted_ = kOverMatch;
    room_.aside = room_.panels = room_.platform = 0;
}

void Showcase::collection(bool isInside) {
    coverWanted_ = 1;
    if (isInside) room_.panels = room_.platform = 1;
}

void Showcase::forget(const std::string& weapon) {
    weapon_.forget(weapon);
    key_.clear();
}

void Showcase::show(const Look& look, const std::function<Files()>& find, ImVec2 at, ImVec2 size, double time, float dt) {
    const auto& [name, color, isKnife] = look;
    const std::string key = name + '|' + color;
    if (key_ != key || time - checked_ > .5) {
        checked_ = time;
        const Files files = find();
        if (key_ != key) {
            key_ = key;
            asked_ = ready_ = false;
            turned_ = speed_ = {0, 0};
            zoom_ = zoomWanted_ = 1;
            since_ = time;
        }
        if (files.areRead && !asked_) {
            if (!opened_) opened_ = weapon_.init(renderer_, error_);
            weapon_.silent = true;
            weapon_.keeps = 3;
            if (opened_) weapon_.ask(renderer_, name, files.weapon.wstring(), files.skin.wstring());
            asked_ = true;
        }
    }
    if (asked_ && !ready_ && opened_ && weapon_.receive(sound_, error_) == 1) {
        ready_ = true;
        since_ = time;
    }

    bool over = false;
    const bool wasHeld = std::exchange(held_, false);
    if (ready_) {
        kit_.zone("showcase", at, size, &over, HudArt::Silent, HudArt::Silent);
        if (over) zoomWanted_ = std::clamp(zoomWanted_ * std::pow(1.15f, ImGui::GetIO().MouseWheel), .6f, 3.5f);
        zoom_ += (zoomWanted_ - zoom_) * (1 - std::exp(-14 * dt));
        if (ImGui::IsItemActivated()) pull_ = {pullFor(turned_.x, kMostTurn), pullFor(turned_.y, kMostLift)};
        held_ = ImGui::IsItemActive();
        if (held_) {
            const ImVec2 moved = ImGui::GetIO().MouseDelta;
            pull_.x -= moved.x / kit_.art.unit() * .0085f;
            pull_.y += moved.y / kit_.art.unit() * .0065f;
        }
        if (over || held_) ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeAll);
    }
    if (held_ != wasHeld) kit_.say(HudArt::SkinTurned);  // when it is taken and when it is let go, as in the game
    swing(dt);
    kit_.fade(1 - open_);
    const float aside = (at.x + size.x / 2 - kit_.center()) * (1 - open_);  // the room and the skin go together
    room_.aside = aside;
    room_.panels = 1 - open_;
    behindWanted_ = color;
    onStage_ = true;
    const float age = float(time - since_), arrives = ready_ ? std::clamp(age / .25f, 0.f, 1.f) : 0, eased = 1 - (1 - arrives) * (1 - arrives) * (1 - arrives);
    if (ready_) {
        const float sway = std::sin(age * .7f) * kSway;  // it never stands still, not even in the hand of the mouse
        const float whole = (isKnife ? .74f : .95f) * (.92f + .08f * eased) * zoom_;
        view_ = {aside / kit_.center(), 1 - (at.y + size.y / 2) / 540, size.x / kit_.width() * whole, size.y / 1080 * whole,
            turned_.x + sway, turned_.y + kLift};
    }
    // The pictures of the game are small: shown at their own size, they stay sharp.
    if (arrives >= 1) return;
    const HudImage* picture = pictures_.of(name, color);
    if (!picture) picture = kit_.art.find("gun:" + name);
    if (!picture || picture->w <= 0) return;
    const float k = std::min({1.f / kit_.art.unit() * 1.1f, size.x / picture->w, size.y / picture->h}), w = picture->w * k, h = picture->h * k;
    kit_.art.image(picture, {at.x + (size.x - w) / 2, at.y + (size.y - h) / 2}, {w, h}, MenuKit::cream(1 - arrives));
}

void Showcase::draw(bool isOpen, bool alone, float exposure, double time, float dt) {
    if (!isOpen) {
        room_.cover = panels_ = platform_ = 0;
        // out of sight for a while, it gives its memory back
        if (!key_.empty() && time - checked_ > 5) {
            weapon_.forget();
            key_.clear();
            asked_ = ready_ = false;
        }
        return;
    }
    // the picture behind leaves before the next one comes
    const HudImage* now = behind_.empty() ? nullptr : pictures_.wallpaper(behind_);
    const HudImage* next = behindWanted_.empty() ? nullptr : pictures_.wallpaper(behindWanted_);
    const auto viewOf = [](const HudImage* i) { return i ? i->view.Get() : nullptr; };
    if (behind_ != behindWanted_ && (viewOf(now) == viewOf(next) || !now || (room_.seen -= dt / .12f) <= 0)) {
        if (viewOf(now) != viewOf(next)) room_.seen = 0;
        behind_ = behindWanted_;
        now = next;
    } else if (behind_ == behindWanted_) room_.seen = std::min(room_.seen + dt / .35f, 1.f);
    room_.picture = viewOf(now);
    if (now && room_.platform > 0) room_.platform = 1 - room_.seen;  // the picture has its own
    room_.time = float(time);
    room_.cover = alone ? 1 : room_.cover + (coverWanted_ - room_.cover) * (1 - std::exp(-18 * dt));
    Renderer::Room room = room_;
    const float goes = 1 - std::exp(-22 * dt);
    room.panels = panels_ += (room_.panels - panels_) * goes;
    room.platform = platform_ += (room_.platform - platform_) * goes;
    renderer_.room(room, exposure);
    const bool onStage = std::exchange(onStage_, false);
    if (!ready_ || !onStage) return;
    Camera cam;
    cam.fovH = kFov;
    const Vec3 sun{-.55f, .3f, .78f};
    weapon_.display(renderer_, cam, Light{}, Vec3{1, 1, 1} * AirLight::kOpenAir, sun, view_, dt);
}
