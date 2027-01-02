// Stats of a weapon, read from the game files by the extractor. Angles in degrees, distances in uu, times in seconds.
#pragma once
#include <array>
#include <filesystem>
#include <map>
#include <string>
#include <vector>

using Table = std::map<std::string, std::vector<float>>;  // name -> values, as the extractor saves them
using Curve = std::vector<float>;  // five per key: type (0 linear, 1 constant, 2 cubic), time, value, arrive and leave tangents
float curveValue(const Curve& c, float t, float lacking = 0);  // same rule as Unreal curves
using Per4 = std::array<float, 4>;  // one value per state: still or walking, running, in the air, crouched

// regions: body, head, leg
struct Damage {
    Curve distance{1, 0, 40, 0, 0};
    std::array<float, 3> regions{1, 4, .85f};
    float at(float dist, int region) const;
    float falloff(float dist) const;
    std::vector<float> steps() const;
};

struct Shot {
    bool exists = false;
    float fireRate = 10, pause = 0, range = 100000;
    int pellets = 1, spends = 1, burst = 0;
    Damage damage;
};

// descent and climb: how fast the multiplier changes from one state to another; blend: how much crouch walking counts as standing
// walking
struct Fit4 {
    Per4 state{1, 1, 1, 1}, sight{1, 1, 1, 1}, sightSum{};
    Curve descent, blend;
    float descentSum = 1, climb = 12;
};

struct Stability {
    bool exists = false;
    Curve falloff, error, vertical, lateral, recovery, descent;
    std::array<Curve, 5> movement;  // walking, running, in the air, crouched and on a rope
    Fit4 aError, aVertical, aLateral;
    Per4 power{1, 1, 1, 1}, stateSwap{1, 1, 1, 1};
    float fixedReturn = 0, swapChance = 0, bulletSwap = 0, swapTime = .1f, descentSum = 0, climb = 1e6f, tap = 1000,
        shotDiscount = 0;
    int wayUp = 0, wayDown = 0;  // tap: TapEfficiency; way: shape of the climb and of the return (0 linear, 1 and 2 quadratic, 3 smooth)
};

struct Reload {
    bool exists = false;
    float duration = 2.5f, refill = 1.5f, intro = 0;
    bool perBullet = false;
};

// Knife: a swing hits once, at "when"; range and radius belong to the sphere sweeping in front of the eye; backstab: damage on
// whoever faces away, within an angle of that size.
struct KnifeSwing { float when = .18f, lasts = .5f, range = 135, radius = 40, damage = 50, backstab = 100, angle = 180; };

// swings: the three of the common sequence, the heavy one, and the two more that some skins have; wait: how long the sequence waits for the next click
struct KnifeStats {
    bool exists = false;
    float wait = .25f;
    std::array<KnifeSwing, 6> swings;
};

struct ZoomLevel { float magnification = 1, fov1P = 82.4f; };

struct WeaponStats {
    Shot shot, alt;
    bool automatic = true, altExplodes = false;
    Stability released, sight, altStability;
    int magazine = 1, reserve = 0;
    Reload reload, empty;
    // instantEquip: when the weapon comes back by itself after the spike; quickEquip: after an ability, with the same animation at
    // another pace
    float equip = 1, instantEquip = .2f, quickEquip = .6f, quickPace = 1, speed = .8f;
    Curve opacity;

    // How the camera shows the shots. size: vertical min and max, lateral min and max, fractions while aiming
    struct Kick {
        Curve vertical, lateral;
        std::array<float, 6> size{};
        std::array<float, 2> follows{.5f, .5f};
        float sight = 0;  // cm the weapon moves away from the eye on each shot while aiming; negative comes closer
    } kick, altKick;
    Curve sightKick;  // how much of that shows, from the shot until the weapon is back

    std::array<std::array<float, 2>, 2> springs{{{300, .75f}, {650, .55f}}};

    struct Look {
        float limit = 3, degrees = 89;
        int poses = -1;
    };

    std::array<std::array<Look, 2>, 2> looks;
    // camera springs: strength and damping; looks: [set][aiming], swap limit per second, rotation of the whole pose and how many
    // poses there are (-1: none); distance from the eye to the aim point
    float sightDistance = 27.5f;
    KnifeStats knife;
    std::vector<ZoomLevel> zoom;
    std::array<float, 2> zoomTime{.15f, .15f};
    // how the weapon goes from the hip to the eye and back, in seconds (ZoomInCurve, ZoomOutCurve); one without length is at once
    std::array<Curve, 2> zoomWay{Curve{0, 0, 0, 0, 0, 0, .15f, 1, 0, 0}, Curve{0, 0, 0, 0, 0, 0, .1f, 1, 0, 0}};
    float zoomSpeed = 1, zoomFireRate = 1;
    static WeaponStats assemble(const Table& t);  // throws runtime_error if something essential is missing
};

// The way of the weapon between the hip (0) and the eye (1), as in the game: from wherever it is, on the curve of the weapon and in
// the part of its time that the way still takes. The scopes of the snipers give the weapon back at once.
struct SightWay {
    float at = 0;
    void step(const WeaponStats& n, float dt, bool toEye);
private:
    float from_ = 0, since_ = 0;
    bool toEye_ = false;
};

// What the game keeps outside the fields read by the extractor, plus what the menu shows.
// closes: the scope closes after the shot (AfterFiringWhileZoomed); heats: the fire rate grows with each shot of the burst; zoomOf: part of the opening where the image does
// not zoom yet (FoVInitialZoomInCurve); lensAt: part where the scope covers the screen (CosmeticZoomInTriggerPercent)
struct WeaponInfo {
    const char* name;
    const char* category;
    int price;
    bool closes;
    bool heats;
    float queue = .12f;  // seconds a click on the main fire waits for its turn; here, our choice for who has none in the file
    float zoomOf = 0, lensAt = 1;
    float altQueue = .125f;  // seconds a click on the alternate fire waits for its turn (InputQueueTimeDurations)
};

const std::vector<WeaponInfo>& catalog();
const WeaponInfo* findWeapon(const std::string& name);
// the ones of a category as the menus of the game show them: by price and, at the same price, the Warden first
std::vector<const WeaponInfo*> weaponsOf(const std::string& category);
// table of the 20 weapons saved by the extractor; empty if the file is missing or from another version
// The numbers that can be read and changed by name; damage is the one up close. What has another name is ignored.
std::map<std::string, float> plainStats(const WeaponStats& w);
bool changesStat(const std::string& name);
void changeStats(WeaponStats& w, const std::map<std::string, float>& to);
std::map<std::string, WeaponStats> readStats(const std::filesystem::path& file);
