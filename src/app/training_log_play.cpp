// The detailed log of the training: what the application knows of each moment, in the lines that docs/TRAINING_LOG.md describes.
#include "app/app.h"
#include "app/hud_style.h"
#include <algorithm>
#include <cmath>
#include <utility>

namespace {
    constexpr double kDegrees = 57.2957795;
    constexpr double kOut = .1;  // seconds without seeing someone until it is out of view
    const char* regionName(int region) { return region == Head ? "head" : region == Leg ? "leg" : "body"; }
    int worth(int region) { return region < 0 ? 0 : region == Head ? 3 : region == Leg ? 1 : 2; }

    std::vector<double> of(const Vec3& v) { return {v.x, v.y, v.z}; }
    std::vector<double> of(const Deviation& d) { return {d.lateral, d.vertical}; }
    std::vector<double> of(const AimOffset& a) { return {a.right, a.up}; }

    Vec3 towards(float yaw, float pitch) { return {std::cos(yaw) * std::cos(pitch), std::sin(yaw) * std::cos(pitch), std::sin(pitch)}; }
}

// Everywhere one can shoot, also where nobody is trained: a map is walked to look for what is wrong in it.
std::string App::logPlace() const {
    if (settings.recordLog <= 0 || rhythm || editor || level.isMenu) return {};
    const std::string place = trainingPlace();
    return place.empty() ? mapTitle(level.name) : place;
}

void App::beginLog(const std::string& when) {
    TrainingRecord& r = record;
    const std::string place = logPlace(), difficulty = trainingPlace().empty() ? "" : trainingLevel();
    forgetTargets();
    if (r.log.isOpen() && place == r.place && difficulty == r.level) {
        r.log.add(LogLine("restart"), time);
        return;
    }
    endLog();
    std::deque<TrainingRecord::Line> lines = std::move(r.lines);
    TrainingLog log = std::move(r.log);
    r = {};
    r.log = std::move(log);
    r.lines = std::move(lines);
    r.place = place;
    r.level = difficulty;
    if (place.empty()) return;
    LogLine first("session");
    first.number("version", TrainingLog::kVersion).text("when", when).text("app", options.version).text("map", textOf(level.name)).text("place", place)
        .text("level", difficulty);
    drill ? first.text("drill", drillTitle) : first.nothing("drill");
    first.flag("bots_shoot", mode->botRules(settings, true).shootBack && !level.isSkinsRange).flag("bots_armor", settings.botsArmor > 0).number("ammo", drill ? settings.drillAmmo : 1)
        .number("sens", settings.sens, 4).number("ads_sens", settings.adsSens, 4).number("scope_sens", settings.scopeSens, 4)
        .number("degrees_per_count", degreesPerCount(settings.sens, 1, 1), 6).number("fov", 103)
        .list("resolution", {renderer.screenWidth(), renderer.screenHeight()}, 0).number("fps_limit", settings.gameFps).number("step_hz", 1 / kStep)
        .list("counter_tap", {settings.counterTap, settings.counterDelay, settings.counterHold}, 0).list("crouch_tap", {settings.crouchTap, settings.crouchDelay, settings.crouchHold}, 0);
    r.log.open(when, first, time);
}

void App::endLog() {
    TrainingRecord& r = record;
    if (!r.log.isOpen()) return;
    r.log.add(LogLine("end").number("shots", r.shots).number("hits", r.hits).number("head", r.head).number("kills", r.kills).number("deaths", r.deaths)
        .number("reaction_ms", r.reactions.empty() ? std::nan("") : partOf(r.reactions, .5), 0).number("seconds", r.played), time);
    r.log.close();
}

void App::forgetTargets() {
    reactions.clear();
    for (LoggedTarget& t : record.targets) hideTarget(t, false);
    record.targets.clear();
}

void App::hideTarget(LoggedTarget& t, bool isAlive) {
    if (std::exchange(t.shown, false)) record.log.addAt(LogLine("hidden").number("id", t.id).flag("alive", isAlive), t.last, time);
}

LoggedTarget& App::targetOf(size_t who) {
    auto& all = record.targets;
    if (who >= all.size()) all.resize(who + 1);
    if (!all[who].id) all[who].id = record.nextId++;
    return all[who];
}

AimOffset App::offsetOf(size_t who) const {
    const Bot& b = bots.list[who];
    AimOffset r;
    r.who = int(who);
    Vec3 head = b.j.pos + Vec3{0, 0, bots.head(b)};
    float radius = 10;
    const auto bones = bots.bones(b, drawAlpha);
    for (const Hitbox& c : bots.skeleton.boxes)
        if (c.region == Head && size_t(c.bone) < bones.size()) {
            head = transformPoint((c.a + c.b) * .5f, bones[size_t(c.bone)]);
            radius = c.radius;
            break;
        }
    const Vec3 d = head - camera.eye;
    r.dist = std::max(1.f, std::sqrt(dot(d, d)));
    r.right = float(std::remainder(std::atan2(d.y, d.x) - yaw, 6.28318531f) * kDegrees);
    r.up = float((std::asin(std::clamp(d.z / r.dist, -1.f, 1.f)) - pitch) * kDegrees);
    r.radius = float(std::atan(radius / r.dist) * kDegrees);
    return r;
}

// Of the ones in view. The nearest is chosen by a cheap look, and only that one is measured.
AimOffset App::nearestSeen() const {
    const Vec3 ahead = towards(yaw, pitch);
    float best = -2;
    std::optional<size_t> who;
    for (size_t k = 0; k < std::min(bots.list.size(), record.targets.size()); k++) {
        if (!record.targets[k].visible || !bots.list[k].alive) continue;
        const Vec3 d = bots.list[k].j.pos + Vec3{0, 0, bots.head(bots.list[k])} - camera.eye;
        if (const float close = dot(d, ahead) / std::max(1.f, std::sqrt(dot(d, d))); close > best) best = close, who = k;
    }
    return who ? offsetOf(*who) : AimOffset{};
}

bool App::tellsShots() const { return record.log.isOpen() || settings.shotReport > 0; }

// Whether the ones already hit are looked for too: the log follows them, the reaction does not.
bool App::logLooks() const { return tellsShots() && (valid[ActFire] || time - record.aimedAt >= 1. / 120); }

void App::logTarget(size_t who, bool isAlive, bool inView) {
    if (!tellsShots()) return;
    LoggedTarget& t = targetOf(who);
    if (isAlive && !t.alive && t.last > 0) t = {record.nextId++};  // another life
    t.alive = isAlive;
    t.visible = isAlive && inView;
    if (!isAlive) return hideTarget(t, false);
    if (t.visible) {
        t.last = time;
        if (std::exchange(t.shown, true)) return;
        const AimOffset a = offsetOf(who);
        record.log.add(LogLine("seen").number("id", t.id).list("off", of(a)).number("dist", a.dist, 0).list("pos", of(bots.list[who].j.pos), 0).list("from", of(camera.eye), 0), time);
    } else {
        t.last = std::max(t.last, 1e-6);
        if (time - t.last > kOut) hideTarget(t, true);
    }
}

std::array<std::pair<const char*, const std::string*>, 9> App::failures() const {
    return {{{"Weapon", &weaponError}, {"Knife", &knifeError}, {"Bots", &botsError}, {"Bullet marks", &impactsError}, {"Kill banner", &bannerError},
        {"Interface", &hudError}, {"Spike", &spikeError}, {"Abilities", &abilitiesError}, {"Sound", &soundError}}};
}

void App::logError(const char* of_, const std::string& text, const Vec3* at, int surface) {
    if (!record.log.isOpen()) return;
    LogLine l("error");
    l.text("of", of_).text("text", text);
    if (at) l.list("pos", of(*at), 0);
    if (surface >= 0) l.number("surface", surface);
    record.log.add(l, time);
    if (at) record.log.keep();  // what fails in the whole program is not worth a file by itself
}

void App::logErrors() {
    for (const auto& [name, error] : failures())
        if (std::exchange(record.errors[name], *error) != *error && !error->empty()) logError(name, *error);
    for (const Impacts::Trouble& t : std::exchange(impacts.troubles, {})) {
        const bool isDrawn = t.kind != Impacts::Trouble::NotDrawn;
        // the same wall once in each session
        const std::string where = std::to_string(t.kind) + (isDrawn ? " " + std::to_string(t.surface)
            : " " + std::to_string(int(t.at.x / 200)) + " " + std::to_string(int(t.at.y / 200)) + " " + std::to_string(int(t.at.z / 200)));
        if (!std::exchange(record.errors[where], "told").empty()) continue;
        if (!isDrawn) logError("invisible wall", "A bullet stopped where nothing is drawn, or far from what is drawn", &t.at, t.surface);
        else if (t.kind == Impacts::Trouble::NoSurface) logError("surface", "A wall without a material", &t.at, t.surface);
        else logError("effect", "A material without a bullet mark of its own", &t.at, t.surface);
    }
}

// Once per frame, while playing, after who is in view is known and before the shots.
void App::logFrame() {
    TrainingRecord& r = record;
    const double before = std::exchange(r.watchedAt, time);
    if (before < 0) r.perfAt = time;
    else if (const double stopped = time - before - frameGap; stopped > .05) {
        r.log.addAt(LogLine("pause").number("seconds", stopped), before, time);
        r.frames.clear();
        r.latencies.clear();
        r.perfAt = time;
    } else {
        r.played += frameGap;
        r.frames.push_back(frameGap * 1000);
        if (r.latency >= 0) r.latencies.push_back(r.latency);
        if (const double ms = frameGap * 1000; elapsed() > 5 && averageFps > 0 && ms > 12 && ms > 2500 / averageFps)
            r.log.add(LogLine("stutter").number("ms", ms, 1).list("pos", of(player.pos), 0), time);
    }
    for (size_t k = 0; k < kActionCount; k++)
        if (std::exchange(r.held[k], valid[k]) != valid[k]) r.log.add(LogLine("input").text("action", kActionInfos[k].lookupKey).flag("down", valid[k]), time);
    const std::string inHand = hand == 2 ? kKnife : weapon.ready() ? weapon.name() : "";
    if (std::exchange(r.weapon, inHand) != inHand) r.log.add(LogLine("weapon").text("name", inHand), time);
    const bool reloads = hand != 2 && weapon.ready() && weapon.reloading();
    if (std::exchange(r.reloading, reloads) != reloads) r.log.add(LogLine("reload").flag("start", reloads).number("bullets", weapon.bullets), time);
    if (drill) {
        const Drill::News news = drill->news();
        if (std::exchange(r.news, news.text) != news.text && !news.text.empty()) r.log.add(LogLine("round").flag("won", news.good).text("text", news.text), time);
    }
    logErrors();

    r.mouseX += mouseX;
    r.mouseY += mouseY;
    const bool any = std::any_of(r.targets.begin(), r.targets.end(), [](const LoggedTarget& t) { return t.visible; });
    if (time - r.aimedAt >= (any ? 1. / 120 : .1)) {
        r.aimedAt = time;
        const AimOffset a = nearestSeen();
        LogLine l("aim");
        l.number("yaw", yaw * kDegrees, 3).number("pitch", pitch * kDegrees, 3).list("view", of(weapon.ready() ? weapon.camera() : Deviation{}), 3)
            .list("mouse", {double(std::exchange(r.mouseX, 0)), double(std::exchange(r.mouseY, 0))}, 0).list("pos", of(player.pos), 0)
            .number("speed", horizontalSpeed(player), 0).flag("ground", player.onGround).flag("crouched", player.height < settings.mov.height - 1)
            .number("ads", hand != 2 && weapon.ready() ? weapon.aiming() : 0);
        if (a.who >= 0) l.number("target", r.targets[size_t(a.who)].id).list("off", of(a), 3).number("dist", a.dist, 0);
        else l.nothing("target");
        r.log.add(l, time);
    }
    if (time - r.perfAt < 5 || r.frames.empty()) return;
    r.perfAt = time;
    r.log.add(LogLine("perf").number("fps", averageFps, 0).list("frame_ms", {partOf(r.frames, .5), partOf(r.frames, .95), partOf(r.frames, .99), partOf(r.frames, 1)})
        .number("game_ms", cost.game).number("render_ms", cost.render).number("gpu_ms", cost.gpu)
        .list("input_to_present_ms", {partOf(r.latencies, .5), partOf(r.latencies, .99)}), time);
    r.frames.clear();
    r.latencies.clear();
}

// F8, also outside a training: what whoever plays wants looked at later, with the picture of it.
void App::logMark() {
    TrainingRecord& r = record;
    const bool now = pressed[VK_F8];
    if (!now || std::exchange(r.markDown, now)) {
        r.markDown = now;
        return;
    }
    if (!r.log.isOpen()) return chat.say(ChatLog::Channel::Warning, "Nothing was marked: the detailed log is off here.", time);
    r.log.keep();
    const std::string image = r.log.name() + "_mark" + std::to_string(++r.marks) + ".bmp";
    r.picture = r.log.folder() / image;
    r.log.add(LogLine("mark").list("pos", of(player.pos), 0).number("yaw", yaw * kDegrees, 3).number("pitch", pitch * kDegrees, 3).text("image", image), time);
    chat.say(ChatLog::Channel::System, "Moment " + std::to_string(r.marks) + " marked in the log.", time);
}

// The first bullet that hits someone. Before the damage is known to the log.
void App::struck(const Hit& hit) {
    const size_t before = scoreboard.reactions.size();
    reactions.hit(size_t(hit.who), matchTime, scoreboard.reactions);
    if (scoreboard.reactions.size() == before || !record.log.isOpen()) return;
    record.reactions.push_back(scoreboard.reactions.back() * 1000);
    record.log.add(LogLine("reaction").number("id", targetOf(size_t(hit.who)).id).number("ms", record.reactions.back(), 0), time);
}

// Asks where the bullet would go without the roll and without the recoil. Nothing of the match changes, nor any of its dice.
ShotStory App::askShot(bool fights) const {
    ShotStory s;
    if (!tellsShots()) return s;
    s.asked = true;
    if (!fights) return s;
    s.target = nearestSeen();
    const Recoil::Roll& roll = weapon.lastRoll();
    const float range = std::min(roll.alt ? weapon.num().alt.range : weapon.num().shot.range, 20000.f);
    const auto regionAt = [&](const Deviation& d) {
        const Vec3 dir = towards(yaw + float(d.lateral / kDegrees), pitch + float(d.vertical / kDegrees));
        const BulletPath path = weapon.crosses ? weapon.crosses(level.world(), camera.eye, dir, range) : crossWalls(level.world(), camera.eye, dir, range, {}, {});
        const Hit h = bots.aimAt(camera.eye, dir, path.until, drawAlpha);
        return h.found ? h.region : -1;
    };
    s.withoutRoll = regionAt(roll.base);
    s.aimOnly = regionAt({});
    return s;
}

void App::tellShot(const ShotStory& s, const std::vector<LoggedHit>& hits) {
    if (!s.asked) return;
    TrainingRecord& r = record;
    const Recoil::Roll& roll = weapon.lastRoll();
    const ShotState& state = weapon.lastState();
    const LoggedHit* best = nullptr;
    for (const LoggedHit& h : hits)
        if (!best || std::pair(h.hit.killed, worth(h.hit.region)) > std::pair(best->hit.killed, worth(best->hit.region))) best = &h;
    const bool single = roll.bullets.size() == 1;
    const int got = worth(best ? best->hit.region : -1), calm = worth(s.withoutRoll);
    const char* why = single ? whyOf(got, calm, worth(s.aimOnly), s.target.who >= 0) : nullptr;
    r.shots++;
    r.hits += best != nullptr;
    r.head += best && best->hit.region == Head;
    for (const LoggedHit& h : hits) r.kills += h.hit.killed;

    if (r.log.isOpen()) {
        LogLine l("shot");
        l.number("n", r.shots).text("weapon", weapon.name()).flag("alt", roll.alt).flag("ads", state.aiming).number("speed", state.speed, 3).flag("ground", state.onGround)
            .flag("crouched", state.crouched).number("burst", roll.burst).number("yaw", yaw * kDegrees, 3).number("pitch", pitch * kDegrees, 3)
            .list("view", of(weapon.camera()), 3).list("from", of(camera.eye), 0).list("cone", {roll.cone[0], roll.cone[1], roll.cone[2]}, 3)
            .number("cone_still", weapon.stillError(), 3).list("recoil", of(roll.base), 3).flag("side_swapped", roll.swapped);
        std::string rolls = "[";
        for (const Deviation& d : roll.bullets)
            rolls += (rolls.size() > 1 ? ",[" : "[") + LogLine::written(d.lateral - roll.base.lateral, 3) + "," + LogLine::written(d.vertical - roll.base.vertical, 3) + "]";
        l.raw("roll", rolls + "]");
        if (s.target.who < 0) l.nothing("target");
        else l.raw("target", "{\"id\":" + std::to_string(targetOf(size_t(s.target.who)).id) + ",\"off\":[" + LogLine::written(s.target.right, 3) + "," + LogLine::written(s.target.up, 3)
            + "],\"head_radius\":" + LogLine::written(s.target.radius, 3) + ",\"dist\":" + LogLine::written(s.target.dist, 0) + "}");
        if (!best) l.nothing("hit");
        else l.raw("hit", "{\"id\":" + std::to_string(targetOf(size_t(best->hit.who)).id) + ",\"region\":\"" + regionName(best->hit.region) + "\",\"damage\":"
            + LogLine::written(best->hit.damage, 1) + ",\"killed\":" + (best->hit.killed ? "true" : "false") + ",\"wall\":" + (best->wall ? "true" : "false") + ",\"dist\":"
            + LogLine::written(best->hit.dist, 0) + "}");
        l.number("pellets_hit", double(hits.size()));
        s.withoutRoll < 0 ? l.nothing("without_roll") : l.text("without_roll", regionName(s.withoutRoll));
        s.aimOnly < 0 ? l.nothing("aim_only") : l.text("aim_only", regionName(s.aimOnly));
        why ? l.text("why", why) : l.nothing("why");
        r.log.add(l, time);
        r.log.keep();
    }

    const std::string reason = why ? why : "";
    TrainingRecord::Line line;
    line.good = best != nullptr;
    line.at = time;
    line.what = best ? best->hit.region == Head ? "HEADSHOT" : best->hit.region == Leg ? "HIT: LEG" : "HIT: BODY" : s.target.who >= 0 ? "MISSED" : "SHOT";
    if (reason == "luck") line.what += best ? ", WITH LUCK" : "";
    else if (reason == "spread") line.what += best ? ", THE SPREAD MADE IT WORSE" : " BY THE SPREAD";
    else if (reason == "recoil") line.what += best ? ", THE RECOIL MADE IT WORSE" : " BY THE RECOIL";
    else if (reason == "aim") line.what += " BY THE AIM";
    const auto degrees = [](double v) { return LogLine::written(v, 2); };
    if (s.target.who >= 0) line.why = "aim " + degrees(s.target.away()) + " from the head, ";
    line.why += "recoil " + degrees(std::hypot(roll.base.lateral, roll.base.vertical));
    if (single) line.why += ", spread " + degrees(std::hypot(roll.bullets[0].lateral - roll.base.lateral, roll.bullets[0].vertical - roll.base.vertical)) + " of " + degrees(roll.cone[2]);
    if (!state.onGround) line.why += ", in the air";
    else if (roll.cone[1] > .05f) line.why += ", moving";
    r.lines.push_front(std::move(line));
    if (r.lines.size() > 6) r.lines.pop_back();
}

void App::logKnife(const Hit& hit) {
    record.kills += hit.killed;
    record.log.add(LogLine("knife").number("id", targetOf(size_t(hit.who)).id).text("region", regionName(hit.region)).number("damage", hit.damage, 1).flag("killed", hit.killed), time);
}

void App::logEnemyShot(const BotShot& b, float left) {
    if (!record.log.isOpen() || b.who < 0 || size_t(b.who) >= bots.list.size()) return;
    const LoggedTarget& t = targetOf(size_t(b.who));
    const AimOffset a = offsetOf(size_t(b.who));
    LogLine l("enemy_shot");
    l.number("id", t.id).text("gun", gunName(b.gun)).number("damage", b.damage, 1);
    b.damage > 0 ? l.text("region", regionName(b.region)) : l.nothing("region");
    record.log.add(l.flag("wall", b.wall).flag("visible", t.visible).list("off", of(a)).number("dist", a.dist, 0).number("life", std::max(0.f, left), 1), time);
}

void App::logDeath(const BotShot& b) {
    record.deaths++;
    if (!record.log.isOpen() || b.who < 0) return;
    const LoggedTarget& t = targetOf(size_t(b.who));
    record.log.add(LogLine("death").number("id", t.id).flag("visible", t.visible).list("pos", of(player.pos), 0), time);
}

// The last shots, explained, on the left of the screen, over the chat: the right side has the kills. The newest is the first.
void App::hudShots() {
    if (settings.shotReport <= 0) return;
    constexpr double kStays = 12;
    constexpr float kLeft = 26, kTop = 330, kTall = 44;
    HudArt& art = gameHud.art;
    float y = kTop;
    for (const TrainingRecord::Line& l : record.lines) {
        const float alpha = float(std::clamp(kStays - (time - l.at), 0., 1.));
        if (alpha <= 0) break;
        const float wide = std::max(art.measure(HudArt::Medium, 12, l.what).x, art.measure(HudArt::Regular, 10, l.why).x) + 24;
        art.rect({kLeft, y}, {wide, kTall}, MenuKit::dark(.55f * alpha));
        art.rect({kLeft, y}, {3, kTall}, (l.good ? MenuKit::green() : MenuKit::red()).faded(alpha));
        art.text(HudArt::Medium, 12, {kLeft + 12, y + 4}, l.what, MenuKit::cream(alpha));
        art.text(HudArt::Regular, 10, {kLeft + 12, y + 24}, l.why, MenuKit::cream(.75f * alpha));
        y += kTall + 4;
    }
}

void App::trainingRows() {
    kit.section("TRAINING LOG");
    kit.onOff("Record Detailed Log", settings.recordLog, "Writes each input, the aim, every shot with its recoil and its random spread, the delays and what fails to the logs folder, only on this computer. F8 marks a moment, with a picture.");
    kit.onOff("Explain Shots on the Screen", settings.shotReport, "Says of each shot whether the aim, the recoil or the random spread decided it.");
}
