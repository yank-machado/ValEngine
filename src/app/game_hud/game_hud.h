// The HUD of the game over the image: life, shield, ammo, inventory, killfeed, and where the damage and the danger come from. The
// places, sizes, colors and curves are those of the panels in /Game/UI/InGame/HUD, on a screen of 1080 lines.
#pragma once
#include "app/game_hud/hud_art.h"
#include "engine/physics/collision.h"
#include "game/ui/chat_log.h"
#include <array>
#include <string>
#include <vector>

class GameHud {
public:
    HudArt art;

    struct Fighter {
        std::string name, face;  // face: file of the agent
        bool me = false;
    };

    struct Kill {
        Fighter killer, victim;
        std::string weapon;
        bool head = false, wall = false;
        int inRound = 0;  // kills of the killer, this one included
    };

    // What the player has in one of the places of the inventory.
    struct Item {
        std::string weapon, title, skin, key;
    };

    struct Side {
        int score = 0;
        std::vector<std::string> alive;  // files of the agents
    };

    enum class Role { None, Attacker, Defender };
    enum class Ultimate { None, Ready, Active };

    struct Top {
        Side mine, theirs;
        float life = 1;  // of the player, from 0 to 1
        double clock = 0;  // seconds
        bool spike = false;  // planted: it takes the place of the clock
        Role role = Role::None;  // of the player
        Ultimate ultimate = Ultimate::None;  // the same
        double now = 0;  // seconds, of what moves
    };

    // A column of the scoreboard: its values side by side, or the weapon in hand.
    struct Column {
        const char* title;
        float width;
        std::vector<std::string> values;
        std::string weapon;
    };

    struct Board {
        static constexpr float kColumns = 534;  // width all of them share
        std::string face, name, place;  // place: of the match, under all of them
        bool alive = true;
        std::vector<Column> columns;
        bool me = true;
    };

    // One of those alone in a deathmatch, at the top of the screen.
    struct Card {
        std::string face;
        int score = 0;
        bool me = false;
    };

    // The panel that says who is about to win.
    struct Announcement {
        std::string title, name, face;
        int number = 0;
        bool me = false;
        float since = 0;  // seconds
    };

    // The kills in a row of a deathmatch and the time there is for the next one.
    struct Streak {
        std::string title;
        float left = 0;  // of the bar, from 0 to 1
        float since = 0;  // seconds since the last kill
    };

    // The end of a round.
    struct Outcome {
        std::string title, detail;
        bool good = false;
        float since = 0, left = 0;  // seconds on the screen and until it leaves
    };

    void begin(ImVec2 screen, double now);  // before the ones below
    void killed(const Kill& kill, double now);
    void hurt(const Vec3& from, double now);
    void danger(int who, const Vec3& from, double now);  // who: the same one moves its mark instead of adding another
    void clear();  // new match

    void drawLife(float health, float armor, float fullArmor);
    void drawAmmo(const std::string& weapon, int bullets, int magazine, int reserve, bool reloading);  // reserve below 0: there is none
    void drawInventory(const std::array<Item, 3>& items, int inHand);  // primary, secondary and knife
    // One of the abilities at the bottom of the screen.
    struct Slot {
        int charges = 0, most = 1;
        bool ready = false, held = false;
        int key = 0;
    };
    struct Abilities {
        std::string agent;
        std::array<Slot, 4> slots;  // the last one is the ultimate
        std::array<int, 2> uses{};  // the keys of what is in the hands
        int points = 0, pointsMost = 0;
        int killsOf = 2, kills = -1, killsNeeded = 0;  // of the one that comes back with them; below 0: it does not need any now
        float left = -1;  // of the bar over them, from 0 to 1; below 0: none
        std::string leftText;  // under it
        std::string notice;  // in its place: why an ability did nothing
    };
    void drawAbilities(const Abilities& a);
    void drawKills();
    // Of what is at hand. place: where a point of the panel, in units from its center, is on the screen
    void drawDefuse(int key, float progress);  // progress: from 0 to 1, or below 0 while it can be done and is not
    void drawUse(int key, const std::string& what);  // on the screen
    void drawUse(int key, const std::string& what, bool ready, const std::function<ImVec2(ImVec2)>& place);
    void drawTop(const Top& top);
    void drawBoard(const std::vector<Board>& rows);  // the titles and the place are those of the first one
    void drawCards(const std::vector<Card>& cards, int goal, double clock);  // the best first
    void drawAnnouncement(const Announcement& a);
    void drawStreak(const Streak& s);
    void drawChat(const ChatLog& chat, bool open, bool popups, const std::string& hint);  // popups: what comes while closed; hint: in the bar
    void scrollChat(float notches);  // up, to what is older
    void drawVersion(const std::string& version);  // in the corner; it can be empty
    void drawOutcome(const Outcome& outcome);
    // The panel of the announcements of the game: what is behind it out of focus, a line above and another below, with their ends.
    void drawFrame(ImVec2 at, ImVec2 size, const HudColor& tint, float alpha = 1);
    void drawStats(const std::vector<std::pair<std::string, std::string>>& stats);
    void drawDamage(const Vec3& eye, float yaw);
    static constexpr float kWeak = 35;  // life under which it is about to end
    void drawWeak(bool weak);  // once per frame
    void drawDanger(const Vec3& eye, float yaw, float fov);  // fov: how much of the world the screen shows sideways, in degrees

private:
    struct Mark {
        int who = 0;
        Vec3 from;
        double at = 0, last = 0;  // when it came up and its last shot
    };
    struct Row : Kill { double at = 0; };
    float drawFighter(const Row& r, bool left, float edge, float y, float alpha);  // the width it takes; edge: the outer one
    float fighterWidth(const Row& r, bool left) const;
    double now_ = 0;
    float chatScroll_ = 0;  // units up from the newest line
    void drawUltimate(const Top& top, float x);
    void drawClock(double seconds);
    Ultimate ultimate_ = Ultimate::None;
    double ultimateSince_ = 0;
    std::vector<Row> rows_;
    std::vector<Mark> hits_, dangers_;
    int abilityKills_ = -1;
    double abilityKillAt_ = -9;
    struct AbilityFlash { int charges = 0; bool held = false; double front = -9, back = -9; };
    std::array<AbilityFlash, 4> abilityFlash_;
    int lifeState_ = 0, handShown_ = -1, lastBullets_ = -1;
    float weak_ = 0;
    double weakAt_ = 0, lifeSince_ = 0, ammoLowSince_ = -1, inventorySince_ = -9, refilledAt_ = -9;
    std::string lastWeapon_;
    std::array<Item, 3> shown_;
};
