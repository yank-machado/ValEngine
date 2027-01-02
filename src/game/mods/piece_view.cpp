#include "game/mods/piece_view.h"
#include "engine/render/shader.h"
#include <cmath>
#include <cstddef>
#include <cstring>
#include <d3dcompiler.h>

static const char kPieceShader[] = R"(
cbuffer C : register(b0) {
    row_major float4x4 vp;
    float4 eye, sun, air;
};
cbuffer M : register(b1) {
    float4 tint;  // w: 1 with texture
    float4 more;  // mip, time, clear, how strong the glass is
    float4 light;  // of the glow
};
Texture2D skin : register(t0);
SamplerState s0 : register(s0);

struct V {
    float4 p : SV_Position;
    float3 w : W;
    float3 n : N;
    nointerpolation float3 color : C;
    nointerpolation float glow : G;
};

static const float2 kCorner[6] = {float2(-1, -1), float2(1, -1), float2(1, 1), float2(-1, -1), float2(1, 1), float2(-1, 1)};

float3 turned(float3 v, float4 q) { return v + 2 * cross(q.xyz, cross(q.xyz, v) + q.w * v); }

V vs(uint id : SV_VertexID, float4 at : P, float4 q : Q, float4 k : K, float4 dye : D) {
    uint face = id / 6, axis = face / 2;
    float side = face % 2 ? 1 : -1;
    float2 c = kCorner[id % 6];
    float3 n = axis == 0 ? float3(side, 0, 0) : axis == 1 ? float3(0, side, 0) : float3(0, 0, side);
    float3 l = axis == 0 ? float3(side, c) : axis == 1 ? float3(c.x, side, c.y) : float3(c, side);
    V o;
    o.w = at.xyz + turned(l, q) * at.w * .5;
    o.n = turned(n, q);
    o.p = mul(vp, float4(o.w, 1));
    o.color = tint.rgb * (tint.w > 0 ? skin.SampleLevel(s0, k.xy, more.x).rgb : 1) * k.w * dye.rgb;
    o.glow = k.z;
    return o;
}

float4 ps(V i) : SV_Target {
    clip(distance(eye.xyz, i.w) - more.z);
    float3 n = normalize(i.n), v = normalize(eye.xyz - i.w), h = normalize(sun.xyz + v);
    float3 solar = float3(1, .9, .75) * sun.w * saturate(dot(n, sun.xyz));
    float3 sky = air.rgb * lerp(.62, 1.1, n.z * .5 + .5);
    float3 c = i.color * (sky + solar) + .04 * (air.rgb * .5 + pow(saturate(dot(n, h)), 24) * solar * 4);
    c = c * .5 + light.rgb * i.glow * i.glow * 1.1 / air.w;
    return float4(c, 1);
}

float4 psGlass(V i) : SV_Target {
    float3 v = normalize(eye.xyz - i.w);
    float edge = 1 - abs(dot(normalize(i.n), v)), scan = .75 + .25 * sin(i.w.z * .25 - more.y * 6);
    return float4(i.color * (.35 + edge) * scan / air.w, more.w * scan);
}
)";

namespace {
    struct Constants { float vp[16], eye[4], sun[4], air[4]; };
}

bool PieceView::init(ID3D11Device* dev, std::string& error) {
    P<ID3DBlob> e;
    error.clear();
    const auto right = [&](HRESULT hr) {
        if (FAILED(hr) && error.empty()) error = e ? static_cast<const char*>(e->GetBufferPointer()) : "Direct3D refused a resource of the pieces";
        return SUCCEEDED(hr);
    };
    const auto compiled = [&](const char* name, const char* target, P<ID3DBlob>& code) {
        e.Reset();
        return right(compileShader(kPieceShader, sizeof kPieceShader - 1, name, target, D3DCOMPILE_OPTIMIZATION_LEVEL3, &code, &e));
    };
    P<ID3DBlob> v, p, g;
    if (!compiled("vs", "vs_5_0", v) || !compiled("ps", "ps_5_0", p) || !compiled("psGlass", "ps_5_0", g))
        return false;
    e.Reset();
    using Piece = ModHost::Piece;
    const D3D11_INPUT_ELEMENT_DESC el[] = {{"P", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, offsetof(Piece, p), D3D11_INPUT_PER_INSTANCE_DATA, 1},
        {"Q", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, offsetof(Piece, q), D3D11_INPUT_PER_INSTANCE_DATA, 1},
        {"K", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, offsetof(Piece, u), D3D11_INPUT_PER_INSTANCE_DATA, 1},
        {"D", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, offsetof(Piece, color), D3D11_INPUT_PER_INSTANCE_DATA, 1}};
    const CD3D11_BUFFER_DESC bv(ModScript::kPieces * sizeof(Piece), D3D11_BIND_VERTEX_BUFFER, D3D11_USAGE_DYNAMIC, D3D11_CPU_ACCESS_WRITE),
        bc(sizeof(Constants), D3D11_BIND_CONSTANT_BUFFER, D3D11_USAGE_DYNAMIC, D3D11_CPU_ACCESS_WRITE),
        bm(48, D3D11_BIND_CONSTANT_BUFFER, D3D11_USAGE_DYNAMIC, D3D11_CPU_ACCESS_WRITE);
    CD3D11_RASTERIZER_DESC rd(D3D11_DEFAULT);
    rd.CullMode = D3D11_CULL_NONE;
    CD3D11_DEPTH_STENCIL_DESC zd(D3D11_DEFAULT);
    zd.DepthFunc = D3D11_COMPARISON_GREATER_EQUAL;
    auto zs = zd;
    zs.DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ZERO;
    CD3D11_BLEND_DESC bd(D3D11_DEFAULT);
    bd.RenderTarget[0].BlendEnable = TRUE;
    bd.RenderTarget[0].SrcBlend = D3D11_BLEND_SRC_ALPHA;
    bd.RenderTarget[0].DestBlend = D3D11_BLEND_INV_SRC_ALPHA;
    CD3D11_SAMPLER_DESC sd(D3D11_DEFAULT);
    sd.AddressU = sd.AddressV = D3D11_TEXTURE_ADDRESS_WRAP;
    return ok_ = right(dev->CreateVertexShader(v->GetBufferPointer(), v->GetBufferSize(), nullptr, &vs_))
        && right(dev->CreatePixelShader(p->GetBufferPointer(), p->GetBufferSize(), nullptr, &ps_))
        && right(dev->CreatePixelShader(g->GetBufferPointer(), g->GetBufferSize(), nullptr, &psGlass_))
        && right(dev->CreateInputLayout(el, UINT(std::size(el)), v->GetBufferPointer(), v->GetBufferSize(), &il_))
        && right(dev->CreateBuffer(&bv, nullptr, &list_)) && right(dev->CreateBuffer(&bc, nullptr, &cb_)) && right(dev->CreateBuffer(&bm, nullptr, &cm_))
        && right(dev->CreateRasterizerState(&rd, &rs_)) && right(dev->CreateDepthStencilState(&zd, &ds_)) && right(dev->CreateDepthStencilState(&zs, &dsGlass_))
        && right(dev->CreateBlendState(&bd, &bl_)) && right(dev->CreateSamplerState(&sd, &sa_));
}

void PieceView::look(ID3D11DeviceContext* x, const float (&values)[12]) {
    D3D11_MAPPED_SUBRESOURCE map;
    if (FAILED(x->Map(cm_.Get(), 0, D3D11_MAP_WRITE_DISCARD, 0, &map))) return;
    std::memcpy(map.pData, values, sizeof values);
    x->Unmap(cm_.Get(), 0);
}

bool PieceView::begin(Renderer& v, const Frame& f, const ModHost::Pieces& p) {
    ID3D11DeviceContext* x = v.ctx();
    D3D11_MAPPED_SUBRESOURCE map;
    if (FAILED(x->Map(list_.Get(), 0, D3D11_MAP_WRITE_DISCARD, 0, &map))) return false;
    std::memcpy(map.pData, p.list.data(), std::min<size_t>(p.list.size(), ModScript::kPieces) * sizeof(ModHost::Piece));
    x->Unmap(list_.Get(), 0);
    Constants c{};
    cameraMatrix(f.cam, v.aspect(), c.vp);
    std::memcpy(c.eye, &f.cam.eye, 12);
    std::memcpy(c.sun, &f.sun, 12);
    c.sun[3] = f.light.sun * (.15f + .85f * f.sunSeen) * std::min(1.f, f.air.x + f.air.y + f.air.z);
    std::memcpy(c.air, &f.air, 12);
    c.air[3] = std::max(f.light.exposure, .05f);
    if (FAILED(x->Map(cb_.Get(), 0, D3D11_MAP_WRITE_DISCARD, 0, &map))) return false;
    std::memcpy(map.pData, &c, sizeof c);
    x->Unmap(cb_.Get(), 0);
    ID3D11Buffer* both[] = {cb_.Get(), cm_.Get()};
    x->VSSetConstantBuffers(0, 2, both);
    x->PSSetConstantBuffers(0, 2, both);
    x->VSSetSamplers(0, 1, sa_.GetAddressOf());
    x->RSSetState(rs_.Get());
    x->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    const UINT step = sizeof(ModHost::Piece), zero = 0;
    x->IASetInputLayout(il_.Get());
    x->IASetVertexBuffers(0, 1, list_.GetAddressOf(), &step, &zero);
    x->VSSetShader(vs_.Get(), nullptr, 0);
    x->PSSetShader((p.glass ? psGlass_ : ps_).Get(), nullptr, 0);
    x->OMSetDepthStencilState((p.glass ? dsGlass_ : ds_).Get(), 0);
    x->OMSetBlendState(p.glass ? bl_.Get() : nullptr, nullptr, ~0u);
    return true;
}

void PieceView::draw(Renderer& v, const Frame& f, const ModHost::Pieces& p, const std::vector<MaterialCpu>& mat, const std::vector<P<ID3D11ShaderResourceView>>& tex) {
    if (!ok_ || p.list.empty() || !begin(v, f, p)) return;
    ID3D11DeviceContext* x = v.ctx();
    const size_t all = std::min<size_t>(p.list.size(), ModScript::kPieces);
    const bool colored = p.model && !mat.empty();
    for (size_t from = 0, until; from < all; from = until) {
        const int m = colored ? p.model->list[from].material : -1;
        until = colored ? from : all;
        while (until < all && p.model->list[until].material == m) until++;
        float values[12]{1, 1, 1, 0, 0, f.time, p.clear, p.strong, p.light.x, p.light.y, p.light.z, 0};
        if (m >= 0 && size_t(m) < mat.size()) {
            const MaterialCpu& q = mat[size_t(m)];
            std::memcpy(values, q.tint, 12);
            if (q.color >= 0 && size_t(q.color) < tex.size() && tex[size_t(q.color)]) {
                ID3D11ShaderResourceView* t = tex[size_t(q.color)].Get();
                P<ID3D11Resource> r;
                P<ID3D11Texture2D> flat;
                t->GetResource(&r);
                if (SUCCEEDED(r.As(&flat))) {
                    D3D11_TEXTURE2D_DESC d;
                    flat->GetDesc(&d);
                    values[3] = 1;
                    // the color of about one piece, and not of one thread of the cloth
                    values[4] = std::clamp(std::log2(float(std::max(d.Width, d.Height))) - 8, 0.f, float(d.MipLevels - 1));
                }
                x->VSSetShaderResources(0, 1, &t);
            }
        }
        look(x, values);
        x->DrawInstanced(36, UINT(until - from), 0, UINT(from));
    }
    ID3D11ShaderResourceView* none = nullptr;
    x->VSSetShaderResources(0, 1, &none);
    x->OMSetBlendState(nullptr, nullptr, ~0u);
    x->RSSetState(nullptr);
}
