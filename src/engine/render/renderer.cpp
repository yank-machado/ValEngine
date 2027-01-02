#include "engine/render/renderer.h"
#include "engine/render/renderer_shader.h"
#include "engine/render/shader.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <d3dcompiler.h>
#include <fstream>

struct Constants {
    float vp[16];
    float bmin[4], bmax[4], color[4], sun[4], light[4];
};

bool Renderer::failed(HRESULT hr, const char* stage) {
    if (SUCCEEDED(hr)) return false;
    char b[160];
    std::snprintf(b, sizeof b, "%s failed (0x%08lX)", stage, static_cast<unsigned long>(hr));
    error_ = b;
    return true;
}

bool Renderer::init(HWND window) {
    const D3D_FEATURE_LEVEL level = D3D_FEATURE_LEVEL_11_0;
    // with video support, so that the graphics card can decode videos; not every driver has it
    HRESULT created = E_FAIL;
    for (const UINT flags : {UINT(D3D11_CREATE_DEVICE_VIDEO_SUPPORT), 0u})
        if (FAILED(created))
            created = D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, flags, &level, 1, D3D11_SDK_VERSION, &dev_,
                nullptr, &ctx_);
    if (failed(created, "Create the device")) return false;
    P<IDXGIDevice1> dx;
    P<IDXGIAdapter> ad;
    P<IDXGIFactory2> fab;
    if (failed(dev_.As(&dx), "IDXGIDevice1") || failed(dx->GetAdapter(&ad), "Adapter")
        || failed(ad->GetParent(IID_PPV_ARGS(&fab)), "DXGI factory"))
        return false;
    dx->SetMaximumFrameLatency(1);
    P<IDXGIFactory5> f5;
    BOOL ok = FALSE;
    if (SUCCEEDED(fab.As(&f5)) && SUCCEEDED(f5->CheckFeatureSupport(DXGI_FEATURE_PRESENT_ALLOW_TEARING, &ok, sizeof ok)))
        tearing_ = ok;
    RECT r;
    GetClientRect(window, &r);
    windowW_ = r.right;
    windowH_ = r.bottom;
    DXGI_SWAP_CHAIN_DESC1 d{};
    d.Width = windowW_;
    d.Height = windowH_;
    d.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    d.SampleDesc.Count = 1;
    d.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
    d.BufferCount = 2;
    d.SwapEffect = DXGI_SWAP_EFFECT_FLIP_DISCARD;
    d.Flags = tearing_ ? DXGI_SWAP_CHAIN_FLAG_ALLOW_TEARING : 0;
    if (failed(fab->CreateSwapChainForHwnd(dev_.Get(), window, &d, nullptr, nullptr, &sc_), "Create the window image"))
        return false;
    fab->MakeWindowAssociation(window, DXGI_MWA_NO_ALT_ENTER);
    P<ID3DBlob> v, p, e;
    auto compiles = [&](const char* fn, const char* target, P<ID3DBlob>& output) {
        e.Reset();
        const HRESULT hr = compileShader(kShader, std::strlen(kShader), fn, target, D3DCOMPILE_OPTIMIZATION_LEVEL3, &output, &e);
        if (FAILED(hr)) error_ = e ? static_cast<const char*>(e->GetBufferPointer()) : "Shader compile error";
        return SUCCEEDED(hr);
    };
    if (!compiles("vs", "vs_5_0", v) || !compiles("ps", "ps_5_0", p)) return false;
    if (failed(dev_->CreateVertexShader(v->GetBufferPointer(), v->GetBufferSize(), nullptr, &vs_), "Vertex shader"))
        return false;
    if (failed(dev_->CreatePixelShader(p->GetBufferPointer(), p->GetBufferSize(), nullptr, &ps_), "Pixel shader"))
        return false;
    const CD3D11_BUFFER_DESC bd(sizeof(Constants), D3D11_BIND_CONSTANT_BUFFER, D3D11_USAGE_DYNAMIC, D3D11_CPU_ACCESS_WRITE);
    if (failed(dev_->CreateBuffer(&bd, nullptr, &cb_), "Buffer")) return false;
    CD3D11_RASTERIZER_DESC rd(D3D11_DEFAULT);
    rd.CullMode = D3D11_CULL_NONE;
    if (failed(dev_->CreateRasterizerState(&rd, &rs_), "Rasterizer")) return false;
    CD3D11_DEPTH_STENCIL_DESC dd(D3D11_DEFAULT);
    dd.DepthFunc = D3D11_COMPARISON_GREATER;
    if (failed(dev_->CreateDepthStencilState(&dd, &ds_), "Depth state")) return false;
    P<ID3DBlob> vf, pf;
    if (!compiles("vsF", "vs_5_0", vf) || !compiles("psF", "ps_5_0", pf)
        || failed(dev_->CreateVertexShader(vf->GetBufferPointer(), vf->GetBufferSize(), nullptr, &vsF_), "Final pass")
        || failed(dev_->CreatePixelShader(pf->GetBufferPointer(), pf->GetBufferSize(), nullptr, &psF_), "Final pass"))
        return false;
    const std::pair<const char*, P<ID3D11PixelShader>*> others[] = {{"psDownscale", &psDownscale_}, {"psBlur", &psBlur_},
        {"psToScreen", &psToScreen_}, {"psFromScreen", &psFromScreen_}, {"psRoom", &psRoom_}, {"psStretch", &psStretch_}};
    for (const auto& [fn, ps] : others) {
        P<ID3DBlob> b;
        if (!compiles(fn, "ps_5_0", b) || failed(dev_->CreatePixelShader(b->GetBufferPointer(), b->GetBufferSize(), nullptr,
            ps->GetAddressOf()), fn))
            return false;
    }
    {
        CD3D11_SAMPLER_DESC a(D3D11_DEFAULT);
        if (failed(dev_->CreateSamplerState(&a, &saC_), "Bloom")) return false;
    }
    dd.DepthEnable = FALSE;
    if (failed(dev_->CreateDepthStencilState(&dd, &dsF_), "Final pass")) return false;
    return createTargets();
}

bool Renderer::createTargets() {
    screenW_ = askedW_ && askedH_ ? askedW_ : windowW_;
    screenH_ = askedW_ && askedH_ ? askedH_ : windowH_;
    w_ = std::max(1u, UINT(std::lround(float(screenW_) * scale_)));
    h_ = std::max(1u, UINT(std::lround(float(screenH_) * scale_)));
    P<ID3D11Texture2D> bb, z;
    if (failed(sc_->GetBuffer(0, IID_PPV_ARGS(&bb)), "Final image")
        || failed(dev_->CreateRenderTargetView(bb.Get(), nullptr, &rtvWindow_), "Target"))
        return false;
    rtvJ_ = rtvWindow_;
    if (isStretched()) {
        const CD3D11_TEXTURE2D_DESC shown(DXGI_FORMAT_R8G8B8A8_UNORM, screenW_, screenH_, 1, 1, D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE);
        P<ID3D11Texture2D> t;
        if (failed(dev_->CreateTexture2D(&shown, nullptr, &t), "Screen") || failed(dev_->CreateRenderTargetView(t.Get(), nullptr, &rtvJ_), "Screen")
            || failed(dev_->CreateShaderResourceView(t.Get(), nullptr, &srvShown_), "Screen"))
            return false;
    }
    const CD3D11_TEXTURE2D_DESC di(DXGI_FORMAT_R11G11B10_FLOAT, w_, h_, 1, 1,
        D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE);
    P<ID3D11Texture2D> im;
    if (failed(dev_->CreateTexture2D(&di, nullptr, &im), "Work image")
        || failed(dev_->CreateRenderTargetView(im.Get(), nullptr, &rtv_), "Work image")
        || failed(dev_->CreateShaderResourceView(im.Get(), nullptr, &srvI_), "Work image"))
        return false;
    image_ = im;
    const CD3D11_TEXTURE2D_DESC ds(DXGI_FORMAT_R16G16B16A16_FLOAT, w_, h_, 1, 1,
        D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE);
    P<ID3D11Texture2D> screen;
    if (failed(dev_->CreateTexture2D(&ds, nullptr, &screen), "Screen colors")
        || failed(dev_->CreateRenderTargetView(screen.Get(), nullptr, rtvScreen_.ReleaseAndGetAddressOf()), "Screen colors")
        || failed(dev_->CreateShaderResourceView(screen.Get(), nullptr, srvScreen_.ReleaseAndGetAddressOf()), "Screen colors"))
        return false;
    const CD3D11_TEXTURE2D_DESC dm(DXGI_FORMAT_R8_UNORM, w_, h_, 1, 1, D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE);
    P<ID3D11Texture2D> mask;
    if (failed(dev_->CreateTexture2D(&dm, nullptr, &mask), "Halo mask")
        || failed(dev_->CreateRenderTargetView(mask.Get(), nullptr, rtvNoHalo_.ReleaseAndGetAddressOf()), "Halo mask")
        || failed(dev_->CreateShaderResourceView(mask.Get(), nullptr, srvNoHalo_.ReleaseAndGetAddressOf()), "Halo mask"))
        return false;
    const CD3D11_TEXTURE2D_DESC dk(DXGI_FORMAT_R11G11B10_FLOAT, w_, h_, 1, 1, D3D11_BIND_SHADER_RESOURCE);
    if (failed(dev_->CreateTexture2D(&dk, nullptr, copy_.ReleaseAndGetAddressOf()), "Image copy")
        || failed(dev_->CreateShaderResourceView(copy_.Get(), nullptr, srvCopy_.ReleaseAndGetAddressOf()), "Image copy"))
        return false;
    for (int n = 0; n < kFlashes; n++)
        for (int k = 0; k < 3; k++) {
            P<ID3D11Texture2D> t;
            const CD3D11_TEXTURE2D_DESC dc(DXGI_FORMAT_R11G11B10_FLOAT, std::max(1u, w_ >> (n + 1)), std::max(1u, h_ >> (n + 1)),
                1, 1, D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE);
            flash_[n][k] = {};
            if (failed(dev_->CreateTexture2D(&dc, nullptr, &t), "Bloom")
                || failed(dev_->CreateRenderTargetView(t.Get(), nullptr, &flash_[n][k].target), "Bloom")
                || failed(dev_->CreateShaderResourceView(t.Get(), nullptr, &flash_[n][k].reads), "Bloom"))
                return false;
        }
    const CD3D11_TEXTURE2D_DESC d(DXGI_FORMAT_R32G8X24_TYPELESS, w_, h_, 1, 1,
        D3D11_BIND_DEPTH_STENCIL | D3D11_BIND_SHADER_RESOURCE);
    const CD3D11_DEPTH_STENCIL_VIEW_DESC v(D3D11_DSV_DIMENSION_TEXTURE2D, DXGI_FORMAT_D32_FLOAT_S8X24_UINT),
        l(D3D11_DSV_DIMENSION_TEXTURE2D, DXGI_FORMAT_D32_FLOAT_S8X24_UINT, 0, 0, 0, D3D11_DSV_READ_ONLY_DEPTH);
    const CD3D11_SHADER_RESOURCE_VIEW_DESC s(D3D11_SRV_DIMENSION_TEXTURE2D, DXGI_FORMAT_R32_FLOAT_X8X24_TYPELESS),
        sm(D3D11_SRV_DIMENSION_TEXTURE2DMS, DXGI_FORMAT_X32_TYPELESS_G8X24_UINT);
    CD3D11_TEXTURE2D_DESC dz(d);
    if (failed(dev_->CreateTexture2D(&dz, nullptr, copyZ_.ReleaseAndGetAddressOf()), "Depth copy")
        || failed(dev_->CreateShaderResourceView(copyZ_.Get(), &s, srvCopyZ_.ReleaseAndGetAddressOf()), "Depth copy")
        || failed(dev_->CreateShaderResourceView(copyZ_.Get(), &sm, srvMark_.ReleaseAndGetAddressOf()), "Weapon mask"))
        return false;
    return !failed(dev_->CreateTexture2D(&d, nullptr, &z), "Depth") && !failed(dev_->CreateDepthStencilView(z.Get(), &v, &dsv_),
        "Depth") && !failed(dev_->CreateDepthStencilView(z.Get(), &l, &dsvReads_), "Depth")
        && !failed(dev_->CreateShaderResourceView(z.Get(), &s, &srvZ_), "Depth");
}

ID3D11ShaderResourceView* Renderer::copyScene() {
    if (!copy_ || !image_) return nullptr;
    ctx_->CopyResource(copy_.Get(), image_.Get());
    return srvCopy_.Get();
}

void Renderer::copyDepth(ID3D11ShaderResourceView*& z, ID3D11ShaderResourceView*& mark) {
    P<ID3D11Resource> r;
    dsv_->GetResource(&r);
    ctx_->CopyResource(copyZ_.Get(), r.Get());
    z = srvCopyZ_.Get();
    mark = srvMark_.Get();
}

ID3D11ShaderResourceView* Renderer::readDepth(bool read) {
    ctx_->OMSetRenderTargets(1, rtv_.GetAddressOf(), read ? dsvReads_.Get() : dsv_.Get());
    return srvZ_.Get();
}

void Renderer::resize(UINT w, UINT h) {
    if (!sc_ || !w || !h || (w == windowW_ && h == windowH_)) return;
    windowW_ = w;
    windowH_ = h;
    renew(true);
}

void Renderer::show(UINT w, UINT h, float scale, bool stretchesWorld) {
    stretchesWorld_ = stretchesWorld;
    if (!sc_ || (w == askedW_ && h == askedH_ && scale == scale_)) return;
    askedW_ = w;
    askedH_ = h;
    scale_ = scale;
    renew(false);
}

void Renderer::renew(bool isNewWindow) {
    ctx_->OMSetRenderTargets(0, nullptr, nullptr);
    rtv_.Reset();
    rtvJ_.Reset();
    rtvWindow_.Reset();
    srvShown_.Reset();
    srvI_.Reset();
    image_.Reset();
    copy_.Reset();
    srvCopy_.Reset();
    copyZ_.Reset();
    srvCopyZ_.Reset();
    srvMark_.Reset();
    dsv_.Reset();
    dsvReads_.Reset();
    srvZ_.Reset();
    if (!isNewWindow || !failed(sc_->ResizeBuffers(0, windowW_, windowH_, DXGI_FORMAT_UNKNOWN, tearing_ ? DXGI_SWAP_CHAIN_FLAG_ALLOW_TEARING : 0),
        "Resize"))
        createTargets();
}

void cameraMatrix(const Camera& cam, float aspect, float m[16]) {
    const float cy = std::cos(cam.yaw), sy = std::sin(cam.yaw), cp = std::cos(cam.tilt), sp = std::sin(cam.tilt);
    const Vec3 f{cy * cp, sy * cp, sp}, r{-sy, cy, 0}, u{-cy * sp, -sy * sp, cp};
    // The horizontal FOV applies to 16:9; wider screens see more.
    const float ty = std::tan(cam.fovH * 0.00872664626f) * 9 / 16, tx = ty * aspect, nearby = 5;
    const Vec3 o = cam.eye;
    const float v[16] = {r.x / tx, r.y / tx, r.z / tx, -dot(r, o) / tx, u.x / ty, u.y / ty, u.z / ty, -dot(u, o) / ty, 0, 0, 0,
        nearby, f.x, f.y, f.z, -dot(f, o)};
    std::memcpy(m, v, sizeof v);
}

bool Renderer::targets() {
    if (!rtv_) return false;
    noHalo_ = false;
    ID3D11ShaderResourceView* nothing = nullptr;
    ctx_->PSSetShaderResources(0, 1, &nothing);
    ctx_->ClearRenderTargetView(rtv_.Get(), sky);
    clearDepth();
    ctx_->OMSetRenderTargets(1, rtv_.GetAddressOf(), dsv_.Get());
    const CD3D11_VIEWPORT vp(0.f, 0.f, float(w_), float(h_));
    ctx_->RSSetViewports(1, &vp);
    return true;
}

// Intensity 1.25 and threshold -0.5: read from the Ascent image volume. Sizes, tints and scale 4 are Unreal's default values,
// which Ascent does not change.
void Renderer::flash(float exposure) {
    static const float tam[kFlashes] = {.3f, 1, 2, 10, 30, 64}, tint[kFlashes] = {.3465f, .138f, .1176f, .066f, .066f, .061f};
    ctx_->RSSetState(rs_.Get());
    ctx_->OMSetDepthStencilState(dsF_.Get(), 0);
    ctx_->OMSetBlendState(nullptr, nullptr, ~0u);
    ctx_->IASetInputLayout(nullptr);
    ctx_->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    ctx_->VSSetShader(vsF_.Get(), nullptr, 0);
    ctx_->PSSetSamplers(0, 1, saC_.GetAddressOf());
    auto step = [&](ID3D11PixelShader* ps, int n, int target, ID3D11ShaderResourceView* a, ID3D11ShaderResourceView* b,
        Constants c) {
        const float w = float(std::max(1u, w_ >> (n + 1))), h = float(std::max(1u, h_ >> (n + 1)));
        c.bmin[0] = 1 / w;
        c.bmin[1] = 1 / h;
        c.bmax[0] *= 1 / w;
        c.bmax[1] *= 1 / h;
        D3D11_MAPPED_SUBRESOURCE m;
        if (FAILED(ctx_->Map(cb_.Get(), 0, D3D11_MAP_WRITE_DISCARD, 0, &m))) return;
        std::memcpy(m.pData, &c, sizeof c);
        ctx_->Unmap(cb_.Get(), 0);
        ID3D11ShaderResourceView *nothing[2]{}, *l[2] = {a, b};
        ctx_->PSSetShaderResources(0, 2, nothing);
        ctx_->OMSetRenderTargets(1, flash_[n][target].target.GetAddressOf(), nullptr);
        const CD3D11_VIEWPORT vp(0.f, 0.f, w, h);
        ctx_->RSSetViewports(1, &vp);
        ctx_->PSSetShader(ps, nullptr, 0);
        ctx_->PSSetConstantBuffers(0, 1, cb_.GetAddressOf());
        ctx_->PSSetShaderResources(0, 2, l);
        ctx_->Draw(3, 0);
    };
    for (int n = 0; n < kFlashes; n++) {
        Constants c{};
        c.light[0] = n ? 0.f : 1.f;
        c.light[2] = exposure;
        step(psDownscale_.Get(), n, 0, n ? flash_[n - 1][0].reads.Get() : srvI_.Get(),
            !n && noHalo_ ? srvNoHalo_.Get() : nullptr, c);
    }
    for (int n = kFlashes - 1; n >= 0; n--) {
        Constants c{};
        c.bmax[2] = std::clamp(tam[n] * 4 * .005f * float(w_) / float(2 << n), 1.f, 32.f);
        for (float& t : c.color) t = 1;
        c.bmax[0] = 1;
        step(psBlur_.Get(), n, 1, flash_[n][0].reads.Get(), nullptr, c);
        c.bmax[0] = 0;
        c.bmax[1] = 1;
        for (float& t : c.color) t = tint[n] * 1.25f / kFlashes;
        c.sun[0] = n + 1 < kFlashes ? 1.f : 0.f;
        step(psBlur_.Get(), n, 2, flash_[n][1].reads.Get(), n + 1 < kFlashes ? flash_[n + 1][2].reads.Get() : nullptr, c);
    }
    const CD3D11_VIEWPORT vp(0.f, 0.f, float(w_), float(h_));
    ctx_->RSSetViewports(1, &vp);
    ID3D11ShaderResourceView* nothing[2]{};
    ctx_->PSSetShaderResources(0, 2, nothing);
}

void Renderer::close(float exposure, Finish finish, float glow) {
    if (!rtvJ_) return;
    Constants c{};
    if (finish == Finish::Raw) glow = 0;
    if (glow > 0) {
        ctx_->OMSetRenderTargets(0, nullptr, nullptr);
        flash(exposure);
        c.light[1] = glow;
    }
    c.bmin[0] = 1 / screenWidth();
    c.bmin[1] = 1 / screenHeight();
    c.bmax[0] = width();
    c.bmax[1] = height();
    c.bmax[2] = w_ != screenW_ || h_ != screenH_ ? 1.f : 0.f;
    c.light[2] = exposure;
    c.light[3] = float(finish);
    D3D11_MAPPED_SUBRESOURCE map;
    if (FAILED(ctx_->Map(cb_.Get(), 0, D3D11_MAP_WRITE_DISCARD, 0, &map))) return;
    std::memcpy(map.pData, &c, sizeof c);
    ctx_->Unmap(cb_.Get(), 0);
    ctx_->OMSetRenderTargets(1, rtvJ_.GetAddressOf(), nullptr);
    const CD3D11_VIEWPORT vp(0.f, 0.f, screenWidth(), screenHeight());
    ctx_->RSSetViewports(1, &vp);
    ctx_->RSSetState(rs_.Get());
    ctx_->OMSetDepthStencilState(dsF_.Get(), 0);
    ctx_->OMSetBlendState(nullptr, nullptr, ~0u);
    ctx_->IASetInputLayout(nullptr);
    ctx_->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    ctx_->VSSetShader(vsF_.Get(), nullptr, 0);
    ctx_->PSSetShader(psF_.Get(), nullptr, 0);
    ctx_->PSSetConstantBuffers(0, 1, cb_.GetAddressOf());
    ID3D11ShaderResourceView* l[2] = {srvI_.Get(), glow > 0 ? flash_[0][2].reads.Get() : nullptr};
    ctx_->PSSetShaderResources(0, 2, l);
    ctx_->PSSetSamplers(0, 1, saC_.GetAddressOf());
    ctx_->Draw(3, 0);
    l[0] = l[1] = nullptr;
    ctx_->PSSetShaderResources(0, 2, l);
}

void Renderer::wholeScreen(ID3D11PixelShader* ps, ID3D11RenderTargetView* target, ID3D11ShaderResourceView* a,
    ID3D11ShaderResourceView* b, float exposure, const float* color, float time, float cover) {
    Constants c{};
    c.bmin[0] = 1 / float(w_);
    c.bmin[1] = 1 / float(h_);
    c.sun[0] = time;
    c.sun[1] = cover;
    c.light[2] = exposure;
    if (color) std::memcpy(c.color, color, sizeof c.color);
    D3D11_MAPPED_SUBRESOURCE map;
    if (FAILED(ctx_->Map(cb_.Get(), 0, D3D11_MAP_WRITE_DISCARD, 0, &map))) return;
    std::memcpy(map.pData, &c, sizeof c);
    ctx_->Unmap(cb_.Get(), 0);
    ID3D11ShaderResourceView *nothing[2]{}, *l[2] = {a, b};
    ctx_->PSSetShaderResources(0, 2, nothing);
    ID3D11RenderTargetView* targets[2] = {target, target == rtv_.Get() ? rtvNoHalo_.Get() : nullptr};
    ctx_->OMSetRenderTargets(2, targets, nullptr);
    ctx_->RSSetState(rs_.Get());
    ctx_->OMSetDepthStencilState(dsF_.Get(), 0);
    ctx_->OMSetBlendState(nullptr, nullptr, ~0u);
    ctx_->IASetInputLayout(nullptr);
    ctx_->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    ctx_->VSSetShader(vsF_.Get(), nullptr, 0);
    ctx_->PSSetShader(ps, nullptr, 0);
    ctx_->PSSetConstantBuffers(0, 1, cb_.GetAddressOf());
    ctx_->PSSetShaderResources(0, 2, l);
    ctx_->Draw(3, 0);
    ctx_->PSSetShaderResources(0, 2, nothing);
}

void Renderer::beginScreenColors(float exposure) {
    wholeScreen(psToScreen_.Get(), rtvScreen_.Get(), copyScene(), nullptr, exposure);
    ctx_->OMSetRenderTargets(1, rtvScreen_.GetAddressOf(), dsv_.Get());
}

void Renderer::room(const Room& r, float exposure) {
    const float color[4]{r.picture ? r.seen : 0, r.aside, r.panels, r.platform};
    ctx_->PSSetSamplers(0, 1, saC_.GetAddressOf());
    wholeScreen(psRoom_.Get(), rtv_.Get(), r.picture, r.cover < 1 ? copyScene() : nullptr, exposure, color, r.time, r.cover);
    clearDepth();
    ctx_->OMSetRenderTargets(1, rtv_.GetAddressOf(), dsv_.Get());
}

void Renderer::endScreenColors(float exposure) {
    const float none[4]{};
    ctx_->ClearRenderTargetView(rtvNoHalo_.Get(), none);
    noHalo_ = true;
    wholeScreen(psFromScreen_.Get(), rtv_.Get(), srvScreen_.Get(), srvCopy_.Get(), exposure);
    ctx_->OMSetRenderTargets(1, rtv_.GetAddressOf(), dsv_.Get());
}

void Renderer::draw(const std::vector<Block>& blocks, const Camera& cam, const Light& light) {
    if (!targets()) return;
    ctx_->RSSetState(rs_.Get());
    ctx_->OMSetDepthStencilState(ds_.Get(), 0);
    ctx_->OMSetBlendState(nullptr, nullptr, 0xffffffff);
    Constants c{};
    cameraMatrix(cam, aspect(), c.vp);
    c.sun[0] = -.5f;
    c.sun[1] = .35f;
    c.sun[2] = .8f;
    c.light[0] = light.sun;
    c.light[1] = light.ambient;
    ctx_->IASetInputLayout(nullptr);
    ctx_->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    ctx_->VSSetShader(vs_.Get(), nullptr, 0);
    ctx_->PSSetShader(ps_.Get(), nullptr, 0);
    ctx_->VSSetConstantBuffers(0, 1, cb_.GetAddressOf());
    ctx_->PSSetConstantBuffers(0, 1, cb_.GetAddressOf());
    for (const Block& b : blocks) {
        std::memcpy(c.bmin, &b.box.min, 12);
        std::memcpy(c.bmax, &b.box.max, 12);
        std::memcpy(c.color, &b.color, 12);
        c.color[3] = b.line;
        D3D11_MAPPED_SUBRESOURCE map;
        if (FAILED(ctx_->Map(cb_.Get(), 0, D3D11_MAP_WRITE_DISCARD, 0, &map))) return;
        std::memcpy(map.pData, &c, sizeof c);
        ctx_->Unmap(cb_.Get(), 0);
        ctx_->Draw(36, 0);
    }
}

// The last thing of the frame, with the interface already on the screen.
void Renderer::toWindow() {
    if (!srvShown_ || !rtvWindow_) return;
    ID3D11ShaderResourceView* nothing = nullptr;
    ctx_->OMSetRenderTargets(1, rtvWindow_.GetAddressOf(), nullptr);
    const CD3D11_VIEWPORT vp(0.f, 0.f, windowWidth(), windowHeight());
    ctx_->RSSetViewports(1, &vp);
    ctx_->RSSetState(rs_.Get());
    ctx_->OMSetDepthStencilState(dsF_.Get(), 0);
    ctx_->OMSetBlendState(nullptr, nullptr, ~0u);
    ctx_->IASetInputLayout(nullptr);
    ctx_->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    ctx_->VSSetShader(vsF_.Get(), nullptr, 0);
    ctx_->PSSetShader(psStretch_.Get(), nullptr, 0);
    Constants c{};
    c.bmin[0] = 1 / windowWidth();
    c.bmin[1] = 1 / windowHeight();
    D3D11_MAPPED_SUBRESOURCE map;
    if (FAILED(ctx_->Map(cb_.Get(), 0, D3D11_MAP_WRITE_DISCARD, 0, &map))) return;
    std::memcpy(map.pData, &c, sizeof c);
    ctx_->Unmap(cb_.Get(), 0);
    ctx_->PSSetConstantBuffers(0, 1, cb_.GetAddressOf());
    ctx_->PSSetShaderResources(0, 1, srvShown_.GetAddressOf());
    ctx_->PSSetSamplers(0, 1, saC_.GetAddressOf());
    ctx_->Draw(3, 0);
    ctx_->PSSetShaderResources(0, 1, &nothing);
}

bool Renderer::present(bool vsync) {
    toWindow();
    return !failed(sc_->Present(vsync ? 1 : 0, (!vsync && tearing_) ? DXGI_PRESENT_ALLOW_TEARING : 0), "Present");
}

bool Renderer::saveBmp(const std::wstring& file) {
    toWindow();
    P<ID3D11Texture2D> bb, t;
    if (FAILED(sc_->GetBuffer(0, IID_PPV_ARGS(&bb)))) return false;
    D3D11_TEXTURE2D_DESC d;
    bb->GetDesc(&d);
    d.Usage = D3D11_USAGE_STAGING;
    d.BindFlags = 0;
    d.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
    d.MiscFlags = 0;
    if (FAILED(dev_->CreateTexture2D(&d, nullptr, &t))) return false;
    ctx_->CopyResource(t.Get(), bb.Get());
    D3D11_MAPPED_SUBRESOURCE m;
    if (FAILED(ctx_->Map(t.Get(), 0, D3D11_MAP_READ, 0, &m))) return false;
    std::vector<unsigned char> px(size_t(d.Width) * d.Height * 4);
    for (UINT y = 0; y < d.Height; y++)
        for (UINT x = 0; x < d.Width; x++) {
            const unsigned char* s = static_cast<unsigned char*>(m.pData) + size_t(y) * m.RowPitch + x * 4;
            unsigned char* o = &px[(size_t(y) * d.Width + x) * 4];
            o[0] = s[2];
            o[1] = s[1];
            o[2] = s[0];
            o[3] = 255;
        }
    ctx_->Unmap(t.Get(), 0);
    BITMAPFILEHEADER fh{};
    BITMAPINFOHEADER ih{};
    ih.biSize = sizeof ih;
    ih.biWidth = LONG(d.Width);
    ih.biHeight = -LONG(d.Height);
    ih.biPlanes = 1;
    ih.biBitCount = 32;
    fh.bfType = 0x4D42;
    fh.bfOffBits = sizeof fh + sizeof ih;
    fh.bfSize = DWORD(fh.bfOffBits + px.size());
    std::ofstream o(file.c_str(), std::ios::binary);
    o.write(reinterpret_cast<char*>(&fh), sizeof fh);
    o.write(reinterpret_cast<char*>(&ih), sizeof ih);
    o.write(reinterpret_cast<char*>(px.data()), std::streamsize(px.size()));
    return bool(o);
}
