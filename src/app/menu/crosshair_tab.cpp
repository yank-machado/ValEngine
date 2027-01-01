// The crosshair, with every option of the game: the preview, the profiles and the lines.
#include "app/menu/crosshair_tab.h"
#include "app/crosshair_view.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <vector>

namespace {
    void colorRows(MenuKit& kit, const char* name, int& color, unsigned& rgba, bool& own) {
        static const std::vector<std::string> kNames{"White", "Green", "Yellow Green", "Green Yellow", "Yellow", "Cyan", "Pink", "Red", "Custom"};
        std::vector<unsigned> samples(std::begin(kCrosshairColors), std::end(kCrosshairColors));
        samples.push_back(rgba >> 8);
        int q = own ? 8 : std::clamp(color, 0, 8);
        if (kit.dropdown(name, q, kNames, nullptr, samples)) {
            color = q;
            own = q == 8;
        }
        if (q != 8) return;
        kit.inside(true);
        kit.color("Custom Color", rgba);
        kit.inside(false);
    }

    void whole(MenuKit& kit, const char* name, float& v, int least, int most) { kit.slider(name, v, float(least), float(most), 0); }
    void real(MenuKit& kit, const char* name, float& v, float most) { kit.slider(name, v, 0, most, 3); }

    // Inner or outer lines.
    void lineRows(MenuKit& kit, const std::string& which, CrosshairLines& l, int longest, int farthest) {
        const auto name = [&](const char* what) { return which + what; };
        std::string title = which + " Lines";
        for (char& c : title) c = char(std::toupper(static_cast<unsigned char>(c)));
        kit.section(title.c_str());
        ImGui::PushID(which.c_str());
        kit.onOff(("Show " + which + " Lines").c_str(), l.shows);
        if (l.shows) {
            real(kit, name(" Line Opacity").c_str(), l.opacity, 1);
            whole(kit, name(" Line Length").c_str(), l.length, 0, longest);
            if (kit.onOff("Independent Vertical Length", l.separate)) l.vertical = l.length;
            kit.inside(true);
            if (l.separate) whole(kit, name(" Line Length (Vertical)").c_str(), l.vertical, 0, 20);
            else l.vertical = l.length;
            kit.inside(false);
            whole(kit, name(" Line Thickness").c_str(), l.thickness, 0, 10);
            whole(kit, name(" Line Offset").c_str(), l.offset, 0, farthest);
            kit.onOff("Movement Error", l.movement);
            kit.inside(true);
            if (l.movement) real(kit, "Movement Error Multiplier", l.movementScale, 3);
            kit.inside(false);
            kit.onOff("Firing Error", l.shot);
            kit.inside(true);
            if (l.shot) real(kit, "Firing Error Multiplier", l.firingScale, 3);
            kit.inside(false);
        }
        ImGui::PopID();
    }

    // One of the two screens of the crosshair: normal or aiming. primary: only in the first, the profile it belongs to.
    void layerRows(MenuKit& kit, CrosshairLayer& m, Crosshair* primary) {
        kit.section("CROSSHAIR");
        colorRows(kit, "Crosshair Color", m.color, m.rgba, m.customColor);
        kit.onOff("Outlines", m.outline);
        if (m.outline) {
            kit.inside(true);
            real(kit, "Outline Opacity", m.outlineOpacity, 1);
            kit.slider("Outline Thickness", m.outlineThickness, 1, 6, 0);
            kit.inside(false);
        }
        kit.onOff("Center Dot", m.point);
        if (m.point) {
            kit.inside(true);
            real(kit, "Center Dot Opacity", m.dotOpacity, 1);
            kit.slider("Center Dot Thickness", m.dotThickness, 1, 6, 0);
            kit.inside(false);
        }
        if (primary) {
            kit.onOff("Fade Crosshair With Firing Error", primary->fadeOnShot);
            kit.onOff("Show Spectated Player's Crosshair", primary->spectated);
        }
        kit.onOff("Override Firing Error Offset With Crosshair Offset", m.noMinError);
        lineRows(kit, "Inner", m.inside, 20, 20);
        lineRows(kit, "Outer", m.outside, 10, 40);
    }

    constexpr float kPreviewTall = 170, kListTop = MenuKit::kUnderSubtabs + kPreviewTall + 14;
}

void CrosshairTab::draw(int subpage) {
    profiles();
    // the buttons above may have changed the profile in use
    Crosshair& c = settings_.crosshairs[size_t(settings_.currentCrosshair)];
    preview(c);
    kit_.subtabs({"GENERAL", "PRIMARY", "AIM DOWN SIGHTS", "SNIPER SCOPE"}, subpage);
    kit_.beginList("crosshair", kListTop);
    switch (subpage) {
        case 0: {
            kit_.section("CROSSHAIR PROFILE");
            std::vector<std::string> names;
            for (const Crosshair& q : settings_.crosshairs) names.push_back(q.name);
            int which = int(settings_.currentCrosshair);
            if (kit_.dropdown("Crosshair Profile", which, names)) settings_.currentCrosshair = float(which);
            Crosshair& now = settings_.crosshairs[size_t(settings_.currentCrosshair)];
            char name[48];
            std::snprintf(name, sizeof name, "%s", now.name.c_str());
            if (kit_.text("Crosshair Profile Name", name, sizeof name)) {
                now.name = name;
                std::erase_if(now.name, [](char q) { return q == '\t' || q == '\n' || q == '\r'; });
            }
            kit_.section("GENERAL");
            bool off = settings_.showCrosshair <= 0;
            if (kit_.onOff("Disable Crosshair", off)) settings_.showCrosshair = off ? 0.f : 1.f;
            kit_.onOff("Use Advanced Options", now.advanced);
            kit_.onOff("Override All Primary Crosshairs With My Primary Crosshair", now.primaryForAll);
            if (bool copies = now.primaryWhenAiming; kit_.onOff("Copy Primary Crosshair for Aim Down Sights", copies)) {
                now.primaryWhenAiming = copies;
                if (!copies && now.sight.color == 0) now.sight = now.primary;
            }
            break;
        }
        case 1:
            layerRows(kit_, c.primary, &c);
            break;
        case 2:
            if (c.primaryWhenAiming) kit_.note("It copies the primary crosshair. Turn off \"Copy Primary Crosshair for Aim Down Sights\", in General, to have another one here.");
            else layerRows(kit_, c.sight, nullptr);
            break;
        default: {
            ScopeCrosshair& l = c.scope;
            kit_.section("CENTER DOT");
            kit_.onOff("Center Dot", l.point);
            if (!l.point) break;
            colorRows(kit_, "Center Dot Color", l.color, l.rgba, l.customColor);
            real(kit_, "Center Dot Opacity", l.opacity, 1);
            real(kit_, "Center Dot Thickness", l.size, 4);
        }
    }
    kit_.endList();
}

void CrosshairTab::preview(const Crosshair& c) {
    constexpr float kGap = 8;
    const float left = kit_.listLeft(), each = (kit_.listWide() - 2 * kGap) / 3, y = MenuKit::kUnderSubtabs;
    const float screen = ImGui::GetIO().DisplaySize.y, unit = kit_.art.unit();
    // over something light, something in between and something dark
    static constexpr HudColor kBehind[3]{{.578f, .434f, .262f}, {.107f, .138f, .181f}, {.013f, .014f, .019f}};
    static constexpr const char* kNames[3]{"PRIMARY", "AIM DOWN SIGHTS", "SNIPER SCOPE"};
    ImDrawList* l = ImGui::GetWindowDrawList();
    for (int k = 0; k < 3; k++) {
        const ImVec2 at{left + float(k) * (each + kGap), y};
        kit_.art.rect(at, {each, kPreviewTall}, kBehind[k]);
        const ImVec2 middle{std::floor((at.x + each / 2) * unit), std::floor((at.y + kPreviewTall / 2) * unit)};
        l->PushClipRect({at.x * unit, at.y * unit}, {(at.x + each) * unit, (at.y + kPreviewTall) * unit}, true);
        const float least = 3.3f * unit;
        if (k < 2) drawCrosshair(l, c.layerFor(k == 1), middle, least, 0, least, 1, false);
        else if (c.scope.point) drawScopeDot(l, c.scope, middle, screen);
        l->PopClipRect();
        kit_.art.text(HudArt::Medium, 10, {at.x + 13, at.y + 11}, kNames[k], {0, 0, 0, .7f});
        kit_.art.text(HudArt::Medium, 10, {at.x + 12, at.y + 10}, kNames[k], MenuKit::cream());
        kit_.border(at, {each, kPreviewTall}, MenuKit::cream(.3f));
    }
}

// The column on the left: what is done with the profile as a whole.
void CrosshairTab::profiles() {
    Crosshair& now = settings_.crosshairs[size_t(settings_.currentCrosshair)];
    const bool fits = settings_.crosshairs.size() < kMaxCrosshairs;
    const auto add = [&](Crosshair fresh) {
        settings_.crosshairs.push_back(std::move(fresh));
        settings_.currentCrosshair = float(settings_.crosshairs.size() - 1);
    };
    std::string title = now.name;
    kit_.sideTitle("CROSSHAIR PROFILE", title);
    if (kit_.side("DUPLICATE", MenuKit::Look::Plain, fits)) {
        Crosshair copy = now;
        copy.name += " (Copy)";
        return add(std::move(copy));
    }
    if (kit_.side("COPY PROFILE CODE")) {
        ImGui::SetClipboardText(writeCode(now).c_str());
        notice_ = "Profile code copied to the clipboard.";
    }
    if (kit_.side("IMPORT PROFILE CODE")) {
        const char* copied = ImGui::GetClipboardText();
        Crosshair fresh;
        fresh.name = "Imported Profile";
        if (!fits) notice_ = "You have reached the maximum number of profiles.";
        else if (!copied || !*copied) notice_ = "Copy a profile code first: it is taken from the clipboard.";
        else if (parseCode(copied, fresh, notice_)) {
            notice_ = "Profile imported.";
            return add(std::move(fresh));
        }
    }
    if (kit_.side("RESET PROFILE")) kit_.ask("reset crosshair");
    if (settings_.crosshairs.size() > 1 && kit_.side("DELETE PROFILE")) kit_.ask("delete crosshair");
    if (!notice_.empty()) kit_.sideText(notice_);
    if (kit_.confirm("reset crosshair", "RESET PROFILE", "\"" + now.name + "\" goes back to the default crosshair.", "RESET")) {
        now = Crosshair{};
        now.name = title;
    }
    if (kit_.confirm("delete crosshair", "DELETE PROFILE", "Delete \"" + now.name + "\"?", "DELETE")) {
        settings_.crosshairs.erase(settings_.crosshairs.begin() + ptrdiff_t(settings_.currentCrosshair));
        settings_.currentCrosshair = std::min(settings_.currentCrosshair, float(settings_.crosshairs.size() - 1));
    }
}
