// The mods of the player: which ones run, their keys and what happens to them. They start again by themselves when their files change, so that
// who writes one sees it at once. Everything they can do is in mod_bridge.cpp.
#include "app/app.h"
#include "app/mods.h"
#include <windows.h>
#include <algorithm>
#include <cmath>

namespace fs = std::filesystem;

std::string embedded(const wchar_t* name) {
    const HRSRC r = FindResourceW(nullptr, name, RT_RCDATA);
    const HGLOBAL h = r ? LoadResource(nullptr, r) : nullptr;
    const char* t = h ? static_cast<const char*>(LockResource(h)) : nullptr;
    return t ? std::string(t, SizeofResource(nullptr, r)) : "";
}

const std::vector<ModTemplate>& modTemplates() {
    static const std::vector<ModTemplate> all{{"EXAMPLE", "A panel on the screen, with a key, two options and a number that is saved. Each part is explained in the code.", L"MOD_EXAMPLE", L"LUA_EXAMPLE"}};
    return all;
}

// The same template with another name: the rest of mod.txt stays as it was, with its notes.
bool writeMod(const fs::path& folder, const ModTemplate& from, const std::string& name, const std::string& author) {
    std::error_code e;
    fs::create_directories(folder, e);
    const auto plain = [](std::string t) {
        for (char& c : t)
            if (static_cast<unsigned char>(c) < 32) c = ' ';
        return t;
    };
    std::string about = embedded(from.about), out;
    std::stringstream lines(about);
    for (std::string l; std::getline(lines, l);) {
        if (!l.empty() && l.back() == '\r') l.pop_back();
        if (!name.empty() && l.starts_with("name =")) l = "name = " + plain(name);
        if (!name.empty() && l.starts_with("author =")) l = "author = " + plain(author);
        out += l + '\n';
    }
    std::ofstream a(folder / "mod.txt", std::ios::binary), b(folder / "main.lua", std::ios::binary);
    a << out;
    b << embedded(from.code);
    a.close();
    b.close();
    return a && b;
}

fs::path App::modsFolder() const { return dataFolder.parent_path() / L"mods"; }

ModFile* App::modFile(const std::string& id) {
    for (ModFile& m : mods.list)
        if (m.id == id) return &m;
    return nullptr;
}

void App::startMods() {
    Mods& m = mods;
    std::error_code e;
    m.choices.read(modsFolder() / "mods.txt");
    // the example is put there once, turned off: who deletes it does not get it back
    constexpr const char* kExample = "example";
    if (std::find(m.choices.given.begin(), m.choices.given.end(), kExample) == m.choices.given.end()
        && (fs::exists(modsFolder() / kExample / "mod.txt", e) || writeMod(modsFolder() / kExample, modTemplates().front(), "", ""))) {
        m.choices.given.push_back(kExample);
        m.changed = true;
    }
    scanMods();
}

// What is in the folder now. Only between two images, as the pictures of a mod that changed are thrown away.
void App::scanMods() {
    Mods& m = mods;
    m.scanned = time;
    std::error_code e;
    m.list = listMods(modsFolder());
    std::erase_if(m.live, [&](const auto& l) {
        if (modFile(l.first) && m.choices.mods[l.first].on) return false;
        m.bridge.forget(l.first);
        return true;
    });
    const bool runs = !level.isMenu && !editor;
    for (const ModFile& f : m.list) {
        if (!m.choices.mods[f.id].on) continue;
        size_t stamp = 1;
        int seen = 0;
        for (auto i = fs::recursive_directory_iterator(f.folder, fs::directory_options::skip_permission_denied, e); !e && i != fs::recursive_directory_iterator(); i.increment(e)) {
            if (++seen > 500) break;
            if (const auto x = i->path().extension(); x != L".lua" && x != L".txt") continue;
            const auto at = i->last_write_time(e).time_since_epoch().count();
            stamp = stamp * 31 + std::hash<long long>{}(at) + fs::hash_value(i->path());
        }
        Mods::Live& l = m.live[f.id];
        if (l.script && l.stamp == stamp && l.runs == runs) continue;
        const bool again = l.script != nullptr && l.stamp != stamp;
        l.script.reset();
        m.bridge.forget(f.id);
        l.stamp = stamp;
        l.runs = runs;
        l.told = false;
        l.script = std::make_unique<ModScript>(f, m.bridge, m.choices);
        runs ? l.script->start() : l.script->check();
        if (again && runs && l.script->runs()) chat.say(ChatLog::Channel::System, f.name + " started again: its files changed.", time);
    }
}

void App::turnMod(const std::string& id, bool on) {
    mods.choices.mods[id].on = on;
    mods.changed = true;
    mods.scanned = -9;
}

void App::restartMod(const std::string& id) {
    if (const auto l = mods.live.find(id); l != mods.live.end()) l->second.stamp = 0;
    mods.scanned = -9;
}

void App::setMod(const ModFile& f, const ModOption& o, float value) {
    mods.choices.mods[f.id].options[o.id] = value;
    mods.changed = true;
    if (const auto l = mods.live.find(f.id); l != mods.live.end() && l->second.runs) l->second.script->event("on_option", {o.id});
}

void App::modEvent(const char* name, std::vector<ModValue> values, ModScript::Fields table) {
    if (!mods.live.empty() && mods.events.size() < 500) mods.events.push_back({name, std::move(values), std::move(table)});
}

void App::modLater(std::function<void()> f) { mods.asking ? mods.later.push_back(std::move(f)) : f(); }

// In the middle of what is about to happen, and not in the next frame like the events.
bool App::askMods(const char* name, ModScript::Question& q) {
    if (!mods.played) return true;
    mods.asking++;
    bool happens = true;
    for (auto& [id, l] : mods.live)
        if (!(happens = l.script->ask(name, q))) break;
    mods.asking--;
    return happens;
}

void App::connectMods() {
    weapon.onLeave = [this](std::vector<Bullet>& bullets, bool isNew) {
        if (mods.live.empty()) return;
        const Weapon::AimError e = weapon.aimError();
        ModScript::Question q{{{"weapon", weapon.name()}, {"spread", double((e.shot + e.movement) * weapon.spreads)}, {"first", isNew}}, "bullets", {},
            {{"x", 0.}, {"y", 0.}, {"z", 0.}, {"dx", 0.}, {"dy", 0.}, {"dz", 0.}, {"damage", 1.}, {"through", false}}};
        for (const Bullet& b : bullets)
            q.list.push_back({{"x", double(b.from.x)}, {"y", double(b.from.y)}, {"z", double(b.from.z)}, {"dx", double(b.dir.x)}, {"dy", double(b.dir.y)}, {"dz", double(b.dir.z)}, {"damage", 1.}, {"through", false}});
        const auto before = bullets;
        const bool leaves = askMods("on_fire", q);
        bullets.clear();
        for (size_t k = 0; leaves && k < q.list.size(); k++) {
            const auto v = [&](size_t n) { return float(std::get<double>(q.list[k][n].second)); };
            Bullet b{{v(0), v(1), v(2)}, {v(3), v(4), v(5)}, {}};
            // one that nobody touched is the very same
            if (k < before.size() && before[k].from.x == b.from.x && before[k].from.y == b.from.y && before[k].from.z == b.from.z && before[k].dir.x == b.dir.x && before[k].dir.y == b.dir.y && before[k].dir.z == b.dir.z) b = before[k];
            const float n = std::sqrt(dot(b.dir, b.dir));
            if (n < 1e-6f) continue;
            b.dir = b.dir * (1 / n);
            b.times = std::clamp(v(6), 0.f, 1000.f);
            b.through = std::get<bool>(q.list[k][7].second);
            bullets.push_back(std::move(b));
        }
    };
    bots.onHurt = [this](const Bot& b, Hit& h) {
        if (mods.live.empty() || !mods.played) return;
        ModScript::Question q{{{"damage", double(h.damage)}, {"bot", double(&b - bots.list.data())}, {"health", double(b.life)}, {"weapon", mods.cause},
            {"headshot", h.region == Head}, {"part", std::string(h.region == Head ? "head" : h.region == Leg ? "leg" : "body")}, {"distance", double(h.dist / 100)}, {"backstab", h.backstab}}};
        if (!askMods("on_damage", q)) h.found = false;
        h.damage = std::clamp(float(std::get<double>(q.table[0].second)), 0.f, 100000.f);
    };
    bots.orders = [this](size_t which, Bot& b, Command& c, float dt) { mods.bridge.orders.follow(which, b, c, dt); };
}

// Bullets that leave from anywhere, in the frame after they are asked for.
void App::modShots() {
    const auto shots = std::exchange(mods.shots, {});
    if (!weapon.ready()) return;
    for (const ModHost::Shot& s : shots) {
        WeaponStats other;
        const WeaponStats* w = &weapon.num();
        if (const auto known = statsOf.find(s.weapon); known != statsOf.end()) {
            other = known->second;
            if (const auto c = weapon.changes.find(s.weapon); c != weapon.changes.end()) changeStats(other, c->second);
            w = &other;
        }
        std::vector<Bullet> one{{s.from, s.dir, {}}};
        one[0].times = s.damage;
        one[0].through = s.through;
        const Damage damage = w->shot.damage;
        mods.extra = true;
        mods.cause = s.weapon.empty() ? weapon.name() : s.weapon;
        weapon.shootFrom(one, w->shot.range, damage, level.world());
        mods.extra = false;
    }
}

void App::modNow(const char* name, float passed) {
    if (mods.played)
        for (auto& [id, l] : mods.live) l.script->event(name, {double(passed)});
}

// Once per frame, before anything uses the keys: what happened in the frame before, their own keys, and on_update.
void App::modKeys() {
    Mods& m = mods;
    if (time - m.scanned > 1) scanMods();
    const bool on = playing() && !ui.shopOpen && !level.isMenu && !editor && ui.captureAction < 0;
    const bool had = m.grabs;
    m.grabs = false;
    m.bridge.follow(on, test.on ? test.volume : settings.volume, dt);
    for (auto& f : std::exchange(m.later, {})) f();
    if (!on) {
        if (std::exchange(m.played, false))
            for (auto& [id, l] : m.live) l.script->release();
    } else {
        m.played = true;
        m.valid = valid;
        m.mouseX = mouseX;
        m.mouseY = mouseY;
        modNews();
        const auto events = std::exchange(m.events, {});
        for (auto& [id, l] : m.live) {
            ModScript& s = *l.script;
            for (const Mods::Event& e : events) s.event(e.name, e.values, e.table);
            for (const ModOption& o : s.file.options)
                if (o.kind == ModOption::Key) {
                    const int key = int(m.choices.value(s.file, o));
                    s.press(o.id, key > 0 && pressed[size_t(key)]);
                }
            s.update(dt);
            m.grabs |= s.grabs;
        }
    }
    m.rules = standardRules();
    for (auto& [id, l] : m.live) {
        ModScript& s = *l.script;
        if (on) joinRules(m.rules, s.rules);
        // with the buy menu open the game goes on, and who was moved by a mod waits where it is
        else if (playing() && s.rules[RuleOwnMovement] > 0) m.rules[RuleOwnMovement] = 1;
        m.changed |= std::exchange(s.keeps, false);
        if (!s.error.empty() && !std::exchange(l.told, true)) chat.say(ChatLog::Channel::Error, "The mod " + s.file.name + " stopped. " + s.error, time);
    }
    if (m.changed && time - m.wrote > 2) {
        m.wrote = time;
        m.changed = !m.choices.write(modsFolder() / "mods.txt");
    }
    // While one has the mouse, the view and the weapon stay still; and a button held since then only counts again when it is let go.
    if (m.grabs || had) mouseX = mouseY = 0;
    for (const Action a : {ActFire, ActAim, ActJump, ActPrimary, ActSecondary, ActMelee, ActLastWeapon, ActReload, ActAbilityC, ActAbilityQ, ActAbilityE, ActUltimate}) {
        m.kept[a] = valid[a] && (m.grabs || had || m.kept[a] || (m.rules[RuleNoFire] > 0 && a != ActJump));
        if (m.kept[a]) valid[a] = held[a] = clicked[a] = false;
    }
    const auto stops = std::exchange(m.stops, {});
    for (size_t a = 0; a < kActionCount; a++)
        if (stops[a] && on) valid[a] = held[a] = clicked[a] = false;
    // what they press is pressed by nobody else
    const auto presses = std::exchange(m.presses, {});
    for (size_t a = 0; a < kActionCount; a++)
        if (presses[a] && on) {
            clicked[a] = clicked[a] || (!valid[a] && !m.pressing[a]);
            valid[a] = held[a] = true;
        }
    m.pressing = presses;
    if (on) dt *= m.rules[RuleTime];  // everything from here on, and not the mods
    if (std::exchange(m.restarts, false) && on) restartMatch();
}

// What no one else tells them.
void App::modNews() {
    auto& w = mods.was;
    if (!player.onGround) w.fell = std::min(w.fell, player.vel.z);
    if (alive && w.alive) {
        if (w.onGround && !player.onGround && player.vel.z > 100) modEvent("on_jump");
        if (!w.onGround && player.onGround) modEvent("on_land", {double(-w.fell)});
    }
    if (player.onGround) w.fell = 0;
    w.onGround = player.onGround;
    w.alive = alive;
    const std::string now = hand == 2 ? "Knife" : weapon.name();
    if (now != w.weapon && !now.empty()) {
        if (!w.weapon.empty()) modEvent("on_weapon", {now});
        w.weapon = now;
    }
    const bool reloads = hand != 2 && weapon.ready() && weapon.reloading();
    if (reloads && !w.reloading) modEvent("on_reload", {now});
    w.reloading = reloads;
    w.bots.resize(bots.list.size());
    for (size_t k = 0; k < w.bots.size(); k++) {
        const char is = botsActive() && bots.list[k].alive;
        if (is && !w.bots[k]) modEvent("on_bot_spawn", {double(k)});
        w.bots[k] = is;
    }
}

BotRules App::modded(BotRules r) const {
    const ModRules& m = mods.rules;
    if (m[RuleBots] >= 0 && !drill) r.living = int(m[RuleBots]);  // a drill has its own
    r.pace *= m[RuleBotSpeed];
    r.reaction *= m[RuleBotReaction];
    r.error *= m[RuleBotSpread];
    r.finalError *= m[RuleBotSpread];
    r.respawn *= m[RuleBotRespawn];
    r.health *= m[RuleBotHealth];
    if (m[RulePeaceful] > 0) r.shootBack = false;
    return r;
}

bool App::outside() const { return alive && !bots.fallen && !editor && !level.isMenu && (mods.view || mods.rules[RuleThirdPerson] > 0); }

// After the camera of the game is in its place.
void App::modCamera() {
    Mods& m = mods;
    modNow("on_camera", dt);
    if (outside()) {
        if (m.view) {
            camera.eye = m.view->eye, camera.yaw = m.view->yaw, camera.tilt = m.view->pitch;
            if (m.view->fov > 0) camera.fovH = m.view->fov;
        }
        else {
            constexpr float kProbe = 14, kAside = 46, kOver = 18;
            const float arm = m.rules[RuleThirdPerson];
            const Vec3 ahead{std::cos(camera.yaw) * std::cos(camera.tilt), std::sin(camera.yaw) * std::cos(camera.tilt), std::sin(camera.tilt)}, right{-std::sin(camera.yaw), std::cos(camera.yaw), 0};
            const Vec3 eye = camera.eye, to = eye + right * kAside + Vec3{0, 0, kOver} - ahead * arm, d = to - eye;
            const float n = std::max(1.f, std::sqrt(dot(d, d)));
            const RayHit wall = level.world().raycast(eye, to + d * (kProbe / n), true);
            camera.eye = wall.found ? eye + d * std::max(0.f, ((n + kProbe) * wall.t - kProbe) / n) : to;
        }
    }
    if (m.shakes > .01f) {
        const float t = float(time), k = m.shakes * .0174532925f;
        camera.yaw += std::sin(t * 61) * k * .7f;
        camera.tilt += std::sin(t * 73 + 1) * k;
        m.shakes *= std::exp(-7 * dt);
    } else m.shakes = 0;
}

// From behind, the view and the eyes do not look at the same place along the same line: the shot goes to what the crosshair is on.
App::Aim App::aim() const {
    const Vec3 eye = shown.pos + Vec3{0, 0, shown.eye + shown.smooth};
    if (!outside() || mods.view) return {outside() ? eye : camera.eye, yaw, pitch};
    constexpr float kFar = 20000;
    const Vec3 ahead{std::cos(yaw) * std::cos(pitch), std::sin(yaw) * std::cos(pitch), std::sin(pitch)};
    const RayHit wall = level.world().raycast(camera.eye, camera.eye + ahead * kFar);
    float until = wall.found ? wall.t * kFar : kFar;
    if (botsActive())
        if (const Hit h = bots.aimAt(camera.eye, ahead, until, drawAlpha); h.found) until = h.dist;
    const Vec3 d = camera.eye + ahead * until - eye;
    if (dot(d, ahead) < 60) return {eye, yaw, pitch};  // closer than the body
    return {eye, std::atan2(d.y, d.x), std::atan2(d.z, std::sqrt(d.x * d.x + d.y * d.y))};
}

void App::drawMods() {
    mods.bridge.meshes.clear();
    mods.bridge.posed.reset();
    mods.bridge.pointsOf.clear();
    for (auto& [id, l] : mods.live)
        if (l.runs) l.script->draw();
    mods.bridge.showBlocks();
}

// Before the sound and the interface go.
void App::closeMods() {
    Mods& m = mods;
    for (auto& [id, l] : m.live) m.changed |= l.script->keeps;
    if (m.changed) m.choices.write(modsFolder() / "mods.txt");
    for (auto& [id, l] : m.live) m.bridge.forget(id);
    m.live.clear();
}
