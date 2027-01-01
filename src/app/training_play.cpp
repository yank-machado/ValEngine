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

void App::startTraining() { training.keepIn((test.on ? test.folder : dataFolder.parent_path()) / L"training.txt"); }

std::string App::trainingPlace() const {
    if (rhythm || editor || level.isMenu || !mode->hasBots(settings)) return {};
    if (level.isSkinsRange) return "SKINS RANGE";
    return drill ? mapTitle(level.name) + ": " + drillTitle : mapTitle(level.name);
}

// The targets of the skins range are the same in all of them.
std::string App::trainingLevel() const { return level.isSkinsRange ? "" : kRanks[size_t(std::clamp(int(settings.botsRank), 0, int(kRanks.size()) - 1))].name; }

void App::beginTraining() {
    reactions.clear();
    training.begin(clockNow(), trainingPlace(), trainingLevel());
}

void App::keepTraining() { training.take(scoreboard, deaths, matchTime); }

// An enemy is seen when its head or one side of its chest is on the screen with nothing before it.
void App::watchTraining() {
    if (training.now().place.empty()) return;
    if (const std::string now = trainingLevel(); now != training.now().level) {
        keepTraining();
        training.split(clockNow(), now);
    }
    if (!alive || !botsActive()) return reactions.clear();
    const float across = std::tan(camera.fovH * .00872664626f), up = across * 9 / 16;  // as in cameraMatrix
    const float wide = up * renderer.aspect();
    const Vec3 ahead{std::cos(camera.yaw) * std::cos(camera.tilt), std::sin(camera.yaw) * std::cos(camera.tilt), std::sin(camera.tilt)};
    const Vec3 left{-std::sin(camera.yaw), std::cos(camera.yaw), 0}, top = cross(ahead, left);
    const auto seen = [&](const Vec3& p) {
        const Vec3 d = p - camera.eye;
        const float far = dot(d, ahead);
        return far > 1 && std::abs(dot(d, left)) < far * wide && std::abs(dot(d, top)) < far * up && level.world().sees(camera.eye, p);
    };
    constexpr float kChest = 35, kSide = 18;  // under the head, and from the middle
    for (size_t k = 0; k < bots.list.size(); k++) {
        const Bot& b = bots.list[k];
        bool shows = false;
        if (b.alive && reactions.waits(k)) {
            const Vec3 head = b.j.pos + Vec3{0, 0, bots.head(b)}, chest = head - Vec3{0, 0, kChest};
            shows = seen(head) || seen(chest + left * kSide) || seen(chest - left * kSide);
        }
        reactions.watch(k, b.alive, shows, matchTime);
    }
}

void App::trainingPage() {
    keepTraining();  // the match is stopped: what was done until here counts too
    progress.draw(training, subpage[TrainingTab]);
}
