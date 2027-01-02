#include "game/weapons/impacts.h"
#include "game/weapons/impacts_shader.h"
#include "engine/assets/data_names.h"
#include "engine/render/shader.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <d3dcompiler.h>
#include <fstream>

// Categories of the marks in the file. The first wall uses the one of the weapon, by the size of its bullet.
enum { FirstStops = 3, NextWall, NextStops, WayOut };
static constexpr size_t kMaxMarks = 256;
static constexpr float kDartLife = 5;

float Impacts::at(const Curve& c, float x) {
    if (c.empty()) return 1;
    if (x <= c.front().first) return c.front().second;
    for (size_t i = 1; i < c.size(); i++)
        if (x < c[i].first) {
            const float k = (x - c[i - 1].first) / std::max(1e-6f, c[i].first - c[i - 1].first);
            return c[i - 1].second + (c[i].second - c[i - 1].second) * k;
        }
    return c.back().second;
}

static Vec3 straight(Vec3 v) {
    const float n = std::sqrt(dot(v, v));
    return n > 1e-6f ? v * (1 / n) : Vec3{ 0, 0, 1 };
}

static Vec3 sideways(const Vec3& n) { return straight(cross(std::fabs(n.z) < .9f ? Vec3{0, 0, 1} : Vec3{1, 0, 0}, n)); }

// X axis in the given direction, equal scale on the three axes.
static Matrix turned(const Vec3& p, const Vec3& x, float s) {
    const Vec3 y = sideways(x), z = cross(x, y);
    return {x.x * s, x.y * s, x.z * s, 0, y.x * s, y.y * s, y.z * s, 0, z.x * s, z.y * s, z.z * s, 0, p.x, p.y, p.z, 1};
}

static const char* const kFxMeasure =
    "cbuffer C : register(b0) { int4 p[32]; }; Texture2D<float> prof : register(t0); RWStructuredBuffer<float> r : register(u0); [numthreads(32, 1, 1)] void cs(uint3 i : SV_DispatchThreadID) { r[i.x] = prof.Load(int3(p[i.x].xy, 0)); }";

bool Impacts::init(Renderer& v, const std::wstring& file, std::string& error) try {
    data_.reset();
    auto o = std::make_shared<Data>();
    FileReader l;
    if (!readWhole(file, l.b)) throw std::runtime_error("impact file not found");
    char mark[4];
    l.copy(mark, 4);
    if (std::memcmp(mark, "TRIA", 4)) throw std::runtime_error("impact file from another version");
    std::vector<TextureCpu> ts;
    std::vector<PaintCpu> pt;
    readMaterials(l, ts, o->mat);
    readPaints(l, pt, o->mat.size(), ts.size());
    ID3D11Device* d = v.dev();
    o->fx.read(l, d, o->mat.size(), false);
    auto curve = [&] {
        Curve c(l.count(8));
        for (auto& q : c) {
            q.first = l.one<float>();
            q.second = l.one<float>();
        }
        return c;
    };
    for (size_t n = l.count(16); n--;) {
        const std::string name = l.text();
        OfWeapon a;
        a.category = l.one<int>();
        a.force.range = l.one<float>();
        a.force.strength = l.one<float>();
        o->weapons[name] = a;
    }
    o->walls.resists.resize(l.count(4));
    for (float& r : o->walls.resists) r = l.one<float>();
    o->walls.left = curve();
    for (size_t n = l.count(48); n--;) {
        const int c = l.one<int>(), s = l.one<int>();
        Line q;
        q.scale = curve();
        q.tex = l.one<int>();
        q.sum = l.one<int>();
        q.mirrors = q.sum & 2;
        q.hole = q.sum & 4;
        q.dent = q.sum & 8;
        q.sum &= 1;
        for (float* x : {&q.tam, &q.high, &q.life, &q.enters, &q.exits, &q.baseSpin, &q.spinRange, &q.contrast, &q.dark,
            &q.bright})
            *x = l.one<float>();
        q.markScale = curve();
        q.alongBullet = l.one<int>() != 0;
        if (q.tex < -1 || q.tex >= int(ts.size())) throw std::runtime_error("bad impact texture");
        o->lines[{c, s}] = std::move(q);
    }
    std::vector<float> corners(l.count(32) * 8);
    for (float& f : corners) f = l.one<float>();
    for (size_t n = l.count(48); n--;) {
        const std::string skin = l.text();
        OfSkin a;
        a.category = l.one<int>();
        a.action = l.text();
        a.surface = l.one<int>();
        Line q;
        q.sum = 3;
        q.tex = l.one<int>();
        for (float* x : {&q.tam, &q.high, &q.life, &q.exits}) *x = l.one<float>();
        if (q.life <= 0) q.life = q.exits;
        q.exits = std::min(q.exits, q.life);
        q.markScale = curve();
        q.soft = l.one<float>();
        if (q.tex < -1 || q.tex >= int(ts.size())) throw std::runtime_error("bad impact texture");
        if (a.action == "dart") {
            a.action.clear();
            a.dart = q.tex;
        }
        for (size_t c = l.count(12); c--; a.marks.push_back(q)) q.glow = l.one<Vec3>();
        o->skins.emplace(skin, std::move(a));
    }
    for (size_t n = l.count(8); n--;) {
        const std::string skin = l.text();
        o->ofKnives[skin] = l.one<int>();
    }
    for (size_t n = l.count(8); n--;) {
        const std::string name = l.text();
        o->swings[name] = curve();
    }
    for (Curve& c : o->perDamage) c = curve();
    if (l.p != l.b.size()) throw std::runtime_error("bad impact file");
    smoothGradients(ts, pt);
    o->tex = createTextures(d, ts);
    auto gray = [&](Line& q) {
        if (q.tex < 0 || !o->tex[size_t(q.tex)]) return;
        D3D11_SHADER_RESOURCE_VIEW_DESC sd;
        o->tex[size_t(q.tex)]->GetDesc(&sd);
        q.gray = sd.Format == DXGI_FORMAT_BC4_UNORM || sd.Format == DXGI_FORMAT_R8_UNORM;
    };
    for (auto& [k, q] : o->lines) gray(q);
    for (auto& [k, a] : o->skins)
        for (Line& q : a.marks) gray(q);
    o->pin = Paints::create(d, pt, o->tex);
    pi_.init(d);
    fx_.init(d);
    sparks_.init(d);
    auto c = [](HRESULT hr) { if (FAILED(hr)) throw std::runtime_error("Direct3D refused an impact resource"); };
    auto compile = [&](const char* name, const char* target, const char* source = kFxMark) {
        P<ID3DBlob> b, e;
        if (FAILED(compileShader(source, std::strlen(source), name, target, D3DCOMPILE_OPTIMIZATION_LEVEL3, &b, &e)))
            throw std::runtime_error(e ? static_cast<const char*>(e->GetBufferPointer()) : "impact shader");
        return b;
    };
    const auto bv = compile("vs", "vs_5_0"), bp = compile("ps", "ps_5_0");
    c(d->CreateVertexShader(bv->GetBufferPointer(), bv->GetBufferSize(), nullptr, &vs_));
    c(d->CreatePixelShader(bp->GetBufferPointer(), bp->GetBufferSize(), nullptr, &ps_));
    const auto bm = compile("cs", "cs_5_0", kFxMeasure);
    c(d->CreateComputeShader(bm->GetBufferPointer(), bm->GetBufferSize(), nullptr, &cs_));
    const CD3D11_BUFFER_DESC m0(kMeasures * 16, D3D11_BIND_CONSTANT_BUFFER),
        m1(kMeasures * 4, D3D11_BIND_UNORDERED_ACCESS, D3D11_USAGE_DEFAULT, 0, D3D11_RESOURCE_MISC_BUFFER_STRUCTURED, 4),
        m2(kMeasures * 4, 0, D3D11_USAGE_STAGING, D3D11_CPU_ACCESS_READ);
    c(d->CreateBuffer(&m0, nullptr, &cbMede_));
    c(d->CreateBuffer(&m1, nullptr, &output_));
    c(d->CreateBuffer(&m2, nullptr, &recovery_));
    c(d->CreateUnorderedAccessView(output_.Get(), nullptr, &uav_));
    const CD3D11_BUFFER_DESC b(224, D3D11_BIND_CONSTANT_BUFFER);
    c(d->CreateBuffer(&b, nullptr, &cb_));
    if (!corners.empty()) {
        o->dartCorners = UINT(corners.size() / 8);
        const CD3D11_BUFFER_DESC k(UINT(corners.size() * 4), D3D11_BIND_SHADER_RESOURCE, D3D11_USAGE_IMMUTABLE, 0,
            D3D11_RESOURCE_MISC_BUFFER_STRUCTURED, 32);
        const D3D11_SUBRESOURCE_DATA from{corners.data(), 0, 0};
        P<ID3D11Buffer> buffer;
        c(d->CreateBuffer(&k, &from, &buffer));
        c(d->CreateShaderResourceView(buffer.Get(), nullptr, &o->dart));
    }
    const auto dv = compile("vs", "vs_5_0", kFxDart), dp = compile("ps", "ps_5_0", kFxDart);
    c(d->CreateVertexShader(dv->GetBufferPointer(), dv->GetBufferSize(), nullptr, &vsDart_));
    c(d->CreatePixelShader(dp->GetBufferPointer(), dp->GetBufferSize(), nullptr, &psDart_));
    const CD3D11_BUFFER_DESC bd1(144, D3D11_BIND_CONSTANT_BUFFER);
    c(d->CreateBuffer(&bd1, nullptr, &cbDart_));
    CD3D11_SAMPLER_DESC sd(D3D11_DEFAULT);
    sd.Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR;
    sd.AddressU = sd.AddressV = D3D11_TEXTURE_ADDRESS_CLAMP;
    c(d->CreateSamplerState(&sd, &sa_));
    CD3D11_BLEND_DESC bd(D3D11_DEFAULT);
    auto& r = bd.RenderTarget[0];
    r.BlendEnable = TRUE;
    r.SrcBlend = D3D11_BLEND_DEST_COLOR;
    r.DestBlend = D3D11_BLEND_SRC_COLOR;
    c(d->CreateBlendState(&bd, &fold_));
    r.SrcBlend = D3D11_BLEND_SRC_ALPHA;
    r.DestBlend = D3D11_BLEND_INV_SRC_ALPHA;
    c(d->CreateBlendState(&bd, &covers_));
    r.DestBlend = D3D11_BLEND_ONE;
    c(d->CreateBlendState(&bd, &adds_));
    CD3D11_DEPTH_STENCIL_DESC zd(D3D11_DEFAULT);
    zd.DepthEnable = FALSE;
    c(d->CreateDepthStencilState(&zd, &ds_));
    zd.DepthEnable = TRUE;
    zd.DepthFunc = D3D11_COMPARISON_GREATER_EQUAL;
    c(d->CreateDepthStencilState(&zd, &dsDart_));
    CD3D11_RASTERIZER_DESC rd(D3D11_DEFAULT);
    rd.CullMode = D3D11_CULL_FRONT;
    rd.DepthClipEnable = FALSE;
    c(d->CreateRasterizerState(&rd, &rs_));
    rd.CullMode = D3D11_CULL_NONE;
    c(d->CreateRasterizerState(&rd, &rsDart_));
    data_ = std::move(o);
    fx_.prepare(data_, data_->fx, data_->pin);
    return true;
}

catch (const std::exception& e) {
    error = e.what();
    return false;
}

const WallRules& Impacts::walls() const {
    static const WallRules none;
    return data_ ? data_->walls : none;
}

BulletForce Impacts::force(const std::string& weapon) const {
    if (!data_) return {};
    const auto i = data_->weapons.find(weapon);
    return i == data_->weapons.end() ? BulletForce{} : i->second.force;
}

void Impacts::wall(const Vec3& eye, const Vec3& dir, const Touch& touch, const std::string& weapon, const std::string& skin,
    const WeaponEffects* worn) {
    if (data_) fresh_.push_back({eye + dir * touch.dist, touch.n, dir, eye, touch.surface, weapon, skin, colorOf(skin, worn), touch.dist, touch.kind});
}

void Impacts::takeMeasure(Renderer& v, const Camera& cam) {
    if (fresh_.empty()) return;
    const float cy = std::cos(cam.yaw), sy = std::sin(cam.yaw), cp = std::cos(cam.tilt), sp = std::sin(cam.tilt);
    float vp[16];
    cameraMatrix(cam, v.aspect(), vp);
    int points[kMeasures][4]{};
    UINT n = 0;
    for (Pending& b : fresh_) {
        const float w = vp[12] * b.p.x + vp[13] * b.p.y + vp[14] * b.p.z + vp[15];
        const Vec3 outside = b.eye - cam.eye;
        // only the first wall is on the screen in front of the bullet
        if (b.kind > Touch::FirstStops || n >= kMeasures || w < 5 || dot(outside, outside) > 1) continue;
        const float x = (vp[0] * b.p.x + vp[1] * b.p.y + vp[2] * b.p.z + vp[3]) / w,
            y = (vp[4] * b.p.x + vp[5] * b.p.y + vp[6] * b.p.z + vp[7]) / w;
        if (std::fabs(x) >= 1 || std::fabs(y) >= 1) continue;
        b.px = int(n);
        b.forward = std::max(.05f, b.dir.x * cy * cp + b.dir.y * sy * cp + b.dir.z * sp);
        points[n][0] = int((x + 1) * .5f * v.width());
        points[n][1] = int((1 - y) * .5f * v.height());
        n++;
    }
    if (n) {
        ID3D11DeviceContext* x = v.ctx();
        ID3D11ShaderResourceView *z = v.readDepth(true), *nothing = nullptr;
        ID3D11UnorderedAccessView* without = nullptr;
        x->UpdateSubresource(cbMede_.Get(), 0, nullptr, points, 0, 0);
        x->CSSetShader(cs_.Get(), nullptr, 0);
        x->CSSetConstantBuffers(0, 1, cbMede_.GetAddressOf());
        x->CSSetShaderResources(0, 1, &z);
        x->CSSetUnorderedAccessViews(0, 1, uav_.GetAddressOf(), nullptr);
        x->Dispatch(1, 1, 1);
        x->CSSetUnorderedAccessViews(0, 1, &without, nullptr);
        x->CSSetShaderResources(0, 1, &nothing);
        x->CopyResource(recovery_.Get(), output_.Get());
        v.readDepth(false);
    }
    measuring_ = std::move(fresh_);
    fresh_.clear();
}

void Impacts::complain(const Trouble& t) {
    if (troubles.size() < 16) troubles.push_back(t);
}

void Impacts::respond(Renderer& v) {
    if (measuring_.empty()) return;
    float z[kMeasures]{};
    bool answered = false;
    if (std::any_of(measuring_.begin(), measuring_.end(), [](const Pending& b) { return b.px >= 0; }))
        if (D3D11_MAPPED_SUBRESOURCE m{}; SUCCEEDED(v.ctx()->Map(recovery_.Get(), 0, D3D11_MAP_READ, 0, &m))) {
            std::memcpy(z, m.pData, sizeof z);
            v.ctx()->Unmap(recovery_.Get(), 0);
            answered = true;
        }
    for (Pending& b : measuring_) {
        if (b.px >= 0 && z[b.px] > 1e-6f) {
            const float d = 5 / z[b.px] / b.forward;
            if (std::fabs(d - b.dist) < 60) {
                deviation = d - b.dist;
                b.dist = d;
                b.p = b.eye + b.dir * d;
            } else complain({Trouble::NotDrawn, b.surface, b.p});
        } else if (b.px >= 0 && answered) complain({Trouble::NotDrawn, b.surface, b.p});
        addMark(b);
    }
    measuring_.clear();
}

void Impacts::addMark(const Pending& b) {
    const Data& o = *data_;
    OfWeapon a;
    if (const auto i = o.weapons.find(b.weapon); i != o.weapons.end()) a = i->second;
    const int surface = b.surface;
    const Vec3 &p = b.p, &n = b.n;
    const float dist = b.dist;
    if (!b.skin.empty() && b.kind <= Touch::FirstStops) addOfSkin(b, b.kind == Touch::First ? a.category : int(FirstStops));
    int category = b.kind == Touch::First ? a.category : FirstStops + int(b.kind) - int(Touch::FirstStops);
    auto i = o.lines.find({category, surface});
    if (i == o.lines.end() && b.kind == Touch::FirstStops) i = o.lines.find({category = a.category, surface});
    if (!surface) complain({Trouble::NoSurface, surface, p});
    else if (i == o.lines.end() && b.kind <= Touch::FirstStops) complain({Trouble::NoEffect, surface, p});
    // no defined type: concrete (our choice), but nothing comes out of a surface that has no such effect
    if (i == o.lines.end() && b.kind > Touch::FirstStops && surface) return;
    if (i == o.lines.end()) i = o.lines.find({category = b.kind == Touch::First ? a.category : category, 1});
    if (i == o.lines.end()) return;
    lastSurface = surface;
    lastTable = category;
    const Line& q = i->second;
    fx_.release(data_, o.fx, o.pin, std::to_string(category) + "." + std::to_string(i->first.second),
        turned(p, q.alongBullet ? b.dir : n, at(q.scale, dist)));
    place(q, p, n, dist);
}

// Which color of the marks of the skin the weapon shows: the one its lights ended the last inspection with. Before any, the first.
int Impacts::colorOf(const std::string& skin, const WeaponEffects* worn) const {
    int best = 0, most = 0;
    if (!worn || worn->color < 0) return best;
    const auto [from, until] = data_->skins.equal_range(skin);
    for (auto i = from; i != until; ++i)
        for (size_t k = 0; k < i->second.marks.size(); k++) {
            const Vec3 g0 = i->second.marks[k].glow, c = g0 * (1 / std::sqrt(std::max(1e-9f, dot(g0, g0))));
            int n = 0;
            for (const FxGlow& g : worn->glows)
                if (g.action == names::kInspect && g.turn == worn->color)
                    for (size_t e = 0; e + 2 < g.end.size(); e++) {
                        const Vec3 q{g.end[e], g.end[e + 1], g.end[e + 2]};
                        const float size = std::sqrt(dot(q, q));
                        n += size > .05f && dot(q, c) > size * .9999f;
                    }
            if (n > most) {
                most = n;
                best = int(k);
            }
        }
    return best;
}

void Impacts::addOfSkin(const Pending& b, int category) {
    const auto [from, until] = data_->skins.equal_range(b.skin);
    for (auto i = from; i != until; ++i) {
        const OfSkin& a = i->second;
        if (a.category != category || (a.surface >= 0 && a.surface != b.surface)) continue;
        // the dart points into the wall, a little out of it and at twice its size, as the game's logic says
        if (a.dart >= 0) {
            if (darts_.size() >= kMaxMarks) darts_.erase(darts_.begin());
            darts_.push_back({turned(b.p + b.n * 2.887f, b.n * -1, 2), a.dart});
        }
        if (!a.action.empty()) fx_.release(data_, data_->fx, data_->pin, a.action, turned(b.p, b.n, 1));
        if (!a.marks.empty()) place(a.marks[size_t(b.rolled) % a.marks.size()], b.p, b.n, b.dist);
    }
}

void Impacts::place(const Line& q, const Vec3& p, const Vec3& n, float dist) {
    if (q.tex < 0) return;
    const float g = (q.baseSpin + std::uniform_real_distribution<float>(-1, 1)(rng_) * q.spinRange) * .0174532925f;
    const Vec3 x = sideways(n), y = cross(n, x);
    if (marks_.size() >= kMaxMarks) marks_.erase(marks_.begin());
    // minimum height of 4: the collision model and the drawn one do not always match
    marks_.push_back({p, n, x * std::cos(g) + y * std::sin(g), q.tam * at(q.markScale, dist), std::max(q.high, 4.f), 0, &q});
}

void Impacts::clearInside(const Box& box) {
    const auto inside = [&](const Vec3& p) {
        return p.x > box.min.x && p.y > box.min.y && p.z > box.min.z && p.x < box.max.x && p.y < box.max.y && p.z < box.max.z;
    };
    std::erase_if(marks_, [&](const Mark& m) { return inside(m.p); });
    std::erase_if(darts_, [&](const Dart& d) { return inside({d.m[12], d.m[13], d.m[14]}); });
}

void Impacts::ofPart(const std::string& effect, const Matrix& where, bool stays) {
    if (data_) fx_.release(data_, data_->fx, data_->pin, "part." + effect, where, -1, stays);
}

bool Impacts::hasOfPart(const std::string& effect) const { return !data_ || fx_.has("part." + effect); }

void Impacts::endOfPart(const std::string& effect) { fx_.turnOff("part." + effect); }

void Impacts::swing(const Vec3& p, const Vec3& n, const Vec3& dir, int which, const std::string& skin) {
    if (!data_) return;
    const Data& o = *data_;
    const auto own = o.ofKnives.find(skin);
    const int category = (own != o.ofKnives.end() ? own->second : 10) + (which > 3 ? which - 4 : which);
    fx_.release(data_, o.fx, o.pin, std::to_string(category) + ".1", turned(p, n, 1));
    int count = 0;
    while (o.lines.contains({category, count + 1})) count++;
    if (!count) return;
    const Line& q = o.lines.at({category, 1 + int(rng_() % unsigned(count))});
    if (q.tex < 0) return;
    Vec3 x = cross(Vec3{0, 0, 1}, dir);
    x = x - n * dot(x, n);
    if (dot(x, x) < 1e-4f) x = sideways(n);
    x = straight(x);
    const Vec3 y = cross(n, x);
    const float g = q.baseSpin * .0174532925f;  // the scratch follows the attacker's side, with the rotation of each swing
    if (marks_.size() >= kMaxMarks) marks_.erase(marks_.begin());
    marks_.push_back({p, n, x * std::cos(g) + y * std::sin(g), q.tam, std::max(q.high, 4.f), 0, &q});
}

void Impacts::body(const Vec3& p, const Vec3& dir, int region, bool killed, bool blood, float dist, float falloff,
    int rider) {
    if (!data_) return;
    const std::string name = std::string(blood ? names::kBloodPrefix : names::kSparkPrefix)
        + (region == 1 ? names::kHead : region == 2 ? names::kLeg : names::kBody) + (killed ? names::kKillPulse : "");
    const auto i = data_->swings.find(name);
    if (i != data_->swings.end())
        (blood ? fx_ : sparks_).release(data_, data_->fx, data_->pin, name, turned(p, dir,
            at(i->second, dist) * at(data_->perDamage[region == 1], falloff)), rider);
}

std::string Impacts::list() const {
    std::string r = fx_.list() + sparks_.list();
    for (const Mark& m : marks_)
        for (const auto& [key, line] : data_->lines)
            if (&line == m.l) {
                char b[160];
                std::snprintf(b, sizeof b, "mark %d.%d tex %d covers %d gray %d at %.0f %.0f %.0f normal %.2f %.2f %.2f half %.1f\n",
                    key.first, key.second, line.tex, line.sum, line.gray, m.p.x, m.p.y, m.p.z, m.n.x, m.n.y, m.n.z, m.tam);
                r += b;
            }
    return r;
}

static bool invert(const float m[16], float r[16]) {
    double a[4][8]{};
    for (int i = 0; i < 4; i++) {
        for (int j = 0; j < 4; j++) a[i][j] = m[i * 4 + j];
        a[i][4 + i] = 1;
    }
    for (int c = 0; c < 4; c++) {
        int k = c;
        for (int i = c + 1; i < 4; i++)
            if (std::fabs(a[i][c]) > std::fabs(a[k][c])) k = i;
        if (std::fabs(a[k][c]) < 1e-12) return false;
        std::swap(a[k], a[c]);
        const double q = 1 / a[c][c];
        for (double& x : a[c]) x *= q;
        for (int i = 0; i < 4; i++)
            if (i != c) {
                const double z = a[i][c];
                for (int j = 0; j < 8; j++) a[i][j] -= z * a[c][j];
            }
    }
    for (int i = 0; i < 4; i++)
        for (int j = 0; j < 4; j++) r[i * 4 + j] = float(a[i][4 + j]);
    return true;
}

void Impacts::draw(Renderer& v, const Camera& cam, const Light& light, const Vec3& air, float sunVisible, const Vec3& sun,
    ID3D11ShaderResourceView* reflection, float dt) {
    if (!data_) return;
    ID3D11DeviceContext* x = v.ctx();
    respond(v);
    takeMeasure(v, cam);
    for (Mark& m : marks_) m.t += dt;
    std::erase_if(marks_, [](const Mark& m) { return m.t >= m.l->life; });
    if (!marks_.empty()) {
        struct {
            float vp[16], inv[16];
            float p[4], n[4], a[4], screen[4], tone[4], glow[4];
        } q{};
        static_assert(sizeof q == 224);
        Camera nearby = cam;
        nearby.eye = {};
        cameraMatrix(nearby, v.aspect(), q.vp);
        if (invert(q.vp, q.inv)) {
            ID3D11ShaderResourceView* z = v.readDepth(true);
            x->OMSetDepthStencilState(ds_.Get(), 0);
            x->RSSetState(rs_.Get());
            x->IASetInputLayout(nullptr);
            x->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
            x->VSSetShader(vs_.Get(), nullptr, 0);
            x->PSSetShader(ps_.Get(), nullptr, 0);
            x->VSSetConstantBuffers(0, 1, cb_.GetAddressOf());
            x->PSSetConstantBuffers(0, 1, cb_.GetAddressOf());
            x->PSSetSamplers(0, 1, sa_.GetAddressOf());
            x->PSSetShaderResources(0, 1, &z);
            const float cy = std::cos(cam.yaw), sy = std::sin(cam.yaw), cp = std::cos(cam.tilt), sp = std::sin(cam.tilt);
            for (const Mark& m : marks_) {
                const Vec3 p = m.p - cam.eye;
                if (p.x * cy * cp + p.y * sy * cp + p.z * sp < -m.tam * 2) continue;
                const Line& l = *m.l;
                const float strength = std::min({1.f, l.enters > 0 ? m.t / l.enters : 1.f, l.exits > 0 ? (l.life - m.t) / l.exits
                    : 1.f});
                const float data[24] = {p.x, p.y, p.z, m.tam, m.n.x, m.n.y, m.n.z, m.high, m.a.x, m.a.y, m.a.z, strength,
                    v.width(), v.height(), float(l.hole ? 2 : l.dent ? -1 : l.sum), light.ambient * .4f + light.sun * sunVisible * .3f, l.contrast, l.dark,
                    l.bright, float(l.gray + 2 * l.mirrors), l.glow.x, l.glow.y, l.glow.z, l.soft};
                std::memcpy(q.p, data, sizeof data);
                x->UpdateSubresource(cb_.Get(), 0, nullptr, &q, 0, 0);
                x->OMSetBlendState(l.sum == 3 ? adds_.Get() : l.sum ? covers_.Get() : fold_.Get(), nullptr, ~0u);
                x->PSSetShaderResources(1, 1, data_->tex[size_t(l.tex)].GetAddressOf());
                x->Draw(36, 0);
            }
            ID3D11ShaderResourceView* nothing[2]{};
            x->PSSetShaderResources(0, 2, nothing);
            x->OMSetBlendState(nullptr, nullptr, ~0u);
            x->RSSetState(nullptr);
            v.readDepth(false);
        }
    }
    drawDarts(v, cam, light.ambient * .4f + light.sun * sunVisible * .3f, sun, dt);
    if (!fx_.count() && !sparks_.count() && fx_.isWarm()) return;
    const float cy = std::cos(cam.yaw), sy = std::sin(cam.yaw), cp = std::cos(cam.tilt), sp = std::sin(cam.tilt);
    const Matrix eye{cy * cp, sy * cp, sp, 0, -sy, cy, 0, 0, -cy * sp, -sy * sp, cp, 0, cam.eye.x, cam.eye.y, cam.eye.z, 1};
    for (Particles* f : {&fx_, &sparks_}) {
        f->carry(carrier);
        f->step(dt, 0, [](const std::string&, Matrix&) { return false; }, eye);
    }
    ModelFrame qm{};
    cameraMatrix(cam, v.aspect(), qm.vp);
    std::memcpy(qm.eye, &cam.eye, 12);
    pi_.climb(x, pi_.cb.Get(), &qm, sizeof qm);
    pi_.bind(x);
    pi_.models(x);
    PaintFrame qp;
    qp.cam = cam;
    qp.aspect = v.aspect();
    qp.width = v.width();
    qp.height = v.height();
    qp.air(air);
    qp.sun = sun;
    qp.sunColor = Vec3{1, .9f, .75f} * (light.sun * (.2f + .8f * sunVisible));
    qp.reflection = reflection;
    pi_.originals.frame(x, qp);
    pi_.originals.scene(v.copyScene());
    ID3D11ShaderResourceView *z = nullptr, *mk = nullptr;
    v.copyDepth(z, mk);
    pi_.originals.depth(z, mk);
    fx_.warm(x, pi_.originals);
    fx_.draw(v, pi_.originals, cam);
    if (sparks_.count()) {
        v.beginScreenColors(light.exposure);
        sparks_.draw(v, pi_.originals, cam);
        v.endScreenColors(light.exposure);
    }
    pi_.originals.depth(nullptr, nullptr);
}

void Impacts::drawDarts(Renderer& v, const Camera& cam, float light, const Vec3& sun, float dt) {
    for (Dart& e : darts_) e.t += dt;
    std::erase_if(darts_, [](const Dart& e) { return e.t >= kDartLife; });
    if (darts_.empty() || !data_->dart) return;
    ID3D11DeviceContext* x = v.ctx();
    x->OMSetDepthStencilState(dsDart_.Get(), 0);
    x->OMSetBlendState(nullptr, nullptr, ~0u);
    x->RSSetState(rsDart_.Get());
    x->IASetInputLayout(nullptr);
    x->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    x->VSSetShader(vsDart_.Get(), nullptr, 0);
    x->PSSetShader(psDart_.Get(), nullptr, 0);
    x->VSSetConstantBuffers(0, 1, cbDart_.GetAddressOf());
    x->PSSetConstantBuffers(0, 1, cbDart_.GetAddressOf());
    x->VSSetShaderResources(0, 1, data_->dart.GetAddressOf());
    x->PSSetSamplers(0, 1, sa_.GetAddressOf());
    struct {
        float vp[16];
        Matrix m;
        float light[4];
    } q{};
    static_assert(sizeof q == 144);
    cameraMatrix(cam, v.aspect(), q.vp);
    for (const Dart& e : darts_) {
        q.m = e.m;
        const float data[4] = {sun.x, sun.y, sun.z, light};
        std::memcpy(q.light, data, sizeof data);
        x->UpdateSubresource(cbDart_.Get(), 0, nullptr, &q, 0, 0);
        if (e.tex >= 0) x->PSSetShaderResources(1, 1, data_->tex[size_t(e.tex)].GetAddressOf());
        x->Draw(data_->dartCorners, 0);
    }
    ID3D11ShaderResourceView* nothing = nullptr;
    x->VSSetShaderResources(0, 1, &nothing);
    x->PSSetShaderResources(1, 1, &nothing);
    x->RSSetState(nullptr);
}
