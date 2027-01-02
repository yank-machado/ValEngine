#include "app/app.h"
#include "engine/assets/picture.h"
#include <algorithm>
#include <cmath>
#include <cstring>
#include <cwctype>

namespace {
    constexpr float kRadian = 57.2957795f;

    HudColor colorOf(unsigned rgba) {
        const auto part = [&](int shift) {
            const float v = float(rgba >> shift & 255) / 255;
            return v <= .04045f ? v / 12.92f : std::pow((v + .055f) / 1.055f, 2.4f);
        };
        return {part(24), part(16), part(8), float(rgba & 255) / 255};
    }

    HudArt::Face faceOf(const std::string& font) {
        return font == "title" ? HudArt::Title : font == "bold" ? HudArt::Bold : font == "medium" ? HudArt::Medium : HudArt::Regular;
    }

    // A WAV of 16 bits, of one or two channels.
    bool readWave(const std::filesystem::path& file, Variation& to) {
        std::ifstream f(file, std::ios::binary);
        std::error_code e;
        if (!f || std::filesystem::file_size(file, e) > 50'000'000 || e) return false;
        const std::vector<char> all{std::istreambuf_iterator<char>(f), {}};
        const auto number = [&](size_t at, size_t size) {
            unsigned v = 0;
            std::memcpy(&v, all.data() + at, size);
            return v;
        };
        if (all.size() < 44 || std::memcmp(all.data(), "RIFF", 4) || std::memcmp(all.data() + 8, "WAVE", 4)) return false;
        bool known = false;
        for (size_t p = 12; p + 8 <= all.size();) {
            const size_t size = number(p + 4, 4), at = p + 8;
            const size_t left = std::min(size, all.size() - at);
            if (!std::memcmp(all.data() + p, "fmt ", 4) && left >= 16) {
                to.channels = int(number(at + 2, 2));
                to.rate = int(number(at + 4, 4));
                known = number(at, 2) == 1 && number(at + 14, 2) == 16 && (to.channels == 1 || to.channels == 2) && to.rate >= 8000 && to.rate <= 96000;
            } else if (!std::memcmp(all.data() + p, "data", 4) && known) {
                to.pcm.resize(left / 2 / size_t(to.channels) * size_t(to.channels));
                std::memcpy(to.pcm.data(), all.data() + at, to.pcm.size() * 2);
                return !to.pcm.empty();
            }
            p = at + left + (left & 1);
        }
        return false;
    }

    constexpr int kBeats = 50;

    // How strong the low notes are, from 0 to 1.
    std::vector<float> bassOf(const std::filesystem::path& file) {
        const SoundTrack t = readSoundTrack(file);
        if (t.rate < kBeats || t.middle.empty()) return {};
        const size_t each = size_t(t.rate / kBeats);
        const float keeps = 1 - std::exp(-6.2831853f * 130 / float(t.rate));
        std::vector<float> r(t.middle.size() / each + 1);
        float a = 0, b = 0, top = 1e-4f;
        for (size_t k = 0; k < t.middle.size(); k++) {
            a += (t.middle[k] - a) * keeps;
            b += (a - b) * keeps;
            r[k / each] = std::max(r[k / each], std::fabs(b));
        }
        for (const float x : r) top = std::max(top, x);
        for (float& x : r) x /= top;
        return r;
    }
}

void ModBridge::forget(const std::string& mod) {
    const std::string start = "mod:" + mod + ':';
    for (auto i = sounds_.begin(); i != sounds_.end();)
        if (i->first.starts_with(start)) {
            app.sound.stop(*i->second);
            i = sounds_.erase(i);
        } else ++i;
    app.gameHud.art.disownAll(start);
    std::erase_if(models_, [&](const auto& m) { return m.first.starts_with(start); });
    std::erase_if(loops_, [&](const auto& l) {
        if (l.second->mod != mod) return false;
        app.sound.stop(l.second->sound);
        return true;
    });
    if (song_ && song_->mod == mod) song_.reset();
    std::erase_if(blocks_, [&](const auto& k) {
        if (k.second.mod != mod) return false;
        app.level.solids().dropLoose(k.first);
        return true;
    });
    if (changes_.erase(mod)) renumber();
    meshes.clear();
    posed.reset();
    pointsOf.forget();
}

double ModBridge::time() { return app.elapsed(); }
std::string ModBridge::map() { return mapTitle(app.level.name); }
ModHost::Score ModBridge::score() {
    const Scoreboard& s = app.scoreboard;
    return {s.kills, app.deaths, s.shots, s.hits, s.headshotKills, app.matchTime};
}

// A mod in a hurry does not fill the chat.
void ModBridge::say(const ModFile& who, const std::string& text) {
    if (app.time - saidAt_ > 1) saidAt_ = app.time, said_ = 0;
    if (said_++ < 5) app.chat.say(ChatLog::Channel::System, who.name + ": " + text, app.time);
}

ModHost::Player ModBridge::player() {
    Player p;
    p.pos = app.player.pos;
    p.vel = app.player.vel;
    p.drawn = app.shown.pos + Vec3{0, 0, app.shown.smooth};
    p.health = app.life;
    p.yaw = app.yaw;
    p.pitch = app.pitch;
    p.eye = app.player.pos.z + app.player.eye;
    p.alive = app.alive;
    p.onGround = app.player.onGround;
    p.crouched = app.player.height < app.settings.mov.height - 1;
    p.weapon = app.hand == 2 ? "Knife" : app.weapon.name();
    if (app.hand != 2 && app.weapon.ready()) p.aiming = app.weapon.aiming(), p.reloading = app.weapon.reloading(), p.reserve = app.weapon.reserve;
    if (app.hand != 2 && app.weapon.ready()) p.ammo = app.weapon.bullets, p.magazine = app.weapon.num().magazine;
    if (app.hand != 2 && app.weapon.ready()) {
        const Deviation d = app.weapon.recoil({horizontalSpeed(app.player) / (app.settings.mov.maxSpeed * app.weapon.num().speed), app.player.onGround,
            app.player.height < app.settings.mov.height - 1, app.weapon.aiming() > .5f});
        p.recoilYaw = d.lateral;
        p.recoilPitch = d.vertical;
        const Weapon::AimError e = app.weapon.aimError();
        p.spread = (e.shot + e.movement) * app.weapon.spreads;
    }
    return p;
}

void ModBridge::setHealth(float health) {
    if (app.alive) app.life = std::clamp(health, 1.f, kFullLife);
}

void ModBridge::hurt(float damage) {
    app.modLater([&a = app, damage] {
        if (!a.alive || a.life <= 0 || damage <= 0 || a.mods.rules[RuleInvincible] > 0) return;
        a.life -= damage;
        a.modEvent("on_hurt", {double(damage)});
        if (a.life > 0) return;
        if (a.player.rope) letGo(a.player);
        a.die(Body, {std::cos(a.yaw), std::sin(a.yaw), 0});
    });
}

void ModBridge::push(const Vec3& speed) {
    if (!app.alive) return;
    constexpr float kMost = 4000;
    ::Player& p = app.player;
    p.vel = {std::clamp(p.vel.x + speed.x, -kMost, kMost), std::clamp(p.vel.y + speed.y, -kMost, kMost), std::clamp(p.vel.z + speed.z, -kMost, kMost)};
    if (speed.z > 0) p.onGround = false;
}

void ModBridge::teleport(const Vec3& to) {
    if (!app.alive) return;
    app.player.pos = app.previousPlayer.pos = app.shown.pos = to;
    app.player.vel = {};
}

void ModBridge::look(float yaw, float pitch) {
    if (!app.alive) return;
    app.yaw = std::remainder(yaw, 6.28318531f);
    app.pitch = std::clamp(pitch, -1.553f, 1.553f);
}

std::vector<ModHost::Bot> ModBridge::bots() {
    std::vector<Bot> r;
    if (!app.botsActive()) return r;
    for (size_t i = 0; i < app.bots.list.size(); i++) {
        const ::Bot& b = app.bots.list[i];
        if (!b.alive) continue;
        const AgentBody* body = app.botRenderer.agents.at(b.agent);
        Bot o;
        o.id = int(i);
        o.pos = b.j.pos;
        o.head = b.j.pos + Vec3{0, 0, app.bots.head(b)};
        o.vel = b.j.vel;
        o.health = b.life;
        o.yaw = b.yaw;
        o.sees = b.seesPlayer;
        o.arrived = orders.arrived(i, b);
        o.name = body ? app.nameOf(body->file) : "Bot";
        o.weapon = gunName(b.gun);
        r.push_back(std::move(o));
    }
    return r;
}

void ModBridge::hurtBot(int id, float damage) {
    if (app.mods.asking) return app.modLater([this, id, damage] { hurtBot(id, damage); });
    if (!app.botsActive() || id < 0 || size_t(id) >= app.bots.list.size() || !app.bots.list[size_t(id)].alive || damage <= 0) return;
    const Vec3 d = app.bots.list[size_t(id)].j.pos - app.player.pos;
    const Hit h = app.bots.harm(size_t(id), damage, d * (1 / std::max(1.f, std::sqrt(dot(d, d)))));
    if (!h.killed) return;
    app.scoreboard.kill(h);
    Weapon::match.victim = app.botRenderer.agents.portrait(h.agent);
    app.celebrateKill(app.weapon);
    app.feedKill(h, app.weapon.name(), false);
    app.narrateKill(h, false);
}

bool ModBridge::clear(const Vec3& from, const Vec3& to) { return !app.level.world().raycast(from, to).found; }

bool ModBridge::onScreen(const Vec3& p, float& x, float& y) {
    float m[16];
    cameraMatrix(app.viewCamera(), app.renderer.aspect(), m);
    const float w = m[12] * p.x + m[13] * p.y + m[14] * p.z + m[15];
    if (w < 10) return false;
    x = (1 + (m[0] * p.x + m[1] * p.y + m[2] * p.z + m[3]) / w) * width() / 2;
    y = (1 - (m[4] * p.x + m[5] * p.y + m[6] * p.z + m[7]) / w) * 540;
    return true;
}

namespace {
    const std::map<std::string, Action> kNames{{"forward", ActForward}, {"back", ActBack}, {"left", ActLeft}, {"right", ActRight}, {"jump", ActJump}, {"crouch", ActCrouch},
        {"walk", ActWalk}, {"fire", ActFire}, {"aim", ActAim}, {"reload", ActReload}, {"use", ActUse}, {"inspect", ActInspect}, {"primary", ActPrimary},
        {"secondary", ActSecondary}, {"melee", ActMelee}, {"last_weapon", ActLastWeapon}, {"ability1", ActAbilityC}, {"ability2", ActAbilityQ},
        {"signature", ActAbilityE}, {"ultimate", ActUltimate}};
}

void ModBridge::press(const std::string& action) {
    if (const auto a = kNames.find(action); a != kNames.end()) app.mods.presses[a->second] = true;
}

void ModBridge::stop(const std::string& action) {
    if (const auto a = kNames.find(action); a != kNames.end()) app.mods.stops[a->second] = true;
}

bool ModBridge::down(const std::string& action) {
    const auto a = kNames.find(action);
    return a != kNames.end() && app.mods.valid[a->second];
}

std::string ModBridge::keyOf(const std::string& action) {
    const auto a = kNames.find(action);
    if (a == kNames.end()) return {};
    const auto& keys = app.settings.keys.t[a->second];
    return keyName(keys[0] ? keys[0] : keys[1]);
}

void ModBridge::mouse(float& x, float& y, int& wheel) {
    x = float(app.mods.mouseX);
    y = float(app.mods.mouseY);
    wheel = int(app.pressed[size_t(kWheelUp)]) - int(app.pressed[size_t(kWheelDown)]);
}

// Read once, and kept until the mod goes; null when it cannot be played.
SoundEvent* ModBridge::soundOf(const ModFile& who, const std::filesystem::path& file) {
    const std::string key = "mod:" + who.id + ':' + file.string();
    if (const auto known = sounds_.find(key); known != sounds_.end()) return known->second.get();
    SoundVoice v;
    v.variations.resize(1);
    if (!readWave(file, v.variations[0])) return nullptr;
    auto fresh = std::make_unique<SoundEvent>();
    fresh->voices.push_back(std::move(v));
    return (sounds_[key] = std::move(fresh)).get();
}

bool ModBridge::sound(const ModFile& who, const std::filesystem::path& file, float volume) {
    SoundEvent* e = soundOf(who, file);
    if (e && app.hasSound) app.sound.play(*e, 0, false, volume);
    return e != nullptr;
}

// Fades in a straight line until 60 m, and comes from its side.
bool ModBridge::soundAt(const ModFile& who, const std::filesystem::path& file, const Vec3& at, float volume) {
    SoundEvent* e = soundOf(who, file);
    if (!e || !app.hasSound) return e != nullptr;
    const Vec3 d = at - app.camera.eye;
    const float away = std::sqrt(dot(d, d)), heard = volume * std::max(0.f, 1 - away / 6000);
    if (heard > .01f) app.sound.playDistant(*e, {{heard}}, away, app.sideOf(at, app.camera.eye));
    return true;
}

float ModBridge::fps() { return app.averageFps; }
void ModBridge::restart() { app.mods.restarts = true; }  // not in the middle of the code of a mod

void ModBridge::send(const ModFile& who, const std::string& name, const ModValue& value) { app.modEvent("on_message", {name, value, who.id}); }

::Bot* ModBridge::bot(int id) {
    if (!app.botsActive() || id < 0 || size_t(id) >= app.bots.list.size() || !app.bots.list[size_t(id)].alive) return nullptr;
    return &app.bots.list[size_t(id)];
}

bool ModBridge::setBotHealth(int id, float health) {
    ::Bot* b = bot(id);
    if (b) b->life = health;
    return b != nullptr;
}

void ModBridge::pushBot(int id, const Vec3& speed) {
    ::Bot* b = bot(id);
    if (!b) return;
    constexpr float kMost = 4000;
    b->j.vel = {std::clamp(b->j.vel.x + speed.x, -kMost, kMost), std::clamp(b->j.vel.y + speed.y, -kMost, kMost), std::clamp(b->j.vel.z + speed.z, -kMost, kMost)};
    if (speed.z > 0) b->j.onGround = false;
}

void ModBridge::teleportBot(int id, const Vec3& to) {
    if (::Bot* b = bot(id)) b->j.pos = b->ant.pos = to, b->j.vel = {};
}

void ModBridge::stunBot(int id, float seconds) {
    if (::Bot* b = bot(id)) b->dazed = seconds;
}

int ModBridge::aimedBot(float& distance) {
    if (!app.botsActive() || !app.alive) return -1;
    const float cp = std::cos(app.pitch);
    const Vec3 eye = app.player.pos + Vec3{0, 0, app.player.eye}, ahead{std::cos(app.yaw) * cp, std::sin(app.yaw) * cp, std::sin(app.pitch)};
    constexpr float kFar = 20000;
    const RayHit wall = app.level.world().raycast(eye, eye + ahead * kFar);
    size_t which = 0;
    const Hit h = app.bots.aimAt(eye, ahead, wall.found ? wall.t * kFar : kFar, 1, &which);
    distance = h.dist;
    return h.found ? int(which) : -1;
}

std::vector<std::string> ModBridge::weapons() {
    std::vector<std::string> r;
    for (const auto& w : catalog()) r.emplace_back(w.name);
    return r;
}

bool ModBridge::giveWeapon(const std::string& name) {
    if (!findWeapon(name) || !app.alive || !app.hasWeapons || app.request.reading || !App::isCurrent(app.weaponFile(name))) return false;
    app.modLater([&a = app, name] {
        const std::string color = a.skinInUse[name];
        const Skin* skin = a.findSkin(name, color);
        a.weapon.refill(name);
        a.use(name, skin && App::isCurrent(skinFile(a.dataFolder, *skin), "TRAt") ? color : "");
    });
    return true;
}

ModHost::Numbers ModBridge::stats(const std::string& weapon) {
    const auto known = app.statsOf.find(weapon);
    if (known == app.statsOf.end()) return {};
    WeaponStats w = known->second;
    for (const auto& [mod, all] : changes_)
        if (const auto c = all.find(weapon); c != all.end()) ::changeStats(w, c->second);
    return plainStats(w);
}

bool ModBridge::changesStat(const std::string& name) { return ::changesStat(name); }

void ModBridge::changeStats(const ModFile& who, const std::string& weapon, const Numbers& to) {
    changes_[who.id][weapon] = to;
    renumber();
}

// What the mods change is joined, and the last one wins where two want the same.
void ModBridge::renumber() {
    app.modLater([this] {
        app.weapon.changes.clear();
        for (const auto& [mod, all] : changes_)
            for (const auto& [weapon, to] : all)
                for (const auto& [name, v] : to) app.weapon.changes[weapon][name] = v;
        app.weapon.renumber();
    });
}

bool ModBridge::shoot(const Shot& s) {
    if (!s.weapon.empty() && !app.statsOf.contains(s.weapon)) return false;
    constexpr size_t kMost = 128;
    if (app.mods.shots.size() < kMost) app.mods.shots.push_back(s);
    return true;
}

static std::optional<BotGun> gunCalled(const std::string& name) {
    for (int g = 0; g < kBotGuns; g++)
        if (name == gunName(BotGun(g))) return BotGun(g);
    return {};
}

int ModBridge::callBot(const Call& c) {
    if (!app.botsActive() || app.drill) return -1;
    return app.bots.call(c.at, c.yaw, gunCalled(c.weapon), c.health, app.player);
}

void ModBridge::dismissBot(int id) {
    if (bot(id)) app.bots.dismiss(size_t(id));
}

bool ModBridge::armBot(int id, const std::string& weapon) {
    ::Bot* b = bot(id);
    const auto gun = gunCalled(weapon);
    if (b && gun) b->gun = *gun;
    return b && gun;
}

bool ModBridge::order(int id, const Order* o) {
    ::Bot* b = bot(id);
    if (!b || app.drill) return false;
    const bool known = app.ways.valid() && app.ways.wait_for(std::chrono::seconds(0)) == std::future_status::ready;
    return orders.give(size_t(id), *b, o, known ? app.ways.get().get() : nullptr, app.level.world());
}

std::vector<std::string> ModBridge::bones() { return app.bots.skeleton.names; }

// id -1: of the body of the player, which is there when it is seen from outside.
std::optional<Matrix> ModBridge::bone(int id, const std::string& name) {
    const ::Bot* b = id < 0 ? app.outside() && app.bots.standing ? &*app.bots.standing : nullptr : bot(id);
    const auto& names = app.bots.skeleton.names;
    const auto n = std::find(names.begin(), names.end(), name);
    if (!b || n == names.end()) return {};
    return app.bots.bones(*b, app.drawAlpha)[size_t(n - names.begin())];
}

int ModBridge::block(const ModFile& who, int id, const Block& b) {
    if (!id) {
        if (blocks_.size() >= size_t(kBlocks)) return 0;
        id = nextBlock_++;
    }
    blocks_[id] = {who.id, b};
    World& w = app.level.solids();
    if (b.stops == b.Nothing) return w.dropLoose(id), id;
    std::array<Vec3, 8> corners;
    for (int k = 0; k < 8; k++)
        corners[size_t(k)] = transformPoint({(k & 1 ? .5f : -.5f) * b.size.x, (k & 2 ? .5f : -.5f) * b.size.y, k & 4 ? b.size.z : 0.f}, b.place);
    return w.setLoose(id, corners, int(b.stops)), id;
}

const ModHost::Block* ModBridge::blockOf(const ModFile& who, int id) {
    const auto b = blocks_.find(id);
    return b == blocks_.end() || b->second.mod != who.id ? nullptr : &b->second.block;
}

void ModBridge::dropBlock(const ModFile& who, int id) {
    if (!blockOf(who, id)) return;
    app.level.solids().dropLoose(id);
    blocks_.erase(id);
}

// A cube of 1 cm, over its base.
static ModMesh cubeMesh(bool shines) {
    ModMesh m;
    if (shines) m.glows.push_back({"block", 1});
    for (int axis = 0; axis < 3; axis++)
        for (int side = 0; side < 2; side++) {
            const uint32_t from = uint32_t(m.v.size());
            for (int k = 0; k < 4; k++) {
                float p[3]{}, n[3]{};
                p[axis] = float(side);
                p[(axis + 1) % 3] = float(k & 1);
                p[(axis + 2) % 3] = float(k >> 1);
                n[axis] = side ? 1.f : -1.f;
                m.v.push_back({{p[0] - .5f, p[1] - .5f, p[2]}, {n[0], n[1], n[2]}, {1, 1, 1}, .8f, 0, shines ? 1u : 0u});
            }
            for (const uint32_t k : {0u, 1u, 2u, 2u, 1u, 3u}) m.i.push_back(from + k);
        }
    return m;
}

void ModBridge::showBlocks() {
    if (blocks_.empty()) return;
    if (!cube_) cube_ = meshView.load(app.renderer.dev(), cubeMesh(false)), lamp_ = meshView.load(app.renderer.dev(), cubeMesh(true));
    for (const auto& [id, s] : blocks_) {
        const Block& b = s.block;
        if (b.hidden || !cube_ || !lamp_) continue;
        MeshView::Item i;
        i.what = b.glow > 0 ? lamp_ : cube_;
        i.place = Matrix{b.size.x, 0, 0, 0, 0, b.size.y, 0, 0, 0, 0, b.size.z, 0, 0, 0, 0, 1} * b.place;
        i.tint = b.color;
        i.glow[0] = b.glow;
        meshes.push_back(std::move(i));
    }
}

void ModBridge::setAmmo(int magazine, int reserve) {
    if (!app.weapon.ready()) return;
    if (magazine >= 0) app.weapon.bullets = magazine;
    if (reserve >= 0) app.weapon.reserve = reserve;
}

void ModBridge::drive(const Vec3& pos, const Vec3& vel, bool onGround) {
    if (!app.alive || !app.ownMovement()) return;
    ::Player& p = app.player;
    p.pos = pos;
    p.vel = vel;
    p.onGround = onGround;
    p.peakFeet = pos.z;
    p.smooth = p.smoothSpeed = 0;
}

float ModBridge::between() { return float(app.stepTime / kStep); }

void ModBridge::pose(const Matrix& place, const ModPose& p) { posed = {place, p}; }

std::string ModBridge::mesh(const ModFile& who, const std::string& name, const std::filesystem::path& file, const Matrix& place, const ModLook& look) {
    const std::string key = "mod:" + who.id + ':' + name;
    auto known = models_.find(key);
    if (known == models_.end()) {
        known = models_.emplace(key, Model{}).first;
        known->second.reading = std::async(std::launch::async, [file, folder = who.folder] {
            Read r;
            readMesh(file, [&](const std::string& other) { return modPath(folder, other); }, r.mesh, r.error);
            return r;
        });
    }
    Model& m = known->second;
    if (m.reading.valid()) {
        // a big one takes longer than a frame: the game goes on, and it shows up when it is ready.
        if (m.reading.wait_for(std::chrono::seconds(0)) != std::future_status::ready) return {};
        Read r = m.reading.get();
        m.error = std::move(r.error);
        if (m.error.empty() && !(m.loaded = meshView.load(app.renderer.dev(), std::move(r.mesh)))) m.error = "the video card refused it";
    }
    if (!m.loaded) return m.error;
    MeshView::Item i;
    i.what = m.loaded;
    i.place = place;
    i.tint = look.tint;
    i.on = look.on;
    if (!look.part.empty() && (i.part = m.loaded->mesh.part(look.part)) < 0) return "there is no part called \"" + look.part + "\" in it";
    for (size_t k = 0; k < m.loaded->mesh.glows.size(); k++) i.glow[k] = m.loaded->mesh.glows[k].strength;
    for (const auto& [material, strength] : look.glow)
        if (const int g = m.loaded->mesh.glow(material); g >= 0) i.glow[size_t(g)] = strength;
        else return "no material called \"" + material + "\" has light (Ke) in it";
    meshes.push_back(std::move(i));
    return {};
}

void ModBridge::shadow(const Matrix& place, float dark) {
    MeshView::Item i;
    i.place = place;
    i.shadow = dark;
    meshes.push_back(std::move(i));
}

int ModBridge::points(const ModFile&, const PointSource& from, std::shared_ptr<Points>& out) { return pointsOf.make(from, out); }
bool ModBridge::onBody(const Points& p, float spread, std::vector<Spot>& out) { return pointsOf.posed(p, spread, out); }
void ModBridge::pieces(Pieces&& p) { pointsOf.pieces.push_back(std::move(p)); }
bool ModBridge::whole(const std::shared_ptr<Points>& p, const Vec3& at) { return pointsOf.whole(p, at); }

ModHost::Object ModBridge::object(const Vec3& from, const Vec3& to) {
    if (!app.level.hasMap) return {};
    const Vec3 d = to - from;
    const float n = std::sqrt(dot(d, d));
    if (n < 1) return {};
    const RayHit wall = app.level.world().raycast(from, to);
    float until = wall.found ? wall.t * n + 45 : n;  // the collision is simpler than what is seen
    const int k = pointsOf.objects.aim(from, d * (1 / n), until);
    if (k < 0) return {};
    const MapProps::Prop& p = pointsOf.objects.list[size_t(k)];
    return {k, pointsOf.objects.base(k), p.high - p.low};
}

int ModBridge::doubting() { return app.bots.doubting(); }

int ModBridge::loop(const ModFile& who, const std::filesystem::path& file) {
    constexpr int kMost = 32;
    if (std::count_if(loops_.begin(), loops_.end(), [&](const auto& l) { return l.second->mod == who.id; }) >= kMost) return 0;
    const SoundEvent* known = soundOf(who, file);
    if (!known) return 0;
    auto l = std::make_unique<Loop>();
    l->mod = who.id;
    SoundVoice v = known->voices[0];
    v.recovery = float(v.variations[0].pcm.size()) / float(v.variations[0].channels * v.variations[0].rate);
    v.times = 0;
    l->sound.voices.push_back(std::move(v));
    loops_[nextLoop_] = std::move(l);
    return nextLoop_++;
}

void ModBridge::shapeLoop(const ModFile& who, int id, float volume, float pitch) {
    const auto l = loops_.find(id);
    if (l == loops_.end() || l->second->mod != who.id) return;
    Loop& o = *l->second;
    o.volume = volume;
    o.pitch = pitch;
    if (!app.hasSound) return;
    if (!std::exchange(o.sounds, true)) app.sound.play(o.sound, 0, true);
    app.sound.shape(o.sound, {volume}, {1200 * std::log2(pitch)});
}

void ModBridge::hush(Loop& l) {
    if (std::exchange(l.sounds, false)) app.sound.stop(l.sound);
}

void ModBridge::endLoop(const ModFile& who, int id) {
    const auto l = loops_.find(id);
    if (l == loops_.end() || l->second->mod != who.id) return;
    hush(*l->second);
    loops_.erase(l);
}

void ModBridge::playMusic(const ModFile& who, const std::filesystem::path& file) {
    if (file.empty()) {
        if (song_ && song_->mod == who.id) song_.reset();
        return;
    }
    if (!song_) song_ = std::make_unique<Song>();
    Song& s = *song_;
    s.mod = who.id;
    s.error.clear();
    s.bass.clear();
    s.open = s.paused = false;
    std::wstring kind = file.extension().wstring();
    for (wchar_t& c : kind) c = wchar_t(std::towlower(c));
    std::error_code e;
    if (kind != L".mp3" && kind != L".m4a" && kind != L".wav" && kind != L".flac") s.error = "music is an MP3, an M4A, a FLAC or a WAV";
    else if (!std::filesystem::exists(file, e)) s.error = "the file is not there";
    else if (!s.started && !s.player.init(app.renderer.dev(), s.error)) return;
    if (!s.error.empty()) return;
    s.started = s.open = true;
    s.player.open(file, true);
    s.listening = std::async(std::launch::async, bassOf, file);
}

void ModBridge::shapeMusic(const ModFile& who, float volume, bool paused) {
    if (song_ && song_->mod == who.id) song_->volume = volume, song_->paused = paused;
}

ModHost::Music ModBridge::music(const ModFile& who) {
    if (!song_ || song_->mod != who.id) return {};
    const Song& s = *song_;
    if (!s.open) return {.error = s.error};
    return {s.player.isPlaying(), s.player.hasEnded(), s.player.time(), s.player.duration(), s.beat, s.player.error()};
}

void ModBridge::follow(bool playing, float volume, float dt) {
    // a loop stops with the game, and its mod shapes it again in the next step
    if (!playing)
        for (auto& [id, l] : loops_) hush(*l);
    if (!song_ || !song_->open) return;
    Song& s = *song_;
    if (s.listening.valid() && s.listening.wait_for(std::chrono::seconds(0)) == std::future_status::ready) s.bass = s.listening.get();
    s.player.update(false);
    float wants = 0;
    if (s.player.error().empty() && s.player.isReady()) {
        const bool plays = playing && !s.paused && !s.player.hasEnded();
        if (plays != s.player.isPlaying()) plays ? s.player.play() : s.player.pause();
        s.player.setVolume(volume * s.volume);
        const size_t k = size_t(std::max(0., s.player.time()) * kBeats);
        if (plays && k < s.bass.size()) wants = std::pow(s.bass[k], 1.4f);
    }
    s.beat += (wants - s.beat) * std::min(1.f, dt * (wants > s.beat ? 45.f : 14.f));
}

ModHost::Touch ModBridge::touch(const Vec3& feet, float radius, float height) {
    const GroundContact c = app.level.world().deeper(feet, radius, height);
    return {c.found && c.background > 0, c.background, c.n};
}

ModHost::Ray ModBridge::ray(const Vec3& from, const Vec3& to, bool solid) {
    const RayHit h = app.level.world().raycast(from, to, solid);
    if (!h.found) return {};
    const Vec3 d = to - from;
    return {true, from + d * h.t, dot(h.n, d) > 0 ? h.n * -1 : h.n};
}

void ModBridge::effect(bool blood, const Vec3& at) {
    if (app.impacts.isReady()) app.impacts.body(at, {0, 0, -1}, 0, false, blood, 1000, 1);
}

ModHost::View ModBridge::view() { return {app.camera.eye, app.camera.yaw, app.camera.tilt, app.camera.fovH}; }

void ModBridge::setView(const View* v) {
    app.mods.view.reset();
    if (v) app.mods.view = *v;
}

void ModBridge::shake(float strength) { app.mods.shakes = std::max(app.mods.shakes, strength); }

bool ModBridge::rawDown(int key) { return key > 0 && key < kKeyCount && app.pressed[size_t(key)]; }

bool ModBridge::cue(const std::string& name) {
    static const std::map<std::string, MenuKit::Cue> kCues{{"hover", HudArt::SubtabHover}, {"click", HudArt::MenuClick}, {"open", HudArt::ShopOpen}, {"close", HudArt::ShopClose}, {"equip", HudArt::SkinEquip}};
    const auto c = kCues.find(name);
    if (c == kCues.end()) return false;
    app.say(c->second);
    return true;
}

float ModBridge::width() { return app.gameHud.art.ready() && app.gameHud.art.width() > 0 ? app.gameHud.art.width() : 1920; }

float ModBridge::textWidth(const std::string& text, const ModPaint& p) { return app.gameHud.art.measure(faceOf(p.font), p.size, text).x; }

// x is where align says; y, the middle of the letters
void ModBridge::text(const std::string& text, float x, float y, const ModPaint& p) {
    HudArt& art = app.gameHud.art;
    const float wide = textWidth(text, p);
    art.centered(faceOf(p.font), p.size, {x + (p.align == 1 ? 0 : p.align ? -wide / 2 : wide / 2), y}, text, colorOf(p.color), {0, 0, 0, .35f * float(p.color & 255) / 255});
}

void ModBridge::rect(float x, float y, float w, float h, const ModPaint& p) {
    HudArt& art = app.gameHud.art;
    const float u = art.unit();
    const ImVec2 from{x * u, y * u}, to{(x + w) * u, (y + h) * u};
    if (p.thick > 0) art.list()->AddRect(from, to, colorOf(p.color).packed(), p.round * u, 0, p.thick * u);
    else if (p.color2) art.list()->AddRectFilledMultiColor(from, to, colorOf(p.color).packed(), colorOf(p.color).packed(), colorOf(p.color2).packed(), colorOf(p.color2).packed());
    else if (p.round > 0) art.list()->AddRectFilled(from, to, colorOf(p.color).packed(), p.round * u);
    else art.rect({x, y}, {w, h}, colorOf(p.color));
}

void ModBridge::circle(float x, float y, float r, const ModPaint& p) {
    HudArt& art = app.gameHud.art;
    const float u = art.unit();
    if (p.thick > 0) art.list()->AddCircle({x * u, y * u}, r * u, colorOf(p.color).packed(), 0, p.thick * u);
    else art.list()->AddCircleFilled({x * u, y * u}, r * u, colorOf(p.color).packed());
}

void ModBridge::polygon(const std::vector<float>& xy, const ModPaint& p) {
    HudArt& art = app.gameHud.art;
    std::vector<ImVec2> points;
    for (size_t k = 0; k + 1 < xy.size(); k += 2) points.push_back({xy[k] * art.unit(), xy[k + 1] * art.unit()});
    if (p.thick > 0) art.list()->AddPolyline(points.data(), int(points.size()), colorOf(p.color).packed(), ImDrawFlags_Closed, p.thick * art.unit());
    else art.list()->AddConcavePolyFilled(points.data(), int(points.size()), colorOf(p.color).packed());
}

void ModBridge::arc(float x, float y, float r, float from, float to, const ModPaint& p) {
    HudArt& art = app.gameHud.art;
    ImDrawList* l = art.list();
    const float u = art.unit();
    l->PathClear();
    l->PathArcTo({x * u, y * u}, r * u, (from - 90) / kRadian, (to - 90) / kRadian, std::clamp(int(std::abs(to - from) / 1.6f), 4, 200));
    l->PathStroke(colorOf(p.color).packed(), 0, std::max(1.f, (p.thick > 0 ? p.thick : 2) * u));
}

void ModBridge::line(float x1, float y1, float x2, float y2, const ModPaint& p) {
    HudArt& art = app.gameHud.art;
    const float u = art.unit();
    art.list()->AddLine({x1 * u, y1 * u}, {x2 * u, y2 * u}, colorOf(p.color).packed(), std::max(1.f, (p.thick > 0 ? p.thick : 2) * u));
}

bool ModBridge::image(const ModFile& who, const std::string& name, const std::filesystem::path& file, float x, float y, float w, float h, const ModPaint& p) {
    HudArt& art = app.gameHud.art;
    const std::string key = file.empty() ? name : "mod:" + who.id + ':' + name;
    if (!file.empty() && !art.owns(key)) {
        constexpr int kMost = 2048;
        const auto read = readPicture(file, kMost);
        if (!read) return false;
        try {
            art.own(key, {createTextures(app.renderer.dev(), {*read})[0], false, float(read->w), float(read->h)});
        } catch (const std::exception&) { return false; }
    }
    if (p.angle != 0) art.tilted(art.find(key), {x + w / 2, y + h / 2}, {w, h}, p.angle / kRadian, colorOf(p.color));
    else art.image(art.find(key), {x, y}, {w, h}, colorOf(p.color));
    return true;
}
