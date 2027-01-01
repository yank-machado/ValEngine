#include "app/menu/training_page.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <optional>

namespace {
    constexpr float kTopY = 172, kSelect = 44, kBodyY = kTopY + kSelect + 18;
    constexpr size_t kMost = 30;  // sessions in a chart
    constexpr size_t kBefore = 5;  // the ones the last is compared with

    std::string format(const char* how, double v) {
        char t[48];
        std::snprintf(t, sizeof t, how, v);
        return t;
    }

    struct Measure {
        const char* name;
        bool lowIsGood, percent;
        std::optional<float> (*of)(const TrainingSession&);
        std::string text(float v) const { return format(percent ? "%.0f%%" : "%.0f ms", v); }
    };

    constexpr std::array<Measure, 4> kMeasures{{
        {"ACCURACY", false, true, [](const TrainingSession& s) -> std::optional<float> { return s.accuracy(); }},
        {"HEADSHOTS", false, true, [](const TrainingSession& s) -> std::optional<float> { return s.hits ? std::optional(s.headshots()) : std::nullopt; }},
        {"REACTION", true, false, [](const TrainingSession& s) -> std::optional<float> { return s.reactions ? std::optional(s.reaction * 1000) : std::nullopt; }},
        {"TIME TO KILL", true, false, [](const TrainingSession& s) -> std::optional<float> { return s.kills ? std::optional(s.killTime * 1000) : std::nullopt; }},
    }};

    std::string valueOf(const Measure& m, const TrainingSession& s) {
        const auto v = m.of(s);
        return v ? m.text(*v) : "-";
    }

    std::string minutes(double seconds) {
        const int s = int(std::lround(seconds));
        char t[24];
        std::snprintf(t, sizeof t, "%d:%02d", s / 60, s % 60);
        return t;
    }

    std::string day(const TrainingSession& s) { return s.when.substr(0, 16); }  // without the seconds

    // The last one against the average of the ones before it.
    std::string change(const Measure& m, const std::vector<const TrainingSession*>& shown) {
        const auto last = m.of(*shown.back());
        float sum = 0;
        int n = 0;
        for (size_t k = shown.size() - 1; k-- > 0 && n < int(kBefore);)
            if (const auto v = m.of(*shown[k])) sum += *v, n++;
        if (!last) return "Not measured in the last session";
        if (!n) return "First session";
        const float by = *last - sum / float(n);
        const std::string before = n == 1 ? "the one before" : "the average of the " + std::to_string(n) + " before";
        if (std::abs(by) < .5f) return "Same as " + before;
        return format(m.percent ? "%.0f points " : "%.0f ms ", std::abs(by)) + ((by < 0) == m.lowIsGood ? "better than " : "worse than ") + before;
    }
}

// Only what was done in the same place and with the same difficulty can be compared, so that is what comes first.
TrainingPage::Sessions TrainingPage::choose(const std::vector<TrainingSession>& all, float left) {
    std::vector<std::string> names{"All training"};
    for (size_t k = all.size(); k--;)
        if (const std::string t = all[k].title(); std::find(names.begin() + 1, names.end(), t) == names.end()) names.push_back(t);
    int current = all_ ? 0 : 1;
    if (const auto it = std::find(names.begin() + 1, names.end(), chosen_); !all_ && it != names.end()) current = int(it - names.begin());
    constexpr float kWide = 620;
    std::vector<std::string> shown;
    for (const std::string& n : names) shown.push_back(kit.shortened(HudArt::Medium, 12, n, kWide - 60));
    if (kit.choice("sessions of", {left, kTopY}, {kWide, kSelect}, current, shown)) {
        all_ = current == 0;
        chosen_ = all_ ? "" : names[size_t(current)];
    }
    Sessions r;
    for (const TrainingSession& s : all)
        if (current == 0 || s.title() == names[size_t(current)]) r.push_back(&s);
    return r;
}

void TrainingPage::draw(const Training& training, int& tab) {
    tab = std::clamp(tab, 0, kTaps);
    kit.subtabs({"CHARTS", "SESSIONS", "TAPS"}, tab);
    if (tab == kTaps) return;
    const std::vector<TrainingSession>& all = training.sessions();
    const float wide = std::min(kit.width() - 152, 1500.f), left = kit.center() - wide / 2;
    if (all.empty()) {
        kit.paragraph(HudArt::Regular, 14, {left, kTopY + 10}, wide, "Nothing here yet. Play a drill of a map, or the skins range, and shoot at least "
            + std::to_string(TrainingSession::kLeastShots) + " times: your accuracy, headshots, reaction and time to kill are kept for each session.", MenuKit::cream(.75f));
        return;
    }
    const Sessions shown = choose(all, left);
    const std::string many = std::to_string(shown.size()) + (shown.size() == 1 ? " session" : " sessions");
    kit.art.text(HudArt::Regular, 12, {left + wide - kit.art.measure(HudArt::Regular, 12, many).x, kTopY + 12}, many, MenuKit::cream(.7f));
    tab == 0 ? charts(shown) : list(shown);
}

// One under the other, along the same sessions: each has its own scale.
void TrainingPage::charts(const Sessions& every) {
    HudArt& art = kit.art;
    const float wide = std::min(kit.width() - 152, 1500.f), left = kit.center() - wide / 2;
    const Sessions shown(every.end() - std::ptrdiff_t(std::min(every.size(), kMost)), every.end());
    constexpr float kTall = 150, kGap = 10, kWords = 360, kScale = 84, kPad = 24;
    const float from = left + kWords, until = left + wide - kScale, u = art.unit();
    const float bottom = kBodyY + 4 * kTall + 3 * kGap;
    const auto x = [&](size_t k) { return shown.size() == 1 ? (from + until) / 2 : from + (until - from) * float(k) / float(shown.size() - 1); };

    // the session under the mouse, in every chart at once
    const ImVec2 mouse{ImGui::GetIO().MousePos.x / u, ImGui::GetIO().MousePos.y / u};
    std::optional<size_t> over;
    if (ImGui::IsWindowHovered() && mouse.x > from - 20 && mouse.x < until + 20 && mouse.y > kBodyY && mouse.y < bottom) {
        const float step = shown.size() == 1 ? 1 : (until - from) / float(shown.size() - 1);
        over = size_t(std::clamp(shown.size() == 1 ? 0 : int(std::lround((mouse.x - from) / step)), 0, int(shown.size()) - 1));
    }
    ImDrawList* const lines = art.list();
    for (size_t m = 0; m < kMeasures.size(); m++) {
        const Measure& measure = kMeasures[m];
        const float top = kBodyY + float(m) * (kTall + kGap), high = top + kPad, low = top + kTall - kPad;
        art.rect({left, top}, {wide, kTall}, MenuKit::cream(.06f));
        art.text(HudArt::Medium, 12, {left + 22, top + 16}, measure.name, MenuKit::cream(.75f));
        art.text(HudArt::Title, 40, {left + 21, top + 36}, valueOf(measure, *shown.back()), MenuKit::cream());
        art.text(HudArt::Regular, 10.5f, {left + 22, top + kTall - 32}, change(measure, shown), MenuKit::cream(.7f));

        float least = 1e9f, most = -1e9f;
        for (const TrainingSession* s : shown)
            if (const auto v = measure.of(*s)) least = std::min(least, *v), most = std::max(most, *v);
        if (least > most) continue;
        const float step = measure.percent ? 10.f : 100.f;
        least = std::max(0.f, std::floor(least / step) * step);
        most = std::ceil(most / step) * step;
        if (most <= least) most = least + step;
        if (measure.percent && most > 100) most = 100, least = std::min(least, 100 - step);
        const auto y = [&](float v) { return low - (low - high) * (v - least) / (most - least); };
        for (const float v : {least, most}) {
            art.rect({from - 12, y(v)}, {until - from + 24, 1}, MenuKit::cream(.16f));
            const std::string t = measure.text(v);
            art.text(HudArt::Regular, 9.5f, {until + 20, y(v) - art.measure(HudArt::Regular, 9.5f, t).y / 2}, t, MenuKit::cream(.6f));
        }
        if (over) art.rect({x(*over), high - 8}, {1, low - high + 16}, MenuKit::cream(.5f));
        const auto at = [&](size_t k, float v) { return ImVec2{x(k) * u, y(v) * u}; };
        std::optional<ImVec2> before;
        for (size_t k = 0; k < shown.size(); k++) {
            const auto v = measure.of(*shown[k]);
            if (v && before) lines->AddLine(*before, at(k, *v), MenuKit::green().packed(), 2 * u);
            before = v ? std::optional(at(k, *v)) : std::nullopt;
        }
        for (size_t k = 0; k < shown.size(); k++)
            if (const auto v = measure.of(*shown[k])) {
                const float radius = over == k || k + 1 == shown.size() ? 6.f : 4.f;
                lines->AddCircleFilled(at(k, *v), (radius + 2) * u, MenuKit::dark().packed());
                lines->AddCircleFilled(at(k, *v), radius * u, MenuKit::green().packed());
            }
    }
    const std::string first = day(*shown.front()), last = day(*shown.back());
    if (shown.size() > 1) art.text(HudArt::Regular, 10, {from, bottom + 8}, first, MenuKit::cream(.6f));
    art.text(HudArt::Regular, 10, {until - art.measure(HudArt::Regular, 10, last).x, bottom + 8}, last, MenuKit::cream(.6f));
    kit.paragraph(HudArt::Regular, 10, {left, bottom + 32}, wide,
        "Reaction goes from an enemy showing up on your screen, or from your last hit on another one, until your first bullet hits it; half of them were faster than the number. "
        "Time to kill goes from that bullet to the kill.", MenuKit::cream(.6f));
    if (!over) return;
    const TrainingSession& s = *shown[*over];
    std::string text = day(s) + "\n" + s.title() + "\n";
    for (const Measure& m : kMeasures) text += std::string(m.name) + ": " + valueOf(m, s) + "\n";
    kit.bubble(text + std::to_string(s.kills) + " kills, " + std::to_string(s.deaths) + " deaths, " + minutes(s.seconds));
}

void TrainingPage::list(const Sessions& shown) {
    HudArt& art = kit.art;
    const float wide = std::min(kit.width() - 152, 1500.f), left = kit.center() - wide / 2;
    struct Column { const char* name; float part; };  // part: of the width, where it starts
    static constexpr std::array<Column, 9> kColumns{{{"WHEN", .012f}, {"TRAINING", .135f}, {"TIME", .5f}, {"KILLS", .56f}, {"DEATHS", .625f}, {"ACCURACY", .695f},
        {"HEADSHOTS", .77f}, {"REACTION", .85f}, {"TIME TO KILL", .92f}}};
    for (const Column& c : kColumns) art.text(HudArt::Medium, 10, {left + wide * c.part, kBodyY}, c.name, MenuKit::cream(.6f));
    constexpr float kRow = 42, kApart = 4, kHead = 26;
    kit.beginArea("training sessions", {left, kBodyY + kHead}, {wide, MenuKit::kBottom - kBodyY - kHead});
    for (size_t k = 0; k < shown.size(); k++) {
        const TrainingSession& s = *shown[shown.size() - 1 - k];  // the last one first
        const float y = kit.areaTop() + float(k) * (kRow + kApart);
        if (!kit.shows(y, kRow)) continue;
        art.rect({left, y}, {wide, kRow}, MenuKit::cream(.07f));
        const std::array<std::string, 9> cells{day(s), kit.shortened(HudArt::Medium, 11, s.title(), wide * .35f), minutes(s.seconds), std::to_string(s.kills), std::to_string(s.deaths),
            valueOf(kMeasures[0], s), valueOf(kMeasures[1], s), valueOf(kMeasures[2], s), valueOf(kMeasures[3], s)};
        for (size_t c = 0; c < cells.size(); c++)
            art.text(HudArt::Medium, 11, {left + wide * kColumns[c].part, y + 11}, cells[c], MenuKit::cream(c == 1 ? 1.f : .85f));
    }
    kit.endArea(float(shown.size()) * (kRow + kApart));
}
