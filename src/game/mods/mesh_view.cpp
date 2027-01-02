#include "game/mods/mesh_view.h"
#include "engine/render/shader.h"
#include "game/mods/mesh_shader.h"
#include <algorithm>
#include <cstddef>
#include <cstring>
#include <d3dcompiler.h>

namespace {
    struct Constants {
        float vp[16];
        Matrix place;
        float eye[4], sun[4], air[4], tint[4], glow[16];
    };
}

std::shared_ptr<const MeshView::Loaded> MeshView::load(ID3D11Device* dev, ModMesh mesh) {
    auto r = std::make_shared<Loaded>();
    const CD3D11_BUFFER_DESC bv(UINT(mesh.v.size() * sizeof(ModVertex)), D3D11_BIND_VERTEX_BUFFER, D3D11_USAGE_IMMUTABLE),
        bi(UINT(mesh.i.size() * 4), D3D11_BIND_INDEX_BUFFER, D3D11_USAGE_IMMUTABLE);
    const D3D11_SUBRESOURCE_DATA dv{mesh.v.data(), 0, 0}, di{mesh.i.data(), 0, 0};
    if (FAILED(dev->CreateBuffer(&bv, &dv, &r->vertices)) || FAILED(dev->CreateBuffer(&bi, &di, &r->indices))) return nullptr;
    r->mesh = std::move(mesh);
    r->mesh.v = {};
    return r;
}

bool MeshView::init(ID3D11Device* dev) {
    const auto compiled = [](const char* name, const char* target, P<ID3DBlob>& code) {
        P<ID3DBlob> why;
        return SUCCEEDED(compileShader(kMeshShader, sizeof kMeshShader - 1, name, target, D3DCOMPILE_OPTIMIZATION_LEVEL3, &code, &why));
    };
    P<ID3DBlob> v, p, vShadow, pShadow;
    if (!compiled("vs", "vs_5_0", v) || !compiled("ps", "ps_5_0", p) || !compiled("vsShadow", "vs_5_0", vShadow) || !compiled("psShadow", "ps_5_0", pShadow))
        return false;
    const D3D11_INPUT_ELEMENT_DESC el[] = {{"P", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, offsetof(ModVertex, p), D3D11_INPUT_PER_VERTEX_DATA, 0},
        {"N", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, offsetof(ModVertex, n), D3D11_INPUT_PER_VERTEX_DATA, 0},
        {"C", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, offsetof(ModVertex, color), D3D11_INPUT_PER_VERTEX_DATA, 0},
        {"L", 0, DXGI_FORMAT_R32G32_FLOAT, 0, offsetof(ModVertex, rough), D3D11_INPUT_PER_VERTEX_DATA, 0},
        {"G", 0, DXGI_FORMAT_R32_UINT, 0, offsetof(ModVertex, glow), D3D11_INPUT_PER_VERTEX_DATA, 0}};
    const CD3D11_BUFFER_DESC bc(sizeof(Constants), D3D11_BIND_CONSTANT_BUFFER, D3D11_USAGE_DYNAMIC, D3D11_CPU_ACCESS_WRITE);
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
    return SUCCEEDED(dev->CreateVertexShader(v->GetBufferPointer(), v->GetBufferSize(), nullptr, &vs_))
        && SUCCEEDED(dev->CreatePixelShader(p->GetBufferPointer(), p->GetBufferSize(), nullptr, &ps_))
        && SUCCEEDED(dev->CreateVertexShader(vShadow->GetBufferPointer(), vShadow->GetBufferSize(), nullptr, &vsShadow_))
        && SUCCEEDED(dev->CreatePixelShader(pShadow->GetBufferPointer(), pShadow->GetBufferSize(), nullptr, &psShadow_))
        && SUCCEEDED(dev->CreateInputLayout(el, UINT(std::size(el)), v->GetBufferPointer(), v->GetBufferSize(), &il_))
        && SUCCEEDED(dev->CreateBuffer(&bc, nullptr, &cb_)) && SUCCEEDED(dev->CreateRasterizerState(&rd, &rs_))
        && SUCCEEDED(dev->CreateDepthStencilState(&zd, &ds_)) && SUCCEEDED(dev->CreateDepthStencilState(&zs, &dsShadow_))
        && SUCCEEDED(dev->CreateBlendState(&bd, &bl_));
}

void MeshView::draw(Renderer& v, const Frame& f, const std::vector<Item>& items) {
    if (items.empty()) return;
    if (!std::exchange(asked_, true)) ok_ = init(v.dev());
    if (!ok_) return;
    ID3D11DeviceContext* x = v.ctx();
    Constants c{};
    cameraMatrix(f.cam, v.aspect(), c.vp);
    std::memcpy(c.eye, &f.cam.eye, 12);
    std::memcpy(c.sun, &f.sun, 12);
    c.sun[3] = f.light.sun * (.15f + .85f * f.sunSeen) * std::min(1.f, f.air.x + f.air.y + f.air.z);
    std::memcpy(c.air, &f.air, 12);
    c.air[3] = std::max(f.light.exposure, .05f);
    x->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    x->VSSetConstantBuffers(0, 1, cb_.GetAddressOf());
    x->PSSetConstantBuffers(0, 1, cb_.GetAddressOf());
    x->RSSetState(rs_.Get());
    const auto given = [&](const Item& i) {
        c.place = i.place;
        c.eye[3] = i.shadow;
        std::memcpy(c.tint, &i.tint, 12);
        std::memcpy(c.glow + 1, i.glow.data(), sizeof i.glow);
        D3D11_MAPPED_SUBRESOURCE map;
        if (FAILED(x->Map(cb_.Get(), 0, D3D11_MAP_WRITE_DISCARD, 0, &map))) return false;
        std::memcpy(map.pData, &c, sizeof c);
        x->Unmap(cb_.Get(), 0);
        return true;
    };
    // the shadows first: they go under everything
    x->IASetInputLayout(nullptr);
    x->VSSetShader(vsShadow_.Get(), nullptr, 0);
    x->PSSetShader(psShadow_.Get(), nullptr, 0);
    x->OMSetDepthStencilState(dsShadow_.Get(), 0);
    x->OMSetBlendState(bl_.Get(), nullptr, ~0u);
    for (const Item& i : items)
        if (!i.what && given(i)) x->Draw(6, 0);
    x->IASetInputLayout(il_.Get());
    x->VSSetShader(vs_.Get(), nullptr, 0);
    x->PSSetShader(ps_.Get(), nullptr, 0);
    x->OMSetDepthStencilState(ds_.Get(), 0);
    x->OMSetBlendState(nullptr, nullptr, ~0u);
    for (const Item& i : items) {
        if (!i.what || !given(i)) continue;
        const UINT step = sizeof(ModVertex), zero = 0;
        x->IASetVertexBuffers(0, 1, i.what->vertices.GetAddressOf(), &step, &zero);
        x->IASetIndexBuffer(i.what->indices.Get(), DXGI_FORMAT_R32_UINT, 0);
        if (i.part < 0) x->DrawIndexed(UINT(i.what->mesh.i.size()), 0, 0);
        else x->DrawIndexed(i.what->mesh.parts[size_t(i.part)].count, i.what->mesh.parts[size_t(i.part)].from, 0);
    }
    x->RSSetState(nullptr);
}
