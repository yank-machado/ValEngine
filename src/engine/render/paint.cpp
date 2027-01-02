#include "engine/render/paint.h"
#include "engine/render/texture_filter.h"
#include <chrono>
#include <cstring>
#include <d3dcompiler.h>
#include <string_view>

constexpr int kDepth = 24, kMask = 47;  // in the same block: the scene depth and the mask of who drew each point
// item of the transparent pass texture block: the scene already drawn. Left empty, materials that distort the background came out
// black (Neptune flash)
constexpr int kSceneColor = 45;
static void c(HRESULT hr) { if (FAILED(hr)) throw std::runtime_error("Direct3D refused a game material"); }

void smoothGradients(std::vector<TextureCpu>& ts, const std::vector<PaintCpu>& ps) {
    constexpr int kSide = 256, kSmall = 8;
    std::vector<int> attaches(ts.size(), -1);
    for (const PaintCpu& p : ps)
        for (const auto& t : p.textures)
            if (t.id >= 0 && size_t(t.id) < ts.size()) attaches[size_t(t.id)] = std::max(attaches[size_t(t.id)], t.attaches);
    for (size_t i = 0; i < ts.size(); i++) {
        TextureCpu& t = ts[i];
        // 4: point by point on purpose
        if (attaches[i] < 0 || attaches[i] & 4 || t.format != 61 || t.w > kSmall || t.h > kSmall || t.w * t.h < 2) continue;
        const auto edge = [](int k, int n, bool clamps) { return clamps ? std::clamp(k, 0, n - 1) : (k + n) % n; };
        std::vector<unsigned char> r(size_t(kSide) * kSide * 2);
        for (int y = 0; y < kSide; y++)
            for (int x = 0; x < kSide; x++) {
                const float u = (float(x) + .5f) / kSide * float(t.w) - .5f, v = (float(y) + .5f) / kSide * float(t.h) - .5f;
                const int x0 = int(std::floor(u)), y0 = int(std::floor(v));
                const auto at = [&](int a, int b) {
                    return float(t.mips[0][size_t(edge(b, t.h, attaches[i] & (2 | 16)) * t.w + edge(a, t.w, attaches[i] & (1 | 8)))]);
                };
                const float fx = u - float(x0), fy = v - float(y0);
                const float c = (at(x0, y0) * (1 - fx) + at(x0 + 1, y0) * fx) * (1 - fy)
                    + (at(x0, y0 + 1) * (1 - fx) + at(x0 + 1, y0 + 1) * fx) * fy;
                const auto n = static_cast<unsigned short>(std::lround(c * 257));
                std::memcpy(&r[size_t(y * kSide + x) * 2], &n, 2);
            }
        t = {56, 0, kSide, kSide, {std::move(r)}};
    }
}

void readPaints(FileReader& l, std::vector<PaintCpu>& ps, size_t materials, size_t textures) {
    if (l.count(4) != materials) throw std::runtime_error("wrong number of materials");
    ps.resize(materials);
    auto program = [&](ProgramCpu& p) {
        p.code.resize(l.count(1));
        l.copy(p.code.data(), p.code.size());
        p.blocks.resize(l.count(8));
        for (auto& b : p.blocks) {
            b.first = l.one<int>();
            b.second = l.one<int>();
            if (b.first < 0 || b.first >= 14 || b.second < 0 || (b.second >= kBlocks && b.second != kRibbon))
                throw std::runtime_error("bad material");
        }
        p.resources.resize(l.count(16));
        for (auto& r : p.resources) {
            l.copy(&r, 16);
            if (r.pos < 0 || r.pos >= (r.sample ? 16 : 32) || r.block < 0 || r.block >= kBlocks || r.index < 0)
                throw std::runtime_error("bad material");
        }
    };
    for (auto& p : ps) {
        if (!(p.exists = l.one<int>() != 0)) continue;
        // low byte: blend mode; bit 8: object; high half: priority
        const int mode = l.one<int>();
        p.blend = mode & 255;
        p.object = (mode & 256) != 0;
        p.priority = mode >> 16;
        p.twoSided = l.one<int>();
        if (p.blend < 0 || p.blend > 5) throw std::runtime_error("bad blend mode");
        program(p.vs);
        program(p.ps);
        p.stats.resize(l.count(4));
        if (!p.stats.empty()) l.copy(p.stats.data(), p.stats.size() * 4);
        p.globals.resize(l.count(4));
        if (p.globals.size() > 4) throw std::runtime_error("too many global values");
        for (auto& g : p.globals) {
            g.resize(l.count(4));
            if (!g.empty()) l.copy(g.data(), g.size() * 4);
        }
        p.textures.resize(l.count(12));
        for (auto& t : p.textures) {
            l.copy(&t, 12);
            if (t.id < -1 || t.id >= int(textures)) throw std::runtime_error("bad material texture");
        }
    }
}

std::vector<Paint> Paints::create(ID3D11Device* d, const std::vector<PaintCpu>& ps,
    const std::vector<P<ID3D11ShaderResourceView>>& tex) {
    // Vertex in three parts: ours (52 bytes), the extra (64 bytes) and one of zeros for what the weapon lacks.
    static const D3D11_INPUT_ELEMENT_DESC el[] = { {"ATTRIBUTE", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 0,
        D3D11_INPUT_PER_VERTEX_DATA, 0}, {"ATTRIBUTE", 3, DXGI_FORMAT_R8G8B8A8_UINT, 0, 32, D3D11_INPUT_PER_VERTEX_DATA, 0},
        {"ATTRIBUTE", 4, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, 36, D3D11_INPUT_PER_VERTEX_DATA, 0},
        {"ATTRIBUTE", 1, DXGI_FORMAT_R32G32B32_FLOAT, 1, 0, D3D11_INPUT_PER_VERTEX_DATA, 0},
        {"ATTRIBUTE", 2, DXGI_FORMAT_R32G32B32A32_FLOAT, 1, 12, D3D11_INPUT_PER_VERTEX_DATA, 0},
        {"ATTRIBUTE", 5, DXGI_FORMAT_R32G32B32A32_FLOAT, 1, 28, D3D11_INPUT_PER_VERTEX_DATA, 0},
        {"ATTRIBUTE", 6, DXGI_FORMAT_R32G32B32A32_FLOAT, 1, 44, D3D11_INPUT_PER_VERTEX_DATA, 0},
        {"ATTRIBUTE", 13, DXGI_FORMAT_B8G8R8A8_UNORM, 1, 60, D3D11_INPUT_PER_VERTEX_DATA, 0},
        {"ATTRIBUTE", 14, DXGI_FORMAT_R8G8B8A8_UINT, 2, 0, D3D11_INPUT_PER_VERTEX_DATA, 0},
        {"ATTRIBUTE", 15, DXGI_FORMAT_R32G32B32A32_FLOAT, 2, 0, D3D11_INPUT_PER_VERTEX_DATA, 0},
        {"ATTRIBUTE", 7, DXGI_FORMAT_R32G32B32A32_FLOAT, 2, 0, D3D11_INPUT_PER_VERTEX_DATA, 0},
        {"ATTRIBUTE", 8, DXGI_FORMAT_R32G32B32A32_FLOAT, 2, 0, D3D11_INPUT_PER_VERTEX_DATA, 0},
        {"ATTRIBUTE", 9, DXGI_FORMAT_R32G32B32A32_FLOAT, 2, 0, D3D11_INPUT_PER_VERTEX_DATA, 0},
        {"ATTRIBUTE", 10, DXGI_FORMAT_R32G32B32A32_FLOAT, 2, 0, D3D11_INPUT_PER_VERTEX_DATA, 0}};
    // Flat particle: sheet corner and one record per particle. Particle with model: model vertex and one record per particle.
    constexpr auto I = D3D11_INPUT_PER_INSTANCE_DATA;
    constexpr auto V = D3D11_INPUT_PER_VERTEX_DATA;
    constexpr auto F4 = DXGI_FORMAT_R32G32B32A32_FLOAT;
    constexpr auto F2 = DXGI_FORMAT_R32G32_FLOAT;
    static const D3D11_INPUT_ELEMENT_DESC sheet[] = {{"ATTRIBUTE", 4, F2, 0, 0, V, 0}, {"ATTRIBUTE", 0, F4, 1, 0, I, 1},
        {"ATTRIBUTE", 1, F4, 1, 16, I, 1}, {"ATTRIBUTE", 2, F4, 1, 32, I, 1}, {"ATTRIBUTE", 3, F4, 1, 48, I, 1},
        {"ATTRIBUTE", 5, F4, 1, 64, I, 1}};
    static const D3D11_INPUT_ELEMENT_DESC mesh[] = {{"ATTRIBUTE", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 0, V, 0},
        {"ATTRIBUTE", 1, DXGI_FORMAT_R32G32B32_FLOAT, 0, 12, V, 0}, {"ATTRIBUTE", 2, F4, 0, 24, V, 0},
        {"ATTRIBUTE", 3, DXGI_FORMAT_B8G8R8A8_UNORM, 0, 72, V, 0}, {"ATTRIBUTE", 4, F2, 0, 40, V, 0},
        {"ATTRIBUTE", 5, F2, 0, 48, V, 0}, {"ATTRIBUTE", 6, F2, 0, 56, V, 0}, {"ATTRIBUTE", 7, F2, 0, 64, V, 0},
        {"ATTRIBUTE", 8, F4, 1, 0, I, 1}, {"ATTRIBUTE", 9, F4, 1, 16, I, 1}, {"ATTRIBUTE", 10, F4, 1, 32, I, 1},
        {"ATTRIBUTE", 14, F4, 1, 48, I, 1}, {"ATTRIBUTE", 15, F4, 1, 64, I, 1},
        {"ATTRIBUTE", 11, DXGI_FORMAT_R32G32B32A32_SINT, 1, 80, I, 1}, {"ATTRIBUTE", 12, F2, 1, 96, I, 1},
        {"ATTRIBUTE", 13, F4, 1, 112, I, 1}};
    // ribbon: vertices already placed in the world
    static const D3D11_INPUT_ELEMENT_DESC ribbon[] = {{"ATTRIBUTE", 0, F4, 0, 0, V, 0}, {"ATTRIBUTE", 1, F4, 0, 16, V, 0},
        {"ATTRIBUTE", 2, F4, 0, 32, V, 0}, {"ATTRIBUTE", 3, F4, 0, 48, V, 0}, {"ATTRIBUTE", 4, F4, 0, 64, V, 0},
        {"ATTRIBUTE", 5, F4, 0, 80, V, 0}};
    std::vector<Paint> r(ps.size());
    std::map<std::string_view, size_t> seenV, seenP;
    for (size_t i = 0; i < ps.size(); i++) {
        const PaintCpu& o = ps[i];
        Paint& p = r[i];
        if (!o.exists) continue;
        p.blend = o.blend;
        p.priority = o.priority;
        p.object = o.object;
        p.twoSided = o.twoSided != 0;
        int type = 0;
        for (const auto& b : o.vs.blocks)
            if (b.second == kSheet || b.second == kMesh || b.second == kRibbon) type = b.second;
        const D3D11_INPUT_ELEMENT_DESC* ed = type == kRibbon ? ribbon : type == kSheet ? sheet : type == kMesh ? mesh : el;
        const UINT en = UINT(type == kRibbon ? std::size(ribbon) : type == kSheet ? std::size(sheet) : type == kMesh
            ? std::size(mesh) : std::size(el));
        const std::string_view cv(o.vs.code.data(), o.vs.code.size()), cp(o.ps.code.data(), o.ps.code.size());
        if (auto v = seenV.find(cv); v != seenV.end()) {
            p.vs = r[v->second].vs;
            p.il = r[v->second].il;
        } else {
            if (FAILED(d->CreateVertexShader(cv.data(), cv.size(), nullptr, &p.vs))
                || FAILED(d->CreateInputLayout(ed, en, cv.data(), cv.size(), &p.il)))
                continue;
            seenV[cv] = i;
        }
        if (auto v = seenP.find(cp); v != seenP.end()) p.ps = r[v->second].ps;
        else {
            if (FAILED(d->CreatePixelShader(cp.data(), cp.size(), nullptr, &p.ps))) continue;
            seenP[cp] = i;
        }
        std::vector<float> n = o.stats;
        n.resize((std::max<size_t>(n.size(), 4) + 3) / 4 * 4);
        const CD3D11_BUFFER_DESC bd(UINT(n.size() * 4), D3D11_BIND_CONSTANT_BUFFER, D3D11_USAGE_IMMUTABLE);
        const D3D11_SUBRESOURCE_DATA s{n.data(), 0, 0};
        c(d->CreateBuffer(&bd, &s, &p.stats));
        p.tam = UINT(n.size());
        p.normal = n;
        for (size_t k = 0; k < o.globals.size(); k++) {
            std::vector<float> g = o.globals[k];
            g.resize((std::max<size_t>(g.size(), 4) + 3) / 4 * 4);
            const CD3D11_BUFFER_DESC gd(UINT(g.size() * 4), D3D11_BIND_CONSTANT_BUFFER, D3D11_USAGE_IMMUTABLE);
            const D3D11_SUBRESOURCE_DATA gs{g.data(), 0, 0};
            c(d->CreateBuffer(&gd, &gs, &p.globals[k]));
            p.normalG[k] = g;
        }
        for (int k = 0; k < 2; k++) {
            const ProgramCpu& g = k ? o.ps : o.vs;
            Paint::Side& a = p.side[k];
            a.block.fill(-1);
            for (const auto& [pos, b] : g.blocks)
                a.block[size_t(pos)] = static_cast<signed char>(b == kRibbon ? kOther : b);
            const int nt = int(o.textures.size());
            for (const auto& q : g.resources) {
                const int t = q.block == kMaterial && q.index / 2 < nt ? q.index / 2 : -1;
                if (q.sample) {
                    a.nSample = std::max(a.nSample, q.pos + 1);
                    a.sample[q.pos] = t >= 0 ? o.textures[size_t(t)].attaches & 31 : q.block == kMaterial && q.index == nt * 2 + 1
                        ? 3 : q.block == kLoose || (q.block == kCamera && q.index == 1) ? 3 : 0;
                } else {
                    a.nTex = std::max(a.nTex, q.pos + 1);
                    if (t >= 0 && !(q.index & 1) && o.textures[size_t(t)].id >= 0)
                        a.tex[q.pos] = tex[size_t(o.textures[size_t(t)].id)].Get();
                    if (q.block == kOther && q.index == kSceneColor && k) a.scene = q.pos;
                    // the fade against what is behind can be in the vertex program too: without depth there, the Kuronami water that
                    // washes over the weapon on reload was always transparent
                    if (q.block == kOther && q.index == kDepth) a.prof = q.pos;
                    if (q.block == kOther && q.index == kMask && k) a.mark = q.pos;
                    if (q.block == kLoose) (k ? a.cube : a.bones) = q.pos;
                    if (q.block == kVertices && !k) {
                        if (q.index == 0) a.search[0] = q.pos;
                        else if (q.index == 3) a.search[1] = q.pos;
                        else if (q.index == 4)
                            a.search[2] = q.pos;
                        if (a.search[0] >= 0 || a.search[1] >= 0) p.rigid = true;
                    }
                }
            }
        }
        p.exists = true;
    }
    return r;
}

void Paints::init(ID3D11Device* d) {
    const UINT lines[kBlocks] = {4, 256, 64, 16, 32, 0, 0, 0, 16, 16};
    for (int k = 0; k < kBlocks; k++) {
        if (!lines[k]) continue;
        const CD3D11_BUFFER_DESC q(lines[k] * 16, D3D11_BIND_CONSTANT_BUFFER, D3D11_USAGE_DYNAMIC, D3D11_CPU_ACCESS_WRITE);
        c(d->CreateBuffer(&q, nullptr, &cb_[k]));
    }
    const CD3D11_BUFFER_DESC sunny(256, D3D11_BIND_CONSTANT_BUFFER, D3D11_USAGE_DYNAMIC, D3D11_CPU_ACCESS_WRITE);
    c(d->CreateBuffer(&sunny, nullptr, &openSun_));
    const CD3D11_BUFFER_DESC z(256, D3D11_BIND_VERTEX_BUFFER, D3D11_USAGE_IMMUTABLE),
        zc(256, D3D11_BIND_CONSTANT_BUFFER, D3D11_USAGE_IMMUTABLE);
    const float nothing[64]{};
    const D3D11_SUBRESOURCE_DATA s{nothing, 0, 0};
    c(d->CreateBuffer(&z, &s, &zero_));
    c(d->CreateBuffer(&zc, &s, &blank_));
    int bu[64]{-1, 4, 0, 0};
    const D3D11_SUBRESOURCE_DATA sb{bu, 0, 0};
    c(d->CreateBuffer(&zc, &sb, &search_));
    const CD3D11_BUFFER_DESC o(kMaxBones * 48, D3D11_BIND_SHADER_RESOURCE, D3D11_USAGE_DYNAMIC, D3D11_CPU_ACCESS_WRITE);
    c(d->CreateBuffer(&o, nullptr, &bones_));
    const CD3D11_SHADER_RESOURCE_VIEW_DESC v(bones_.Get(), DXGI_FORMAT_R32G32B32A32_FLOAT, 0, kMaxBones * 3);
    c(d->CreateShaderResourceView(bones_.Get(), &v, &srvBones_));
    for (int k = 0; k < 32; k++) {
        CD3D11_SAMPLER_DESC a(D3D11_DEFAULT);
        if (k & 4) a.Filter = D3D11_FILTER_MIN_MAG_MIP_POINT;
        else filterAsGame(a);
        a.AddressU = k & 1 ? D3D11_TEXTURE_ADDRESS_CLAMP : k & 8 ? D3D11_TEXTURE_ADDRESS_MIRROR : D3D11_TEXTURE_ADDRESS_WRAP;
        a.AddressV = k & 2 ? D3D11_TEXTURE_ADDRESS_CLAMP : k & 16 ? D3D11_TEXTURE_ADDRESS_MIRROR : D3D11_TEXTURE_ADDRESS_WRAP;
        a.AddressW = a.AddressU;
        c(d->CreateSamplerState(&a, &sa_[k]));
    }
    // Opaque, masked, translucent, additive, modulated and alpha composite: Unreal's blend modes.
    const D3D11_BLEND from[] = {D3D11_BLEND_ONE, D3D11_BLEND_ONE, D3D11_BLEND_SRC_ALPHA, D3D11_BLEND_ONE, D3D11_BLEND_DEST_COLOR,
        D3D11_BLEND_ONE}, to[] = {D3D11_BLEND_ZERO, D3D11_BLEND_ZERO, D3D11_BLEND_INV_SRC_ALPHA, D3D11_BLEND_ONE,
        D3D11_BLEND_ZERO, D3D11_BLEND_INV_SRC_ALPHA};
    for (int k = 0; k < 6; k++) {
        CD3D11_BLEND_DESC b(D3D11_DEFAULT);
        b.RenderTarget[0].BlendEnable = k > 1;
        b.RenderTarget[0].SrcBlend = from[k];
        b.RenderTarget[0].DestBlend = to[k];
        c(d->CreateBlendState(&b, &bl_[k]));
    }
    CD3D11_DEPTH_STENCIL_DESC zd(D3D11_DEFAULT);
    zd.DepthFunc = D3D11_COMPARISON_GREATER_EQUAL;
    addMark(zd);
    c(d->CreateDepthStencilState(&zd, &writes_));
    zd.StencilEnable = FALSE;
    c(d->CreateDepthStencilState(&zd, &object_));
    zd.DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ZERO;
    c(d->CreateDepthStencilState(&zd, &reads_));
    for (int k = 0; k < 3; k++) {
        CD3D11_RASTERIZER_DESC rd(D3D11_DEFAULT);
        rd.FrontCounterClockwise = TRUE;
        rd.CullMode = k == 0 ? D3D11_CULL_BACK : k == 1 ? D3D11_CULL_NONE : D3D11_CULL_FRONT;
        c(d->CreateRasterizerState(&rd, &rs_[k]));
    }
}

static void climb(ID3D11DeviceContext* x, ID3D11Buffer* b, const void* p, size_t n) {
    D3D11_MAPPED_SUBRESOURCE m;
    if (SUCCEEDED(x->Map(b, 0, D3D11_MAP_WRITE_DISCARD, 0, &m))) {
        std::memcpy(m.pData, p, n);
        x->Unmap(b, 0);
    }
}

float paintTime() {
    static const auto t0 = std::chrono::steady_clock::now();
    return std::chrono::duration<float>(std::chrono::steady_clock::now() - t0).count();
}

void paintCamera(const PaintFrame& q, float v[256][4]) {
    static float before = 0;
    const float t = paintTime(), dt = t - before;
    before = t;
    auto line = [&](int i, float a, float b, float d, float e) {
        v[i][0] = a;
        v[i][1] = b;
        v[i][2] = d;
        v[i][3] = e;
    };
    auto vector = [&](int i, const Vec3& a, float e) { line(i, a.x, a.y, a.z, e); };
    const float cy = std::cos(q.cam.yaw), sy = std::sin(q.cam.yaw), cp = std::cos(q.cam.tilt), sp = std::sin(q.cam.tilt),
        ty = std::tan((q.fov > 0 ? q.fov : q.cam.fovH) * .00872664626f) * 9 / 16, tx = ty * q.aspect;
    const Vec3 f{cy * cp, sy * cp, sp}, r{-sy, cy, 0}, u{-cy * sp, -sy * sp, cp}, o = q.cam.eye;
    const float ff[3] = {f.x, f.y, f.z}, rr[3] = {r.x, r.y, r.z}, uu[3] = {u.x, u.y, u.z};
    // World seen from the camera to the screen, in the three copies the programs read; then the way back from the pixel.
    for (int b : {0, 4, 8}) {
        for (int k = 0; k < 3; k++) line(b + k, rr[k] / tx, uu[k] / ty, 0, ff[k]);
        line(b + 3, 0, 0, 5, 0);
    }
    // To the view and back, then to the camera and back: outside of shadows the two are the same. The sheets that widen toward the
    // screen (vines of Gaia's Vengeance, on the equip) read the second pair; with zeros they had no width.
    for (int b : {28, 36}) {
        for (int k = 0; k < 3; k++) line(b + k, rr[k], uu[k], ff[k], 0);
        line(b + 3, 0, 0, 0, 1);
        vector(b + 4, r, 0);
        vector(b + 5, u, 0);
        vector(b + 6, f, 0);
        line(b + 7, 0, 0, 0, 1);
    }
    line(47, 0, 0, 5, 0);  // of the view to the screen: with perspective
    for (int b : {60, 64}) {
        vector(b, r * (tx * 2 / q.width), 0);
        vector(b + 1, u * (-ty * 2 / q.height), 0);
        line(b + 2, 0, 0, 0, .2f);
        vector(b + 3, f - r * tx + u * ty, 0);
    }
    vector(82, f, 0);
    vector(83, u, 0);
    vector(84, r, 0);
    vector(85, u, 0);
    vector(86, r, 0);
    line(87, 0, 0, .2f, 0);
    line(88, .5f, -.5f, .5f, .5f);
    vector(89, o, 0);
    vector(91, o, 0);
    vector(92, o * -1, 0);
    line(145, q.width, q.height, 1 / q.width, 1 / q.height);
    line(148, q.width, q.height, 1 / q.width, 1 / q.height);
    line(149, .5f / q.width, .5f / q.height, 1 - .5f / q.width, 1 - .5f / q.height);
    line(152, 1, 1, 1, 1);
    for (int k = 153; k < 156; k++) line(k, 0, 0, 0, 1);
    line(156, 0, 1, 0, 0);
    line(158, 0, 0, 0, 1);
    line(159, 0, t, t, dt);
    line(174, PaintFrame::kMapScale.x, PaintFrame::kMapScale.y, PaintFrame::kMapScale.z, 1);
    line(212, 0, 0, 8, 0);
}

void Paints::frame(ID3D11DeviceContext* x, const PaintFrame& q) {
    float v[256][4]{};
    paintCamera(q, v);
    climb(x, cb_[kCamera].Get(), v, sizeof v);
    float s[16][4]{};
    std::memcpy(s[0], &q.sunColor, 12);
    std::memcpy(s[1], &q.sun, 12);
    climb(x, cb_[kSun].Get(), s, sizeof s);
    // Most Low programs of what others hold have the sun as their only light, without shadows: the sun of Ascent (color of the file x
    // intensity 7 / pi) reaches them in the shade too.
    constexpr float kOpenSun[3] = {2.228f, 1.454f, .704f};
    std::memcpy(s[0], kOpenSun, 12);
    climb(x, openSun_.Get(), s, sizeof s);
    float l[32][4]{};
    for (int k : {13, 14, 16})
        for (float& n : l[k]) n = q.brightness;
    std::memcpy(l[15], &q.lightColor, 12);
    climb(x, cb_[kIndirectLight].Get(), l, sizeof l);
    const float loose[4][4]{{1, 0, 0, 0}};
    climb(x, cb_[kLoose].Get(), loose, sizeof loose);
    reflection_ = q.reflection;
}

// piece option that tells the vertex program to add the material's displacement (World Position Offset). Without it the mesh
// stays still, and the Kuronami water shell becomes a black strip instead of shrinking.
constexpr unsigned kMoveVertex = 0x8000;
// and the one that tells it that the piece is mirrored
constexpr unsigned kMirrored = 64;

void Paints::piece(ID3D11DeviceContext* x, const BoneMatrices& bones, size_t n, const Matrix& root,
    const Vec3& smallest, const Vec3& largest) {
    const Matrix recovery = rigidInverse(root);
    float b[kMaxBones][3][4]{};
    for (size_t i = 0; i < n; i++) {
        const Matrix m = bones[i] * recovery;
        for (int k = 0; k < 3; k++)
            for (int j = 0; j < 4; j++) b[i][k][j] = m[size_t(j * 4 + k)];
    }
    climb(x, bones_.Get(), b, sizeof b);
    float p[64][4]{};
    mirrored = isMirrored(root);
    const unsigned options = kMoveVertex | (mirrored ? kMirrored : 0);
    std::memcpy(p[0], &options, 4);
    std::memcpy(p[2], root.data(), 64);
    std::memcpy(p[6], recovery.data(), 64);
    p[22][0] = p[22][1] = p[22][2] = 1;
    const Vec3 middle = transformPoint((smallest + largest) * .5f, root);
    std::memcpy(p[23], &middle, 12);
    for (int k : {27, 29}) {
        std::memcpy(p[k], &smallest, 12);
        std::memcpy(p[k + 1], &largest, 12);
    }
    p[48][3] = p[49][3] = 1;
    // Half box of the piece on the world axes (ObjectBounds) and its radius: it is the height that fills the SplashX water tanks.
    // With zero here, everything above the middle would be empty.
    const Vec3 side = (largest - smallest) * .5f;
    const float ll[3] = {side.x, side.y, side.z};
    float radius = 0;
    for (int e = 0; e < 3; e++) {
        float s = 0;
        for (int k = 0; k < 3; k++) s += std::abs(root[size_t(k * 4 + e)]) * ll[k];
        p[28 + e][3] = s;
        radius += s * s;
    }
    p[23][3] = std::sqrt(radius);
    climb(x, cb_[kPiece].Get(), p, sizeof p);
}

// owner: matrix of the effect when the emitter lives in its space. The material rotates the sheet around this piece's axes (the
// Phaseguard screen tilts up 32 degrees this way); with the identity it came out lying down.
// place: even out of its own space, the game tells the material where the effect is. The Spectrum lines take their color from it;
// with zero they stayed green forever.
void Paints::released(ID3D11DeviceContext* x, const Matrix* owner, const Vec3& place) {
    float p[64][4]{};
    mirrored = owner && isMirrored(*owner);
    const unsigned options = kMoveVertex | (mirrored ? kMirrored : 0);
    std::memcpy(p[0], &options, 4);
    if (owner) {
        const Matrix recovery = rigidInverse(*owner);
        std::memcpy(p[2], owner->data(), 64);
        std::memcpy(p[6], recovery.data(), 64);
    } else
        for (int k = 0; k < 4; k++) p[2 + k][k] = p[6 + k][k] = 1;
    std::memcpy(p[23], &place, 12);
    p[22][0] = p[22][1] = p[22][2] = 1;
    p[48][3] = p[49][3] = 1;
    climb(x, cb_[kPiece].Get(), p, sizeof p);
    const float z[16][4]{};
    climb(x, cb_[kMesh].Get(), z, sizeof z);
}

void Paints::rigid(ID3D11DeviceContext* x, const Paint& p, ID3D11ShaderResourceView* const* search) const {
    const Paint::Side& a = p.side[0];
    for (UINT i = 0; i < 14; i++)
        if (a.block[i] == kVertices) x->VSSetConstantBuffers(i, 1, search_.GetAddressOf());
    for (int k = 0; k < 3; k++)
        if (a.search[k] >= 0) x->VSSetShaderResources(UINT(a.search[k]), 1, &search[k]);
}

// When zeroed, every model with a flipbook image always read its corner: the flame of the Elderflame equip did not appear.
void Paints::mesh(ID3D11DeviceContext* x, int columns, int lines) {
    float z[16][4]{};
    z[0][0] = 1.f / float(std::max(1, columns));
    z[0][1] = 1.f / float(std::max(1, lines));
    climb(x, cb_[kMesh].Get(), z, sizeof z);
}

void Paints::sheet(ID3D11DeviceContext* x, const void* c, size_t n) { climb(x, cb_[kSheet].Get(), c, n); }

void Paints::bind(ID3D11DeviceContext* x, const Paint& p, bool twoSided) const {
    const UINT st = 0, of = 0;
    x->IASetVertexBuffers(2, 1, zero_.GetAddressOf(), &st, &of);
    x->IASetInputLayout(p.il.Get());
    x->VSSetShader(p.vs.Get(), nullptr, 0);
    x->PSSetShader(p.ps.Get(), nullptr, 0);
    x->RSSetState(rs_[p.twoSided || twoSided ? 1 : mirrored ? 2 : 0].Get());
    x->OMSetDepthStencilState((p.blend <= 1 ? writes_ : p.object ? object_ : reads_).Get(), mark);
    x->OMSetBlendState(bl_[p.blend].Get(), nullptr, ~0u);
    for (int k = 0; k < 2; k++) {
        const Paint::Side& a = p.side[k];
        const bool shaded = std::find(a.block.begin(), a.block.end(), kIndirectLight) != a.block.end();
        ID3D11Buffer* b[14];
        for (size_t i = 0; i < 14; i++)
            b[i] = a.block[i] < 0 ? nullptr : a.block[i] == kMaterial ? (p.alive ? p.living : p.stats).Get()
                : a.block[i] >= kGlobal ? (p.aliveG[a.block[i] - kGlobal] ? p.livingG : p.globals)[a.block[i] - kGlobal].Get()
                : a.block[i] == kLoose && !k ? blank_.Get() : a.block[i] == kSun && !shaded ? openSun_.Get() : a.block[i] < kMaterial || a.block[i] >= kSheet
                ? cb_[a.block[i]].Get() : blank_.Get();
        ID3D11ShaderResourceView* t[32];
        std::memcpy(t, a.tex, sizeof t);
        if (a.bones >= 0) t[a.bones] = srvBones_.Get();
        if (a.cube >= 0) t[a.cube] = reflection_;
        if (a.scene >= 0) t[a.scene] = background_;
        if (a.prof >= 0) t[a.prof] = z_;
        if (a.mark >= 0) t[a.mark] = mask_;
        ID3D11SamplerState* s[16];
        for (int i = 0; i < a.nSample; i++) s[i] = sa_[a.sample[i]].Get();
        if (k) {
            x->PSSetConstantBuffers(0, 14, b);
            if (a.nTex) x->PSSetShaderResources(0, UINT(a.nTex), t);
            if (a.nSample) x->PSSetSamplers(0, UINT(a.nSample), s);
        } else {
            x->VSSetConstantBuffers(0, 14, b);
            if (a.nTex) x->VSSetShaderResources(0, UINT(a.nTex), t);
            if (a.nSample) x->VSSetSamplers(0, UINT(a.nSample), s);
        }
    }
}
