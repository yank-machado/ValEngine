// Reads the bot file and draws the bots on the map.
#pragma once
#include "engine/render/skin_points.h"
#include "game/bots/agent_pool.h"
#include "game/bots/bots.h"
#include "engine/render/model.h"

// Outline of every enemy; the menu turns it off and chooses the color: red, purple, yellow
struct BotHighlight {
    bool on = true;
    int color = 0;
    float width = .75f, strength = 1;
    bool distant = true;
};

BotClip readClip(FileReader& l, size_t bones, int bodies);  // of a file of the extractor

class BotRenderer {
public:
    static constexpr const char* kVersion = "TRB8";
    // The device that defuses the spike, which comes from its own file; without it they keep the weapon in their hands.
    struct Held {
        const Model* model = nullptr;
        const std::vector<MaterialCpu>* mat = nullptr;
        const std::vector<P<ID3D11ShaderResourceView>>* tex = nullptr;
        const std::vector<Paint>* pin = nullptr;
    } defuser;
    bool init(Renderer& v, const std::wstring& file, BotSkeleton& skeleton, std::string& error);
    // Between the eyes of the body of the player, looking ahead; none: it is not there, or has no eyes.
    std::optional<Matrix> playerEyes(const Bots& bots, float k) const;
    void draw(Renderer& v, const Bots& bots, float k, const Camera& cam, const Light& light, const World& world, const Vec3& sun,
        bool hasSun, const AirLight& air, ID3D11ShaderResourceView* reflection, float dt, bool others = true);  // others: and not only the body of the player
    BoneMatrices skin(const AgentBody& a, const std::vector<Matrix>& bones) const { return copyPose(a.model, a.from, bones); }
    // A weapon by itself. Lying: on its side, on the origin, pointing to +X.
    static constexpr float kGunCell = 1.1f;
    Matrix lying(ID3D11DeviceContext* x, BotGun g) const;
    std::vector<SkinPoint> gunPoints(ID3D11DeviceContext* x, BotGun g, const Matrix& at) const;
    void drawLoose(Renderer& v, BotGun g, const Matrix& at, const Camera& cam, const Light& light, const Vec3& sun, float sunSeen, const AirLight& air,
        ID3D11ShaderResourceView* reflection);
    const std::vector<MaterialCpu>& materials() const { return mat_; }
    const std::vector<P<ID3D11ShaderResourceView>>& textures() const { return tex_; }
    BotHighlight highlight;
    AgentPool agents;
    std::vector<SoundEvent> sounds;  // body hit, head hit, kill
    std::vector<SoundEvent> shot;  // of an enemy, in the order of BotGun
    std::vector<std::vector<float>> curves[kBotGuns];  // the volume of each layer of the shot by distance
    bool isReady() const { return ok_; }
    bool isSilenced(BotGun g) const { return guns_[size_t(g)].silenced; }
private:
    Painter pi_;
    Model body_;  // while no agent is ready
    struct Gun {
        Model model;
        int root = -1;
        Vec3 barrel;
        // magazine, sight and silencer: on a bone of the model
        struct Piece {
            Model model;
            int bone = 0;
            float scale = 1;
        };
        std::vector<Piece> pieces;
        BotClip reload, shot;  // its own movements; without frames, none
        bool silenced = false;
    };
    std::array<Gun, kBotGuns> guns_;
    void prepare(Renderer& v, const Vec3& feet, const Camera& cam, const Light& light, const Vec3& sun, float sunSeen, const AirLight& air, ID3D11ShaderResourceView* reflection);
    void drawGun(ID3D11DeviceContext* x, const Gun& gun, const Bot& b, const Matrix& hand, const std::vector<Paint>& pin);
    std::vector<int> from_;  // same as AgentBody::from
    std::vector<std::string> bones_;  // of the shared body
    BoneMatrices copyPose(const Model& m, std::vector<int>& from, const std::vector<Matrix>& core) const;
    std::vector<MaterialCpu> mat_;
    std::vector<P<ID3D11ShaderResourceView>> tex_;
    std::vector<Paint> pin_;
    struct SunSeen {
        Vec3 from;
        float sun = 1;
        bool known = false;
    };
    std::vector<SunSeen> sun_;  // of each bot: whether the sun reaches it
    // What each bot has on, by its place in the list
    struct Worn {
        std::shared_ptr<const AgentBody> agent;
        Particles fx;
    };
    std::vector<std::unique_ptr<Worn>> worn_;
    int hand_ = -1;
    bool ok_ = false;
    P<ID3D11VertexShader> vsC_;
    P<ID3D11PixelShader> psC_;
    P<ID3D11BlendState> bl_;
    P<ID3D11DepthStencilState> ds_;
};
