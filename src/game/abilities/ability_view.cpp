#include "game/abilities/ability_view.h"
#include "game/weapons/clip_pose.h"
#include "game/weapons/weapon_internal.h"
#include <cstring>
#include <map>
#include <set>
#include <sstream>
#include <tuple>
#include <utility>

namespace {
    constexpr const char* kOnHand = "Hand:";  // and the bone of the arms the effect is on
    constexpr const char* kFacing = "Viewer";  // it turns to who looks; then, how fast it goes
    constexpr const char* kAlong = "Way";  // it points where it was thrown to
    constexpr int kInWorld = 4;  // see the extractor
    constexpr float kTrip = .05f, kStays = 5;  // seconds a thrown knife takes to get there and stays on the wall: ours
    // FXC_Wushu_4_SmokeNearsight and its parent
    constexpr BallPaint::Sight kInSmoke{250, 100, 400, 175, {.116971f, .212231f, .296138f}, {.171441f, .250158f, .300544f}};

    // The bones of a model without its mesh.
    void readBones(FileReader& l, Model& m) {
        const size_t bones = l.count(8);
        if (!bones || bones > kMaxBones) throw std::runtime_error("bad bones");
        for (size_t i = 0; i < bones; i++) {
            m.names.push_back(l.text());
            m.parents.push_back(l.one<int>());
            if (m.parents[i] >= int(i)) throw std::runtime_error("bones out of order");
            l.copy(&m.base.emplace_back(), sizeof(Bone));
        }
    }

    Matrix facing(const Vec3& at, const Vec3& way) {
        const float n = std::max(1e-3f, std::sqrt(dot(way, way)));
        const Vec3 x = way * (1 / n);
        Vec3 y = std::fabs(x.z) < .99f ? Vec3{-x.y, x.x, 0} : Vec3{0, 1, 0};
        y = y * (1 / std::sqrt(dot(y, y)));
        const Vec3 z = cross(x, y);
        return {x.x, x.y, x.z, 0, y.x, y.y, y.z, 0, z.x, z.y, z.z, 0, at.x, at.y, at.z, 1};
    }
}

struct AbilityView::Clip {
    std::string name;
    float enters = 0, leaves = 0, rate = 1;
    bool repeats = false, holds = false;  // holds: it also moves what is held
    BotClip arms, held;
};

struct AbilityView::Data {
    enum From { Self, Place, Thrown };
    struct Event {
        std::string clip;
        int from = Self;
        std::vector<int> stops, starts;
        std::vector<std::string> ends;
    };
    std::vector<MaterialCpu> mat;
    std::vector<P<ID3D11ShaderResourceView>> tex;
    std::vector<Paint> pin;
    Model arms, held, thing;  // the first two are only bones
    int many = 0;
    struct Sway { float springs[2][2], looks[2][2]; };  // strength and damping; change per second and degrees
    std::map<std::string, Sway> sways;
    std::vector<Clip> clips;
    std::map<std::string, Event> events;
    WeaponEffects fx;
    std::vector<SoundEvent> sounds;
    std::vector<std::vector<std::vector<float>>> curves;
    struct Shape { float bends, straight, turning; };  // cents, and volumes: see the extractor
    std::vector<std::vector<Shape>> shapes;
    std::vector<std::pair<std::vector<std::string>, Line>> lines;  // with the events that bring them
    std::set<std::string> ended;  // the events whose effects another one turns off
};

bool AbilityView::init(Renderer& v, const std::filesystem::path& file, std::string& error) try {
    forget();
    auto o = std::make_shared<Data>();
    FileReader l = openLook(file, kVersion);
    ID3D11Device* d = v.dev();
    std::vector<TextureCpu> ts;
    std::vector<PaintCpu> pt;
    readMaterials(l, ts, o->mat);
    readPaints(l, pt, o->mat.size(), ts.size());
    readBones(l, o->arms);
    readBones(l, o->held);
    o->many = l.one<int>();
    if (l.one<int>()) o->thing = readModel(l, d, o->mat.size());
    for (size_t left = l.count(36); left > 0; left--) {
        const std::string name = l.text();
        l.copy(&o->sways[name], sizeof(Data::Sway));
    }
    for (size_t left = l.count(24); left > 0; left--) {
        Clip& c = o->clips.emplace_back();
        c.name = l.text();
        c.enters = l.one<float>();
        c.leaves = l.one<float>();
        c.rate = std::max(.01f, l.one<float>());
        c.repeats = l.one<int>() != 0;
        c.arms = readClip(l, o->arms.names.size(), 1);
        c.holds = l.one<int>() != 0;
        if (c.holds) c.held = readClip(l, o->held.names.size(), 1);
    }
    for (size_t left = l.count(16); left > 0; left--) {
        Data::Event& e = o->events[l.text()];
        e.clip = l.text();
        e.from = l.one<int>();
        for (auto* list : {&e.stops, &e.starts})
            for (size_t n = l.count(4); n > 0; n--) list->push_back(l.one<int>());
        for (size_t n = l.count(4); n > 0; n--) e.ends.push_back(l.text());
    }
    o->fx.read(l, d, o->mat.size(), false);
    for (FxPlace& p : o->fx.places)
        if (p.point.starts_with(kFacing)) {
            if (const float pace = float(std::atof(p.point.c_str() + std::strlen(kFacing))); pace > 0) p.pace = pace;
            p.point = kFacing;
        }
    for (size_t left = l.count(8); left > 0; left--) {
        o->sounds.push_back(readEvent(l));
        auto& curves = o->curves.emplace_back();
        auto& shapes = o->shapes.emplace_back();
        o->sounds.back().goes = l.one<float>();
        for (SoundVoice& s : o->sounds.back().voices) {
            s.quieter = l.one<float>();
            s.louder = l.one<float>();
            l.copy(curves.emplace_back(41).data(), 164);
            s.enters = l.one<float>();
            l.copy(&shapes.emplace_back(), sizeof(Data::Shape));
        }
    }
    for (size_t left = l.count(8); left > 0; left--) {
        auto& [events, line] = o->lines.emplace_back();
        for (size_t n = l.count(4); n > 0; n--) events.push_back(l.text());
        line.priority = l.one<int>();
        line.delay = l.one<float>();
        line.patience = l.one<float>();
        line.sound = std::make_shared<SoundEvent>(readEvent(l));
        for (SoundVoice& s : line.sound->voices) {
            s.quieter = l.one<float>();
            s.louder = l.one<float>();
        }
    }
    for (const auto& [name, e] : o->events) o->ended.insert(e.ends.begin(), e.ends.end());
    for (const auto& [name, e] : o->events)
        for (const auto* list : {&e.stops, &e.starts})
            for (int s : *list)
                if (s < 0 || size_t(s) >= o->sounds.size()) throw std::runtime_error("bad sound of an ability");
    for (size_t i = 0; i < o->mat.size() && i < pt.size(); i++)
        if (!o->mat[i].mode && pt[i].exists) o->mat[i].mode = 3;
    smoothGradients(ts, pt);
    o->tex = createTextures(d, ts);
    o->pin = Paints::create(d, pt, o->tex);
    pi_.init(d);
    for (Particles* p : {&world_, &mine_, &held_}) p->init(d);
    fog_ = std::make_unique<BallPaint>(d);
    data_ = std::move(o);
    world_.prepare(data_, data_->fx, data_->pin);
    return true;
} catch (const std::exception& e) {
    error = e.what();
    return false;
}

void AbilityView::forget() {
    for (Particles* p : {&world_, &mine_, &held_}) {
        p->clear();
        p->forget();
    }
    now_ = next_ = nullptr;
    flights_.clear();
    sounding_.clear();
    asides_.clear();
    facings_.clear();
    data_.reset();
}

const AbilityView::Clip* AbilityView::clip(const std::string& name) const {
    for (const Clip& c : data_->clips)
        if (c.name == name) return &c;
    return nullptr;
}

void AbilityView::start(const Clip* c) {
    armsFrom_ = arms_;
    heldFrom_ = heldPose_;
    now_ = c;
    next_ = c ? clip(c->name + ".hold") : nullptr;
    t_ = 0;
}

void AbilityView::quiet(Sound* sound) {
    if (!data_) return;
    if (sound)
        for (const auto& [name, e] : data_->events)
            // what ends by itself too: the one of the end of an ultimate is longer than the wait to come back
            for (const auto* of : {&e.starts, &e.stops})
                for (int s : *of) sound->stop(data_->sounds[size_t(s)]);
    for (Particles* p : {&world_, &mine_, &held_}) p->clear();
    now_ = next_ = nullptr;
    flights_.clear();
    sounding_.clear();
    asides_.clear();
    facings_.clear();
}

void AbilityView::turnOff(const std::string& name, int id) {
    mine_.turnOff(name);
    held_.turnOff(name);
    world_.turnOff(name + '@' + std::to_string(id % kInWorld));
}

void AbilityView::effect(const std::string& name, int id, const Vec3& at, const Vec3& eye, const Vec3& way) {
    const std::string there = name + '@' + std::to_string(id % kInWorld);
    bool inHands = false, onEyes = false, onGround = false, faces = false, points = false;
    for (const FxPlace& p : data_->fx.places)
        if (p.action == there && p.point == kFacing) {
            if (facings_.size() >= 16) facings_.erase(facings_.begin());
            facings_.push_back({id, at});
            faces = true;
        } else if (p.action == there && p.point == kAlong) points = true;
        else if (p.action == name) (p.point == "Held" || p.point.starts_with(kOnHand) ? inHands : p.point == "Ground" ? onGround : onEyes) = true;
    if (inHands) held_.bind(data_, data_->fx, data_->pin, name, false, {});
    if (onEyes) mine_.bind(data_, data_->fx, data_->pin, name, false, {});
    if (onGround) world_.bind(data_, data_->fx, data_->pin, name, false, {});
    const Matrix still{1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, at.x, at.y, at.z, 1};
    world_.release(data_, data_->fx, data_->pin, there, faces ? facing(at, eye - at) : points ? facing(at, way) : still, id, true);
    if (!data_->ended.contains(name)) return;
    for (Particles* p : {&held_, &mine_}) p->keep(name);
    world_.keep(there);
}

void AbilityView::play(const std::string& event, Sound* sound, const Ear& ear, int id, const Vec3& at, float strength, const Vec3& way) {
    if (!data_) return;
    if (event == "reset") return quiet(sound);
    if (event == "down") return start(nullptr);
    effect(event, id, at, ear.at, way);
    for (const auto& [events, line] : data_->lines)
        if (std::find(events.begin(), events.end(), event) != events.end()) said.push_back(line);
    const auto found = data_->events.find(event);
    if (found == data_->events.end()) return;
    const Data::Event& e = found->second;
    if (!e.clip.empty()) start(clip(e.clip));
    for (const std::string& n : e.ends) turnOff(n, id);
    if (!sound) return;
    for (int s : e.stops) {
        // the same sound of another one, somewhere else, goes on
        const int which = data_->events.at(event).from == Data::Self ? 0 : id;
        std::erase_if(sounding_, [&](const Sounding& q) { return q.sound == s && q.id == which; });
        sound->stop(data_->sounds[size_t(s)], which);
    }
    const Vec3 d = at - ear.at;
    for (int s : e.starts)
        if (e.from == Data::Self) sound->play(data_->sounds[size_t(s)], 0, true, strength);
        else {
            sound->playFollowed(data_->sounds[size_t(s)], data_->curves[size_t(s)], std::sqrt(dot(d, d)), ear.side(at), 0, id);
            sounding_.push_back({s, id, at});
        }
}

void AbilityView::flies(int which, const Vec3& to, bool sticks) {
    if (!data_) return;
    if (flights_.size() > 40) flights_.erase(flights_.begin());
    flights_.push_back({which, {}, to, 0, false, sticks});
}

void AbilityView::update(AbilityKit& kit, Sound* sound, const Ear& ear, float alpha) {
    const auto events = std::exchange(kit.events, {});
    if (!data_) return;
    if (!std::exchange(drawn_, false)) newSway_ = true;
    std::erase_if(asides_, [&](const Aside& a) { return std::none_of(kit.thrown.begin(), kit.thrown.end(), [&](const Thrown& t) { return t.id == a.id; }); });
    const auto seen = [&](const Thrown& t) {
        const Vec3 p = t.before + (t.pos - t.before) * alpha;
        if (t.joins <= 0) return p;
        auto a = std::find_if(asides_.begin(), asides_.end(), [&](const Aside& q) { return q.id == t.id; });
        if (a == asides_.end()) a = asides_.insert(a, {t.id, leftHand_ - p});
        return p + a->off * std::max(0.f, 1 - t.age / t.joins);
    };
    for (const AbilityEvent& e : events) {
        const auto t = std::find_if(kit.thrown.begin(), kit.thrown.end(), [&](const Thrown& q) { return q.id == e.id; });
        const bool flies = t != kit.thrown.end();
        play(e.name, sound, ear, e.id, flies && t->joins > 0 ? seen(*t) : e.at, e.strength, flies ? t->vel : Vec3{});
    }
    world_.carry([&](int id, Matrix& m) {
        for (const Thrown& t : kit.thrown)
            if (t.id == id) {
                m = facing(seen(t), t.vel);
                return true;
            }
        for (size_t k = facings_.size(); k-- > 0;)
            if (facings_[k].id == id) {
                m = facing(facings_[k].at, ear.at - facings_[k].at);
                return true;
            }
        return false;
    });
    if (sound) {
        for (Sounding& s : sounding_) {
            for (const Thrown& t : kit.thrown)
                if (t.id == s.id) s.at = t.pos;
            const Vec3 d = s.at - ear.at;
            sound->follow(data_->sounds[size_t(s.sound)], data_->curves[size_t(s.sound)], std::sqrt(dot(d, d)), ear.side(s.at), s.id);
        }
        shape(kit, *sound);
    }
    if (sounding_.size() > 24) sounding_.erase(sounding_.begin());
}

// The sounds that change while they play: what is in the air with its turns, and the glide with those of the player.
void AbilityView::shape(const AbilityKit& kit, Sound& sound) {
    std::vector<float> gains, cents;
    const auto fill = [&](size_t s, float bend) {
        gains.clear();
        cents.clear();
        for (const Data::Shape& q : data_->shapes[s]) {
            gains.push_back(q.straight + (q.turning - q.straight) * kit.turning);
            cents.push_back(q.bends * bend);
        }
    };
    for (const Sounding& s : sounding_)
        for (const Thrown& t : kit.thrown)
            if (t.id == s.id) {
                fill(size_t(s.sound), std::clamp(t.yawing, -1.f, 1.f) + std::clamp(t.pitching, -1.f, 1.f));
                sound.shape(data_->sounds[size_t(s.sound)], gains, cents, s.id);
            }
    for (size_t s = 0; s < data_->sounds.size(); s++) {
        const bool changes = std::any_of(data_->shapes[s].begin(), data_->shapes[s].end(), [](const Data::Shape& q) { return q.straight != q.turning; });
        if (!changes) continue;
        fill(s, 0);
        sound.shape(data_->sounds[s], gains, cents);
    }
}

void AbilityView::frame(Renderer& v, const Frame& f, const Camera& lens, float fov) {
    ID3D11DeviceContext* x = v.ctx();
    ModelFrame q{};
    cameraMatrix(lens, v.aspect(), q.vp);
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
    p.fov = fov;
    p.aspect = v.aspect();
    p.width = v.width();
    p.height = v.height();
    p.air(f.air);
    p.sun = f.sun;
    p.sunColor = Vec3{1, .9f, .75f} * (f.light.sun * (.2f + .8f * f.sunVisible));
    p.reflection = f.reflection;
    pi_.originals.frame(x, p);
}

void AbilityView::draw(Renderer& v, const Frame& f, const AbilityKit& kit, const Vec3& feet) {
    if (!data_) return;
    world_.step(f.dt, 0, [&](const std::string&, Matrix& at) {
        at = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, feet.x, feet.y, feet.z, 1};
        return true;
    }, eyeOf(f.cam));
    for (Flight& n : flights_) n.t += n.launched ? f.dt : 0;
    std::erase_if(flights_, [](const Flight& n) { return n.t > (n.sticks ? kStays : kTrip); });
    if (!world_.count() && flights_.empty()) {
        fog(v, f, kit);
        return;
    }
    ID3D11DeviceContext* x = v.ctx();
    const auto ready = [&] {
        frame(v, f, f.cam, 0);
        pi_.originals.mark = 0;
        pi_.originals.scene(v.copyScene());
        ID3D11ShaderResourceView *z = nullptr, *mark = nullptr;
        v.copyDepth(z, mark);
        pi_.originals.depth(z, mark);
    };
    ready();
    for (const bool translucent : {false, true})
        for (const Flight& n : flights_) {
            if (!n.launched || data_->thing.sections.empty()) continue;
            const Vec3 way = n.to - n.from;
            BoneMatrices one{};
            one[0] = facing(n.from + way * std::min(1.f, n.t / kTrip), way);
            pi_.draw(x, data_->thing, one, data_->mat, data_->tex, data_->pin, one[0], translucent);
        }
    world_.warm(x, pi_.originals);
    // the opaque wall of the smoke fades with everything else that is far; what is translucent in it does not
    bool faded = false;
    world_.draw(v, pi_.originals, f.cam, {}, [&] {
        faded = true;
        if (fog(v, f, kit)) ready();
    });
    if (!faded) fog(v, f, kit);
    pi_.originals.depth(nullptr, nullptr);
    pi_.originals.scene(nullptr);
}

// Inside a smoke only what is near is seen. What is in the hands is drawn after it.
bool AbilityView::fog(Renderer& v, const Frame& f, const AbilityKit& kit) {
    for (const SmokeCloud& c : kit.clouds) {
        const Vec3 d = c.center - f.cam.eye;
        if (dot(d, d) >= c.radius() * c.radius()) continue;
        fog_->draw(v, f.cam, kInSmoke);
        return true;
    }
    return false;
}

const char* AbilityView::holding(const AbilityKit& kit) const {
    if (kit.ammo >= 0) return "held";
    if (now_)
        for (const auto& [name, sway] : data_->sways)
            if (now_->name.starts_with(name) && (now_->name.size() == name.size() || now_->name[name.size()] == '.')) return name.c_str();
    return "";
}

// As in the program of the arms (FP_Core_AnimGraph), the same one of the weapons: see Weapon::applySway and Weapon::update.
void AbilityView::moves(const Frame& f, const AbilityKit& kit, float pace, bool walks, bool onGround) {
    Sway& s = sway_;
    const float now[2] = {f.cam.yaw / kRad, f.cam.tilt / kRad};
    if (std::exchange(newSway_, false)) {
        s = {};
        s.looked[0] = now[0];
        s.looked[1] = now[1];
        s.off = !onGround;
    }
    float turned[2];
    for (int e = 0; e < 2; e++) turned[e] = std::remainder(now[e] - std::exchange(s.looked[e], now[e]), 360.f);
    if (f.leftHanded) turned[0] = -turned[0];  // see Weapon::applySway
    if (const auto q = data_->sways.find(holding(kit)); q != data_->sways.end())
        for (size_t i = 0; i < 2; i++) {
            s.springs[i].step(turned, q->second.springs[i][0], q->second.springs[i][1], f.dt);
            // AB_Wushu_S0_AnimGraph: what is held follows half of it
            for (size_t k = 0; k < 2; k++) s.springs[i].show(s.weight[i][k], q->second.looks[i][0], q->second.looks[i][1], f.dt, k ? .5f : 1);
        }
    if (s.off != !onGround) {
        s.off = !onGround;
        if (s.off) s.inAir = 0;
        else s.sinceGround = s.inAir > .15f ? 0.f : 99.f;
    }
    const auto to = [&](float& x, bool on, float in) { x = std::clamp(x + (on ? f.dt : -f.dt) / in, 0.f, 1.f); };
    const bool going = onGround && pace > .02f;
    if (going && s.moves <= 0 && s.ways[Walking] + s.ways[Running] <= 0) s.steps = 0;
    s.inAir += f.dt;
    s.sinceGround += f.dt;
    s.still += f.dt;
    s.steps += f.dt;
    to(s.air, s.off, .1f);
    to(s.moves, going, .3f);
    to(s.slow, walks, .3f);
    // what is held has whole poses, one for each way of moving, .3 s from one to another
    const Clip* land = clip("held.jumpland");
    const int way = s.off ? Jumping : land && s.sinceGround < land->held.dur ? Landing : !going ? Still : walks ? Walking : Running;
    if (way != s.way) {
        s.way = way;
        std::copy(std::begin(s.ways), std::end(s.ways), s.waysFrom);
        s.sinceWay = 0;
    }
    s.sinceWay += f.dt;
    const float x = std::min(1.f, s.sinceWay / .3f), in = x * x * (3 - 2 * x);
    for (int i = 0; i < Ways; i++) s.ways[i] = s.waysFrom[i] + ((i == way ? 1.f : 0.f) - s.waysFrom[i]) * in;
}

// Over what the hands do, and not under it: throwing a knife, they go on running, falling and trailing the camera.
void AbilityView::besides(const AbilityKit& kit, std::vector<Bone>& arms, std::vector<Bone>& things) const {
    const Data& d = *data_;
    const Sway& s = sway_;
    const std::string held = holding(kit);
    if (held.empty()) return;
    const auto add = [&](const std::string& name, float t, bool repeats, float weight) {
        if (const Clip* c = clip(held + '.' + name)) ::play(d.arms, c->arms, t, repeats, weight, arms);
    };
    const float steps = s.moves * s.moves * (3 - 2 * s.moves) * std::clamp(pace_, 0.f, 1.f);
    add("idle", s.still, true, 1 - steps);
    add("run", s.steps, true, steps * (1 - s.slow));
    add("walk", s.steps, true, steps * s.slow);
    add("jump", s.inAir, false, s.air);
    if (const Clip* c = clip(held + ".jumpland"); c && !s.off && s.sinceGround < c->arms.dur)
        add("jumpland", s.sinceGround, false, std::min(std::clamp((c->arms.dur - s.sinceGround) / .15f, 0.f, 1.f), 1 - s.air));
    for (size_t i = 0; i < 2; i++)
        for (size_t e = 0; e < 4; e++)
            if (const Clip* c = clip(held + (i ? ".aim2." : ".aim.") + "EWNS"[e])) {
                ::play(d.arms, c->arms, 0, false, s.weight[i][0][e], arms);
                if (c->holds) ::play(d.held, c->held, 0, false, s.weight[i][1][e], things);
            }
}

void AbilityView::drawHands(Renderer& v, const Frame& f, const Hands& hands, const AbilityKit& kit, float pace, bool walks, bool onGround) {
    if (!data_) return;
    const Data& d = *data_;
    drawn_ = true;
    pace_ = pace;
    moves(f, kit, pace, walks, onGround);
    t_ += f.dt * (now_ ? now_->rate : 1);
    if (now_ && !now_->repeats && t_ >= now_->arms.dur) {
        if (next_) start(next_);
        else if (kit.ammo >= 0) start(nullptr);
    }

    // what was thrown leaves from where it was in the last image: after a kill the hands are already taking out others
    const auto fromEye = [&](const Matrix& m) {
        // it is seen through another lens: the point of the world that shows in the same place
        const Matrix e = eyeOf(f.cam);
        const Vec3 p = Vec3{m[12], m[13], m[14]} - f.cam.eye;
        const float k = std::tan(f.cam.fovH * .00872664626f) / std::tan(kWeaponFov * .00872664626f);
        const Vec3 ex{e[0], e[1], e[2]}, ey{e[4], e[5], e[6]}, ez{e[8], e[9], e[10]};
        return f.cam.eye + ex * dot(p, ex) + ey * (dot(p, ey) * k) + ez * (dot(p, ez) * k);
    };
    for (Flight& n : flights_) {
        if (std::exchange(n.launched, true) || places_.empty()) continue;
        shown_ = std::clamp(n.which - 1, 0, int(places_.size()) - 1);
        n.from = fromEye(places_[size_t(shown_)]);
        const Matrix& p0 = places_[size_t(shown_)];
        const Matrix e = eyeOf(f.cam);
        const Vec3 d0 = Vec3{p0[12], p0[13], p0[14]} - f.cam.eye;
        left_ = {dot(d0, {e[0], e[1], e[2]}), dot(d0, {e[4], e[5], e[6]}), dot(d0, {e[8], e[9], e[10]})};
        for (const FxPlace& p : d.fx.places)
            if (p.action == names::kTracer) {
                world_.trace(data_, d.fx, d.pin, p, n.from, n.to, 0);
                break;
            }
    }
    // under it all, what the hands do while they only hold
    std::vector<Bone> arms = d.arms.base, things = d.held.base;
    if (const Clip* c = kit.ammo >= 0 ? clip("held") : nullptr) {
        ::play(d.arms, c->arms, sway_.still, true, 1, arms);
        float sum = 0;
        for (const auto& [name, way, t, repeats] : {std::tuple{"held", Still, sway_.still, true}, {"held.walk", Walking, sway_.steps, true},
                 {"held.run", Running, sway_.steps, true}, {"held.jump", Jumping, sway_.inAir, false}, {"held.jumpland", Landing, sway_.sinceGround, false}}) {
            const Clip* q = clip(name);
            const float w = sway_.ways[way];
            if (!q || !q->holds || w <= 0) continue;
            std::vector<Bone> own = d.held.base;
            ::play(d.held, q->held, t, repeats, 1, own);
            sum += w;
            for (size_t i = 0; i < things.size(); i++) things[i] = mix(things[i], own[i], w / sum);
        }
    }
    if (now_) {
        const Clip& c = *now_;
        const float ends = c.repeats || kit.ammo < 0 || c.leaves <= 0 ? 1 : std::clamp((c.arms.dur - t_) / (c.leaves * c.rate), 0.f, 1.f);
        const auto put = [&](const BotClip& b, const Model& m, std::vector<Bone>& pose) {
            std::vector<Bone> own = m.base;
            ::play(m, b, t_, c.repeats, 1, own);
            for (size_t i = 0; i < pose.size(); i++) pose[i] = mix(pose[i], own[i], ends);
        };
        put(c.arms, d.arms, arms);
        if (c.holds) put(c.held, d.held, things);
        const float in = c.enters > 0 ? std::clamp(t_ / (c.enters * c.rate), 0.f, 1.f) : 1;
        if (in < 1 && armsFrom_.size() == arms.size())
            for (size_t i = 0; i < arms.size(); i++) arms[i] = mix(armsFrom_[i], arms[i], in);
        if (in < 1 && heldFrom_.size() == things.size())
            for (size_t i = 0; i < things.size(); i++) things[i] = mix(heldFrom_[i], things[i], in);
    }
    arms_ = arms;
    heldPose_ = things;
    besides(kit, arms, things);

    ID3D11DeviceContext* x = v.ctx();
    v.clearDepth();
    Camera lens = f.cam;
    lens.fovH = kWeaponFov;
    frame(v, f, lens, lens.fovH);
    const Matrix inHand = f.leftHanded ? mirrored(eyeOf(f.cam)) : eyeOf(f.cam);
    const Matrix body = Matrix{1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, -kArmsEye, 1} * inHand;
    const std::vector<Matrix> posed = placed(d.arms, arms);
    if (const int bone = d.arms.bone("L_WeaponPoint"); bone >= 0) leftHand_ = fromEye(posed[size_t(bone)] * body);
    BoneMatrices ofHands{};
    const auto& g = handsPose_.of(hands, d.arms, posed, body, f.dt);
    for (size_t i = 0; i < g.size(); i++) ofHands[i] = hands.model.inverse[i] * g[i] * body;

    // each thing on its own bone, in front of the camera of the arms
    places_.clear();
    const int camera = d.arms.bone("Camera");
    const Matrix socket = (camera >= 0 ? posed[size_t(camera)] : Matrix{1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, kArmsEye, 1}) * body;
    const std::vector<Matrix> bones = placed(d.held, things);
    for (int k = 1; k <= d.many; k++) {
        const int bone = d.held.bone(("Knife" + std::to_string(k)).c_str());
        places_.push_back((bone >= 0 ? bones[size_t(bone)] : bones[0]) * socket);
    }
    held_.step(f.dt, 0, [&](const std::string& point, Matrix& at) {
        if (point.starts_with(kOnHand)) {
            const int bone = d.arms.bone(point.c_str() + std::strlen(kOnHand));
            at = (bone >= 0 ? posed[size_t(bone)] : Matrix{1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1}) * body;
            return true;
        }
        at = inHand;
        const Vec3 from = transformPoint(left_, eyeOf(f.cam));
        at[12] = from.x;
        at[13] = from.y;
        at[14] = from.z;
        return true;
    }, eyeOf(f.cam));
    const int first = kit.ammo < 0 ? d.many : d.many - kit.ammo;  // the ones already thrown
    for (const bool translucent : {false, true}) {
        if (translucent) {
            pi_.originals.scene(v.copyScene());
            ID3D11ShaderResourceView *z = nullptr, *mark = nullptr;
            v.copyDepth(z, mark);
            pi_.originals.depth(z, mark);
        }
        pi_.originals.mark = Paints::kHands;
        pi_.draw(x, hands.model, ofHands, hands.mat, hands.tex, hands.pin, body, translucent);
        pi_.originals.mark = Paints::kWeapon;
        for (int k = first; k < d.many && !d.thing.sections.empty(); k++) {
            BoneMatrices one{};
            one[0] = places_[size_t(k)];
            pi_.draw(x, d.thing, one, d.mat, d.tex, d.pin, one[0], translucent);
        }
    }
    held_.draw(v, pi_.originals, f.cam);
    pi_.originals.depth(nullptr, nullptr);
    pi_.originals.scene(nullptr);
}

void AbilityView::drawOver(Renderer& v, const Frame& f) {
    if (!data_) return;
    mine_.step(f.dt, 0, [&](const std::string&, Matrix& at) {
        at = eyeOf(f.cam);
        return true;
    }, eyeOf(f.cam));
    if (!mine_.count()) return;
    v.clearDepth();
    // through the same lens as the hands: their edges are out of the screen
    Camera lens = f.cam;
    lens.fovH = kWeaponFov;
    frame(v, f, lens, lens.fovH);
    pi_.originals.mark = 0;
    pi_.originals.scene(v.copyScene());
    ID3D11ShaderResourceView *z = nullptr, *mark = nullptr;
    v.copyDepth(z, mark);
    pi_.originals.depth(z, mark);
    mine_.draw(v, pi_.originals, f.cam);
    pi_.originals.depth(nullptr, nullptr);
    pi_.originals.scene(nullptr);
}

std::string AbilityView::list() const {
    std::ostringstream o;
    o << "clip " << (now_ ? now_->name : "-") << ' ' << t_ << "; world " << world_.list() << "; eyes " << mine_.list() << "; hands " << held_.list();
    return o.str();
}
