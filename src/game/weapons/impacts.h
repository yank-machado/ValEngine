// What appears where the bullet hits: mark and particles by surface, and blood or sparks on bots. The data comes from the
// installed game (format in tools/extractor, Impacts).
#pragma once
#include "game/weapons/effects.h"
#include "game/weapons/penetration.h"
#include "engine/render/model.h"
#include <memory>
#include <random>

class Impacts {
public:
    bool init(Renderer& v, const std::wstring& file, std::string& error);
    bool isReady() const { return bool(data_); }

    void clear() {
        marks_.clear();
        darts_.clear();
        fresh_.clear();
        measuring_.clear();
        fx_.clear();
        sparks_.clear();
    }

    // What walls do to the bullets of a weapon.
    const WallRules& walls() const;
    BulletForce force(const std::string& weapon) const;
    // one face of a wall that a bullet from the eye went through or stopped at. skin: its color file, empty for the common weapon;
    // worn: the effects of the skin, which know the rolled color it is showing
    void wall(const Vec3& eye, const Vec3& dir, const Touch& touch, const std::string& weapon, const std::string& skin,
        const WeaponEffects* worn);
    // knife scratch and spark on the wall, the skin's own if it has them (skin: its color file); which: 0 to 2 in the sequence, 3 the heavy one, 4 and 5 the rest of the sequence
    void swing(const Vec3& p, const Vec3& n, const Vec3& dir, int which, const std::string& skin);
    // region: 0 body, 1 head, 2 leg; falloff: part of the full damage left at that distance
    // rider: what the effect follows from then on (step), -1 nothing
    void body(const Vec3& p, const Vec3& dir, int region, bool killed, bool blood, float dist, float falloff, int rider = -1);
    Particles::Carrier carrier;  // where each rider is now
    void draw(Renderer& v, const Camera& cam, const Light& light, const Vec3& air, float sunVisible, const Vec3& sun,
        ID3D11ShaderResourceView* reflection, float dt);
    std::string list() const;  // particles and marks alive, for the tests
    size_t count() const { return marks_.size(); }
    void clearInside(const Box& box);  // the marks on something that moves or breaks
    void ofPart(const std::string& effect, const Matrix& where, bool stays = false);  // of the map; stays: until endOfPart
    void endOfPart(const std::string& effect);
    bool hasOfPart(const std::string& effect) const;  // also true while there is nothing to show
    float deviation = 0;
    int lastSurface = -1, lastTable = -1;
    // What is wrong in a wall that a bullet touched, until someone reads it.
    struct Trouble {
        enum Kind { NoSurface, NoEffect, NotDrawn } kind;  // NotDrawn: nothing is seen there, or it is far from it
        int surface = 0;
        Vec3 at;
    };
    std::vector<Trouble> troubles;
private:
    void complain(const Trouble& t);

    // The collision model does not always match the drawn one. On the frame of the shot the camera is on the bullet's line, so
    // the depth of that pixel tells where the drawn wall is; the answer arrives on the next frame.
    struct Pending {
        Vec3 p, n, dir, eye;
        int surface;
        std::string weapon, skin;
        int rolled;
        float dist;
        Touch::Kind kind;
        int px = -1, py = -1;
        float forward = 1;
    };

    std::vector<Pending> fresh_, measuring_;
    void takeMeasure(Renderer& v, const Camera& cam);
    void respond(Renderer& v);
    void addMark(const Pending& b);
    int colorOf(const std::string& skin, const WeaponEffects* worn) const;
    void addOfSkin(const Pending& b, int category);

    static constexpr UINT kMeasures = 32;
    P<ID3D11ComputeShader> cs_;
    P<ID3D11Buffer> cbMede_, output_, recovery_;
    P<ID3D11UnorderedAccessView> uav_;
    using Curve = std::vector<std::pair<float, float>>;
    static float at(const Curve& c, float x);

    struct Line {
        Curve scale, markScale;
        int tex = -1, sum = 0;
        bool gray = false, mirrors = false, hole = false, dent = false, alongBullet = false;  // alongBullet: the particles follow it, not the face
        float tam = 15, high = 1, life = 10, enters = 0, exits = 1, baseSpin = 0, spinRange = 180, contrast = 0, dark = 0,
            bright = 1;
        Vec3 glow{};     // color of a mark that only adds light
        float soft = 0;  // 1: it fades towards the edge
    };
    void place(const Line& l, const Vec3& p, const Vec3& n, float dist);

    // What a skin adds: particles on one surface or on all (-1), a glowing mark, or a dart that stays in the wall.
    struct OfSkin {
        int category = 0, surface = -1, dart = -1;  // dart: its texture
        std::string action;
        std::vector<Line> marks;  // one for each color
    };

    struct OfWeapon {
        int category = 0;
        BulletForce force;
    };

    struct Data {
        std::vector<MaterialCpu> mat;
        std::vector<P<ID3D11ShaderResourceView>> tex;
        std::vector<Paint> pin;
        WeaponEffects fx;
        std::map<std::string, OfWeapon> weapons;
        WallRules walls;
        std::map<std::pair<int, int>, Line> lines;
        std::multimap<std::string, OfSkin> skins;
        std::map<std::string, int> ofKnives;  // the first of the four "categories" of the skins with their own marks
        std::map<std::string, Curve> swings;
        Curve perDamage[2];
        P<ID3D11ShaderResourceView> dart;  // position, normal and place in the texture of each corner
        UINT dartCorners = 0;
    };

    struct Dart {
        Matrix m;
        int tex;
        float t = 0;
    };
    void drawDarts(Renderer& v, const Camera& cam, float light, const Vec3& sun, float dt);

    struct Mark {
        Vec3 p, n, a;
        float tam, high, t;
        const Line* l;
    };

    std::shared_ptr<Data> data_;
    std::vector<Mark> marks_;
    std::vector<Dart> darts_;
    Particles fx_, sparks_;  // sparks_: what replaces the blood, drawn in the colors of the screen, as the game shows it
    Painter pi_;
    std::mt19937 rng_{std::random_device{}()};
    P<ID3D11VertexShader> vs_, vsDart_;
    P<ID3D11PixelShader> ps_, psDart_;
    P<ID3D11Buffer> cb_, cbDart_;
    P<ID3D11BlendState> fold_, covers_, adds_;
    P<ID3D11DepthStencilState> ds_, dsDart_;
    P<ID3D11RasterizerState> rs_, rsDart_;
    P<ID3D11SamplerState> sa_;
};
