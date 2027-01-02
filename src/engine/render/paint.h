// Original paints: the material programs that are in the installed game, read into this PC's data folder, and the data they
// expect from the engine.
#pragma once
#include "engine/render/air_light.h"
#include "engine/render/skeleton.h"
#include "engine/core/file_reader.h"
#include "engine/render/renderer.h"
#include <algorithm>
#include <map>

enum PaintBlock {
    kLoose, kCamera, kPiece, kSun, kIndirectLight, kMaterial, kVertices, kOther, kSheet, kMesh, kGlobal, kBlocks = kGlobal + 4,
        kRibbon = 20
};

struct ProgramCpu {
    std::vector<char> code;
    std::vector<std::pair<int, int>> blocks;
    struct Resource { int sample, pos, block, index; };
    std::vector<Resource> resources;
};

struct PaintCpu {
    bool exists = false;
    int blend = 0, twoSided = 0, priority = 0;
    bool object = false;
    ProgramCpu vs, ps;
    std::vector<float> stats;
    std::vector<std::vector<float>> globals;
    struct Texture { int id, type, attaches; };  // attaches: 1 and 2 clamp in x and y, 4 no blending, 8 and 16 mirror
    std::vector<Texture> textures;
};

void readPaints(FileReader& l, std::vector<PaintCpu>& ps, size_t materials, size_t textures);
// Gradients of a few points, stretched by the materials over a whole effect: the video card blends neighboring points in few
// steps, and the effect came out in bands. Redraws them bigger, already blended.
void smoothGradients(std::vector<TextureCpu>& ts, const std::vector<PaintCpu>& ps);

struct Paint {
    template <class T> using P = Microsoft::WRL::ComPtr<T>;
    bool exists = false;
    int blend = 0;
    int priority = 0;  // the transparent materials with the lowest number are drawn first, model and effects together
    // glass that, once drawn, hides what is drawn later behind it (the glow inside the barrel of the Popmonz Sheriff)
    bool object = false;
    bool twoSided = false, rigid = false;  // rigid: boneless mesh program, which fetches uv, tangents and color from buffers
    P<ID3D11VertexShader> vs;
    P<ID3D11PixelShader> ps;
    P<ID3D11InputLayout> il;
    P<ID3D11Buffer> stats, living, globals[4], livingG[4];
    bool alive = false, aliveG[4]{};
    std::vector<float> normalG[4];
    UINT tam = 0;
    // bends what is behind it: it has to come after everything it can bend, with a copy of the screen that already has it
    bool bends() const { return side[1].scene >= 0; }
    // living: numbers of the material while an action changes them; keeps: those an action left (color rolled on inspection)
    std::vector<float> normal, keeps;

    // vertex, pixel. sample: 0 to 3 = clamped edges
    struct Side {
        std::array<signed char, 14> block;
        ID3D11ShaderResourceView* tex[32]{};
        int search[3] = {-1, -1, -1};
        int sample[16]{}, nTex = 0, nSample = 0, bones = -1, cube = -1, scene = -1, prof = -1, mark = -1;
    } side[2];
};

// What changes per frame: camera, local light and reflection.
struct PaintFrame {
    Camera cam;
    float aspect = 1, fov = 0, width = 1920, height = 1080, brightness = 1;
    Vec3 sun{0, 0, 1}, sunColor{1, 1, 1}, lightColor{1, 1, 1};
    ID3D11ShaderResourceView* reflection = nullptr;

    // How much Ascent multiplies the light it stored. The programs do it by themselves, on the brightness and on the color.
    static constexpr Vec3 kMapScale{1.5f, 1.434f, 1.32f};
    // light: the light in the air there. The game's programs want the brightness and the color apart
    void air(const Vec3& light) {
        const Vec3 stored{light.x / kMapScale.x, light.y / kMapScale.y, light.z / kMapScale.z};
        const float average = std::max(::brightness(stored), .001f);
        lightColor = stored * (1 / average);
        // They take what reaches a surface, pi times the average of all sides. Checked against a picture of the game on Low, taken
        // at a known place of Ascent: color and reflection of the weapon come out within 10%.
        brightness = average * 3.14159265f;
    }
};

// The block of the camera that the programs of the game read.
void paintCamera(const PaintFrame& q, float v[256][4]);
float paintTime();  // the seconds they see in it

class Paints {
public:
    void init(ID3D11Device* d);
    static std::vector<Paint> create(ID3D11Device* d, const std::vector<PaintCpu>& ps,
        const std::vector<Microsoft::WRL::ComPtr<ID3D11ShaderResourceView>>& tex);
    void frame(ID3D11DeviceContext* x, const PaintFrame& q);
    void piece(ID3D11DeviceContext* x, const BoneMatrices& bones, size_t n, const Matrix& root, const Vec3& smallest,
        const Vec3& largest);
    void bind(ID3D11DeviceContext* x, const Paint& p, bool twoSided = false) const;  // after this, DrawIndexed
    // after bind: where the boneless mesh takes uv, tangents and color from
    void rigid(ID3D11DeviceContext* x, const Paint& p, ID3D11ShaderResourceView* const* search) const;
    // Mask recorded along with the depth. The game's fake light and pulse materials only paint where the number (shifted one bit)
    // has the 4 and is not 5 or 6. Assumption: 4 is the weapon and 5 the hands, because the meaning is in the game's code.
    static constexpr UINT kWeapon = 4 << 1, kHands = 5 << 1;
    UINT mark = 0;
    bool mirrored = false;  // what comes next shows the other side of its triangles; piece() finds it out by itself

    // without them, these layers were invisible (the pulse of the Kuronami reload)
    void depth(ID3D11ShaderResourceView* z, ID3D11ShaderResourceView* m) {
        z_ = z;
        mask_ = m;
    }

    static void addMark(D3D11_DEPTH_STENCIL_DESC& d) {
        d.StencilEnable = TRUE;
        d.FrontFace.StencilPassOp = d.BackFace.StencilPassOp = D3D11_STENCIL_OP_REPLACE;
    }

    // image already drawn behind the transparencies; null outside first person
    void scene(ID3D11ShaderResourceView* c) { background_ = c; }

    // particles: the piece stays at the world origin; place: where the effect is, for the materials that ask
    void released(ID3D11DeviceContext* x, const Matrix* owner = nullptr, const Vec3& place = {});
    void mesh(ID3D11DeviceContext* x, int columns, int lines);  // how the image of a particle with model is split
    void sheet(ID3D11DeviceContext* x, const void* c, size_t n);  // where the flat particles face and how the image is split
private:
    template <class T> using P = Microsoft::WRL::ComPtr<T>;
    P<ID3D11Buffer> cb_[kBlocks], openSun_, bones_, zero_, blank_, search_;
    P<ID3D11ShaderResourceView> srvBones_;
    ID3D11ShaderResourceView *reflection_ = nullptr, *background_ = nullptr, *z_ = nullptr, *mask_ = nullptr;
    P<ID3D11SamplerState> sa_[32];
    P<ID3D11BlendState> bl_[6];
    P<ID3D11DepthStencilState> writes_, reads_, object_;
    P<ID3D11RasterizerState> rs_[3];
};
