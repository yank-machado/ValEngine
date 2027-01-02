// Particles: birth, movement and end.
#include "game/weapons/effects_internal.h"
#include "engine/render/ball_paint.h"

float Particles::one(const FxCurve& c, float t, float lacking) {
    if (!c.n) return lacking;
    if (c.op == 4) return c.v[size_t(shot_ % c.n)];
    const float x = std::max(0.f, (t - c.base) * c.scale);
    const int i = std::min(int(x), c.n - 1), k = std::min(i + 1, c.n - 1);
    const float j = std::clamp(x - float(int(x)), 0.f, 1.f);
    const float* a = &c.v[size_t(i * c.step)], *b = &c.v[size_t(k * c.step)];
    auto L = [&](int q) { return a[q] + (b[q] - a[q]) * j; };
    if (c.op < 2) return L(0);
    const float s = luck();
    return c.op == 2 ? L(0) + (L(c.sub) - L(0)) * s : L(s > .5f ? c.sub : 0);
}

void Particles::follow(float dt, int state) {
    for (auto& [name, t] : since_) t += dt;
    const std::string now = state & 4 ? names::kEquip : state & 8 ? names::kReload : state & 16 ? names::kInspect
        : state & 32 ? names::kAim : "";
    if (now == state_) return;
    if (now == names::kEquip) since_.clear();
    // the end of the previous state only counts for what the new one does not change
    else if (!state_.empty()) since_[state_ + "-"] = 1e-4f;
    if (!now.empty()) since_[now] = 0;
    state_ = now;
}

void Particles::drive(const FxModule& q, P1& p, bool born) const {
    float latest[4] = {1e9f, 1e9f, 1e9f, 1e9f};
    for (const auto& d : q.driven) {
        if (!born && q.f[d.which * 2 + 1] > 0) continue;  // read only at birth
        const auto s = since_.find(d.state);
        if (s == since_.end() || s->second >= latest[d.which]) continue;
        latest[d.which] = s->second;
        const float x = s->second * 40;
        const size_t last = d.values.size() - 1, i = std::min(size_t(x), last), k = std::min(i + 1, last);
        p.din[d.which] = d.values[i] + (d.values[k] - d.values[i]) * (x - std::floor(x));
    }
}

Vec3 Particles::three(const FxCurve& c, float t, float lacking) {
    if (!c.n) return {lacking, lacking, lacking};
    if (c.step < 3) {
        const float q = one(c, t, lacking);
        return {q, q, q};
    }
    const float x = std::max(0.f, (t - c.base) * c.scale);
    const int i = std::min(int(x), c.n - 1), k = std::min(i + 1, c.n - 1);
    const float j = std::clamp(x - float(int(x)), 0.f, 1.f);
    const float* a = &c.v[size_t(i * c.step)], *b = &c.v[size_t(k * c.step)];
    auto L = [&](int q) { return a[q] + (b[q] - a[q]) * j; };
    if (c.op < 2) return {L(0), L(1), L(2)};
    if (c.op > 2) {  // one of the two ends, the same one for all
        const int end = luck() > .5f ? c.sub : 0;
        return {L(end), L(end + 1), L(end + 2)};
    }
    float s[3] = {luck(), luck(), luck()};
    if (c.gate == 1 || c.gate == 4) s[1] = s[0];
    if (c.gate == 2 || c.gate == 4) s[2] = s[0];
    if (c.gate == 3) s[2] = s[1];
    float r[3];
    for (int q = 0; q < 3; q++) r[q] = L(q) + (L(q + c.sub) - L(q)) * s[q];
    return {r[0], r[1], r[2]};
}

void Particles::init(ID3D11Device* d) {
    const float q[8] = {0, 0, 0, 1, 1, 0, 1, 1};
    const CD3D11_BUFFER_DESC b(sizeof q, D3D11_BIND_VERTEX_BUFFER, D3D11_USAGE_IMMUTABLE);
    const D3D11_SUBRESOURCE_DATA s{q, 0, 0};
    if (FAILED(d->CreateBuffer(&b, &s, &corner_))) throw std::runtime_error("Direct3D refused an effect resource");
    const float zeros[256]{};
    const CD3D11_BUFFER_DESC bn(sizeof zeros, D3D11_BIND_VERTEX_BUFFER, D3D11_USAGE_IMMUTABLE);
    const D3D11_SUBRESOURCE_DATA sn{zeros, 0, 0};
    if (FAILED(d->CreateBuffer(&bn, &sn, &nothing_))) throw std::runtime_error("Direct3D refused an effect resource");
}

void Particles::prepare(std::shared_ptr<const void> owner, const WeaponEffects& e, const std::vector<Paint>& pin) {
    std::vector<char> did(pin.size(), 0), of(e.systems.size(), 0);
    std::vector<Unseen> isNew;
    auto take = [&](int system) {
        if (system < 0 || size_t(system) >= of.size() || std::exchange(of[size_t(system)], char(1))) return;
        for (const FxEmitter& m : e.systems[size_t(system)].emitters) {
            if (m.ballEdge > 0) {
                if (!balls_) {
                    Microsoft::WRL::ComPtr<ID3D11Device> d;
                    corner_->GetDevice(&d);
                    balls_ = std::make_shared<BallPaint>(d.Get());
                }
                continue;
            }
            for (size_t k = 0; k < m.parts.size(); k++) {
                const size_t n = size_t(m.parts[k]);
                if (m.invisible || n >= pin.size() || !pin[n].exists || std::exchange(did[n], char(1))) continue;
                isNew.push_back({owner, &pin[n], m.model < 0 ? nullptr : &e.models[size_t(m.model)], int(k), m.ribbon});
            }
        }
    };
    for (const FxPlace& l : e.places)
        if (l.action.starts_with(names::kShoot) || l.action.starts_with(names::kTracer)) take(l.system);
    for (const FxPlace& l : e.places) take(l.system);
    unseen_.insert(unseen_.begin(), isNew.rbegin(), isNew.rend());
}

void Particles::bind(std::shared_ptr<const void> owner, const WeaponEffects& e, const std::vector<Paint>& pin,
    const std::string& action, bool aiming, const std::array<float, 3>& errors) {
    std::map<int, int> total, rolled;
    for (const FxPlace& l : e.places)
        if (l.group > 0 && l.action == action) total[l.group]++;
    for (const auto& [g, n] : total) rolled[g] = std::min(n - 1, int(luck() * float(n)));
    // only one of each group
    {
        int one = -1;
        for (auto& [g, k] : rolled)
            if (g > 1000) {
                if (one < 0) one = k;
                k = one;
            }
    }
    for (const FxPlace& l : e.places) {
        if (l.group > 0 && l.action == action && rolled[l.group]-- != 0) continue;
        // of another variant (ORA); the inspection only spawns when it swaps the variant, and already with the new one
        if (l.group < 0 && (-1 - l.group != e.isNew || (action == names::kInspect && e.tSwap > e.swapAt))) continue;
        // type 3 is not an error: the effect only exists with that many kills
        const float error = l.errorType == 3 ? float(e.killsNow) : errors[size_t(std::clamp(l.errorType, 0, 2))];
        if (l.action != action || (l.zoom >= 0 && (l.zoom != 0) != aiming)
            || (action != names::kSmoke && (error < l.minError || error >= l.maxError)))
            continue;
        if (living_.size() >= kMaxAlive)
            if (const auto old = std::find_if(living_.begin(), living_.end(), [](const Alive& i) {
                return !continuous(i.place->action);
            }); old != living_.end())
                living_.erase(old);
        Alive v;
        v.owner = owner;
        v.e = &e;
        v.pin = &pin;
        v.place = &l;
        v.at.resize(e.systems[size_t(l.system)].emitters.size());
        for (size_t k = 0; k < v.at.size(); k++)
            begin(e.systems[size_t(l.system)].emitters[k], v.at[k], std::max(0.f, l.lag));
        v.heats = std::clamp(-l.lag, 0.f, 10.f);
        living_.push_back(std::move(v));
    }
}

void Particles::release(std::shared_ptr<const void> owner, const WeaponEffects& e, const std::vector<Paint>& pin,
    const std::string& action, const Matrix& where, int rider, bool stays) {
    if (living_.size() >= kMaxAlive)
        if (const auto old = std::ranges::find(living_, true, &Alive::justOnce); old != living_.end()) living_.erase(old);
    const size_t before = living_.size();
    bind(std::move(owner), e, pin, action, false, {});
    for (size_t k = before; k < living_.size(); k++) {
        living_[k].m = matrix(living_[k].place->local) * where;
        living_[k].loose = true;
        living_[k].justOnce = !stays;
        living_[k].kept = stays;  // also what it emits once and never dies (the surface of the portals)
        living_[k].rider = rider;
    }
}

void Particles::carry(const Carrier& where) {
    for (Alive& i : living_) {
        if (i.rider < 0) continue;
        Matrix b;
        if (!where || !where(i.rider, b)) i.rider = -1;
        else if (i.held) i.m = i.onRider * b;
        else {
            i.onRider = i.m * rigidInverse(b);
            i.held = true;
        }
    }
}

void Particles::trace(std::shared_ptr<const void> owner, const WeaponEffects& e, const std::vector<Paint>& pin, const FxPlace& place,
    const Vec3& from, const Vec3& to, int shot) {
    const float all = size(to - from), ahead = place.local.t.x;
    if (all <= ahead + 1) return;
    if (living_.size() >= kMaxAlive) living_.erase(living_.begin());
    const auto& emitters = e.systems[size_t(place.system)].emitters;
    Alive v;
    v.owner = std::move(owner);
    v.e = &e;
    v.pin = &pin;
    v.place = &place;
    v.loose = v.justOnce = true;
    v.at.resize(emitters.size());
    for (size_t k = 0; k < v.at.size(); k++) begin(emitters[k], v.at[k], std::max(0.f, place.lag));
    v.way.on = true;
    v.way.dir = (to - from) * (1 / all);
    v.way.from = from + v.way.dir * ahead;
    v.way.length = all - ahead;
    v.way.shot = std::max(0, shot);
    fly(v, 0);
    living_.push_back(std::move(v));
}

// Bullets hit at once, so the line covers the whole way (up to its length) from the first frame, and what flies is its back end:
// it shrinks from the muzzle towards the hit and is gone in a few frames, as in recordings of the game. The sniper ones stay
// whole (our choice where the game does not store the speed) and the effect itself fades.
bool Particles::fly(Alive& i, float dt) {
    Alive::Way& w = i.way;
    const Vec3& numbers = i.place->local.s;
    const float speed = numbers.x, length = numbers.y, stays = numbers.z;
    w.t += dt;
    const bool flies = speed > 0 && length > 0;
    w.tail = flies ? std::min(w.length, speed * w.t) : 0;
    w.head = flies ? std::min(w.length, w.tail + length) : w.length;
    const float end = stays > 0 ? stays : flies ? .1f : 2;
    // X runs along the bullet, as in the actor of the game
    const Vec3 x = w.dir, y = unit(cross(std::fabs(x.z) < .99f ? Vec3{0, 0, 1} : Vec3{0, 1, 0}, x)), z = cross(x, y),
        o = w.from + x * (flies ? w.tail : w.head);
    i.m = {x.x, x.y, x.z, 0, y.x, y.y, y.z, 0, z.x, z.y, z.z, 0, o.x, o.y, o.z, 1};
    return w.t < end && w.tail < w.length;
}

void Particles::keep(const std::string& a) {
    for (Alive& v : living_)
        if (v.place->action == a) v.kept = true;
}

void Particles::stop(Alive& v) {
    if (std::exchange(v.off, true)) return;
    const auto& es = v.e->systems[size_t(v.place->system)].emitters;
    for (size_t k = 0; k < es.size(); k++)
        if (es[k].killTurnsOff) v.at[k].ps.clear();
        else std::erase_if(v.at[k].ps, [](const P1& p) { return p.perLife == 0; });
}

void Particles::turnOff(const std::string& a) {
    for (Alive& v : living_)
        if (v.place->action == a) stop(v);
}

void Particles::turnOff(int rider) {
    for (Alive& v : living_)
        if (v.rider == rider) stop(v);
}

bool Particles::has(const std::string& a) const {
    return std::any_of(living_.begin(), living_.end(), [&](const Alive& v) { return !v.off && v.place->action == a; });
}

// all: the game turned the whole effect off (reload or equip over), so what was still waiting to start does not start: the puff
// the Evori Ghost brought from a rifle, 0.4 s after its reload, never shows.
void Particles::finish(Alive& v, bool all) {
    const auto& es = v.e->systems[size_t(v.place->system)].emitters;
    for (size_t k = 0; k < es.size(); k++)
        if (v.at[k].end) std::erase_if(v.at[k].ps, [](const P1& p) { return p.perLife == 0; });
        else if (all || es[k].laps <= 0) {
            v.at[k].end = true;
            if (es[k].killTurnsOff) v.at[k].ps.clear();
            else std::erase_if(v.at[k].ps, [](const P1& p) { return p.perLife == 0; });
        }
}

void Particles::finishUp(const std::string& a) {
    for (Alive& v : living_)
        if (v.place->action == a && !v.off) finish(v);
}

// Seconds: what ends this near to the end of the lap ends with it.
constexpr float kSameTime = 1e-4f;

// Takes a vector from the world to the effect's space.
static Vec3 inward(const Vec3& a, const Matrix& m) {
    float c[3];
    for (size_t k = 0; k < 3; k++) {
        const Vec3 x{m[k * 4], m[k * 4 + 1], m[k * 4 + 2]};
        c[k] = dot(a, x) / std::max(1e-9f, dot(x, x));
    }
    return {c[0], c[1], c[2]};
}

void Particles::begin(const FxEmitter& e, Alive1& v, float extra) {
    v = Alive1{};
    v.wait = (e.minDelay >= 0 ? e.minDelay + (e.lag - e.minDelay) * luck() : e.lag) + extra;
    v.dur = e.minDuration >= 0 ? e.minDuration + (e.duration - e.minDuration) * luck() : e.duration;
    v.went.assign(e.bursts.size(), 0);
}

void Particles::spawn(const FxEmitter& e, Alive1& v, const Alive& i, const WhereIs& where, const Vec3* there) {
    const Matrix& m = i.m;
    if (v.ps.size() >= kMaxParticles) return;
    P1 p{};
    for (float& c : p.color) c = 1;
    for (float& c : p.din) c = 1; /* without the module, the game sends 1 in all four */
    p.tam = {1, 1, 1};
    p.turnsX = p.turnsY = 1;
    const float t = v.time;
    p.rpy = e.rpy;
    if (e.rpyRange.n > 0) {
        const Vec3 g = three(e.rpyRange, t, 0);
        p.rpy = e.lyingPanel ? Vec3{g.y, g.x, g.z} : Vec3{g.x, g.y, g.z};
    }
    const Matrix spawns = matrix({rotate(e.spin.x, e.spin.y, e.spin.z), e.origin, {1, 1, 1}})
        * (e.local ? matrix({{}, {}, {1, 1, 1}}) : m);
    p.pos = there ? *there : Vec3{spawns[12], spawns[13], spawns[14]};
    auto right = [](float a, float b, float s) { return a > 0 ? b > 0 ? s * 2 - 1 : s : b > 0 ? -s : 0.f; };
    for (const FxModule& q : e.mods)
        switch (q.type) {
            case FxModule::Life:
                {
                    const float a = one(q.c[0], t, 0), before = p.perLife;
                    p.perLife = a > 0 ? 1 / a : 0;
                    if (before > 0 && p.perLife > 0) p.perLife = 1 / (1 / before + a);
                    break;
                }
            case FxModule::Size:
                {
                    const Vec3 a = three(q.c[0], t, 1);
                    p.tam = p.baseSize.x == 0 && p.baseSize.y == 0 && p.baseSize.z == 0 ? a : p.tam + a;
                    p.baseSize = p.tam;
                    break;
                }
            case FxModule::Color:
            case FxModule::ColorOverLife:
                {
                    const float u = q.type == FxModule::Color ? t : 0;
                    const Vec3 a = three(q.c[0], u, 1);
                    p.color[0] = a.x;
                    p.color[1] = a.y;
                    p.color[2] = a.z;
                    p.color[3] = one(q.c[1], u, 1);
                    break;
                }
            case FxModule::Place:
                p.pos = p.pos + direction(three(q.c[0], t, 0), spawns);
                break;
            case FxModule::Sphere:
            case FxModule::Cylinder:
                {
                    Vec3 u{right(q.f[0], q.f[1], luck()), right(q.f[2], q.f[3], luck()), right(q.f[4], q.f[5], luck())};
                    const float r = one(q.c[0], t, 50);
                    Vec3 o = three(q.c[1], t, 0), shift;
                    const bool cil = q.type == FxModule::Cylinder;
                    const int ax = int(q.f[9]);
                    float* c = &u.x;
                    const float high = c[ax];
                    if (cil) c[ax] = 0;
                    if (q.f[6] > 0 || size(u) > 1) u = unit(u);
                    shift = u * r;
                    if (cil) (&shift.x)[ax] = high * one(q.c[3], t, 50) * .5f;
                    p.pos = p.pos + direction(o + shift, spawns);
                    if (q.f[7] > 0) {
                        Vec3 vv = shift;
                        if (cil && q.f[8] > 0) (&vv.x)[ax] = 0;
                        p.vel = p.vel + direction(vv, spawns) * one(q.c[2], t, 1);
                    }
                    break;
                }
            case FxModule::FxBone:
                if (!q.t.empty()) {
                    const size_t k = q.f[q.t.size() * 3] > 0 ? std::min(size_t(luck() * float(q.t.size())), q.t.size() - 1)
                        : size_t(v.tally) % q.t.size();
                    Matrix b;
                    if (where && where(q.t[k], b)) {
                        const Vec3 o = transformPoint({q.f[k * 3], q.f[k * 3 + 1], q.f[k * 3 + 2]}, b);
                        if (e.local) {
                            const Vec3 s = o - Vec3{m[12], m[13], m[14]};
                            auto axis = [&](int l) {
                                const Vec3 a{m[size_t(l * 4)], m[size_t(l * 4 + 1)], m[size_t(l * 4 + 2)]};
                                return dot(s, a) / std::max(1e-9f, dot(a, a));
                            };
                            p.pos = {axis(0), axis(1), axis(2)};
                        } else p.pos = o;
                    }
                }
                break;
            case FxModule::Speed:
                {
                    const Vec3 a = three(q.c[0], t, 0);
                    p.vel = p.vel + (q.f[0] > 0 ? e.local ? inward(a, m) : a : direction(a, spawns))
                        + unit(p.pos - Vec3{spawns[12], spawns[13], spawns[14]}) * one(q.c[1], t, 0);
                    break;
                }
            case FxModule::Cone:
                {
                    const float a = one(q.c[0], t, 0) * kDegree, g = luck() * kReturn;
                    const Vec3 z = unit({q.f[0], q.f[1], q.f[2]}),
                        x = unit(cross(std::fabs(z.z) < .9f ? Vec3{0, 0, 1} : Vec3{1, 0, 0}, z)), y = cross(z, x);
                    p.vel = p.vel + direction((z * std::cos(a) + (x * std::cos(g) + y * std::sin(g)) * std::sin(a)) * one(q.c[1],
                        t, 0), spawns);
                    break;
                }
            case FxModule::Acceleration:
            case FxModule::ConstantAcceleration:
                {
                    const bool pinned = q.type == FxModule::ConstantAcceleration;
                    const Vec3 a = pinned ? Vec3{q.f[0], q.f[1], q.f[2]} : three(q.c[0], t, 0);
                    p.accel = p.accel + (e.local && q.f[pinned ? 3 : 0] > 0 ? inward(a, m) : a);
                    break;
                }
            case FxModule::OfEmitter:
                {
                    const auto& es = i.e->systems[size_t(i.place->system)].emitters;
                    for (size_t k = 0; k < es.size(); k++)
                        if (_stricmp(es[k].name.c_str(), q.t[0].c_str()) == 0) {
                            const Alive1& f = i.at[k];
                            if (f.ps.empty()) break;
                            const P1& a = f.ps[q.f[0] > 0 ? size_t(v.tally) % f.ps.size()
                                : std::min(size_t(luck() * float(f.ps.size())), f.ps.size() - 1)];
                            const bool la = es[k].local;
                            p.pos = la == e.local ? a.pos : la ? transformPoint(a.pos, m)
                                : inward(a.pos - Vec3{m[12], m[13], m[14]}, m);
                            if (q.f[1] != 0)
                                p.vel = p.vel + (la == e.local ? a.vel : la ? direction(a.vel, m) : inward(a.vel, m)) * q.f[1];
                            if (q.f[2] != 0) {
                                p.spin += a.spin * q.f[2];
                                p.spinM = p.spinM + a.spinM * q.f[2];
                            }
                            break;
                        }
                    break;
                }
            case FxModule::InheritVelocity:
                p.vel = p.vel + turn(e.local ? inward(i.ownerVel, m) : i.ownerVel, three(q.c[0], t, 1));
                break;
            case FxModule::SubFilm:
                p.sub = p.film = q.f[0] > 0 ? q.f[0] - 1 : std::floor(luck() * float(e.columns * e.lines));
                break;
            case FxModule::DirectPlace:
                p.deviation = direction(three(q.c[1], t, 0), spawns);
                p.pos = transformPoint(three(q.c[0], 0, 0), spawns) + p.deviation;
                break;
            case FxModule::WorldPlace:
                {
                    const Vec3 a = three(q.c[0], t, 0);
                    p.pos = p.pos + (e.local ? inward(a, m) : a);
                    break;
                }
            case FxModule::Drag:
                p.drag += one(q.c[0], t, 0);
                break;
            case FxModule::Spin:
                p.spin += one(q.c[0], t, 0) * kReturn;
                break;
            case FxModule::SpinRate:
                p.rate += one(q.c[0], t, 0) * kReturn;
                break;
            case FxModule::ModelSpin:
                p.spinM = p.spinM + three(q.c[0], t, 0) * 360;
                if (q.f[0] > 0 && !e.local) p.inherited = spinOf(m);
                break;
            case FxModule::ModelSpinRate:
                p.rateM = p.rateM + three(q.c[0], t, 0) * 360;
                break;
            case FxModule::Orbit:
                p.orb = p.orb + three(q.c[0], t, 0);
                p.orbSpin = p.orbSpin + three(q.c[1], t, 0);
                p.orbRate = p.orbRate + three(q.c[2], t, 0);
                break;
            case FxModule::Offset:
                {
                    const float a = one(q.c[0], t, 0);
                    p.baseOffset = q.f[1] == 1 ? p.baseOffset + a : q.f[1] == 2 ? p.baseOffset * a : a;
                    p.offset = p.baseOffset;
                    break;
                }
            case FxModule::Parameters:
                for (size_t k = 0; k < 4; k++) p.din[k] = one(q.c[k], t, 0);
                drive(q, p, true);
                break;
            default:
                break;
        }
    if (p.baseSize.x == 0 && p.baseSize.y == 0 && p.baseSize.z == 0) p.baseSize = p.tam;
    // As in Unreal (GetParticleBaseSize), the sign of the size does not turn a model over: with it, the fire of the Elderflame Dagger
    // came out of the other end of the knife. On a sheet it only flips the image.
    if (e.model >= 0) p.baseSize = {std::abs(p.baseSize.x), std::abs(p.baseSize.y), std::abs(p.baseSize.z)};
    if (e.interpolate == 3) p.sub = std::floor(luck() * float(e.columns * e.lines));
    const bool a = luck() > .5f, b = luck() > .5f;
    const int f = e.turns;
    if (f == 1 || f == 2 || ((f == 4 || f == 5 || f == 7) && a)) p.turnsX = -1;
    if (f == 1 || f == 3 || (f == 4 && a) || (f == 6 && a) || (f == 7 && b)) p.turnsY = -1;
    p.baseVel = p.vel;
    p.baseRate = p.rate;
    p.baseRateM = p.rateM;
    std::memcpy(p.baseColor, p.color, 16);
    change(e, v, p, 0, i);
    p.before = p.pos;
    if (e.ribbon) {
        if (!v.ps.empty()) v.distant += size(p.pos - v.last);
        v.last = p.pos;
        p.distant = v.distant;
    }
    v.tally++;
    v.ps.push_back(std::move(p));
}

void Particles::change(const FxEmitter& e, const Alive1& v, P1& p, float dt, const Alive& i) {
    p.offset = p.baseOffset;
    Vec3 pushes;
    p.vel = p.baseVel;
    p.tam = p.baseSize;
    p.rate = p.baseRate;
    p.rateM = p.baseRateM;
    std::memcpy(p.color, p.baseColor, 16);
    p.t += dt * p.perLife;
    const float t = p.t;
    for (const FxModule& q : e.mods)
        switch (q.type) {
            case FxModule::SizeOverLife:
                {
                    const Vec3 a = three(q.c[0], t, 1);
                    if (q.f[0] > 0) p.tam.x *= a.x;
                    if (q.f[1] > 0) p.tam.y *= a.y;
                    if (q.f[2] > 0) p.tam.z *= a.z;
                    break;
                }
            case FxModule::SizeScale:
                p.tam = turn(p.baseSize, three(q.c[0], t, 1));
                break;
            case FxModule::SizeBySpeed:
                {
                    const float s = size(p.vel);
                    p.tam.x *= std::max(1.f, std::min(q.f[0] * s, q.f[2]));
                    p.tam.y *= std::max(1.f, std::min(q.f[1] * s, q.f[3]));
                    break;
                }
            case FxModule::ColorOverLife:
                {
                    const Vec3 a = three(q.c[0], t, 1);
                    p.color[0] = a.x;
                    p.color[1] = a.y;
                    p.color[2] = a.z;
                    p.color[3] = one(q.c[1], t, 1);
                    break;
                }
            case FxModule::ColorScale:
                {
                    const float u = q.f[0] > 0 ? v.time : t;
                    const Vec3 a = three(q.c[0], u, 1);
                    p.color[0] *= a.x;
                    p.color[1] *= a.y;
                    p.color[2] *= a.z;
                    p.color[3] *= one(q.c[1], u, 1);
                    break;
                }
            case FxModule::SkinColor:
                for (int k = 0; k < 3; k++) p.color[k] *= q.f[size_t(k)];
                break;
            case FxModule::VelocityOverLife:
                {
                    Vec3 a = three(q.c[0], t, 1);
                    if (q.f[0] > 0 && q.f[1] > 0 && e.local) a = inward(a, i.m);
                    p.vel = q.f[0] > 0 ? a : turn(p.vel, a);
                    break;
                }
            case FxModule::Acceleration:
            case FxModule::ConstantAcceleration:
                break;
            case FxModule::SpinRateOverLife:
                p.rate *= one(q.c[0], t, 1);
                break;
            case FxModule::ModelSpinRateOverLife:
                p.rateM = turn(p.rateM, three(q.c[0], t, 1));
                break;
            case FxModule::SubImage:
                if (e.interpolate != 3) p.sub = one(q.c[0], t, 0);
                break;
            case FxModule::Parameters:
                for (size_t k = 0; k < 4; k++)
                    if (!(q.f[k * 2 + 1] > 0)) p.din[k] = one(q.c[k], q.f[k * 2] > 0 ? v.time : t, 0);
                drive(q, p, false);
                break;
            case FxModule::Offset:
                if (!(q.f[0] > 0)) {
                    const float a = one(q.c[0], t, 0);
                    p.offset = q.f[1] == 1 ? p.offset + a : q.f[1] == 2 ? p.offset * a : a;
                }
                break;
            case FxModule::SubFilm:
                p.film = std::fmod(p.film + one(q.c[0], t, 30) * dt, float(e.columns * e.lines));
                p.sub = p.film;
                break;
            case FxModule::DirectPlace:
                {
                    const Matrix n = matrix({rotate(e.spin.x, e.spin.y, e.spin.z), e.origin, {1, 1, 1}})
                        * (e.local ? matrix({{}, {}, {1, 1, 1}}) : i.m);
                    p.pos = transformPoint(three(q.c[0], t, 0), n) + p.deviation;
                    break;
                }
            case FxModule::AccelerationOverLife:
                {
                    const Vec3 a = three(q.c[0], t, 0);
                    pushes = pushes + (e.local && q.f[0] > 0 ? inward(a, i.m) : a);
                    break;
                }
            case FxModule::Attractor:
                {
                    Vec3 target = three(q.c[0], v.time, 0);
                    if (e.local && q.f[2] > 0) target = inward(target - Vec3{i.m[12], i.m[13], i.m[14]}, i.m);
                    else if (!e.local && !(q.f[2] > 0))
                        target = transformPoint(target, i.m);
                    const Vec3 d = target - p.pos;
                    const float r = one(q.c[1], v.time, 0), l = size(d);
                    if (l > 1e-4f && l <= r) {
                        const Vec3 g = unit(d) * (one(q.c[2], q.f[0] > 0 ? (r - l) / r : v.time, 0) * dt);
                        p.vel = p.vel + g;
                        if (q.f[1] > 0) p.baseVel = p.baseVel + g;
                    }
                    break;
                }
            case FxModule::SpinOverLife:
                {
                    const float a = one(q.c[0], t, 1);
                    if (q.f[0] > 0) p.spin *= a;
                    else p.spin += a * kReturn * dt;
                    break;
                }
            case FxModule::ModelSpinRateSum:
                {
                    const Vec3 a = three(q.c[0], t, 0);
                    p.rateM = q.f[0] > 0 ? turn(p.rateM, a) : p.rateM + a * 360;
                    break;
                }
            case FxModule::FollowsSource:
                if (!e.local) p.pos = p.pos + turn(i.ownerVel * dt, three(q.c[0], t, 1));
                break;
            default:
                break;
        }
    const Vec3 a = (p.accel + pushes) * dt;
    p.vel = p.vel + a;
    p.baseVel = p.baseVel + a;
    if (p.drag != 0) {
        const float k = std::max(0.f, 1 - p.drag * dt);
        p.vel = p.vel * k;
        p.baseVel = p.baseVel * k;
    }
    p.before = p.pos;
    p.pos = p.pos + p.vel * dt;
    p.spin += p.rate * dt;
    p.spinM = p.spinM + p.rateM * dt;
    p.orbSpin = p.orbSpin + p.orbRate * dt;
}

void Particles::step(float dt, int state, const WhereIs& where, const Matrix& camera) {
    const float dtFrame = std::min(dt, .1f);
    follow(dt, state);
    std::erase_if(living_, [&](Alive& i) { return i.way.on && !fly(i, dtFrame); });
    for (Alive& i : living_) {
        shot_ = i.way.shot;
        const int priorTo = int(std::ceil(i.heats * 20));
        const float dtHeat = priorTo ? i.heats / float(priorTo) : 0;
        i.heats = 0;
        for (int drawGroups = 0; drawGroups <= priorTo; drawGroups++) {
            // whoever is born ahead (WarmupTime) runs that time at once
            const FxPlace& l = *i.place;
            dt = (drawGroups < priorTo ? dtHeat : dtFrame) * l.pace;
            Matrix b;
            if (i.loose) {
            } else if (!where(l.point, b)) {
                for (auto& v : i.at) {
                    v.end = true;
                    v.ps.clear();
                }
                continue;
            }
            // Some effects spawn at the barrel and from then on follow the view, without swaying with the weapon.
            if (!i.loose) i.m = matrix(l.local) * b;
            if (!i.loose && l.unmirrored && isMirrored(b)) i.m = mirrored(i.m);
            if (l.inCamera) {
                if (!i.loose) {
                    i.inCam = i.m * rigidInverse(camera);
                    i.loose = true;
                } else i.m = i.inCam * camera;
            }
            const auto& es = i.e->systems[size_t(l.system)].emitters;
            const Vec3 here{i.m[12], i.m[13], i.m[14]};
            const float moved = i.hasPlace ? size(here - i.where) : 0;
            i.ownerVel = i.hasPlace && dt > 0 ? (here - i.where) * (1 / dt) : Vec3{};
            i.where = here;
            i.hasPlace = true;
            // It ends with the weapon's state, before the animation: what never dies would cover what comes back at that moment
            // (the energy diamond of the Blackspyre).
            if ((l.vanishes & 16384) && !i.off && !(state & (l.action == names::kEquip ? 4 : 8))) finish(i, true);
            // Out of its states a permanent effect is only hidden and goes on running, as in the game. With 8192 it stops emitting,
            // what is in the air finishes, and it starts over in the next state.
            const bool vanishes = (l.vanishes & state) != 0;
            if (l.action == names::kAlways && (l.vanishes & 8192)) {
                if (vanishes) {
                    for (size_t k = 0; k < es.size(); k++) {
                        Alive1& v = i.at[k];
                        if (!i.still) {
                            if (es[k].killTurnsOff) v.ps.clear();
                            else std::erase_if(v.ps, [](const P1& p) { return p.perLife == 0; });
                        }
                        v.end = true;
                    }
                    i.still = true;
                } else if (i.still) {
                    i.still = false;
                    for (size_t k = 0; k < i.at.size(); k++) begin(es[k], i.at[k], std::max(0.f, l.lag));
                }
            }
            i.hidden = vanishes && !(l.vanishes & 8192);
            struct Message {
                int when;
                const std::string* name;
                Vec3 where;
            };
            std::vector<Message> messages;
            auto notify = [&](const FxEmitter& e, Alive1& v, int q, const Vec3& pos) {
                for (const auto& a : e.notifies)
                    if (a.when == q || a.when == FxEmitter::Any) {
                        if (a.each > 1 && v.banners++ % a.each) continue;
                        if ((a.first && v.recovery > 0) || (a.last && e.laps > 0 && v.recovery + 1 < e.laps)) continue;
                        if (messages.size() < 64)
                            messages.push_back({q, &a.name, e.local ? transformPoint(pos, i.m) : pos});
                    }
            };
            for (size_t k = 0; k < es.size(); k++) {
                // Glitchpop sign: the noisy version only appears on equip and reload; the rest of the time the still one stays.
                // Both together scrambled the text.
                if (l.action == names::kAlways && (es[k].name == "Logo_Glitch" || es[k].name == "Logo_Static")
                    && (es[k].name == "Logo_Glitch") != ((state & 12) != 0)) {
                    begin(es[k], i.at[k], 0);
                    i.at[k].ps.clear();
                    continue;
                }
                const FxEmitter& e = es[k];
                Alive1& v = i.at[k];
                for (P1& p : v.ps) {
                    change(e, v, p, dt, i);
                    if (p.t >= 1 && !e.notifies.empty() && !i.off) notify(e, v, FxEmitter::Dies, p.pos);
                }
                std::erase_if(v.ps, [](const P1& p) { return p.t >= 1; });
                if (v.end || i.off) {
                    v.end = true;
                    continue;
                }
                if (v.wait > 0) {
                    v.wait -= dt;
                    if (v.wait > 0) continue;
                }
                const float before = v.time;
                v.time += dt;
                const float tx = one(e.rate, v.time, 0) * one(e.rateScale, v.time, 1);
                if (!e.noRate) v.leftover += std::max(0.f, tx) * dt;
                int n = 0;
                if (e.distanceRate.n) {
                    v.walked += moved / e.perDistance * one(e.distanceRate, v.time, 0);
                    while (v.walked >= 1 && n < 200) {
                        v.walked -= 1;
                        n++;
                    }
                }
                const auto burst = [&] {
                    int many = 0;
                    for (size_t r = 0; r < e.bursts.size(); r++)
                        if (!v.went[r] && v.time >= e.bursts[r].t) {
                            v.went[r] = 1;
                            const auto& q = e.bursts[r];
                            const int a = q.min >= 0 && q.min < q.n ? q.min + int(luck() * float(q.n - q.min + 1)) : q.n;
                            many += int(std::ceil(float(a) * one(e.burstScale, v.time, 1)));
                        }
                    return many;
                };
                n += burst();
                if (before == 0 && !e.bursts.empty()) v.time = std::max(v.time, 1e-5f);
                while (v.leftover >= 1) {
                    v.leftover -= 1;
                    n++;
                }
                const auto give = [&](int many, float age) {
                    for (many = std::min(many, 200); many--;) {
                        const size_t had = v.ps.size();
                        spawn(e, v, i, where);
                        if (v.ps.size() > had) v.ps.back().t += age * v.ps.back().perLife;
                        if (!e.notifies.empty() && !v.ps.empty()) notify(e, v, FxEmitter::Spawns, v.ps.back().pos);
                    }
                };
                give(n, 0);
                if (e.duration > 0 && v.time >= v.dur - kSameTime) {
                    v.recovery++;
                    const int laps = e.laps <= 0 && (i.justOnce || l.action.starts_with(names::kShoot)) ? 1 : e.laps;
                    if (laps > 0 && v.recovery >= laps)
                        // a shot does not repeat by itself. In the permanent effect the endless particle spawns once and stays
                        {
                            v.end = true;
                            if (!i.kept && !continuous(l.action) && !lasts(l.action))
                                std::erase_if(v.ps, [](const P1& p) { return p.perLife == 0; });
                        }
                    else {
                        v.time -= std::max(1e-3f, v.dur);
                        if (!e.delayFirstOnly && e.lag > 0) {
                            v.wait = (e.minDelay >= 0 ? e.minDelay + (e.lag - e.minDelay) * luck() : e.lag) - v.time;
                            v.time = 0;
                        }
                        std::fill(v.went.begin(), v.went.end(), char(0));
                        // The next lap starts in this same step, as in the game: what lives for exactly one lap would be gone for a frame
                        // between two of them.
                        if (v.wait <= 0 && !e.bursts.empty()) {
                            v.time = std::max(0.f, v.time);
                            std::erase_if(v.ps, [](const P1& p) { return p.perLife > 0 && (1 - p.t) < kSameTime * p.perLife; });
                            give(burst(), v.time);
                        }
                    }
                }
            }
            for (const Message& r : messages)
                for (size_t k = 0; k < es.size(); k++)
                    for (const auto& s : es[k].listens)
                        if ((s.when == FxEmitter::Any || s.when == r.when) && _stricmp(s.name.c_str(), r.name->c_str()) == 0) {
                            const FxEmitter& e = es[k];
                            Alive1& v = i.at[k];
                            if (s.slays) {
                                v.ps.clear();
                                if (s.to) v.end = true;
                                continue;
                            }
                            Vec3 there = s.inSystem ? Vec3{i.m[12], i.m[13], i.m[14]} : r.where;
                            if (e.local) {
                                const Vec3 d = there - Vec3{i.m[12], i.m[13], i.m[14]};
                                float c[3];
                                for (size_t a = 0; a < 3; a++) {
                                    const Vec3 x{i.m[a * 4], i.m[a * 4 + 1], i.m[a * 4 + 2]};
                                    c[a] = dot(d, x) / std::max(1e-9f, dot(x, x));
                                }
                                there = {c[0], c[1], c[2]};
                            }
                            for (int n = std::clamp(int(std::lround(one(s.count, 0, 0))), 0, 100); n--;)
                                spawn(e, v, i, where, &there);
                        }
        }
    }
    std::erase_if(living_, [](const Alive& i) {
        return (i.off || !continuous(i.place->action)) && std::all_of(i.at.begin(), i.at.end(), [](const Alive1& v) {
            return v.end && v.ps.empty();
        });
    });
}

std::string Particles::list() const {
    std::string r;
    char b[512];
    for (const Alive& i : living_) {
        const auto& es = i.e->systems[size_t(i.place->system)].emitters;
        for (size_t k = 0; k < es.size(); k++)
            if (!i.at[k].ps.empty()) {
                const FxEmitter& e = es[k];
                const P1& p = i.at[k].ps[0];
                const Paint& q = (*i.pin)[size_t(e.parts.empty() ? 0 : e.parts[0])];
                const Vec3 w = e.local ? transformPoint(p.pos, i.m) : p.pos;
                std::snprintf(b, sizeof b,
                    "%s/%s at %s%s emitter %zu %s n%zu mat%d blend%d t%.2f size %.1f %.1f %.1f color %.2f %.2f %.2f %.2f dyn %.2f %.2f %.2f %.2f pos %.0f %.0f %.0f align%d axis%d X(%.1f %.1f %.1f) Y(%.1f %.1f %.1f) Z(%.1f %.1f %.1f)\n",
                    i.place->action.c_str(), i.e->systems[size_t(i.place->system)].name.c_str(), i.place->point.c_str(),
                    i.hidden ? " (hidden)" : "", k, e.model < 0 ? "sheet" : "mesh", i.at[k].ps.size(),
                    e.parts.empty() ? -1 : e.parts[0], q.blend, p.t, p.tam.x, p.tam.y, p.tam.z, p.color[0], p.color[1],
                    p.color[2], p.color[3], p.din[0], p.din[1], p.din[2], p.din[3], w.x, w.y, w.z, e.alignment, e.axis, i.m[0],
                    i.m[1], i.m[2], i.m[4], i.m[5], i.m[6], i.m[8], i.m[9], i.m[10]);
                r += b;
            }
    }
    return r;
}
