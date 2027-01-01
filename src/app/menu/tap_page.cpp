#include "app/menu/tap_page.h"
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>

namespace {
    template <class... Of> std::string format(const char* how, Of... v) {
        char t[400];
        std::snprintf(t, sizeof t, how, v...);
        return t;
    }

    double ms(float seconds) { return double(seconds) * 1000; }

    double percent(float part) { return double(part) * 100; }

    const char* when(TapOn on) { return on == TapOn::Release ? "ON RELEASE" : on == TapOn::Press ? "ON PRESS" : "NO TAP"; }
}

void TapPage::draw(const std::map<std::string, WeaponStats>& stats, const std::string& inHand) {
    kit.beginList("taps", MenuKit::kUnderSubtabs);
    std::vector<std::string> names;
    for (const auto& [name, s] : stats)
        if (s.released.exists && s.shot.exists && !s.knife.exists) names.push_back(name);
    if (names.empty()) {
        kit.note("The weapons were not read from your VALORANT yet.");
        return kit.endList();
    }
    const auto has = [&](const std::string& n) { return std::find(names.begin(), names.end(), n) != names.end(); };
    if (inHand != hand_ && has(inHand)) chosen_ = inHand;
    hand_ = inHand;
    if (!has(chosen_)) chosen_ = has("Vandal") ? "Vandal" : names[0];
    kit.section("MEASURE");
    int current = int(std::find(names.begin(), names.end(), chosen_) - names.begin());
    if (kit.dropdown("Weapon", current, names, "Each one stops and opens in its own way.")) chosen_ = names[size_t(current)];

    const WeaponStats& weapon = stats.at(chosen_);
    const std::string key = chosen_ + format(" %.0f", double(fps()));
    if (going_.valid() && going_.wait_for(std::chrono::seconds(0)) == std::future_status::ready) {
        report_ = going_.get();
        measured_ = measuring_;
    }
    if (measured_ != key && !going_.valid()) {
        measuring_ = key;
        going_ = std::async(std::launch::async, [weapon, rate = fps()] { return measureTaps(weapon, rate); });
    }
    if (measured_ == key) results(weapon, report_);
    else kit.note("Measuring " + chosen_ + "...");
    rows(weapon);
    kit.endList();
}

void TapPage::results(const WeaponStats& weapon, const TapReport& r) {
    kit.note(format("COUNTER-STRAFE: %s. Time from letting go of the key until the bullet is as good as one standing still: %.0f ms with the tap on release, "
        "%.0f ms on press, %.0f ms only letting go. Wait %.0f ms and hold %.0f ms; any hold from %.0f to %.0f ms is as good.",
        when(r.stop()), ms(r.stopRelease.accurate), ms(r.stopPress.accurate), ms(r.letGo.accurate), ms(r.stopRelease.tap.delay), ms(r.stopRelease.tap.hold),
        ms(r.leastHold), ms(r.mostHold)));
    const SprayResult& best = r.spray() == TapOn::Release ? r.sprayRelease : r.sprayPress;
    kit.note(format("SPRAY of %d: %s. Bullets on a chest at 20 m with the recoil controlled: %.0f%% crouching on press, %.0f%% on release, %.0f%% standing. "
        "Wait %.0f ms and hold %.0f ms.", sprayOf(weapon), when(r.spray()), percent(r.sprayPress.onTarget), percent(r.sprayRelease.onTarget),
        percent(r.standing.onTarget), ms(best.tap.delay), ms(best.tap.hold)));
    const int pressed = kit.buttons({"USE THE BEST", "TURN BOTH OFF"});
    if (pressed < 0) return;
    const ShotTaps t = pressed == 0 ? r.best() : ShotTaps{};
    const auto use = [](const Tap& tap, float& on, float& delay, float& hold) {
        on = float(int(tap.on));
        if (tap.on == TapOn::Off) return;
        delay = std::round(tap.delay * 1000);
        hold = std::round(tap.hold * 1000);
    };
    use(t.counter, settings.counterTap, settings.counterDelay, settings.counterHold);
    use(t.crouch, settings.crouchTap, settings.crouchDelay, settings.crouchHold);
}

void TapPage::rows(const WeaponStats& weapon) {
    const std::vector<std::string> ways{"Off", "On Release", "On Press"};
    const auto way = [&](const char* name, float& on, const char* hint) {
        int k = int(on);
        if (kit.dropdown(name, k, ways, hint)) on = float(k);
    };
    kit.section("COUNTER-STRAFE");
    way("Tap the Opposite Key", settings.counterTap, "Only inside ValEngine: no key is sent to Windows or to any other game. Turn it off to train your own fingers.");
    kit.enabled(settings.counterTap > 0);
    kit.slider("Wait Before", settings.counterDelay, 0, 200, 0, nullptr, nullptr, " ms");
    kit.slider("Hold", settings.counterHold, 1, 300, 0, "Too long and you start to run to the other side.", nullptr, " ms");
    kit.enabled(true);
    kit.section("SPRAY");
    way("Crouch With the Trigger", settings.crouchTap, "On release, an automatic weapon only crouches after the last bullet.");
    kit.enabled(settings.crouchTap > 0);
    kit.slider("Wait Before Crouching", settings.crouchDelay, 0, 500, 0, nullptr, nullptr, " ms");
    kit.slider("Hold Crouched", settings.crouchHold, 1, 3000, 0, nullptr, nullptr, " ms");
    kit.enabled(true);
    const ShotTaps taps = settings.taps();
    const std::string key = chosen_ + format(" %.0f %d %.0f %.0f %d %.0f %.0f", double(fps()), int(taps.counter.on), ms(taps.counter.delay), ms(taps.counter.hold),
        int(taps.crouch.on), ms(taps.crouch.delay), ms(taps.crouch.hold));
    if (key != now_) {
        now_ = key;
        stop_ = measureStop(weapon, taps.counter, 1, fps());
        spray_ = measureSpray(weapon, taps.crouch, sprayOf(weapon), fps());
    }
    kit.note(format("As it is now: as good as standing still %.0f ms after letting go, and %.0f%% of the spray on the chest.", ms(stop_.accurate), percent(spray_.onTarget)));
}
