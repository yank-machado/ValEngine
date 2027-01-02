#include "app/game_hud/hud_art.h"
#include "app/hud_style.h"
#include "engine/core/file_reader.h"
#include "engine/render/shader.h"
#include <algorithm>
#include <backends/imgui_impl_dx11.h>
#include <cmath>
#include <cstring>
#include <d3dcompiler.h>
#include <fstream>
#include <imgui_internal.h>

namespace {
    // 1 numbers to picture, 2 portrait of an agent, 3 shield, 4 flames, 5 gradient, 6 blur, 7 cut letters,
    // 8 the pieces that cut them, alone, 9 light. The math
    // of 2 to 5 and 7 is that of the game's shaders: KillFeedCharacterPortrait, M_UI_Temp_FillableArmor, m_ui_killfeed_OnFire,
    // KillFeedGradient, UI_Onfire and UI_ULTReady.
    constexpr const char* kFx = R"(
cbuffer Material : register(b0) { float kind, full, time, spare; float4 a, b; };
struct Input { float4 pos : SV_POSITION; float4 col : COLOR0; float2 uv : TEXCOORD0; };
Texture2D t0 : register(t0); Texture2D t1 : register(t1); Texture2D t2 : register(t2); Texture2D t3 : register(t3);
SamplerState s0 : register(s0); SamplerState s1 : register(s1);
float3 shown(float3 c) { c = max(c, 0); return c <= .0031308 ? c * 12.92 : 1.055 * pow(c, 1 / 2.4) - .055; }
static const float PI = 3.14159265;
// high: times the second axis repeats
float sparks(float2 uv, float high) {
    float beat = round(sin(time * 4 * PI));
    float rows = round(abs(beat * .1 + sin(uv.y * high * .75 * 2.855993)));
    float thin = max(sin((uv.x * 2 + time + .2) * PI), 0) * round(sin((uv.y * high * 2 + .2) * 2.855993));
    rows *= min(abs(beat * .1 + sin((uv.x * 3 + time) * PI)), 1);
    float2 steps = floor((1 - uv.y) * float2(3, 4));
    float side = (1 - uv.x) * saturate(uv.x * 10), edge = 1 - saturate(uv.x * 8) * (1 - uv.x);
    float2 fades = side <= 0 ? 0 : pow(max(side, 1e-6), float2(steps.x * .666667 + .5, steps.y + .5));
    float a = side <= 0 ? 0 : round(thin * fades.x + .3), b = side <= 0 ? 0 : round(rows * fades.y + .3);
    float around = edge <= 0 ? 1 : 1 - edge * edge, around2 = edge <= 0 ? 1 : 1 - edge * edge * edge * edge;
    float wave = sin((uv.x + time) * PI), lines = sin(uv.y * high * 2.855993), low = beat * .05 - .3;
    float hole = round(around * max(wave + low, 0) * round(lines + low));
    float full = round(around2 * max(wave, 0) * round(lines));
    return saturate(saturate(saturate(a + b) + full) - hole);
}
float4 main(Input i) : SV_Target {
    float2 uv = i.uv;
    if (kind > 8.5) return float4(shown(pow(t0.Sample(s0, uv).rgb, 2.2) * a.rgb), 0);
    if (kind > 7.5) return float4(i.col.rgb, i.col.a * sparks(uv.yx, full));
    if (kind > 6.5) return float4(i.col.rgb, i.col.a * t0.Sample(s0, uv).a * sparks(uv * a.xy + a.zw, 1));
    if (kind < 1.5) { float4 t = t0.Sample(s0, uv); return float4(shown(t.rgb), t.a) * i.col; }
    if (kind < 2.5) {
        float4 t = t0.Sample(s0, uv);
        float behind = t0.Sample(s0, uv - float2(.04, 0)).a;
        return float4(lerp(shown(a.rgb), t.rgb, t.a), saturate(max(uv.x >= .4 ? t.a : 1, behind)) * i.col.a);
    }
    if (kind < 3.5) {
        float3 t = t0.Sample(s0, uv).rgb;
        float empty = ceil(saturate(1 - full - uv.y));
        float inside = (1 - t.r) * t.b;
        float alpha = saturate(saturate(inside - empty) * a.a + t.r * b.a);
        return float4(shown(a.rgb * inside + b.rgb * t.r), alpha * i.col.a);
    }
    if (kind < 4.5) {
        float noise = 1 - t1.Sample(s1, uv - float2(time, 0)).r;
        float2 c = uv + noise * .1 - .5;
        float d = min(length(c), .7);
        float round = saturate(sqrt(max(.49 - d * d, 0)) / .7);
        round = round <= 0 ? 0 : pow(round * .7, 2);
        float2 q = float2(uv.y, 1 - uv.x), n = floor(frac(time) * float2(16, 4)), m = floor(frac(time * 1.5) * float2(12, 3));
        float flames = t0.Sample(s1, (q + n) * .25).a, smoke = t2.Sample(s1, (q + m) * float2(.25, 1. / 3)).a;
        float alpha = saturate((flames * .35 + round + smoke) * pow(t3.Sample(s0, uv).r, 1.5) * full);
        return float4(shown(a.rgb), alpha * i.col.a);
    }
    if (kind > 5.5) {
        float3 sum = 0;
        float all = 0;
        for (int y = -5; y <= 5; y++)
            for (int x = -5; x <= 5; x++) {
                float w = exp(-(x * x + y * y) / 12.5);
                sum += t1.SampleLevel(s0, saturate((i.pos.xy + float2(x, y) * full) / a.xy), 0).rgb * w;
                all += w;
            }
        return float4(sum / all, i.col.a);
    }
    float x = uv.x;
    return float4(i.col.rgb, saturate(1.5 * (x + x * x * x - x * x)) * i.col.a);
})";

    float curve(float v) { return v <= .0031308f ? v * 12.92f : 1.055f * std::pow(v, 1 / 2.4f) - .055f; }

    // Height of a line for each unit of the letters: the game sizes the letters, ImGui the line.
    float lineHeight(const std::vector<char>& font) {
        const auto at = [&](size_t p, int bytes) {
            unsigned v = 0;
            for (int k = 0; k < bytes; k++) v = v << 8 | (p + size_t(k) < font.size() ? static_cast<unsigned char>(font[p + size_t(k)]) : 0u);
            return v;
        };
        float unit = 0, up = 0, down = 0;
        for (unsigned k = 0; k < at(4, 2); k++) {
            const size_t entry = 12 + 16 * size_t(k), table = at(entry + 8, 4);
            if (at(entry, 4) == 0x68656164) unit = float(at(table + 18, 2));
            if (at(entry, 4) == 0x68686561) {
                up = float(short(at(table + 4, 2)));
                down = float(short(at(table + 6, 2)));
            }
        }
        if (unit <= 0 || up <= down) throw std::runtime_error("bad font");
        return (up - down) / unit;
    }
}

ImU32 HudColor::packed() const {
    const auto c = [](float v) { return int(std::clamp(v, 0.f, 1.f) * 255 + .5f); };
    return IM_COL32(c(curve(std::max(r, 0.f))), c(curve(std::max(g, 0.f))), c(curve(std::max(b, 0.f))), c(a));
}

std::shared_ptr<const HudPack> HudArt::read(ID3D11Device* d, const std::filesystem::path& file, std::string& error) {
    try {
        FileReader l;
        if (!readWhole(file, l.b)) throw std::runtime_error("no file");
        char mark[4];
        l.copy(mark, 4);
        if (std::memcmp(mark, kVersion, 4)) throw std::runtime_error("bad file");
        auto pack = std::make_shared<HudPack>();
        auto& images = pack->images;
        std::vector<std::string> names(l.count(24));
        std::vector<TextureCpu> ts(names.size());
        for (size_t i = 0; i < names.size(); i++) {
            names[i] = l.text();
            HudImage& g = images[names[i]];
            TextureCpu& t = ts[i];
            g.linear = l.one<int>() != 0;
            t.format = l.one<int>();
            t.srgb = 0;  // ImGui mixes the colors as they are shown
            t.w = l.one<int>();
            t.h = l.one<int>();
            if (t.w <= 0 || t.h <= 0 || t.w > 8192 || t.h > 8192) throw std::runtime_error("bad drawing");
            t.mips.resize(l.count(4));
            for (size_t k = 0; k < t.mips.size(); k++) {
                auto& m = t.mips[k];
                m.resize(l.count(1));
                l.copy(m.data(), m.size());
                const size_t w = size_t(std::max(1, t.w >> k)), h = size_t(std::max(1, t.h >> k));
                if (m.size() < (t.format == 61 ? w * h : t.format == 87 ? w * h * 4
                    : (w + 3) / 4 * ((h + 3) / 4) * (t.format == 1 || t.format == 4 ? 8 : 16)))
                    throw std::runtime_error("bad drawing");
            }
            if (t.mips.empty()) throw std::runtime_error("bad drawing");
            g.w = float(t.w);
            g.h = float(t.h);
        }
        const auto views = createTextures(d, ts);
        for (size_t i = 0; i < names.size(); i++) images[names[i]].view = views[i];
        const size_t faces = l.count(8);
        for (size_t i = 0; i < faces; i++) {
            const std::string name = l.text();
            std::vector<char> data(l.count(1));
            l.copy(data.data(), data.size());
            const size_t face = name == "Regular" ? Regular : name == "Medium" ? Medium : name == "Bold" ? Bold : name == "Light" ? Light
                : name == "Title" ? Title : kFaces;
            if (face == kFaces) continue;
            pack->heights[face] = lineHeight(data);
            pack->fonts[face] = std::move(data);
        }
        if (std::any_of(pack->fonts.begin(), pack->fonts.end(), [](const auto& f) { return f.empty(); })) throw std::runtime_error("missing font");

        pack->sounds = readEvents(l);
        if (pack->sounds.size() != kSounds) throw std::runtime_error("missing sound");

        P<ID3DBlob> code, why;
        if (FAILED(compileShader(kFx, std::strlen(kFx), "main", "ps_5_0", D3DCOMPILE_OPTIMIZATION_LEVEL3, &code, &why)))
            throw std::runtime_error(why ? static_cast<char*>(why->GetBufferPointer()) : "shader");
        const CD3D11_BUFFER_DESC size(sizeof(Material), D3D11_BIND_CONSTANT_BUFFER, D3D11_USAGE_DYNAMIC, D3D11_CPU_ACCESS_WRITE);
        CD3D11_SAMPLER_DESC repeat(D3D11_DEFAULT);
        repeat.AddressU = repeat.AddressV = D3D11_TEXTURE_ADDRESS_WRAP;
        CD3D11_BLEND_DESC adds(D3D11_DEFAULT);
        adds.RenderTarget[0].BlendEnable = true;
        adds.RenderTarget[0].SrcBlend = adds.RenderTarget[0].DestBlend = adds.RenderTarget[0].SrcBlendAlpha = adds.RenderTarget[0].DestBlendAlpha
            = D3D11_BLEND_ONE;
        if (FAILED(d->CreateBlendState(&adds, &pack->adds)) || FAILED(d->CreateBuffer(&size, nullptr, &pack->constants)) || FAILED(d->CreateSamplerState(&repeat, &pack->repeats))
            || FAILED(d->CreatePixelShader(code->GetBufferPointer(), code->GetBufferSize(), nullptr, &pack->shader)))
            throw std::runtime_error("graphics");
        return pack;
    } catch (const std::exception& e) {
        error = e.what();
        return nullptr;
    }
}

void HudArt::use(std::shared_ptr<const HudPack> pack) {
    pack_ = std::move(pack);
    heights_ = pack_->heights;
    sounds = pack_->sounds;
    loadFonts();
    fire_ = {find("fire_flames"), find("fire_noise"), find("fire_smoke"), find("fire_shape")};
}

void HudArt::loadFonts() {
    ImFontConfig own;
    own.FontDataOwnedByAtlas = false;  // the pack keeps it
    for (size_t k = 0; k < kFaces; k++) {
        const std::vector<char>& data = pack_->fonts[k];
        fonts_[k] = ImGui::GetIO().Fonts->AddFontFromMemoryTTF(const_cast<char*>(data.data()), int(data.size()), 32, &own);
        hud::mergeChinese(32, k == Medium || k == Bold || k == Title);
        if (k == Regular) hud::mergeSymbols(32);  // song names
    }
}

const HudImage* HudArt::find(const std::string& name) const {
    if (const auto i = own_.find(name); i != own_.end()) return &i->second;
    if (!pack_) return nullptr;
    const auto i = pack_->images.find(name);
    return i == pack_->images.end() ? nullptr : &i->second;
}

void HudArt::begin(ImVec2 screen) {
    scale_ = std::max(screen.y, 1.f) / 1080;
    width_ = screen.x / scale_;
}

void HudArt::copyScreen(ID3D11DeviceContext* x) const {
    P<ID3D11RenderTargetView> target;
    x->OMGetRenderTargets(1, &target, nullptr);
    if (!target) return;
    P<ID3D11Resource> from;
    P<ID3D11Texture2D> image;
    target->GetResource(&from);
    if (FAILED(from.As(&image))) return;
    D3D11_TEXTURE2D_DESC now, before{};
    image->GetDesc(&now);
    if (screen_) screen_->GetDesc(&before);
    if (now.Width != before.Width || now.Height != before.Height) {
        P<ID3D11Device> d;
        x->GetDevice(&d);
        now.BindFlags = D3D11_BIND_SHADER_RESOURCE;
        now.MiscFlags = 0;
        screenView_.Reset();
        if (FAILED(d->CreateTexture2D(&now, nullptr, screen_.ReleaseAndGetAddressOf()))
            || FAILED(d->CreateShaderResourceView(screen_.Get(), nullptr, &screenView_)))
            return;
    }
    x->CopyResource(screen_.Get(), image.Get());
}

// Called while ImGui draws: from here to the next reset, the pieces go through the shader above.
void HudArt::bind(const ImDrawList*, const ImDrawCmd* cmd) {
    const Call& call = *static_cast<const Call*>(cmd->UserCallbackData);
    const auto* state = static_cast<ImGui_ImplDX11_RenderState*>(ImGui::GetPlatformIO().Renderer_RenderState);
    if (!state) return;
    ID3D11DeviceContext* x = state->DeviceContext;
    D3D11_MAPPED_SUBRESOURCE m;
    if (FAILED(x->Map(call.art->pack_->constants.Get(), 0, D3D11_MAP_WRITE_DISCARD, 0, &m))) return;
    std::memcpy(m.pData, &call.m, sizeof call.m);
    x->Unmap(call.art->pack_->constants.Get(), 0);
    x->PSSetShader(call.art->pack_->shader.Get(), nullptr, 0);
    x->PSSetConstantBuffers(0, 1, call.art->pack_->constants.GetAddressOf());
    x->PSSetSamplers(1, 1, call.art->pack_->repeats.GetAddressOf());
    if (call.m.kind == 6) {
        call.art->copyScreen(x);
        x->PSSetShaderResources(1, 1, call.art->screenView_.GetAddressOf());
    }
    if (call.m.kind == 9) x->OMSetBlendState(call.art->pack_->adds.Get(), nullptr, 0xffffffff);
    if (call.m.kind == 4)
        for (UINT k = 1; k < 4; k++) x->PSSetShaderResources(k, 1, call.art->fire_[k]->view.GetAddressOf());
}

void HudArt::quad(const HudImage* g, const ImVec2 (&p)[4], ImVec2 a, ImVec2 b, ImU32 color, const Material* m) {
    if (!g || !g->view || !(color >> IM_COL32_A_SHIFT)) return;
    ImDrawList* l = list();
    const Material numbers{1};
    if (!m && g->linear) m = &numbers;
    if (m) {
        Call call{this, *m};
        l->AddCallback(bind, &call, sizeof call);
    }
    l->AddImageQuad(ImTextureID(reinterpret_cast<intptr_t>(g->view.Get())), p[0], p[1], p[2], p[3], a, {b.x, a.y}, b, {a.x, b.y}, color);
    if (m) l->AddCallback(ImGui::GetPlatformIO().DrawCallback_ResetRenderState, nullptr);
}

void HudArt::box(const HudImage* g, ImVec2 at, ImVec2 size, bool mirrored, bool flipped, ImU32 color, const Material* m) {
    const float x0 = at.x * scale_, y0 = at.y * scale_, x1 = (at.x + size.x) * scale_, y1 = (at.y + size.y) * scale_;
    quad(g, {{x0, y0}, {x1, y0}, {x1, y1}, {x0, y1}}, {mirrored ? 1.f : 0.f, flipped ? 1.f : 0.f},
        {mirrored ? 0.f : 1.f, flipped ? 0.f : 1.f}, color, m);
}

void HudArt::image(const HudImage* g, ImVec2 at, ImVec2 size, const HudColor& tint, bool mirrored, bool flipped) {
    box(g, at, size, mirrored, flipped, tint.packed(), nullptr);
}

void HudArt::image(const char* name, ImVec2 at, ImVec2 size, const HudColor& tint, bool mirrored) {
    image(find(name), at, size, tint, mirrored);
}

void HudArt::piece(const char* name, ImVec2 at, ImVec2 size, const HudColor& tint, bool mirrored) {
    const auto whole = [&](float v) { return std::round(v * scale_) / scale_; };
    const ImVec2 a{whole(at.x), whole(at.y)}, b{whole(at.x + size.x), whole(at.y + size.y)};
    image(name, a, {b.x - a.x, b.y - a.y}, tint, mirrored);
}

void HudArt::cover(const HudImage* g, ImVec2 at, ImVec2 size, const HudColor& tint, float zoom) {
    if (!g || g->h <= 0 || size.y <= 0) return;
    const float wide = size.x / size.y, own = g->w / g->h, u = std::min(wide / own, 1.f) / zoom / 2, v = std::min(own / wide, 1.f) / zoom / 2;
    const float x0 = at.x * scale_, y0 = at.y * scale_, x1 = (at.x + size.x) * scale_, y1 = (at.y + size.y) * scale_;
    quad(g, {{x0, y0}, {x1, y0}, {x1, y1}, {x0, y1}}, {.5f - u, .5f - v}, {.5f + u, .5f + v}, tint.packed(), nullptr);
}

void HudArt::tilted(const HudImage* g, ImVec2 middle, ImVec2 size, float angle, const HudColor& tint) {
    const float s = std::sin(angle), c = std::cos(angle);
    const auto turned = [&](float x, float y) {
        x *= size.x / 2, y *= size.y / 2;
        return ImVec2{(middle.x + x * c - y * s) * scale_, (middle.y + x * s + y * c) * scale_};
    };
    quad(g, {turned(-1, -1), turned(1, -1), turned(1, 1), turned(-1, 1)}, {0, 0}, {1, 1}, tint.packed(), nullptr);
}

void HudArt::part(const char* name, ImVec2 at, ImVec2 size, float full, const HudColor& tint) {
    full = std::clamp(full, 0.f, 1.f);
    const float x0 = at.x * scale_, y0 = at.y * scale_, x1 = (at.x + size.x * full) * scale_, y1 = (at.y + size.y) * scale_;
    quad(find(name), {{x0, y0}, {x1, y0}, {x1, y1}, {x0, y1}}, {0, 0}, {full, 1}, tint.packed(), nullptr);
}

void HudArt::around(const char* name, float up, ImVec2 size, float angle, const HudColor& tint) {
    const float s = std::sin(angle), c = std::cos(angle);
    const auto turned = [&](float x, float y) {
        return ImVec2{(width_ / 2 + x * c - y * s) * scale_, (540 + x * s + y * c) * scale_};
    };
    const float w = size.x / 2, h = size.y / 2;
    quad(find(name), {turned(-w, -up - h), turned(w, -up - h), turned(w, -up + h), turned(-w, -up + h)}, {0, 0}, {1, 1}, tint.packed(), nullptr);
}

void HudArt::flipbook(const char* name, ImVec2 at, ImVec2 size, const HudColor& tint, int columns, int rows, float part) {
    if (part < 0 || part > 1) return;
    const int frame = int(std::min(part, .99f) * float(columns * rows));
    const float w = 1 / float(columns), h = 1 / float(rows), u = float(frame % columns) * w, v = float(frame / columns) * h;
    const float x0 = at.x * scale_, y0 = at.y * scale_, x1 = (at.x + size.x) * scale_, y1 = (at.y + size.y) * scale_;
    const Material m{9, 0, 0, 0, {tint.r, tint.g, tint.b, 1}};
    quad(find(name), {{x0, y0}, {x1, y0}, {x1, y1}, {x0, y1}}, {u, v}, {u + w, v + h}, IM_COL32_WHITE, &m);
}

int HudArt::drawn() const { return list()->VtxBuffer.Size; }

void HudArt::take(int since, const std::function<ImVec2(ImVec2)>& where) const {
    ImDrawList* l = list();
    for (int k = since; k < l->VtxBuffer.Size; k++) {
        ImVec2& p = l->VtxBuffer[k].pos;
        p = where({p.x / scale_, p.y / scale_});
    }
}

void HudArt::rect(ImVec2 at, ImVec2 size, const HudColor& tint) {
    // whole pixels, so that neighbors neither leave a seam nor add up, and lines never vanish
    const ImVec2 a{std::round(at.x * scale_), std::round(at.y * scale_)};
    const ImVec2 b{std::max(std::round((at.x + size.x) * scale_), a.x + 1), std::max(std::round((at.y + size.y) * scale_), a.y + 1)};
    list()->AddRectFilled(a, b, tint.packed());
}

void HudArt::smooth(ImVec2 at, ImVec2 size, const HudColor& tint) {
    const float l = at.x * scale_, t = at.y * scale_, r = (at.x + size.x) * scale_, b = (at.y + size.y) * scale_;
    const ImVec2 corners[4]{{l, t}, {r, t}, {r, b}, {l, b}};
    list()->AddConvexPolyFilled(corners, 4, tint.packed());
}

void HudArt::diamond(ImVec2 c, float r, const HudColor& tint, bool filled) {
    const ImVec2 p[4]{{c.x * scale_, (c.y - r) * scale_}, {(c.x + r) * scale_, c.y * scale_}, {c.x * scale_, (c.y + r) * scale_},
        {(c.x - r) * scale_, c.y * scale_}};
    ImDrawList* l = list();
    if (filled) l->AddQuadFilled(p[0], p[1], p[2], p[3], tint.packed());
    else l->AddQuad(p[0], p[1], p[2], p[3], tint.packed(), scale_);
}

// The sizes of the game are in points, of which there are 72 for every 96 units.
ImVec2 HudArt::measure(Face face, float points, const std::string& text, float spacing) const {
    const float size = points * 96 / 72 * heights_[face];
    const int gaps = spacing == 0 || text.empty() ? 0 : ImTextCountCharsFromUtf8(text.c_str(), nullptr) - 1;
    return {font(face)->CalcTextSizeA(size * scale_, 1e5f, 0, text.c_str()).x / scale_ + spacing * float(gaps), size};
}

void HudArt::letters(Face face, float size, ImVec2 at, ImU32 color, const std::string& text, float spacing) const {
    ImDrawList* l = list();
    // to the nearest pixel, which ImGui would cut to the previous one
    const auto write = [&](const char* from, const char* to) {
        l->AddText(font(face), size, {std::round(at.x), std::round(at.y)}, color, from, to);
    };
    if (spacing == 0) return write(text.c_str(), text.c_str() + text.size());
    for (const char *c = text.c_str(), *end = c + text.size(); c < end;) {
        const char* next = c + 1;
        while (next < end && (*next & 0xC0) == 0x80) next++;  // the other bytes of the same letter
        write(c, next);
        at.x += font(face)->CalcTextSizeA(size, 1e5f, 0, c, next).x + spacing * scale_;
        c = next;
    }
}

void HudArt::centered(Face face, float points, ImVec2 at, const std::string& text, const HudColor& color, const HudColor& outline, float spacing) {
    if (text.empty()) return;
    const ImVec2 middle = middleOf(face, points, text, spacing);
    this->text(face, points, {at.x - middle.x, at.y - middle.y}, text, color, outline, 1, spacing);
}

ImVec2 HudArt::middleOf(Face face, float points, const std::string& text, float spacing) const {
    const ImVec2 size = measure(face, points, text, spacing);
    ImFontBaked* baked = font(face)->GetFontBaked(size.y * scale_);
    const float unit = size.y / baked->Size;
    const char* start = text.c_str();
    const char* end = start + text.size();
    unsigned first, last;
    ImTextCharFromUtf8(&first, start, end);
    ImTextCharFromUtf8(&last, ImTextFindPreviousUtf8Codepoint(start, end), end);
    // Copy metrics before the next glyph lookup can grow the atlas.
    const float left = baked->FindGlyph(ImWchar(first))->X0 * unit;
    const ImFontGlyph tail = *baked->FindGlyph(ImWchar(last));
    const float right = size.x - (tail.AdvanceX - tail.X1) * unit;
    const ImFontGlyph* reference = baked->FindGlyph(first >= 0x4e00 && first <= 0x9fff ? ImWchar(first) : ImWchar('0'));
    return {(left + right) / 2, (reference->Y0 + reference->Y1) / 2 * unit};
}

// One pattern covers the whole word, from the start of the first letter to the end of the last, as tall as the line and a bit higher.
void HudArt::cutLetters(Face face, float points, float grown, ImVec2 at, const std::string& text, const HudColor& color, float time) {
    if (text.empty()) return;
    ImDrawList* l = list();
    const float tall = points * grown * 96 / 72 * heights_[face] * scale_;
    ImFontBaked* baked = font(face)->GetFontBaked(tall);
    const ImVec2 middle = middleOf(face, points * grown, text, 0);
    const float left = (at.x - middle.x) * scale_, y = (at.y - middle.y) * scale_, wide = measure(face, points * grown, text).x * scale_;
    float x = left;
    for (const char *p = text.c_str(), *end = p + text.size(); p < end;) {
        unsigned code;
        p += ImTextCharFromUtf8(&code, p, end);
        const ImFontGlyph g = *baked->FindGlyph(ImWchar(code));
        if (g.Visible) {
            const ImVec2 k{(g.X1 - g.X0) / (g.U1 - g.U0) / wide, (g.Y1 - g.Y0) / (g.V1 - g.V0) / tall};  // from the picture of the letters to the word
            Call call{this, {7, 0, time, 0, {k.x, k.y, (x + g.X0 - left) / wide - g.U0 * k.x, g.Y0 / tall - g.V0 * k.y + .04f}}};
            l->AddCallback(bind, &call, sizeof call);
            l->AddImage(ImGui::GetIO().Fonts->TexRef, {x + g.X0, y + g.Y0}, {x + g.X1, y + g.Y1}, {g.U0, g.V0}, {g.U1, g.V1}, color.packed());
            l->AddCallback(ImGui::GetPlatformIO().DrawCallback_ResetRenderState, nullptr);
        }
        x += g.AdvanceX;
    }
}

void HudArt::text(Face face, float points, ImVec2 at, const std::string& text, const HudColor& color, const HudColor& outline, float spread,
    float spacing) {
    if (text.empty()) return;
    const float size = points * 96 / 72 * heights_[face] * scale_;
    if (outline.a > 0)
        for (int k = 0; k < 8; k++) {
            const float a = float(k) * .7853982f, d = spread * scale_;
            letters(face, size, {at.x * scale_ + std::cos(a) * d, at.y * scale_ + std::sin(a) * d}, outline.faded(.3f).packed(), text, spacing);
        }
    letters(face, size, {at.x * scale_, at.y * scale_}, color.packed(), text, spacing);
}

void HudArt::portrait(const HudImage* face, ImVec2 at, ImVec2 size, const HudColor& back, float alpha, bool mirrored) {
    const Material m{2, 0, 0, 0, {back.r, back.g, back.b, back.a}};
    box(face, at, size, mirrored, false, HudColor{1, 1, 1, alpha}.packed(), &m);
}

void HudArt::shield(ImVec2 at, ImVec2 size, float full, const HudColor& fill, const HudColor& stroke, float alpha) {
    const Material m{3, full, 0, 0, {fill.r, fill.g, fill.b, fill.a}, {stroke.r, stroke.g, stroke.b, stroke.a}};
    box(find("shield"), at, size, false, false, HudColor{1, 1, 1, alpha}.packed(), &m);
}

void HudArt::flames(ImVec2 at, ImVec2 size, const HudColor& team, float time, float strength, float alpha, bool mirrored) {
    if (std::find(fire_.begin(), fire_.end(), nullptr) != fire_.end()) return;
    const Material m{4, strength, time, 0, {team.r, team.g, team.b, team.a}};
    box(fire_[0], at, size, mirrored, false, HudColor{1, 1, 1, alpha}.packed(), &m);
}

void HudArt::gradient(ImVec2 at, ImVec2 size, const HudColor& tint, bool mirrored) {
    const Material m{5};
    box(find("feed_line"), at, size, mirrored, false, tint.packed(), &m);
}

void HudArt::sparks(ImVec2 at, ImVec2 size, const HudColor& tint, float time) {
    const Material m{8, 1.131137f, time};
    box(find("key"), at, size, false, true, tint.packed(), &m);
}

void HudArt::blur(ImVec2 at, ImVec2 size, float strength, float alpha) {
    const ImVec2 screen = ImGui::GetIO().DisplaySize;
    const Material m{6, strength * scale_ * .4f, 0, 0, {screen.x, screen.y}};
    box(find("key"), at, size, false, false, HudColor{1, 1, 1, alpha}.packed(), &m);
}

void HudArt::stretched(const char* name, ImVec2 at, ImVec2 size, const HudColor& tint) {
    const float end = std::min(size.x, size.y) / 2, x[4]{at.x, at.x + end, at.x + size.x - end, at.x + size.x}, u[4]{0, .5f, .5f, 1};
    const float y0 = at.y * scale_, y1 = (at.y + size.y) * scale_;
    for (int k = 0; k < 3; k++) {
        const float x0 = std::round(x[k] * scale_), x1 = std::round(x[k + 1] * scale_);
        if (x1 > x0) quad(find(name), {{x0, y0}, {x1, y0}, {x1, y1}, {x0, y1}}, {u[k], 0}, {u[k + 1], 1}, tint.packed(), nullptr);
    }
}
