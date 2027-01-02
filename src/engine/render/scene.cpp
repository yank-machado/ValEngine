#include "engine/render/scene.h"
#include "engine/render/model_points.h"
#include "engine/render/paint.h"
#include "engine/render/scene_program.h"
#include "engine/render/scene_shader.h"
#include "engine/render/texture_filter.h"
#include "engine/render/shader.h"
#include <algorithm>
#include <cfloat>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <d3dcompiler.h>
#include <map>
#include <tuple>
#include <atomic>
#include <thread>

static constexpr UINT kShadow = 8192;
struct Frame { float vp[16], vpS[16], eye[4], sun[4], sunColor[4], light[4], indirect[4], fog[12], bend[4], bendUp[4]; };

constexpr int kOneSide = 1 << 22;  // of the options of a material: only drawn from its front

struct Mat {
    float tint[4], tint2[4], ao[4], uses[4], uses2[4];
    int op[4];
    float x[20];
};

bool Scene::makePrograms(ID3D11Device* d, const MapCpu& m, std::string& error) {
    programs_.resize(m.programs.size());
    std::atomic<size_t> next = 0;
    std::atomic<bool> all = true;
    const auto work = [&] {
        for (size_t k; all && (k = next++) < m.programs.size();) {
            const std::string code = std::string(kFx) + kProgramStart + m.programs[k] + kProgramEnd;
            P<ID3DBlob> b, why;
            if (FAILED(compileShader(code.c_str(), code.size(), "psP", "ps_5_0", D3DCOMPILE_OPTIMIZATION_LEVEL1 | D3DCOMPILE_SKIP_VALIDATION, &b, &why))
                || FAILED(d->CreatePixelShader(b->GetBufferPointer(), b->GetBufferSize(), nullptr, &programs_[k])))
                if (all.exchange(false)) error = why ? static_cast<char*>(why->GetBufferPointer()) : "could not create a program of the map";
        }
    };
    {
        std::vector<std::jthread> others;
        for (unsigned k = 1; k < std::clamp(std::thread::hardware_concurrency() / 2, 1u, 8u); k++) others.emplace_back(work);
        work();
    }
    painted_.resize(mat_.size());
    for (size_t k = 0; all && k < m.painted.size(); k++) {
        const PaintedCpu& a = m.painted[k];
        Painted& to = painted_[k];
        to.program = a.program;
        if (a.program < 0) continue;
        std::vector<float> numbers = a.numbers;
        numbers.resize(std::max<size_t>(numbers.size(), 4));
        const CD3D11_BUFFER_DESC q(UINT(numbers.size() * 4), D3D11_BIND_CONSTANT_BUFFER);
        const D3D11_SUBRESOURCE_DATA s{numbers.data(), 0, 0};
        if (FAILED(d->CreateBuffer(&q, &s, &to.numbers))) {
            error = "could not create the numbers of a program";
            return false;
        }
        to.lives = a.lives;
        to.since = a.since;
        for (int t : a.textures) to.textures.push_back(tex_[size_t(t)].Get());
        for (int r : a.samplers) {
            auto& o = repeats_[r & 31];
            if (!o) {
                CD3D11_SAMPLER_DESC w(D3D11_DEFAULT);
                filterAsGame(w);
                const auto way = [&](int clamp, int mirror) {
                    return r & clamp ? D3D11_TEXTURE_ADDRESS_CLAMP : r & mirror ? D3D11_TEXTURE_ADDRESS_MIRROR : D3D11_TEXTURE_ADDRESS_WRAP;
                };
                w.AddressU = w.AddressW = way(1, 8);
                w.AddressV = way(2, 16);
                if (r & 4) w.Filter = D3D11_FILTER_MIN_MAG_MIP_POINT;
                d->CreateSamplerState(&w, &o);
            }
            to.samplers.push_back(o.Get());
        }
    }
    return all;
}

bool Scene::init(Renderer& v, const MapCpu& m, std::string& error, const AirLight* air) {
    ID3D11Device* d = v.dev();
    P<ID3DBlob> b[8], e;
    const char* fn[] = {"vs", "ps", "vsS", "psS", "vsC", "psC", "vsE", "psE"};
    for (int i = 0; i < 8; i++)
        if (FAILED(compileShader(kFx, std::strlen(kFx), fn[i], i % 2 ? "ps_5_0" : "vs_5_0", D3DCOMPILE_OPTIMIZATION_LEVEL3, &b[i], &e))) {
            error = e ? static_cast<char*>(e->GetBufferPointer()) : "shader";
            return false;
        }
    bool ok = true;
    auto c = [&](HRESULT hr, const char* o) {
        if (FAILED(hr) && ok) {
            ok = false;
            error = std::string("could not create ") + o;
        }
    };
    auto vsn = [&](int i, auto& s) {
        c(d->CreateVertexShader(b[i]->GetBufferPointer(), b[i]->GetBufferSize(), nullptr, &s), fn[i]);
    };
    auto psn = [&](int i, auto& s) {
        c(d->CreatePixelShader(b[i]->GetBufferPointer(), b[i]->GetBufferSize(), nullptr, &s), fn[i]);
    };
    vsn(0, vs_);
    psn(1, ps_);
    vsn(2, vsS_);
    psn(3, psS_);
    vsn(4, vsC_);
    psn(5, psC_);
    vsn(6, vsE_);
    psn(7, psE_);
    const D3D11_INPUT_ELEMENT_DESC el[] = {{"P", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 0, D3D11_INPUT_PER_VERTEX_DATA, 0},
        {"N", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 12, D3D11_INPUT_PER_VERTEX_DATA, 0},
        {"T", 0, DXGI_FORMAT_R32G32_FLOAT, 0, 24, D3D11_INPUT_PER_VERTEX_DATA, 0},
        {"L", 0, DXGI_FORMAT_R32G32_FLOAT, 0, 32, D3D11_INPUT_PER_VERTEX_DATA, 0},
        {"I", 0, DXGI_FORMAT_R32_UINT, 1, 0, D3D11_INPUT_PER_INSTANCE_DATA, 1}};
    c(d->CreateInputLayout(el, 5, b[0]->GetBufferPointer(), b[0]->GetBufferSize(), &il_), "layout");
    auto dyn = [&](UINT t, UINT bind, auto& o) {
        const CD3D11_BUFFER_DESC q(t, bind, D3D11_USAGE_DYNAMIC, D3D11_CPU_ACCESS_WRITE);
        c(d->CreateBuffer(&q, nullptr, &o), "buffer");
    };
    dyn(sizeof(Frame), D3D11_BIND_CONSTANT_BUFFER, cb_);
    dyn(4096, D3D11_BIND_CONSTANT_BUFFER, view_);
    CD3D11_SAMPLER_DESC sd(D3D11_DEFAULT);
    filterAsGame(sd);
    sd.AddressU = sd.AddressV = sd.AddressW = D3D11_TEXTURE_ADDRESS_WRAP;
    c(d->CreateSamplerState(&sd, &sa_), "amostrador");
    CD3D11_SAMPLER_DESC sl(D3D11_DEFAULT);
    c(d->CreateSamplerState(&sl, &sl_), "amostrador");
    CD3D11_SAMPLER_DESC sq(D3D11_DEFAULT);
    sq.Filter = D3D11_FILTER_COMPARISON_MIN_MAG_LINEAR_MIP_POINT;
    sq.ComparisonFunc = D3D11_COMPARISON_LESS_EQUAL;
    c(d->CreateSamplerState(&sq, &sc_), "amostrador");
    CD3D11_BLEND_DESC bd(D3D11_DEFAULT);
    auto& rt = bd.RenderTarget[0];
    rt.BlendEnable = TRUE;
    rt.SrcBlend = D3D11_BLEND_SRC_ALPHA;
    rt.DestBlend = D3D11_BLEND_INV_SRC_ALPHA;
    c(d->CreateBlendState(&bd, &blend_), "blend");
    rt.SrcBlend = D3D11_BLEND_ONE;
    c(d->CreateBlendState(&bd, &added_), "blend");
    CD3D11_DEPTH_STENCIL_DESC zd(D3D11_DEFAULT);
    c(d->CreateDepthStencilState(&zd, &shadowDs_), "z");
    zd.DepthFunc = D3D11_COMPARISON_GREATER_EQUAL;
    c(d->CreateDepthStencilState(&zd, &writes_), "z");
    zd.DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ZERO;
    c(d->CreateDepthStencilState(&zd, &reads_), "z");
    CD3D11_RASTERIZER_DESC rd(D3D11_DEFAULT);
    rd.CullMode = D3D11_CULL_NONE;
    c(d->CreateRasterizerState(&rd, &rs_), "raster");
    rd.CullMode = D3D11_CULL_FRONT;
    c(d->CreateRasterizerState(&rd, &front_), "raster");
    rd.CullMode = D3D11_CULL_BACK;
    c(d->CreateRasterizerState(&rd, &mirrored_), "raster");
    rd.CullMode = D3D11_CULL_NONE;
    rd.SlopeScaledDepthBias = 1.5f;
    rd.DepthClipEnable = FALSE;
    c(d->CreateRasterizerState(&rd, &rsS_), "raster");
    P<ID3D11Texture2D> ts;
    const CD3D11_TEXTURE2D_DESC td(DXGI_FORMAT_R16_TYPELESS, kShadow, kShadow, 1, 1,
        D3D11_BIND_DEPTH_STENCIL | D3D11_BIND_SHADER_RESOURCE);
    c(d->CreateTexture2D(&td, nullptr, &ts), "shadow");
    if (!ok) return false;
    const CD3D11_DEPTH_STENCIL_VIEW_DESC dv(D3D11_DSV_DIMENSION_TEXTURE2D, DXGI_FORMAT_D16_UNORM);
    c(d->CreateDepthStencilView(ts.Get(), &dv, &dsS_), "shadow");
    const CD3D11_SHADER_RESOURCE_VIEW_DESC sv(D3D11_SRV_DIMENSION_TEXTURE2D, DXGI_FORMAT_R16_UNORM);
    c(d->CreateShaderResourceView(ts.Get(), &sv, &srvS_), "shadow");
    // the video card takes them from several threads at once
    tex_.resize(m.textures.size());
    const auto create = [&](const TextureCpu& t) -> P<ID3D11ShaderResourceView> {
        if (t.format == 106 || t.format == 110) {  // cubes
            std::vector<D3D11_SUBRESOURCE_DATA> s;
            for (size_t f = 0; f < 6; f++)
                for (size_t k = 0; k < t.mips.size(); k++) {
                    const UINT l = UINT(std::max(1, t.w >> k));
                    s.push_back({t.mips[k].data() + t.mips[k].size() / 6 * f, t.format == 106 ? (l + 3) / 4 * 16 : l * 8, 0});
                }
            const CD3D11_TEXTURE2D_DESC q(t.format == 106 ? DXGI_FORMAT_BC6H_UF16 : DXGI_FORMAT_R16G16B16A16_FLOAT, t.w, t.w, 6, UINT(t.mips.size()),
                D3D11_BIND_SHADER_RESOURCE, D3D11_USAGE_IMMUTABLE, 0, 1, 0, D3D11_RESOURCE_MISC_TEXTURECUBE);
            P<ID3D11Texture2D> x;
            P<ID3D11ShaderResourceView> r;
            if (FAILED(d->CreateTexture2D(&q, s.data(), &x)) || FAILED(d->CreateShaderResourceView(x.Get(), nullptr, &r))) return nullptr;
            return r;
        }
        const DXGI_FORMAT f = t.format == 1 ? (t.srgb ? DXGI_FORMAT_BC1_UNORM_SRGB : DXGI_FORMAT_BC1_UNORM) : t.format == 3
            ? (t.srgb ? DXGI_FORMAT_BC3_UNORM_SRGB : DXGI_FORMAT_BC3_UNORM) : t.format == 4 ? DXGI_FORMAT_BC4_UNORM
            : t.format == 61 ? DXGI_FORMAT_R8_UNORM : t.format == 87
            ? (t.srgb ? DXGI_FORMAT_B8G8R8A8_UNORM_SRGB : DXGI_FORMAT_B8G8R8A8_UNORM) : t.format == 7
            ? (t.srgb ? DXGI_FORMAT_BC7_UNORM_SRGB : DXGI_FORMAT_BC7_UNORM) : DXGI_FORMAT_BC5_UNORM;
        std::vector<D3D11_SUBRESOURCE_DATA> s;
        for (size_t k = 0; k < t.mips.size(); k++)
            s.push_back({t.mips[k].data(), t.format == 61 ? UINT(std::max(1, t.w >> k)) : t.format == 87
                ? UINT(std::max(1, t.w >> k) * 4) : UINT((std::max(1, t.w >> k) + 3) / 4 * (t.format == 1
                || t.format == 4 ? 8 : 16)), 0});
        const CD3D11_TEXTURE2D_DESC q(f, t.w, t.h, 1, UINT(s.size()), D3D11_BIND_SHADER_RESOURCE, D3D11_USAGE_IMMUTABLE);
        P<ID3D11Texture2D> x;
        P<ID3D11ShaderResourceView> r;
        if (FAILED(d->CreateTexture2D(&q, s.data(), &x)) || FAILED(d->CreateShaderResourceView(x.Get(), nullptr, &r))) return nullptr;
        return r;
    };
    std::atomic<size_t> next = 0;
    std::atomic<bool> all = true;
    const auto work = [&] {
        for (size_t k; all && (k = next++) < m.textures.size();)
            if (tex_[k] = create(m.textures[k]); !tex_[k]) all = false;
    };
    {
        std::vector<std::jthread> others;
        for (int k = 0; k < 3; k++) others.emplace_back(work);
        work();
    }
    c(all ? S_OK : E_FAIL, "texture");
    if (!ok) return false;
    if (m.reflection.size() == 8) {
        std::vector<D3D11_SUBRESOURCE_DATA> s;
        for (size_t f = 0; f < 6; f++)
            for (size_t k = 0; k < 8; k++) {
                const size_t l = size_t(128) >> k;
                s.push_back({m.reflection[k].data() + f * l * l * 4, UINT(l * 8), 0});
            }
        const CD3D11_TEXTURE2D_DESC q(DXGI_FORMAT_R16G16B16A16_FLOAT, 128, 128, 6, 8, D3D11_BIND_SHADER_RESOURCE,
            D3D11_USAGE_IMMUTABLE, 0, 1, 0, D3D11_RESOURCE_MISC_TEXTURECUBE);
        P<ID3D11Texture2D> x;
        c(d->CreateTexture2D(&q, s.data(), &x), "reflection");
        if (ok) c(d->CreateShaderResourceView(x.Get(), nullptr, &srvR_), "reflection");
    }
    for (const auto& a : m.meshes) {
        Mesh g;
        g.s = a.s;
        if (a.v.empty() || a.i.empty()) {
            g.s.clear();
            meshes_.push_back(g);
            continue;
        }
        Vec3 lo{FLT_MAX, FLT_MAX, FLT_MAX}, hi{-FLT_MAX, -FLT_MAX, -FLT_MAX};
        for (const auto& p : a.v) {
            lo = {std::min(lo.x, p.p.x), std::min(lo.y, p.p.y), std::min(lo.z, p.p.z)};
            hi = {std::max(hi.x, p.p.x), std::max(hi.y, p.p.y), std::max(hi.z, p.p.z)};
        }
        g.center = (lo + hi) * .5f;
        g.half = (hi - lo) * .5f;
        g.radius = std::sqrt(dot(hi - lo, hi - lo)) * .5f;
        const CD3D11_BUFFER_DESC vb(UINT(a.v.size() * sizeof(Vertex)), D3D11_BIND_VERTEX_BUFFER, D3D11_USAGE_IMMUTABLE),
            ib(UINT(a.i.size() * 4), D3D11_BIND_INDEX_BUFFER, D3D11_USAGE_IMMUTABLE);
        const D3D11_SUBRESOURCE_DATA vd{a.v.data(), 0, 0}, id{a.i.data(), 0, 0};
        c(d->CreateBuffer(&vb, &vd, &g.v), "mesh");
        c(d->CreateBuffer(&ib, &id, &g.i), "mesh");
        meshes_.push_back(g);
    }
    mat_ = m.materials;
    if (!makePrograms(d, m, error)) return false;
    std::vector<float> layers;
    std::vector<int> layersAt(m.meshes.size(), -1);
    for (size_t k = 0; k < m.meshes.size(); k++)
        if (!m.meshes[k].more.empty()) {
            layersAt[k] = int(layers.size() / 4);
            layers.insert(layers.end(), m.meshes[k].more.begin(), m.meshes[k].more.end());
        }
    if (!layers.empty()) {
        const CD3D11_BUFFER_DESC q(UINT(layers.size() * 4), D3D11_BIND_SHADER_RESOURCE, D3D11_USAGE_IMMUTABLE);
        const D3D11_SUBRESOURCE_DATA s{layers.data(), 0, 0};
        P<ID3D11Buffer> o;
        c(d->CreateBuffer(&q, &s, &o), "layers");
        const CD3D11_SHADER_RESOURCE_VIEW_DESC sv2(D3D11_SRV_DIMENSION_BUFFER, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, UINT(layers.size() / 4));
        if (ok) c(d->CreateShaderResourceView(o.Get(), &sv2, &srvL_), "layers");
    }
    sun_ = m.sun;
    sunColor_ = m.sunColor;
    indirect_ = m.indirectLight;
    std::memcpy(fog_, m.fog, 48);
    mn_ = {FLT_MAX, FLT_MAX, FLT_MAX};
    mx_ = {-FLT_MAX, -FLT_MAX, -FLT_MAX};
    std::vector<PieceGpu> gpu;
    std::map<std::tuple<int, int, int, int, int, bool>, std::vector<uint32_t>> gr;
    std::vector<bool> moves(m.pieces.size());
    for (const PartCpu& p : m.parts)
    {
        for (const PartCpu::Piece& i : p.pieces) {
            moves[size_t(i.index)] = true;
            if (i.paints) living_[i.index] = m.pieces[size_t(i.index)].materials;
        }
        for (const PartCpu::Switch& s : p.switches)
            for (int i : {s.lamp, s.lever})
                if (i >= 0) moves[size_t(i)] = true;
    }
    for (const auto& p : m.pieces) {
        Piece q;
        PieceGpu pg{};
        for (int o1 = 0; o1 < 3; o1++)
            for (int l = 0; l < 4; l++) pg.m[o1 * 4 + l] = p.m[l * 4 + o1];
        std::memcpy(pg.light, p.lightDecal, 80);
        pg.colors = p.colors;
        pg.texture = p.light;
        pg.x = p.shadow;
        pg.layers = layersAt[size_t(p.mesh)];
        const Vec3 lo = meshes_[p.mesh].center - meshes_[p.mesh].half, hi = meshes_[p.mesh].center + meshes_[p.mesh].half;
        std::memcpy(pg.lo, &lo, 12);
        std::memcpy(pg.hi, &hi, 12);
        pg.mirrored = dot(cross({p.m[0], p.m[1], p.m[2]}, {p.m[4], p.m[5], p.m[6]}), {p.m[8], p.m[9], p.m[10]}) < 0;
        gpu.push_back(pg);
        const Mesh& g = meshes_[p.mesh];
        const float* k = p.m;
        const Vec3 o = g.center;
        q.center = {o.x * k[0] + o.y * k[4] + o.z * k[8] + k[12], o.x * k[1] + o.y * k[5] + o.z * k[9] + k[13],
            o.x * k[2] + o.y * k[6] + o.z * k[10] + k[14]};
        float esc = 0;
        for (int l = 0; l < 3; l++)
            esc = std::max(esc, std::sqrt(k[l * 4] * k[l * 4] + k[l * 4 + 1] * k[l * 4 + 1] + k[l * 4 + 2] * k[l * 4 + 2]));
        q.radius = g.radius * esc;
        for (int mt : p.materials)
            if (mat_[mt].mode == 5) {
                // the card can turn to the camera
                const Vec3 r = q.center - Vec3{k[12], k[13], k[14]};
                q.radius += std::sqrt(dot(r, r)) * 2 + 150;
                break;
            }
        const uint32_t id = uint32_t(pieces_.size());
        pieces_.push_back(q);
        const bool turns = std::any_of(p.materials.begin(), p.materials.end(), [&](int mt) { return mat_[mt].mode == 5; });
        const Vec3 h = g.half;
        boxes_.push_back(turns ? TurnedBox{q.center, {{q.radius, 0, 0}, {0, q.radius, 0}, {0, 0, q.radius}}}
            : TurnedBox{q.center, {{k[0] * h.x, k[1] * h.x, k[2] * h.x}, {k[4] * h.y, k[5] * h.y, k[6] * h.y}, {k[8] * h.z, k[9] * h.z, k[10] * h.z}}});
        if (p.light < 0 && air && !air->empty()) {
            // what has no stored light takes the one of the air around it, as in the game: s0 of the shader
            const Vec3 l = air->at(q.center);
            pg.light[8] = l.x / std::max(indirect_.x, .01f);
            pg.light[9] = l.y / std::max(indirect_.y, .01f);
            pg.light[10] = l.z / std::max(indirect_.z, .01f);
            pg.light[11] = std::log2(1.01858136f);
            gpu.back() = pg;
        }
        if (moves[id]) moving_[int(id)] = {pg, q.center, boxes_.back(), {}};
        const bool mirrored = dot(cross({k[0], k[1], k[2]}, {k[4], k[5], k[6]}), {k[8], k[9], k[10]}) < 0;
        std::vector<Vec3> solid;  // what moves or breaks hides nothing behind it
        const MeshCpu& cpu = m.meshes[p.mesh];
        for (const SectionCpu& s : g.s)
            if (!moves[id] && s.material >= 0 && s.material < int(p.materials.size()) && mat_[p.materials[s.material]].mode == 1) {
                const auto at = [&](int i) {
                    const Vec3 a = cpu.v[cpu.i[size_t(i)]].p;
                    return Vec3{a.x * k[0] + a.y * k[4] + a.z * k[8] + k[12], a.x * k[1] + a.y * k[5] + a.z * k[9] + k[13],
                        a.x * k[2] + a.y * k[6] + a.z * k[10] + k[14]};
                };
                const bool both = !(mat_[p.materials[s.material]].options & kOneSide);
                for (int i = s.start; i + 2 < s.start + s.total; i += 3) {
                    if (both || !mirrored) solid.insert(solid.end(), {at(i), at(i + 1), at(i + 2)});
                    if (both || mirrored) solid.insert(solid.end(), {at(i), at(i + 2), at(i + 1)});
                }
            }
        occlusion_.addPiece(solid);
        for (int s = 0; s < int(g.s.size()); s++) {
            const int mi = g.s[s].material;
            if (mi < 0 || mi >= int(p.materials.size())) continue;
            const int mt = p.materials[mi];
            if (mat_[mt].mode) gr[{mt, p.mesh, s, p.light, p.shadow, mirrored}].push_back(id);
        }
    }
    for (auto& [ch, ps] : gr) {
        const auto [mt, ma, se, lu, only, mirrored] = ch;
        (mat_[mt].mode == 5 ? effects_ : mat_[mt].mode == 4 ? sky_ : mat_[mt].mode == 3 ? transp_ : opaque_)
            .push_back({ma, se, mt, lu, only, mirrored, ps});
    }
    // fewer changes of program
    std::stable_sort(opaque_.begin(), opaque_.end(), [&](const Group& a, const Group& b) {
        const auto key = [&](const Group& g) { return std::pair(mat_[g.material].mode != 1, painted_[size_t(g.material)].program); };
        return key(a) < key(b);
    });
    // water covers the background; translucents come on top
    std::stable_partition(effects_.begin(), effects_.end(), [&](const Group& g) { return (mat_[g.material].options & 15) == 6; });
    size_t largest = 1;
    for (const auto* l : {&opaque_, &transp_, &sky_, &effects_}) {
        size_t n = 0;
        for (const Group& g : *l) n += g.pieces.size();
        largest = std::max(largest, n);
    }
    dyn(UINT(largest * 4 + kCopies * 4), D3D11_BIND_VERTEX_BUFFER, inst_);
    for (const auto& p : m.pieces) meshOf_.push_back(p.mesh);
    while (loaded_.size() < m.pieces.size() && loaded_.size() < gpu.size()) loaded_.push_back(gpu[loaded_.size()]);
    gpu.push_back({});  // the copy
    {
        const CD3D11_BUFFER_DESC q(UINT(gpu.size() * sizeof(PieceGpu)), D3D11_BIND_SHADER_RESOURCE, D3D11_USAGE_DEFAULT, 0,
            D3D11_RESOURCE_MISC_BUFFER_STRUCTURED, sizeof(PieceGpu));
        const D3D11_SUBRESOURCE_DATA s{gpu.data(), 0, 0};
        c(d->CreateBuffer(&q, &s, &place_), "pieces");
        if (ok) c(d->CreateShaderResourceView(place_.Get(), nullptr, &srvP_), "pieces");
    }
    {
        std::vector<uint32_t> co = m.colors;
        if (co.empty()) co.push_back(~0u);
        const CD3D11_BUFFER_DESC q(UINT(co.size() * 4), D3D11_BIND_SHADER_RESOURCE, D3D11_USAGE_IMMUTABLE);
        const D3D11_SUBRESOURCE_DATA s{co.data(), 0, 0};
        P<ID3D11Buffer> o;
        c(d->CreateBuffer(&q, &s, &o), "colors");
        const CD3D11_SHADER_RESOURCE_VIEW_DESC sv2(D3D11_SRV_DIMENSION_BUFFER, DXGI_FORMAT_R8G8B8A8_UNORM, 0, UINT(co.size()));
        if (ok) c(d->CreateShaderResourceView(o.Get(), &sv2, &srvC_), "colors");
    }
    if (!ok) return false;
    for (const MaterialCpu& a : mat_) {
        Mat k{{a.tint[0], a.tint[1], a.tint[2], a.power}, {a.tint2[0], a.tint2[1], a.tint2[2], a.mode == 3
            && !(a.options & 2) ? a.x[0] : 1}, {a.ao[0], a.ao[1], a.ao[2], a.glow},
            {float(a.color >= 0), float(a.normal >= 0), float(a.mra >= 0), a.mode == 2 ? 1.f : a.mode == 3 ? 2.f : a.mode == 4
            ? 3.f : 0.f}, {float(a.color2 >= 0), float(a.normal2 >= 0), float(a.mra2 >= 0), 0}, {a.options, 0, 0, 0}, {}};
        std::memcpy(k.x, a.x, 80);
        const CD3D11_BUFFER_DESC q(sizeof k, D3D11_BIND_CONSTANT_BUFFER, D3D11_USAGE_IMMUTABLE);
        const D3D11_SUBRESOURCE_DATA s{&k, 0, 0};
        P<ID3D11Buffer> o;
        c(d->CreateBuffer(&q, &s, &o), "material");
        matCb_.push_back(o);
    }
    // The shadow covers the playable area; the distant scenery does not need it.
    for (const auto& i : m.spawnPoints) {
        mn_ = {std::min(mn_.x, i.pos.x), std::min(mn_.y, i.pos.y), 0};
        mx_ = {std::max(mx_.x, i.pos.x), std::max(mx_.y, i.pos.y), 0};
    }
    return ok;
}

static bool same(const Vec3& a, const Vec3& b) { return a.x == b.x && a.y == b.y && a.z == b.z; }

void Scene::changePiece(Renderer& v, int piece, const Change& now) {
    Moving& m = moving_.at(piece);
    const Change before = m.now;
    const bool stays = before.up == now.up && same(before.by, now.by) && before.turn == now.turn && before.gone == now.gone;
    if (stays && before.glows == now.glows && same(before.glow, now.glow)) return;
    m.now = now;
    PieceGpu g = m.loaded;
    if (now.glows) {
        const auto bits = [](float x) { return int(std::clamp(x / 10, 0.f, 1.f) * 1023 + .5f); };
        g.glow = 1 << 30 | bits(now.glow.x) << 20 | bits(now.glow.y) << 10 | bits(now.glow.z);
    }
    const float c = std::cos(now.turn), s = std::sin(now.turn);
    const auto turned = [&](const Vec3& p) { return p * c + cross(now.axis, p) * s + now.axis * (dot(now.axis, p) * (1 - c)); };
    const auto placed = [&](const Vec3& p) { return (now.turn ? turned(p - now.pivot) + now.pivot : p) + now.by + Vec3{0, 0, now.up}; };
    for (int k = 0; k < 4; k++) {
        const Vec3 column{g.m[k], g.m[4 + k], g.m[8 + k]}, q = k == 3 ? placed(column) : now.turn ? turned(column) : column;
        g.m[k] = q.x;
        g.m[4 + k] = q.y;
        g.m[8 + k] = q.z;
    }
    // whole pieces only: Direct3D ignores a part of one
    const UINT at = UINT(size_t(piece) * sizeof g);
    const D3D11_BOX place{at, 0, 0, at + UINT(sizeof g), 1, 1};
    v.ctx()->UpdateSubresource(place_.Get(), 0, &place, &g, 0, 0);
    if (stays) return;
    Piece& p = pieces_[size_t(piece)];
    p.center = placed(m.center);
    p.gone = now.gone;
    TurnedBox& box = boxes_[size_t(piece)] = m.box;
    box.center = placed(box.center);
    if (now.turn)
        for (Vec3& h : box.half) h = turned(h);
    visible_.clear();
    shadowReady_ = false;
}

void Scene::paintLife(Renderer& v, int piece, float life) {
    for (int k : living_[piece]) {
        Painted& p = painted_[size_t(k)];
        if (p.lives.empty()) continue;
        const int last = int(p.lives.size()) - 1, step = life <= 0 ? 0 : std::max(1, int(life * float(last) + .5f));
        if (step == p.step) continue;
        p.step = step;
        std::vector<float> now = p.lives[size_t(step)];
        if (!step && p.since >= 0) now[size_t(p.since)] = paintTime();
        v.ctx()->UpdateSubresource(p.numbers.Get(), 0, nullptr, now.data(), 0, 0);
    }
}

void Scene::findVisible(const float vp[16], const Camera& cam, float width) {
    if (visible_.size() == pieces_.size() && !std::memcmp(seenFrom_, vp, sizeof seenFrom_)) return;
    std::memcpy(seenFrom_, vp, sizeof seenFrom_);
    float pl[20];
    for (int k = 0; k < 5; k++) {
        for (int i = 0; i < 4; i++)
            pl[k * 4 + i] = vp[12 + i] + (k < 2 ? (k ? -vp[i] : vp[i]) : k < 4 ? (k == 3 ? -vp[4 + i] : vp[4 + i]) : 0);
        const float n = 1 / std::sqrt(pl[k * 4] * pl[k * 4] + pl[k * 4 + 1] * pl[k * 4 + 1] + pl[k * 4 + 2] * pl[k * 4 + 2]);
        for (int i = 0; i < 4; i++) pl[k * 4 + i] *= n;
    }
    visible_.assign(pieces_.size(), 1);
    for (size_t i = 0; i < pieces_.size(); i++) {
        const Piece& p = pieces_[i];
        if (p.gone) visible_[i] = 0;
        for (int k = 0; k < 5; k++)
            if (pl[k * 4] * p.center.x + pl[k * 4 + 1] * p.center.y + pl[k * 4 + 2] * p.center.z + pl[k * 4 + 3] < -p.radius) {
                visible_[i] = 0;
                break;
            }
    }
    static const bool drawsHidden = GetEnvironmentVariableA("VAL_HIDDEN", nullptr, 0) > 0;
    if (!drawsHidden) occlusion_.hide(vp, cam.eye, width, boxes_, visible_);
}

void Scene::drawGroups(Renderer& v, const std::vector<Group>& gs, Pass pass) {
    const bool shadow = pass == Pass::Shadow, deep = pass == Pass::Depth, solid = &gs == &opaque_ && !shadow && !deep,
        glass = &gs == &transp_;
    // First gathers the visible instances into a single buffer; then draws each group from it.
    ID3D11DeviceContext* x = v.ctx();
    struct Slice {
        const Group* g;
        UINT ini, n;
    };
    std::vector<Slice> slices;
    slices.reserve(gs.size());
    D3D11_MAPPED_SUBRESOURCE mp;
    if (FAILED(x->Map(inst_.Get(), 0, D3D11_MAP_WRITE_DISCARD, 0, &mp))) return;
    uint32_t* f = static_cast<uint32_t*>(mp.pData);
    size_t copied = 0;
    UINT total = 0;
    for (const Group& g : gs) {
        if (deep && mat_[g.material].mode != 1) continue;
        const UINT ini = total;
        for (uint32_t i : g.pieces)
            if (shadow ? !pieces_[i].gone : visible_[i]) {
                *f++ = i;
                total++;
            }
        if (copied < kCopies && copy.piece >= 0 && !shadow && std::binary_search(g.pieces.begin(), g.pieces.end(), uint32_t(copy.piece))) {
            *f++ = uint32_t(loaded_.size());
            total++;
            copied++;
        }
        if (total > ini) slices.push_back({&g, ini, total - ini});
    }
    x->Unmap(inst_.Get(), 0);
    bool covered = false;
    ID3D11RasterizerState* sides = nullptr;
    int mAnt = -1, gAnt = -1, lAnt = -2, sAnt = -2, used = -1;
    for (const auto& [g, ini, n] : slices) {
        if (solid && (mat_[g->material].mode == 1) != covered) {
            covered = !covered;
            x->OMSetDepthStencilState((covered ? reads_ : writes_).Get(), 0);
        }
        if (!shadow) {
            const MaterialCpu& a = mat_[g->material];
            ID3D11RasterizerState* now = (a.mode > 3 || !(a.options & kOneSide) ? rs_ : g->mirrored ? mirrored_ : front_).Get();
            if (now != sides) x->RSSetState(sides = now);
        }
        if (!deep && g->material != mAnt) {
            mAnt = g->material;
            const MaterialCpu& a = mat_[mAnt];
            x->VSSetConstantBuffers(1, 1, matCb_[mAnt].GetAddressOf());
            x->PSSetConstantBuffers(1, 1, matCb_[mAnt].GetAddressOf());
            auto t = [&](int i) { return i >= 0 ? tex_[i].Get() : nullptr; };
            ID3D11ShaderResourceView* r[] = {t(a.color), t(a.normal), t(a.mra)};
            x->PSSetShaderResources(0, 3, r);
            ID3D11ShaderResourceView* r2[] = {t(a.color2), t(a.normal2), t(a.mra2)};
            x->PSSetShaderResources(5, 3, r2);
            if (solid || glass) {
                const Painted& p = painted_[size_t(mAnt)];
                const int program = study() == 0 ? p.program : -1;
                if (program != used) x->PSSetShader((program < 0 ? ps_ : programs_[size_t(program)]).Get(), nullptr, 0);
                // the programs leave the color already multiplied by how much it covers
                if (glass && program != used) x->OMSetBlendState((program < 0 ? blend_ : added_).Get(), nullptr, ~0u);
                used = program;
                if (program >= 0) {
                    x->PSSetConstantBuffers(3, 1, p.numbers.GetAddressOf());
                    if (!p.textures.empty()) x->PSSetShaderResources(16, UINT(p.textures.size()), p.textures.data());
                    if (!p.samplers.empty()) x->PSSetSamplers(3, UINT(p.samplers.size()), p.samplers.data());
                }
            }
        }
        if (pass == Pass::Color && g->light != lAnt) {
            lAnt = g->light;
            ID3D11ShaderResourceView* l = lAnt >= 0 ? tex_[lAnt].Get() : nullptr;
            x->PSSetShaderResources(4, 1, &l);
        }
        if (pass == Pass::Color && g->shadow != sAnt) {
            sAnt = g->shadow;
            ID3D11ShaderResourceView* l = sAnt >= 0 ? tex_[sAnt].Get() : nullptr;
            x->PSSetShaderResources(10, 1, &l);
        }
        const Mesh& ma = meshes_[g->mesh];
        if (gAnt != g->mesh) {
            gAnt = g->mesh;
            const UINT st[] = {40, 4}, of[] = {0, 0};
            ID3D11Buffer* b[] = {ma.v.Get(), inst_.Get()};
            x->IASetVertexBuffers(0, 2, b, st, of);
            x->IASetIndexBuffer(ma.i.Get(), DXGI_FORMAT_R32_UINT, 0);
        }
        x->DrawIndexedInstanced(UINT(ma.s[g->section].total), n, UINT(ma.s[g->section].start), 0, ini);
        if (pass == Pass::Color) {
            calls++;
            visiblePieces += int(n);
        }
    }
}

static void multiply(ID3D11DeviceContext* x, ID3D11Buffer* b, const Frame& q) {
    D3D11_MAPPED_SUBRESOURCE m;
    if (SUCCEEDED(x->Map(b, 0, D3D11_MAP_WRITE_DISCARD, 0, &m))) {
        std::memcpy(m.pData, &q, sizeof q);
        x->Unmap(b, 0);
    }
}

void Scene::makeShadow(Renderer& v) {
    ID3D11DeviceContext* x = v.ctx();
    const Vec3 f = sun_ * -1;
    Vec3 r = cross({0, 0, 1}, f);
    r = r * (1 / std::sqrt(std::max(1e-6f, dot(r, r))));
    const Vec3 u = cross(f, r);
    const Vec3 c = (mn_ + mx_) * .5f;
    const float half = std::max({mx_.x - mn_.x, mx_.y - mn_.y, 4000.f}) * .5f + 3500, background = 20000;
    const float m[16] = {r.x / half, r.y / half, r.z / half, -dot(r, c) / half, u.x / half, u.y / half, u.z / half,
        -dot(u, c) / half, f.x / (2 * background), f.y / (2 * background), f.z / (2 * background),
        .5f - dot(f, c) / (2 * background), 0, 0, 0, 1};
    std::memcpy(vpS_, m, 64);
    Frame q{};
    std::memcpy(q.vpS, m, 64);
    multiply(x, cb_.Get(), q);
    ID3D11ShaderResourceView* nothing = nullptr;
    x->PSSetShaderResources(3, 1, &nothing);
    x->ClearDepthStencilView(dsS_.Get(), D3D11_CLEAR_DEPTH, 1, 0);
    x->OMSetRenderTargets(0, nullptr, dsS_.Get());
    x->OMSetDepthStencilState(shadowDs_.Get(), 0);
    const CD3D11_VIEWPORT vp(0.f, 0.f, float(kShadow), float(kShadow));
    x->RSSetViewports(1, &vp);
    x->RSSetState(rsS_.Get());
    x->VSSetShader(vsS_.Get(), nullptr, 0);
    x->PSSetShader(psS_.Get(), nullptr, 0);
    drawGroups(v, opaque_, Pass::Shadow);
    shadowReady_ = true;
}

float Scene::study() {
    static const float v = [] {
        char b[8];
        size_t n = 0;
        return getenv_s(&n, b, "VAL_VIEW") == 0 && n ? float(std::atof(b)) : 0.f;
    }();
    return v;
}

void Scene::draw(Renderer& v, const Camera& cam, const Light& light) {
    ID3D11DeviceContext* x = v.ctx();
    visiblePieces = calls = 0;
    x->IASetInputLayout(il_.Get());
    x->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    x->PSSetSamplers(0, 1, sa_.GetAddressOf());
    x->PSSetSamplers(1, 1, sc_.GetAddressOf());
    x->PSSetSamplers(2, 1, sl_.GetAddressOf());
    ID3D11ShaderResourceView* dataP[] = {srvP_.Get(), srvC_.Get()};
    x->VSSetShaderResources(8, 2, dataP);
    x->VSSetShaderResources(11, 1, srvL_.GetAddressOf());
    x->PSSetShaderResources(8, 1, dataP);
    x->VSSetConstantBuffers(0, 1, cb_.GetAddressOf());
    x->PSSetConstantBuffers(0, 1, cb_.GetAddressOf());
    x->OMSetBlendState(nullptr, nullptr, ~0u);
    if (!shadowReady_) makeShadow(v);
    if (!v.targets()) return;
    Frame q{};
    cameraMatrix(cam, v.aspect(), q.vp);
    std::memcpy(q.vpS, vpS_, 64);
    std::memcpy(q.eye, &cam.eye, 12);
    q.eye[3] = light.open;
    std::memcpy(q.sun, &sun_, 12);
    std::memcpy(q.sunColor, &sunColor_, 12);
    std::memcpy(q.indirect, &indirect_, 12);
    std::memcpy(q.fog, fog_, 48);
    std::memcpy(q.bend, &bend.by, 12);
    q.bend[3] = float(bend.piece);
    std::memcpy(q.bendUp, &bend.up, 12);
    q.light[0] = light.sun;
    q.light[1] = light.ambient;
    q.light[2] = light.exposure;
    const float ver = study();
    q.light[3] = ver;
    static const auto t0 = std::chrono::steady_clock::now();
    q.indirect[3] = std::chrono::duration<float>(std::chrono::steady_clock::now() - t0).count();
    multiply(x, cb_.Get(), q);
    if (!programs_.empty()) {
        float lines[256][4]{};
        PaintFrame now;
        now.cam = cam;
        now.aspect = v.aspect();
        now.width = v.width();
        now.height = v.width() / v.aspect();
        paintCamera(now, lines);
        std::memcpy(lines[174], &indirect_, 12);  // what this map multiplies the light it stored by
        D3D11_MAPPED_SUBRESOURCE to;
        if (SUCCEEDED(x->Map(view_.Get(), 0, D3D11_MAP_WRITE_DISCARD, 0, &to))) {
            std::memcpy(to.pData, lines, sizeof lines);
            x->Unmap(view_.Get(), 0);
        }
        x->PSSetConstantBuffers(2, 1, view_.GetAddressOf());
    }
    if (copy.piece >= int(loaded_.size())) copy.piece = -1;
    if (copy.piece >= 0) {
        PieceGpu g = loaded_[size_t(copy.piece)];
        g.m[3] += copy.by.x;
        g.m[7] += copy.by.y;
        g.m[11] += copy.by.z;
        const UINT at = UINT(loaded_.size() * sizeof g);
        const D3D11_BOX place{at, 0, 0, at + UINT(sizeof g), 1, 1};
        x->UpdateSubresource(place_.Get(), 0, &place, &g, 0, 0);
    }
    findVisible(q.vp, cam, v.width());
    x->RSSetState(rs_.Get());
    x->PSSetShaderResources(3, 1, srvS_.GetAddressOf());
    x->OMSetDepthStencilState(writes_.Get(), 0);
    x->VSSetShader(vs_.Get(), nullptr, 0);
    x->PSSetShader(nullptr, nullptr, 0);
    drawGroups(v, opaque_, Pass::Depth);
    x->PSSetShader(ps_.Get(), nullptr, 0);
    drawGroups(v, opaque_, Pass::Color);
    x->OMSetDepthStencilState(reads_.Get(), 0);
    x->IASetInputLayout(nullptr);
    x->VSSetShader(vsC_.Get(), nullptr, 0);
    x->PSSetShader(psC_.Get(), nullptr, 0);
    x->Draw(3, 0);
    x->IASetInputLayout(il_.Get());
    x->VSSetShader(vs_.Get(), nullptr, 0);
    x->PSSetShader(ps_.Get(), nullptr, 0);
    drawGroups(v, sky_, Pass::Color);
    x->OMSetBlendState(blend_.Get(), nullptr, ~0u);
    drawGroups(v, transp_, Pass::Color);
    if (ver == 11) {
        // study: without effects, to measure their cost
        x->OMSetBlendState(nullptr, nullptr, ~0u);
        return;
    }
    ID3D11ShaderResourceView* z = v.readDepth(true);
    x->PSSetShaderResources(12, 1, &z);
    x->VSSetShader(vsE_.Get(), nullptr, 0);
    x->PSSetShader(psE_.Get(), nullptr, 0);
    x->OMSetBlendState(added_.Get(), nullptr, ~0u);
    drawGroups(v, effects_, Pass::Color);
    z = nullptr;
    x->PSSetShaderResources(12, 1, &z);
    v.readDepth(false);
    x->OMSetBlendState(nullptr, nullptr, ~0u);
}

std::vector<SkinPoint> Scene::corners(ID3D11DeviceContext* x, int piece) const {
    std::vector<SkinPoint> r;
    if (piece < 0 || size_t(piece) >= meshOf_.size()) return r;
    const Mesh& m = meshes_[size_t(meshOf_[size_t(piece)])];
    const std::vector<char> v = readBack(x, m.v.Get()), i = readBack(x, m.i.Get());
    for (const SectionCpu& s : m.s)
        for (int k = s.start; k < s.start + s.total / 3 * 3; k++) {
            uint32_t at;
            Vertex from;
            if (size_t(k) * 4 + 4 > i.size()) return {};
            std::memcpy(&at, i.data() + size_t(k) * 4, 4);
            if ((size_t(at) + 1) * sizeof from > v.size()) return {};
            std::memcpy(&from, v.data() + size_t(at) * sizeof from, sizeof from);
            SkinPoint& p = r.emplace_back();
            p.p = from.p;
            p.n = from.n;
            p.u = from.u;
            p.v = from.v;
            p.material = s.material;
            p.weight[0] = 1;
        }
    return r;
}
