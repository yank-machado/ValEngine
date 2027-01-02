// Draws thousands of little blocks at once, each with the color its model has in that place, or as glass.
// By matheuscamargo44, first made for the mod of the cubes.
#pragma once
#include "engine/render/model.h"
#include "game/mods/mod_script.h"

class PieceView {
public:
    struct Frame {
        Camera cam;
        Light light;
        Vec3 air, sun;
        float sunSeen = 1, time = 0;
    };
    bool init(ID3D11Device* dev, std::string& error);
    bool isReady() const { return ok_; }
    void draw(Renderer& v, const Frame& f, const ModHost::Pieces& p, const std::vector<MaterialCpu>& mat, const std::vector<P<ID3D11ShaderResourceView>>& tex);
private:
    bool begin(Renderer& v, const Frame& f, const ModHost::Pieces& p);
    void look(ID3D11DeviceContext* x, const float (&values)[12]);
    P<ID3D11VertexShader> vs_;
    P<ID3D11PixelShader> ps_, psGlass_;
    P<ID3D11InputLayout> il_;
    P<ID3D11Buffer> list_, cb_, cm_;
    P<ID3D11RasterizerState> rs_;
    P<ID3D11DepthStencilState> ds_, dsGlass_;
    P<ID3D11BlendState> bl_;
    P<ID3D11SamplerState> sa_;
    bool ok_ = false;
};
