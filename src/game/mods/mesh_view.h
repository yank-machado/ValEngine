// Draws the 3D models of the mods, with a shader of its own and the light of the map.
#pragma once
#include "engine/render/renderer.h"
#include "engine/render/skeleton.h"
#include "game/mods/mod_mesh.h"
#include "game/mods/mod_script.h"
#include <array>
#include <memory>

class MeshView {
    template <class T> using P = Microsoft::WRL::ComPtr<T>;
public:
    // One of them in the video card.
    struct Loaded {
        ModMesh mesh;  // without its points
        P<ID3D11Buffer> vertices, indices;
    };
    struct Item {
        std::shared_ptr<const Loaded> what;  // null: only a shadow on the ground, of 2 by 2 in its place
        int part = -1;  // -1: all of them
        Matrix place{};
        Vec3 tint{1, 1, 1};
        std::array<float, ModMesh::kGlows> glow{};
        float shadow = 0;
        ModLook::On on = ModLook::Map;
    };
    struct Frame {
        Camera cam;
        Light light;
        Vec3 air, sun;  // the light in the air there, and where the sun is
        float sunSeen = 1;
    };
    std::shared_ptr<const Loaded> load(ID3D11Device* dev, ModMesh mesh);  // null: Direct3D refused it
    void draw(Renderer& v, const Frame& f, const std::vector<Item>& items);
private:
    bool init(ID3D11Device* dev);
    P<ID3D11VertexShader> vs_, vsShadow_;
    P<ID3D11PixelShader> ps_, psShadow_;
    P<ID3D11InputLayout> il_;
    P<ID3D11Buffer> cb_;
    P<ID3D11RasterizerState> rs_;
    P<ID3D11DepthStencilState> ds_, dsShadow_;
    P<ID3D11BlendState> bl_;
    bool asked_ = false, ok_ = false;
};
