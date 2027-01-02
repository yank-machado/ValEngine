// The drawings, fonts and moving materials of the game's own HUD, read from Game.hud (format in tools/extractor/Hud). Every panel
// of the game is designed on a screen of 1080 lines: here everything is given in those units, and Canvas takes it to the screen.
#pragma once
#include "engine/render/model.h"
#include <array>
#include <filesystem>
#include <functional>
#include <imgui.h>
#include <map>
#include <memory>
#include <string>
#include <utility>

// A color as the game writes it, in linear numbers.
struct HudColor {
    float r = 1, g = 1, b = 1, a = 1;
    HudColor faded(float by) const { return {r, g, b, a * by}; }
    ImU32 packed() const;
};

struct HudImage {
    P<ID3D11ShaderResourceView> view;
    bool linear = false;  // the file holds numbers, not a picture: it is converted when drawn
    float w = 0, h = 0;
};

struct HudPack;  // all that is in the file

class HudArt {
public:
    static constexpr const char* kVersion = "TRUl";
    enum Face { Regular, Medium, Bold, Light, Title, kFaces };
    static std::shared_ptr<const HudPack> read(ID3D11Device* d, const std::filesystem::path& file, std::string& error);  // null: it cannot
    void use(std::shared_ptr<const HudPack> pack);  // once, with ImGui open
    void loadFonts();  // after changing the interface language between frames
    bool ready() const { return pack_ != nullptr; }
    const HudImage* find(const std::string& name) const;
    // A drawing that is not in the file, or none. Only between two images: what is being drawn may use the one it replaces.
    void own(const std::string& name, HudImage image) { own_[name] = std::move(image); }
    void disown(const std::string& name) { own_.erase(name); }
    void disownAll(const std::string& start) { std::erase_if(own_, [&](const auto& o) { return o.first.starts_with(start); }); }
    bool owns(const std::string& name) const { return own_.contains(name); }

    // Drawing. begin gives the size of the screen; positions and sizes come in units of the 1080 lines.
    void begin(ImVec2 screen);
    // Everything goes to this list until the next call; null: behind the windows.
    void onto(ImDrawList* list) { list_ = list; }
    ImDrawList* list() const { return list_ ? list_ : ImGui::GetBackgroundDrawList(); }
    float unit() const { return scale_; }  // pixels
    ImFont* font(Face face) const { return fonts_[face] ? fonts_[face] : ImGui::GetFont(); }  // the common one, before the file is read
    float letterHeight(Face face, float points) const { return points * 96 / 72 * heights_[face]; }  // in units, as ImGui sizes a font
    float width() const { return width_; }  // of the screen, in units
    // Takes to another place what was drawn since drawn() gave that number. where: from units to the screen, in pixels
    int drawn() const;
    void take(int since, const std::function<ImVec2(ImVec2)>& where) const;
    void image(const char* name, ImVec2 at, ImVec2 size, const HudColor& tint = {}, bool mirrored = false);
    void image(const HudImage* image, ImVec2 at, ImVec2 size, const HudColor& tint = {}, bool mirrored = false, bool flipped = false);
    void piece(const char* name, ImVec2 at, ImVec2 size, const HudColor& tint, bool mirrored);  // in whole pixels, to touch a rect
    void cover(const HudImage* image, ImVec2 at, ImVec2 size, const HudColor& tint = {}, float zoom = 1);  // fills it all, cutting what is left over
    void tilted(const HudImage* image, ImVec2 middle, ImVec2 size, float angle, const HudColor& tint = {});  // turned clockwise
    void part(const char* name, ImVec2 at, ImVec2 size, float full, const HudColor& tint);  // from the left until full, from 0 to 1
    // around the center of the screen: distance up, turned clockwise by angle
    void around(const char* name, float up, ImVec2 size, float angle, const HudColor& tint);
    void rect(ImVec2 at, ImVec2 size, const HudColor& tint);
    void smooth(ImVec2 at, ImVec2 size, const HudColor& tint);  // with soft edges, for what take() will tilt
    void diamond(ImVec2 center, float radius, const HudColor& tint, bool filled);
    // spacing: added after each letter
    ImVec2 measure(Face face, float points, const std::string& text, float spacing = 0) const;
    void text(Face face, float points, ImVec2 at, const std::string& text, const HudColor& color, const HudColor& outline = {0, 0, 0, 0},
        float spread = 1, float spacing = 0);

    // The materials of the game that are more than a picture, with the math of their shaders.
    void portrait(const HudImage* face, ImVec2 at, ImVec2 size, const HudColor& back, float alpha, bool mirrored);
    void shield(ImVec2 at, ImVec2 size, float full, const HudColor& fill, const HudColor& stroke, float alpha);
    void flames(ImVec2 at, ImVec2 size, const HudColor& team, float time, float strength, float alpha, bool mirrored);
    void gradient(ImVec2 at, ImVec2 size, const HudColor& tint, bool mirrored);  // of the lines of the killfeed
    // Behind who has the ultimate: UI_ULTReady. Upside down, as the game puts them there.
    void sparks(ImVec2 at, ImVec2 size, const HudColor& tint, float time);
    // by what is seen of the letters, not by the space the font keeps around them; the height is the one of the digits
    void centered(Face face, float points, ImVec2 at, const std::string& text, const HudColor& color, const HudColor& outline = {0, 0, 0, 0},
        float spacing = 0);

    // A word with pieces missing, which move with time (UI_Onfire), around its center, grown from it.
    void cutLetters(Face face, float points, float grown, ImVec2 at, const std::string& text, const HudColor& color, float time);

    // What is behind it, out of focus. strength: as the game writes it, in units.
    void blur(ImVec2 at, ImVec2 size, float strength, float alpha = 1);
    // Three pieces side by side: the two ends as tall as they are drawn, and the middle stretched.
    void stretched(const char* name, ImVec2 at, ImVec2 size, const HudColor& tint);

    // One of the drawings of a picture that has columns x rows of them, as light over what is behind. part: of its time, from 0 to 1
    void flipbook(const char* name, ImVec2 at, ImVec2 size, const HudColor& tint, int columns, int rows, float part);

    // From MenuHover on, the ones of the menus; Silent: none
    enum Sounds { CountdownSound, RoundWon, RoundLost, ChatTick, MenuHover, MenuClick, SubtabHover, GunHover, GunSelect,
        SkinEquip, AgentHover, AgentChoose, ShopOpen, ShopClose, ShopHover, ShopBuy, ListOpen, PanelOpen, PanelClose, SkinTurned, MapEntered,
        kSounds, Silent = kSounds };
    std::vector<SoundEvent> sounds;

private:
    ImVec2 middleOf(Face face, float points, const std::string& text, float spacing) const;  // of what is seen of the letters
    void letters(Face face, float size, ImVec2 at, ImU32 color, const std::string& text, float spacing) const;
    struct Material { float kind = 0, full = 0, time = 0, spare = 0, a[4]{}, b[4]{}; };
    struct Call { const HudArt* art; Material m; };
    static void bind(const ImDrawList*, const ImDrawCmd* cmd);
    void copyScreen(ID3D11DeviceContext* x) const;
    void quad(const HudImage* image, const ImVec2 (&corner)[4], ImVec2 uv0, ImVec2 uv1, ImU32 color, const Material* m);
    void box(const HudImage* image, ImVec2 at, ImVec2 size, bool mirrored, bool flipped, ImU32 color, const Material* m);
    std::shared_ptr<const HudPack> pack_;
    std::map<std::string, HudImage> own_;
    std::array<ImFont*, kFaces> fonts_{};
    std::array<float, kFaces> heights_{1.2f, 1.2f, 1.2f, 1.2f, 1.2f};  // of a line, for each unit of the size of the letters
    std::array<const HudImage*, 4> fire_{};
    mutable P<ID3D11Texture2D> screen_;  // what was drawn so far, for the blur
    mutable P<ID3D11ShaderResourceView> screenView_;
    ImDrawList* list_ = nullptr;
    float scale_ = 1, width_ = 1920;
};

struct HudPack {
    std::map<std::string, HudImage> images;
    std::array<std::vector<char>, HudArt::kFaces> fonts;
    std::array<float, HudArt::kFaces> heights{};
    std::vector<SoundEvent> sounds;
    P<ID3D11PixelShader> shader;
    P<ID3D11Buffer> constants;
    P<ID3D11SamplerState> repeats;
    P<ID3D11BlendState> adds;
};
