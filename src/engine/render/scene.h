// Draws a loaded map: grouped instances, only what the camera can see, and sun shadow.
#pragma once
#include "engine/assets/map_file.h"
#include "engine/render/air_light.h"
#include "engine/render/occlusion.h"
#include "engine/render/renderer.h"
#include "engine/render/skin_points.h"
#include <map>

class Scene {
public:
    bool init(Renderer& v, const MapCpu& m, std::string& error, const AirLight* air = nullptr);  // air: lights the pieces without light of their own
    void draw(Renderer& v, const Camera& cam, const Light& light);
    ID3D11ShaderResourceView* reflection() const { return srvR_.Get(); }
    static float study();  // VAL_VIEW; 1 to 9 show raw data, without the tone curve
    int visiblePieces = 0, calls = 0;
    // How a piece of the parts of the map that move or break is now, from where it was loaded: higher, turned around a line, gone, or
    // glowing with another color.
    struct Change {
        float up = 0, turn = 0;  // turn: radians around the axis that goes through the pivot
        Vec3 pivot, axis, by;  // by: how far it is from its place
        bool gone = false, glows = false;
        Vec3 glow;
    };
    void changePiece(Renderer& v, int piece, const Change& now);
    void paintLife(Renderer& v, int piece, float life);  // from 0 to 1, of the part it belongs to
    // Of this piece, what is near the camera moves away from it, as the rope one holds does (Mat_BendingRope). up: the way it goes.
    struct Bend {
        int piece = -1;
        Vec3 by, up;
    };
    Bend bend;
    // One more of a piece, that far from it, with the light the piece has where it is.
    struct Copy {
        int piece = -1;
        Vec3 by;
    };
    Copy copy;
    std::vector<SkinPoint> corners(ID3D11DeviceContext* x, int piece) const;  // three for each triangle, in the place of its model
    const std::vector<Microsoft::WRL::ComPtr<ID3D11ShaderResourceView>>& textures() const { return tex_; }
private:
    template <class T> using P = Microsoft::WRL::ComPtr<T>;

    struct Mesh {
        P<ID3D11Buffer> v, i;
        Vec3 center, half;
        float radius = 0;
        std::vector<SectionCpu> s;
    };

    struct Group {
        int mesh, section, material, light, shadow;
        bool mirrored;
        std::vector<uint32_t> pieces;
    };

    struct PieceGpu {
        float m[12], light[20];
        int colors, texture, x, glow;  // glow: of the piece instead of its materials, 0 to 10 in 10 bits each; 0: none
        int layers, mirrored, none[2];
        float lo[4], hi[4];  // of its model
    };

    struct Piece {
        Vec3 center;
        float radius;
        bool gone = false;
    };

    struct Moving {
        PieceGpu loaded;
        Vec3 center;
        TurnedBox box;
        Change now;
    };

    // Depth: only the solid part of the scene, so that what ends up covered costs no light
    enum class Pass { Shadow, Depth, Color };
    void findVisible(const float vp[16], const Camera& cam, float width);
    void drawGroups(Renderer& v, const std::vector<Group>& gs, Pass pass);
    void makeShadow(Renderer& v);
    bool makePrograms(ID3D11Device* d, const MapCpu& m, std::string& error);
    std::vector<Mesh> meshes_;
    std::vector<Piece> pieces_;
    std::map<int, Moving> moving_;  // of the parts of the map
    std::vector<TurnedBox> boxes_;  // of each piece
    Occlusion occlusion_;
    float seenFrom_[16]{};  // the camera of visible_
    std::vector<Group> opaque_, transp_, sky_, effects_;
    std::vector<P<ID3D11ShaderResourceView>> tex_;
    std::vector<MaterialCpu> mat_;
    P<ID3D11VertexShader> vs_, vsS_, vsC_, vsE_;
    P<ID3D11PixelShader> ps_, psS_, psC_, psE_;
    P<ID3D11InputLayout> il_;
    P<ID3D11Buffer> cb_, inst_, place_;
    std::vector<P<ID3D11Buffer>> matCb_;
    // the programs of the game, and what each material gives to its own
    std::vector<P<ID3D11PixelShader>> programs_;
    struct Painted {
        int program = -1;
        P<ID3D11Buffer> numbers;
        std::vector<ID3D11ShaderResourceView*> textures;
        std::vector<ID3D11SamplerState*> samplers;
        std::vector<std::vector<float>> lives;  // as in PaintedCpu
        int since = -1, step = -1;
    };
    std::vector<Painted> painted_;
    std::map<int, std::vector<int>> living_;  // the materials of each piece that shows a life
    P<ID3D11Buffer> view_;
    P<ID3D11SamplerState> repeats_[32];  // as PaintCpu says
    std::vector<char> visible_;
    std::vector<PieceGpu> loaded_;  // and one more place after them, of the copy
    std::vector<int> meshOf_;
    static constexpr size_t kCopies = 64;  // the sections of a copy
    P<ID3D11SamplerState> sa_, sc_, sl_;
    P<ID3D11BlendState> blend_, added_;
    P<ID3D11DepthStencilState> writes_, reads_, shadowDs_;
    P<ID3D11RasterizerState> rs_, rsS_, front_, mirrored_;
    P<ID3D11DepthStencilView> dsS_;
    P<ID3D11ShaderResourceView> srvS_, srvP_, srvC_, srvR_, srvL_;
    float vpS_[16]{};
    Vec3 sun_, sunColor_, indirect_, mn_, mx_;
    float fog_[12]{};
    bool shadowReady_ = false;
};
