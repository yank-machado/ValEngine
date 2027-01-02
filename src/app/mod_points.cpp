#include "app/app.h"
#include "engine/render/model_points.h"
#include <algorithm>
#include <cmath>

using Source = ModHost::PointSource;

struct ModPoints::Thing : ModHost::Points {
    Source::Kind kind = Source::Player;
    std::shared_ptr<const AgentBody> body;
    int object = -1, map = 0;
    int gun = -1, reading = 0;  // reading: of a weapon with its skin; 0: the one that the bots hold
    Weapon::Look look;
    Matrix lies{};
};

namespace {
    constexpr float kBodyCell = 3;
    Matrix moved(const Vec3& p) { return {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, p.x, p.y, p.z, 1}; }

    std::vector<SkinPoint> pointsOfBody(ID3D11DeviceContext* x, const AgentBody& a) {
        std::vector<SkinPoint> r = pointsOf(x, a.model, kBodyCell);
        std::erase_if(r, [&](const SkinPoint& p) {
            const size_t m = size_t(p.material);
            return m >= a.mat.size() || !a.mat[m].mode || (m < a.pin.size() && a.pin[m].exists && a.pin[m].blend > 1);
        });
        return r;
    }

    std::pair<Vec3, Vec3> bounds(const std::vector<SkinPoint>& points) {
        Vec3 low{1e9f, 1e9f, 1e9f}, high = low * -1;
        for (const SkinPoint& p : points) {
            low = {std::min(low.x, p.p.x), std::min(low.y, p.p.y), std::min(low.z, p.p.z)};
            high = {std::max(high.x, p.p.x), std::max(high.y, p.p.y), std::max(high.z, p.p.z)};
        }
        return {low, high};
    }

    bool take(ModHost::Points& t, std::vector<SkinPoint> points) {
        t.list = onePerCell(std::move(points));
        if (t.list.size() < 20 || t.list.size() > size_t(ModScript::kPieces)) return false;
        const auto [low, high] = bounds(t.list);
        t.size = high - low;
        return true;
    }
}

int ModPoints::make(const Source& from, std::shared_ptr<ModHost::Points>& out) {
    if (!app.level.hasMap) return -1;
    if (from.kind == Source::Weapon) return makeWeapon(from.name, out);
    auto t = std::make_shared<Thing>();
    t->kind = from.kind;
    t->map = map_;
    if (from.kind == Source::Object) {
        if (from.id < 0 || size_t(from.id) >= objects.list.size()) return -1;
        t->object = from.id;
        if (!take(*t, objects.points(from.id))) return -1;
    } else {
        int agent = AgentPool::kPlayer;
        if (from.kind == Source::Bot) {
            if (from.id < 0 || size_t(from.id) >= app.bots.list.size()) return -1;
            agent = app.bots.list[size_t(from.id)].agent;
        }
        t->body = app.botRenderer.agents.share(agent);
        if (!t->body) return 0;
        if (!take(*t, pointsOfBody(app.renderer.ctx(), *t->body))) return -1;
    }
    out = std::move(t);
    return 1;
}

// The one with the skin of the loadout is read first. Without its file, the one that the bots hold.
int ModPoints::makeWeapon(const std::string& name, std::shared_ptr<ModHost::Points>& out) {
    int which = -1;
    for (int k = 0; k < kBotGuns; k++)
        if (gunName(BotGun(k)) == name) which = k;
    if (which < 0) return -1;
    auto t = std::make_shared<Thing>();
    t->kind = Source::Weapon;
    t->map = map_;
    t->gun = which;
    if (reads_ != name) {
        if (!opened_) {
            std::string e;
            opened_ = weapon_.init(app.renderer, e);
            weapon_.silent = true;
            weapon_.keeps = 2;
            weapon_.cell = BotRenderer::kGunCell;
        }
        reads_.clear();
        if (opened_ && app.isCurrent(app.weaponFile(name))) {
            const auto worn = app.skinInUse.find(name);
            const Skin* k = worn == app.skinInUse.end() || worn->second.empty() ? nullptr : app.findSkin(name, worn->second);
            const bool has = k && app.isCurrent(skinFile(app.dataFolder, *k), "TRAt");
            weapon_.ask(app.renderer, name, app.weaponFile(name).wstring(), has ? skinFile(app.dataFolder, *k).wstring() : L"");
            reads_ = name;
            return 0;
        }
    } else {
        std::string e;
        const int r = weapon_.receive(app.sound, e);
        if (r == 0) return 0;
        reads_.clear();
        if (r > 0) {
            // on its side, across the view, with the side that the Collection shows up
            const float cy = std::cos(app.yaw), sy = std::sin(app.yaw);
            Matrix at{0, 0, -1, 0, -sy, cy, 0, 0, cy, sy, 0, 0, 0, 0, 0, 1};
            Weapon::Look l = weapon_.surface(app.renderer, at);
            const auto [low, high] = bounds(l.points);
            const Vec3 off{-(low.x + high.x) / 2, -(low.y + high.y) / 2, -low.z};
            for (SkinPoint& p : l.points) p.p = p.p + off;
            read_++;
            if (take(*t, std::move(l.points))) {
                at[12] = off.x, at[13] = off.y, at[14] = off.z;
                l.points.clear();
                t->look = std::move(l);
                t->lies = at;
                t->reading = read_;
                out = std::move(t);
                return 1;
            }
        }
    }
    const float c = -std::sin(app.yaw), n = std::cos(app.yaw);
    ID3D11DeviceContext* x = app.renderer.ctx();
    t->lies = app.botRenderer.lying(x, BotGun(which)) * Matrix{c, n, 0, 0, -n, c, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
    if (!take(*t, app.botRenderer.gunPoints(x, BotGun(which), t->lies))) return -1;
    out = std::move(t);
    return 1;
}

bool ModPoints::stillThere(const Thing& t) const { return t.kind != Source::Object || (t.map == map_ && size_t(t.object) < objects.list.size()); }

void ModPoints::forget() {
    clear();
    reads_.clear();
    read_++;
    if (opened_) weapon_.forget();
    suns_.clear();
}

void ModPoints::newMap() {
    map_++;
    clear();
}

bool ModPoints::posed(const ModHost::Points& p, float open, std::vector<ModHost::Spot>& out) {
    const Thing& t = static_cast<const Thing&>(p);
    if (!t.body) return false;
    spread = open;
    if (!app.bots.standing) app.standBody(0);  // the first image it is asked for; the next ones move on from it
    if (!app.bots.standing) return false;
    app.bots.bare = open;
    Bot& me = *app.bots.standing;
    const int was = std::exchange(me.body, t.body->body);
    std::vector<Matrix> bones = app.bots.bones(me, 1);
    me.body = was;
    for (Matrix& m : bones) m[12] -= me.j.pos.x, m[13] -= me.j.pos.y, m[14] -= me.j.pos.z;
    const BoneMatrices skin = app.botRenderer.skin(*t.body, bones);
    for (const auto& [at, q] : onBones(t.list, skin)) out.push_back({at, q});
    return true;
}

bool ModPoints::whole(const std::shared_ptr<ModHost::Points>& p, const Vec3& at) {
    auto t = std::static_pointer_cast<Thing>(p);
    if (t->body) return false;
    if (stillThere(*t)) wholes_.push_back({std::move(t), at});
    return true;
}

void ModPoints::beforeMap() {
    app.scene.copy = {};
    for (const Whole& w : wholes_)
        if (w.what->kind == Source::Object) app.scene.copy = {objects.list[size_t(w.what->object)].piece, w.at - objects.base(w.what->object)};
}

void ModPoints::draw(const Camera& view, const Light& light, ID3D11ShaderResourceView* reflection, float dt) {
    if (pieces.empty() && wholes_.empty()) return;
    const Level& level = app.level;
    if (!std::exchange(asked3d_, true)) {
        std::string error;
        if (!view_.init(app.renderer.dev(), error)) app.chat.say(ChatLog::Channel::Warning, "The pieces of the mods cannot be drawn: " + error, app.time);
    }
    // the light where they are, without a jump when it goes into the shade
    size_t turn = 0;
    const auto lit = [&](const Vec3& middle) {
        if (turn >= suns_.size()) suns_.emplace_back();
        Sun& s = suns_[turn++];
        const Vec3 off = middle - s.from;
        if (const float far2 = dot(off, off); far2 > 25 * 25) {
            s.seen = level.hasSun() && level.world().raycast(middle, middle + level.map.sun * 30000).found ? 0.f : 1.f;
            s.from = middle;
            if (far2 > 300 * 300) s.now = s.seen;
        }
        return s.now += (s.seen - s.now) * std::min(1.f, dt * 8);
    };
    const auto airAt = [&](const Vec3& middle) { return level.air.at(middle + Vec3{0, 0, AirLight::kAboveFeet - 90}); };
    for (const Whole& w : wholes_) {
        const Thing& t = *w.what;
        if (t.kind != Source::Weapon) continue;
        const Matrix at = t.lies * moved(w.at);
        const Vec3 middle = w.at + Vec3{0, 0, 90};
        const float sun = lit(middle);
        if (!t.reading) app.botRenderer.drawLoose(app.renderer, BotGun(t.gun), at, view, light, level.map.sun, sun, level.air, reflection);
        else if (t.reading == read_) weapon_.lay(app.renderer, view, light, airAt(middle), sun, level.map.sun, at, dt);
    }
    if (!view_.isReady()) return;
    PieceView::Frame v;
    v.cam = view;
    v.light = light;
    v.sun = level.map.sun;
    v.time = float(app.time - app.startTime);
    for (const ModHost::Pieces& p : pieces) {
        const Thing* t = static_cast<const Thing*>(p.model.get());
        if (p.list.empty() || (t && !stillThere(*t))) continue;
        Vec3 middle;
        for (const ModHost::Piece& k : p.list) middle = middle + k.p * (1 / float(p.list.size()));
        v.sunSeen = lit(middle);
        v.air = airAt(middle);
        if (!t || p.glass) view_.draw(app.renderer, v, p, {}, {});
        else if (t->body) view_.draw(app.renderer, v, p, t->body->mat, t->body->tex);
        else if (t->kind == Source::Object) view_.draw(app.renderer, v, p, objects.materials, app.scene.textures());
        else if (t->reading) view_.draw(app.renderer, v, p, t->look.mat, t->look.tex);
        else view_.draw(app.renderer, v, p, app.botRenderer.materials(), app.botRenderer.textures());
    }
}
