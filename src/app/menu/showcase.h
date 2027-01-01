// The room behind the menu and the skin being looked at in it, in the Collection. It is another copy of the weapon: the one in the hand
// goes on as it is.
#pragma once
#include "app/menu/menu_kit.h"
#include "app/menu/skin_pictures.h"
#include "engine/audio/sound.h"
#include "engine/render/renderer.h"
#include "game/weapons/weapon.h"
#include <filesystem>
#include <functional>
#include <string>

class Showcase {
public:
    static constexpr float kOverMatch = .95f;  // how much the room covers what is behind the menu

    Showcase(Renderer& renderer, Sound& sound, MenuKit& kit, SkinPictures& pictures) : renderer_(renderer), sound_(sound), kit_(kit), pictures_(pictures) {}

    // How the room is, asked for in every frame by the page that is open: first empty, then what that page changes.
    void empty();
    void collection(bool isInside);  // inside: of a weapon or of the agents, with the sides dark and the floor
    void aside(float units) { room_.aside = units; }  // to the right of the middle
    void leaveSkin() { behindWanted_.clear(); }  // its wallpaper goes away

    struct Look {
        const std::string &weapon, &color;  // empty color: the common look
        bool isKnife = false;
    };
    struct Files {
        std::filesystem::path weapon, skin;  // empty skin: the common look
        bool areRead = false;  // from the game, and of this version
    };
    // at, size: the room it has, in the units of the menu. find: asked now and then, since a skin may be read meanwhile.
    void show(const Look& look, const std::function<Files()>& find, ImVec2 at, ImVec2 size, double time, float dt);
    // Over the world and under the menu: the skin has to be in front of the room. alone: there is no match behind it.
    void draw(bool isOpen, bool alone, float exposure, double time, float dt);
    void forget(const std::string& weapon);  // its files changed
private:
    void swing(float dt);

    Renderer& renderer_;
    Sound& sound_;
    MenuKit& kit_;
    SkinPictures& pictures_;
    Weapon weapon_;
    Weapon::Display view_;
    std::string key_, error_;  // key: what is on display
    bool opened_ = false, asked_ = false, ready_ = false;
    bool onStage_ = false;  // a skin is being looked at
    ImVec2 turned_, speed_, pull_;  // how far from its pose, in radians, and how much the mouse has pulled
    float zoom_ = 1, zoomWanted_ = 1;
    float open_ = 0;  // while it is being turned the menu goes away, and it takes the middle of the screen
    bool held_ = false;
    double since_ = 0, checked_ = 0;
    std::string behind_, behindWanted_;  // the color whose wallpaper is seen
    float panels_ = 0, platform_ = 0;  // of the room, on their way to what it asks for
    Renderer::Room room_;  // behind every page of the menu
    float coverWanted_ = 1;
};
