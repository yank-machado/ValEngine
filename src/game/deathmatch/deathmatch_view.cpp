#include "game/deathmatch/deathmatch_view.h"
#include "game/weapons/weapon_internal.h"
#include "game/weapons/clip_pose.h"
#include <algorithm>
#include <cmath>
#include <cstring>
#include <utility>

struct DeathmatchView::Data {
    std::vector<MaterialCpu> mat;
    std::vector<P<ID3D11ShaderResourceView>> tex;
    std::vector<Paint> pin;
    std::map<std::string, std::vector<FreeStart>> starts;  // by the name the map has in the files
    WeaponEffects fx;
    std::vector<SoundEvent> sounds;
    std::vector<std::vector<float>> curves[kSounds];
};

bool DeathmatchView::init(Renderer& v, const std::filesystem::path& file, std::string& error) try {
    data_.reset();
    auto o = std::make_shared<Data>();
    FileReader l = openLook(file, kVersion);
    ID3D11Device* d = v.dev();
    std::vector<TextureCpu> ts;
    std::vector<PaintCpu> pt;
    readMaterials(l, ts, o->mat);
    readPaints(l, pt, o->mat.size(), ts.size());
    for (size_t maps = l.count(8); maps > 0; maps--) {
        std::vector<FreeStart>& all = o->starts[l.text()];
        for (size_t left = l.count(20); left > 0; left--) {
            FreeStart& s = all.emplace_back();
            l.copy(&s.feet, 12);
            s.initial = l.one<int>() != 0;
            s.yaws.resize(l.count(4));
            for (float& y : s.yaws) y = l.one<float>();
        }
    }
    o->fx.read(l, d, o->mat.size(), false);
    if (l.one<int>() != kSounds) throw std::runtime_error("missing sounds of the health pack");
    for (int k = 0; k < kSounds; k++) {
        o->sounds.push_back(readEvent(l));
        for (SoundVoice& s : o->sounds.back().voices) {
            s.quieter = l.one<float>();
            s.louder = l.one<float>();
            l.copy(o->curves[k].emplace_back(41).data(), 164);
        }
    }
    for (size_t i = 0; i < o->mat.size() && i < pt.size(); i++)
        if (!o->mat[i].mode && pt[i].exists) o->mat[i].mode = 3;
    // the light that goes up over the pack came out as white stripes: without it
    for (size_t i = 0; i < o->mat.size() && i < pt.size(); i++)
        if (o->mat[i].name.ends_with("m_healthPack_01"))
            for (const PaintCpu::Texture& t : pt[i].textures)
                if (t.id >= 0 && size_t(t.id) < ts.size()) ts[size_t(t.id)] = {61, 0, 1, 1, {{0}}};
    smoothGradients(ts, pt);
    o->tex = createTextures(d, ts);
    o->pin = Paints::create(d, pt, o->tex);
    pi_.init(d);
    fx_.init(d);
    data_ = std::move(o);
    fx_.prepare(data_, data_->fx, data_->pin);
    return true;
} catch (const std::exception& e) {
    error = e.what();
    return false;
}

std::vector<FreeStart> DeathmatchView::starts(const std::string& map) const {
    if (!data_) return {};
    const auto i = data_->starts.find(map);
    return i == data_->starts.end() ? std::vector<FreeStart>{} : i->second;
}

void DeathmatchView::clear(Sound* sound) {
    if (!data_) return;
    if (sound)
        for (const auto& [id, at] : seen_) sound->stop(data_->sounds[Loop], id);
    seen_.clear();
    fx_.clear();
}

void DeathmatchView::update(const Deathmatch& game, bool took, Sound* sound, const SpikeView::Ear& ear) {
    if (!data_) return;
    const auto away = [&](const Vec3& at) { const Vec3 d = at - ear.at; return std::sqrt(dot(d, d)); };
    for (const Deathmatch::Pack& p : game.packs()) {
        if (!seen_.emplace(p.id, p.at).second) continue;
        fx_.release(data_, data_->fx, data_->pin, "pack", {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, p.at.x, p.at.y, p.at.z, 1}, p.id, true);
        if (!sound) continue;
        sound->playDistant(data_->sounds[Creation], data_->curves[Creation], away(p.at), ear.side(p.at));
        sound->playFollowed(data_->sounds[Loop], data_->curves[Loop], away(p.at), ear.side(p.at), 0, p.id);
    }
    std::erase_if(seen_, [&](const auto& s) {
        const auto& [id, at] = s;
        const bool stays = std::any_of(game.packs().begin(), game.packs().end(), [&](const Deathmatch::Pack& p) { return p.id == id; });
        if (stays) {
            if (sound) sound->follow(data_->sounds[Loop], data_->curves[Loop], away(at), ear.side(at), id);
            return false;
        }
        fx_.turnOff(id);
        if (sound) sound->stop(data_->sounds[Loop], id);
        return true;
    });
    if (took && sound) sound->play(data_->sounds[Pickup]);
}

void DeathmatchView::draw(Renderer& v, const SpikeView::Frame& f) {
    if (!data_) return;
    fx_.step(f.dt, 0, [&](const std::string&, Matrix& at) {
        at = eyeOf(f.cam);
        return true;
    }, eyeOf(f.cam));
    ID3D11DeviceContext* x = v.ctx();
    fx_.warm(x, pi_.originals);
    if (!fx_.count()) return;
    ModelFrame q{};
    cameraMatrix(f.cam, v.aspect(), q.vp);
    std::memcpy(q.eye, &f.cam.eye, 12);
    std::memcpy(q.sun, &f.sun, 12);
    q.light[0] = f.light.sun * f.sunVisible;
    q.light[1] = f.light.ambient;
    q.light[2] = f.light.exposure;
    pi_.climb(x, pi_.cb.Get(), &q, sizeof q);
    pi_.bind(x);
    pi_.models(x);
    PaintFrame p;
    p.cam = f.cam;
    p.aspect = v.aspect();
    p.width = v.width();
    p.height = v.height();
    p.air(f.air);
    p.sun = f.sun;
    p.sunColor = Vec3{1, .9f, .75f} * (f.light.sun * (.2f + .8f * f.sunVisible));
    p.reflection = f.reflection;
    pi_.originals.frame(x, p);
    pi_.originals.scene(v.copyScene());
    ID3D11ShaderResourceView *z = nullptr, *mark = nullptr;
    v.copyDepth(z, mark);
    pi_.originals.depth(z, mark);
    fx_.draw(v, pi_.originals, f.cam);
    pi_.originals.depth(nullptr, nullptr);
    pi_.originals.scene(nullptr);
}
