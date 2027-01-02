#pragma once
#include "engine/physics/collision.h"
#include <algorithm>
#include <d3d11.h>
#include <dxgi1_5.h>
#include <string>
#include <vector>
#include <wrl/client.h>

// line: how much the grid lightens (or darkens) the color; kGlows: no grid, the block shines with its color
inline constexpr float kGlows = -2;
struct Block {
    Box box;
    Vec3 color;
    float line = -.35f;
    int surface = 1;  // what it is made of (EAresSurfaceType); 1: concrete
};

struct Camera {
    Vec3 eye;
    float yaw = 0, tilt = 0, fovH = 103;
};

// The numbers that repeat the light of the game. Nobody changes them: they are not in the settings.
// open: 1 is a map as it was baked; above it, more light from the sky, and what was baked black is lit too
struct Light { float sun = 1, ambient = 1, exposure = 1, bloom = 1, open = 1; };

// View and projection matrix with reversed depth (1 near, 0 far).
void cameraMatrix(const Camera& cam, float aspect, float m[16]);

class Renderer {
public:
    float sky[4] = {.45f, .6f, .78f, 1};  // background color, in linear light
    bool init(HWND window);
    void resize(UINT w, UINT h);  // of the window
    // The image has three sizes. The interface is drawn on the screen, which is what the person chose, and then stretched to the window;
    // the world has as many pixels as the screen times scale. stretchesWorld: the world is stretched with the interface; without it, only
    // the interface is, and the world keeps its shape and all that is seen of it. 0 x 0: the size of the window.
    void show(UINT w, UINT h, float scale, bool stretchesWorld);
    float screenWidth() const { return float(screenW_); }
    float screenHeight() const { return float(screenH_); }
    float windowWidth() const { return float(windowW_); }
    float windowHeight() const { return float(windowH_); }
    bool isStretched() const { return screenW_ != windowW_ || screenH_ != windowH_; }
    void draw(const std::vector<Block>& blocks, const Camera& cam, const Light& light);
    bool targets();  // clears and binds the work image, in linear light
    enum class Finish { Game, Raw, Soft };  // tone curve: of the game, none (studies) or the long one of the rhythm mode
    // the tone curve and copy to the window; after this, only the interface
    void close(float exposure, Finish finish = Finish::Game, float glow = 0);
    // Between these two, what is drawn shows its own color on the screen, cut at white: the tone curve does not touch it and it
    // has no halo. Whatever comes later still goes over it.
    void beginScreenColors(float exposure);
    void endScreenColors(float exposure);
    // The room of the Collection, over everything that was drawn; what comes later is in it.
    struct Room {
        ID3D11ShaderResourceView* picture = nullptr;  // behind the skin
        float seen = 1;                    // how much of the picture, from 0 to 1
        float aside = 0;                   // how far to the right of the middle, in units of a screen of 1080 lines
        float panels = 0, platform = 0;    // the dark sides and the lines on the floor, from 0 to 1
        float cover = 1;                   // 1: the world is not seen behind it
        float time = 0;
    };
    void room(const Room& r, float exposure);
    float width() const { return float(w_); }  // of the image of the world, in pixels
    float height() const { return float(h_); }
    void clearDepth() { ctx_->ClearDepthStencilView(dsv_.Get(), D3D11_CLEAR_DEPTH | D3D11_CLEAR_STENCIL, 0, 0); }
    ID3D11ShaderResourceView* copyScene();  // copy of what was already drawn this frame, for the materials that distort the background
    // the depth and the mask (weapon or hands) of what was already drawn, for the effects
    void copyDepth(ID3D11ShaderResourceView*& z, ID3D11ShaderResourceView*& mark);
    ID3D11ShaderResourceView* readDepth(bool read);  // on: the depth becomes read-only and can be queried in the shader
    // The shape of what is seen of the world, which is not always the one of its pixels.
    float aspect() const { return stretchesWorld_ ? screenWidth() / std::max(screenHeight(), 1.f) : windowWidth() / std::max(windowHeight(), 1.f); }
    bool present(bool vsync = false);
    bool saveBmp(const std::wstring& file);
    ID3D11Device* dev() const { return dev_.Get(); }
    ID3D11DeviceContext* ctx() const { return ctx_.Get(); }
    const std::string& error() const { return error_; }
private:
    template <class T> using P = Microsoft::WRL::ComPtr<T>;
    bool createTargets();
    void renew(bool isNewWindow);  // the images, after a size changed
    void toWindow();
    void flash(float exposure);
    void wholeScreen(ID3D11PixelShader* ps, ID3D11RenderTargetView* target, ID3D11ShaderResourceView* a,
        ID3D11ShaderResourceView* b, float exposure, const float* color = nullptr, float time = 0, float cover = 1);
    static constexpr int kFlashes = 6;

    struct TargetC {
        P<ID3D11RenderTargetView> target;
        P<ID3D11ShaderResourceView> reads;
    } flash_[kFlashes][3];

    P<ID3D11PixelShader> psDownscale_, psBlur_;
    P<ID3D11SamplerState> saC_;
    bool failed(HRESULT hr, const char* stage);
    P<ID3D11Device> dev_;
    P<ID3D11DeviceContext> ctx_;
    P<IDXGISwapChain1> sc_;
    P<ID3D11RenderTargetView> rtv_, rtvJ_, rtvScreen_, rtvNoHalo_;
    P<ID3D11ShaderResourceView> srvI_, srvScreen_, srvNoHalo_, srvCopy_, srvCopyZ_, srvMark_;
    P<ID3D11Texture2D> image_, copy_, copyZ_;
    P<ID3D11VertexShader> vsF_;
    P<ID3D11PixelShader> psF_, psToScreen_, psFromScreen_, psRoom_;
    P<ID3D11DepthStencilState> dsF_;
    P<ID3D11DepthStencilView> dsv_, dsvReads_;
    P<ID3D11ShaderResourceView> srvZ_;
    P<ID3D11VertexShader> vs_;
    P<ID3D11PixelShader> ps_;
    P<ID3D11Buffer> cb_;
    P<ID3D11RasterizerState> rs_;
    P<ID3D11DepthStencilState> ds_;
    P<ID3D11RenderTargetView> rtvWindow_;
    P<ID3D11ShaderResourceView> srvShown_;  // the screen, to be stretched; null when it has the size of the window
    P<ID3D11PixelShader> psStretch_;
    UINT w_ = 0, h_ = 0, screenW_ = 0, screenH_ = 0, windowW_ = 0, windowH_ = 0, askedW_ = 0, askedH_ = 0;
    float scale_ = 1;
    bool stretchesWorld_ = false;
    bool tearing_ = false, noHalo_ = false;  // noHalo_: this frame has something without halo
    std::string error_;
};
