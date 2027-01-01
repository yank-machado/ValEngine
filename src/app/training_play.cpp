// The training sessions of whoever plays: when one begins, who is seen on the screen, and what is kept. The rules are in
// game/modes/training.h and the page that shows them in menu/training_page.h.
#include "app/app.h"
#include "game/modes/ranks.h"
#include <algorithm>
#include <cmath>
#include <ctime>

static std::string clockNow() {
    const std::time_t t = std::time(nullptr);
    std::tm local{};
    localtime_s(&local, &t);
    char text[32]{};
    std::strftime(text, sizeof text, "%Y-%m-%d %H:%M:%S", &local);
    return text;
}

void App::startTraining() {
    const std::filesystem::path folder = test.on ? test.folder : dataFolder.parent_path();
    training.keepIn(folder / L"training.txt");
    record.log.keepIn(folder / L"logs");
}

std::string App::trainingPlace() const {
    if (rhythm || editor || level.isMenu || !mode->hasBots(settings)) return {};
    if (level.isSkinsRange) return "SKINS RANGE";
    return drill ? mapTitle(level.name) + ": " + drillTitle : mapTitle(level.name);
}

// The targets of the skins range are the same in all of them.
std::string App::trainingLevel() const { return level.isSkinsRange ? "" : kRanks[size_t(std::clamp(int(settings.botsRank), 0, int(kRanks.size()) - 1))].name; }

void App::beginTraining() {
    const std::string when = clockNow();
    training.begin(when, trainingPlace(), trainingLevel());
    beginLog(when);
}

void App::keepTraining() { training.take(scoreboard, deaths, matchTime); }

// An enemy is seen when its head or one side of its chest is on the screen with nothing before it.
void App::watchTraining() {
    const bool trains = !training.now().place.empty();
    if (const std::string now = trainingLevel(); trains && now != training.now().level) {
        keepTraining();
        const std::string when = clockNow();
        training.split(when, now);
        beginLog(when);
    }
    if (logPlace() != record.place) beginLog(clockNow());  // it was turned on or off
    logMark();
    watchTargets();
    logFrame();
}

void App::watchTargets() {
    if (!alive || !botsActive()) return forgetTargets();
    const float across = std::tan(camera.fovH * .00872664626f), up = across * 9 / 16;  // as in cameraMatrix
    const float wide = up * renderer.aspect();
    const Vec3 ahead{std::cos(camera.yaw) * std::cos(camera.tilt), std::sin(camera.yaw) * std::cos(camera.tilt), std::sin(camera.tilt)};
    const Vec3 side{-std::sin(camera.yaw), std::cos(camera.yaw), 0}, top = cross(ahead, side);
    const auto inView = [&](const Vec3& p) {
        const Vec3 d = p - camera.eye;
        const float deep = dot(d, ahead);
        return deep > 1 && std::abs(dot(d, side)) < deep * wide && std::abs(dot(d, top)) < deep * up && level.world().sees(camera.eye, p);
    };
    constexpr float kChest = 35, kSide = 18;  // under the head, and from the middle
    const bool looksAtAll = logLooks();
    for (size_t k = 0; k < bots.list.size(); k++) {
        const Bot& b = bots.list[k];
        bool shows = false;
        const bool looks = looksAtAll || reactions.waits(k);
        if (b.alive && looks) {
            const Vec3 head = b.j.pos + Vec3{0, 0, bots.head(b)}, chest = head - Vec3{0, 0, kChest};
            shows = inView(head) || inView(chest + side * kSide) || inView(chest - side * kSide);
        }
        reactions.watch(k, b.alive, shows, matchTime);
        if (looks || !b.alive) logTarget(k, b.alive, shows);
    }
}

void App::trainingPage() {
    keepTraining();  // the match is stopped: what was done until here counts too
    trainingCharts.draw(training, subpage[TrainingTab]);
    if (subpage[TrainingTab] == TrainingPage::kTaps) tapPage.draw(statsOf, weapon.ready() ? weapon.name() : std::string{});
}
