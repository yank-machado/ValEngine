#include "game/weapons/weapon_stats.h"
#include "engine/assets/data_names.h"
#include <algorithm>
#include <cmath>
#include <fstream>
#include <sstream>
#include <stdexcept>
#include <utility>

float curveValue(const Curve& c, float t, float lacking) {
    const size_t n = c.size() / 5;
    if (!n) return lacking;
    auto k = [&](size_t i) { return &c[i * 5]; };
    if (t <= k(0)[1]) return k(0)[2];
    if (t >= k(n - 1)[1]) return k(n - 1)[2];
    size_t i = 0;
    while (t >= k(i + 1)[1]) i++;
    const float *a = k(i), *b = k(i + 1), d = b[1] - a[1], x = (t - a[1]) / d;
    if (a[0] == 1) return a[2];
    if (a[0] == 0) return a[2] + (b[2] - a[2]) * x;
    const float x2 = x * x, x3 = x2 * x;
    return (2 * x3 - 3 * x2 + 1) * a[2] + (x3 - 2 * x2 + x) * a[4] * d + (3 * x2 - 2 * x3) * b[2] + (x3 - x2) * b[3] * d;
}

// The game shows damage rounded down (Guardian on the leg: 48).
float Damage::at(float dist, int r) const { return std::floor(curveValue(distance, dist) * regions[size_t(r)] + .001f); }

float Damage::falloff(float dist) const {
    const float full = curveValue(distance, 0);
    return full > 0 ? std::clamp(curveValue(distance, dist) / full, 0.f, 1.f) : 1.f;
}

// Distances at which the damage changes at once or starts to change.
std::vector<float> Damage::steps() const {
    std::vector<float> r{0};
    for (size_t i = 5; i + 4 < distance.size(); i += 5)
        if (distance[i + 1] > r.back() + 1) r.push_back(distance[i + 1]);
    return r;
}

WeaponStats WeaponStats::assemble(const Table& t) {
    auto has = [&](const std::string& n) { return t.count(n) > 0; };
    auto list = [&](const std::string& n) -> const std::vector<float>& { static const std::vector<float> empty;
        const auto i = t.find(n); return i == t.end() ? empty : i->second; };
    auto num = [&](const std::string& n, float lacking, size_t k = 0) {
        const auto& v = list(n);
        return k < v.size() ? v[k] : lacking;
    };
    auto curve = [&](const std::string& n) {
        Curve c = list(n);
        if (c.size() % 5) throw std::runtime_error("bad curve: " + n);
        for (size_t i = 5; i < c.size(); i += 5)
            if (c[i + 1] < c[i - 4]) throw std::runtime_error("curve out of order: " + n);
        return c;
    };
    auto four = [&](const std::string& n, Per4 v) {
        for (size_t i = 0; i < 4; i++) v[i] = num(n, v[i], i);
        return v;
    };
    auto fit = [&](const std::string& n) {
        return Fit4{four(n + names::kStatStateSuffix, {1, 1, 1, 1}), four(n + names::kStatAimSuffix, {1, 1, 1, 1}),
            four(n + names::kStatAimSumSuffix, {}), curve(n + names::kStatDescentSuffix), curve(n + names::kStatBlendSuffix),
            num(n + names::kStatDescentSumSuffix, 1), num(n + names::kStatClimbSuffix, 12)};
    };
    auto stability = [&](const std::string& p) {
        Stability e;
        if (!has(p + names::kStatError)) return e;
        e.exists = true;
        e.falloff = curve(p + names::kStatFalloff);
        e.error = curve(p + names::kStatError);
        e.vertical = curve(p + "vertical");
        e.lateral = curve(p + "lateral");
        e.recovery = curve(p + names::kStatReturn);
        e.descent = curve(p + names::kStatMovementDescent);
        e.descentSum = num(p + names::kStatMovementDescentSum, 0);
        for (size_t i = 0; i < e.movement.size(); i++) e.movement[i] = curve(p + names::kStatMovement + char('0' + i));
        e.aError = fit(p + names::kStatError);
        e.aVertical = fit(p + "vertical");
        e.aLateral = fit(p + "lateral");
        e.power = four(p + names::kStatPower, e.power);
        e.stateSwap = four(p + names::kStatSwitchState, e.stateSwap);
        e.fixedReturn = num(p + names::kStatFixedReturn, 0);
        e.swapChance = num(p + names::kStatSwitchChance, 0);
        e.bulletSwap = num(p + names::kStatSwitchBullets, 0);
        e.swapTime = std::max(.01f, num(p + names::kStatSwitchTime, .1f));
        e.climb = num(p + names::kStatMovementClimb, 1e6f);
        e.tap = std::max(1e-3f, num(p + names::kStatTap, 1000));
        e.shotDiscount = num(p + names::kStatShotDiscount, 0);
        e.wayUp = int(num(p + names::kStatShape, 0));
        e.wayDown = int(num(p + names::kStatShape, 0, 1));
        return e;
    };
    auto shot = [&](const std::string& p) {
        Shot x;
        if (!has(p + names::kStatFireRate)) return x;
        x.exists = true;
        x.fireRate = num(p + names::kStatFireRate, 0);
        x.pellets = int(num(p + names::kStatPellets, 1));
        x.spends = int(num(p + names::kStatAmmoPerShot, 1));
        x.burst = int(num(p + names::kBurst, 0));
        x.pause = num(p + names::kBurst, 0, 1);
        x.range = num(p + names::kStatRange, 100000);
        x.damage.distance = curve(p + names::kStatDamage);
        for (size_t i = 0; i < 3; i++) x.damage.regions[i] = num(p + names::kStatRegions, 1, i);
        if (!(x.fireRate > .05f && x.fireRate < 100) || x.pellets < 1 || x.pellets > 64 || x.spends < 1 || x.burst < 0
            || x.burst > 20 || x.damage.distance.empty())
            throw std::runtime_error("bad shot data");
        return x;
    };
    auto reload = [&](const std::string& n) {
        Reload r;
        if (!has(n)) return r;
        return Reload{true, num(n, 2.5f), num(n, 1.5f, 1), num(n, 0, 2), num(n, 0, 3) > 0};
    };
    WeaponStats a;
    a.shot = shot("");
    a.alt = shot("alt.");
    a.released = stability("");
    a.sight = stability(names::kStatAimPrefix);
    a.altStability = stability("alt.");
    a.reload = reload(names::kStatReload);
    a.empty = reload(names::kStatReloadEmpty);
    a.automatic = num(names::kStatAutomatic, 1) > 0;
    a.altExplodes = num(names::kStatAltBursts, 0) > 0;
    a.magazine = int(num(names::kStatMagazine, 0));
    a.reserve = int(num(names::kStatReserve, 0));
    a.equip = num(names::kEquip, 1);
    a.instantEquip = num(names::kStatInstantEquip, .2f);
    a.quickEquip = num(names::kStatQuickEquip, a.instantEquip);
    a.quickPace = std::clamp(num(names::kStatQuickEquip, 1, 1), .1f, 10.f);
    a.speed = num(names::kStatSpeed, .8f);
    if (has(names::kStatKnife)) {
        a.knife.exists = true;
        a.knife.wait = num(names::kStatKnife, .25f);
        const char* const qs[] = {names::kStatKnife1, names::kStatKnife2, names::kStatKnife3, names::kStatKnifeAlt,
            names::kStatKnife4, names::kStatKnife5};
        for (size_t g = 0; g < 6; g++) {
            const auto& v = list(qs[g > 3 && !has(qs[g]) ? 0 : g]);
            if (v.size() < 7 || !(v[0] >= 0 && v[0] < v[1] && v[2] > 0 && v[4] > 0))
                throw std::runtime_error("bad knife numbers");
            a.knife.swings[g] = {v[0], v[1], v[2], v[3], v[4], v[5], v[6]};
        }
        a.magazine = 1;
    } else if (!a.shot.exists || !a.released.exists || !a.reload.exists || a.magazine < 1)
        throw std::runtime_error("missing weapon numbers");
    if (a.alt.exists && !a.altStability.exists) a.altStability = a.released;
    a.opacity = curve(names::kStatOpacity);
    // the alternate fire of Bulldog and Stinger brings its own
    const auto kick = [&](const std::string& p) {
        WeaponStats::Kick k{curve(p + names::kStatKickVertical), curve(p + names::kStatKickLateral)};
        for (size_t i = 0; i < 6; i++) k.size[i] = num(p + names::kStatKick, i > 3 ? 1.f : 0.f, i);
        for (size_t i = 0; i < 2; i++) k.follows[i] = num(p + names::kStatFollow, .5f, i);
        k.sight = num(p + names::kStatSightKick, 0);
        return k;
    };
    a.kick = kick("");
    a.altKick = has(std::string("alt.") + names::kStatKick) ? kick("alt.") : a.kick;
    if (has(std::string("alt.") + names::kStatSightKick)) a.altKick.sight = num(std::string("alt.") + names::kStatSightKick, 0);
    a.sightKick = curve(names::kStatSightKickCurve);
    for (size_t i = 0; i < 2; i++) a.zoomTime[i] = num(names::kStatZoomTime, .15f, i);
    for (size_t i = 0; i < 2; i++)
        if (const char* n = i ? names::kStatZoomOutCurve : names::kStatZoomInCurve; list(n).size() >= 5) a.zoomWay[i] = curve(n);
    for (size_t i = 0; i + 1 < list("zoom").size(); i += 2)
        a.zoom.push_back({num("zoom", 1, i), num("zoom", 82.4f, i + 1)});
    a.zoomSpeed = num(names::kStatZoomSpeed, 1);
    a.sightDistance = num(names::kStatZoomDistance, 27.5f);
    for (size_t i = 0; i < 2; i++)
        for (size_t k = 0; k < 2; k++)
            a.springs[i][k] = num(i ? names::kStatSpring2 : names::kStatSpring1, a.springs[i][k], k);
    a.zoomFireRate = num(names::kStatZoomFireRate, 1);
    for (size_t i = 0; i < 2; i++)
        for (size_t m = 0; m < 2; m++) {
            const std::string n = std::string(i ? names::kLook2 : names::kLook1) + (m ? "m" : "");
            if (list(n).size() < 3) continue;
            a.looks[i][m] = {num(n, 3, 0), std::max(1.f, num(n, 89, 1)), int(num(n, 0, 2))};
        }
    return a;
}

void SightWay::step(const WeaponStats& n, float dt, bool toEye) {
    if (toEye != toEye_) {
        toEye_ = toEye;
        from_ = at;
        since_ = 0;
    }
    const Curve& way = n.zoomWay[toEye ? 0 : 1];
    const float to = toEye ? 1.f : 0.f, begins = way[1], lasts = way[way.size() - 4] - begins, takes = lasts * std::abs(to - from_);
    since_ += dt;
    at = since_ >= takes ? to : std::clamp(from_ + (to - from_) * curveValue(way, begins + lasts * since_ / takes), 0.f, 1.f);
}

const std::vector<WeaponInfo>& catalog() {
    static const std::vector<WeaponInfo> l = { {"Classic", "Sidearms", 0, false, false, .12f, 0, 1, .225f}, {"Shorty", "Sidearms", 300, false, false, .125f},
        {"Frenzy", "Sidearms", 450, false, false, .015f}, {"Ghost", "Sidearms", 500, false, false}, {"Bandit", "Sidearms", 600, false, false, .125f},
        {"Sheriff", "Sidearms", 800, false, false, .125f}, {"Stinger", "SMGs", 1100, false, false, .14f}, {"Spectre", "SMGs", 1600, false, false, .015f},
        {"Bucky", "Shotguns", 850, false, false, .125f}, {"Judge", "Shotguns", 1850, false, false}, {"Bulldog", "Rifles", 2050, false, false, .15f},
        {"Guardian", "Rifles", 2250, false, false, .1175f}, {"Phantom", "Rifles", 2900, false, false, .015f}, {"Vandal", "Rifles", 2900, false, false, .015f},
        {"Warden", "Rifles", 2900, false, false, .015f, .6f, .75f}, {"Marshal", "Sniper Rifles", 950, true, false, .12f, .5f, .75f},
        {"Outlaw", "Sniper Rifles", 2400, false, false, .125f, .5f, .75f}, {"Operator", "Sniper Rifles", 4700, true, false, .12f, .85f, .85f},
        {"Ares", "Machine Guns", 1600, false, false, .015f}, {"Odin", "Machine Guns", 3200, false, true, .015f}};
    return l;
}

std::vector<const WeaponInfo*> weaponsOf(const std::string& category) {
    std::vector<const WeaponInfo*> l;
    for (const auto& a : catalog())
        if (category == a.category) l.push_back(&a);
    const auto place = [](const WeaponInfo* a) { return std::pair(a->price, std::string(a->name) != "Warden"); };
    std::stable_sort(l.begin(), l.end(), [&](const WeaponInfo* a, const WeaponInfo* b) { return place(a) < place(b); });
    return l;
}

const WeaponInfo* findWeapon(const std::string& n) {
    for (const auto& a : catalog())
        if (n == a.name) return &a;
    return nullptr;
}

std::map<std::string, WeaponStats> readStats(const std::filesystem::path& file) {
    std::ifstream f(file);
    std::string l;
    std::map<std::string, WeaponStats> r;
    if (!std::getline(f, l) || l.compare(0, 4, "TRN1")) return r;
    std::map<std::string, Table> t;
    while (std::getline(f, l)) {
        std::istringstream s(l);
        std::string a, n;
        s >> a >> n;
        auto& v = t[a][n];
        for (float x; s >> x;) v.push_back(x);
    }
    for (const auto& [a, x] : t) r[a] = WeaponStats::assemble(x);
    return r;
}

std::map<std::string, float> plainStats(const WeaponStats& w) {
    const auto at = [&](int region) { return w.shot.damage.at(0, region); };
    return {{"body", at(0)}, {"head", at(1)}, {"leg", at(2)}, {"fire_rate", w.shot.fireRate}, {"pellets", float(w.shot.pellets)}, {"range", w.shot.range},
        {"magazine", float(w.magazine)}, {"reserve", float(w.reserve)}, {"automatic", w.automatic ? 1.f : 0.f}, {"speed", w.speed}, {"equip", w.equip},
        {"reload", w.reload.duration}, {"zoom", w.zoom.empty() ? 1.f : w.zoom[0].magnification}};
}

bool changesStat(const std::string& name) {
    for (const char* n : {"body", "head", "leg", "fire_rate", "range", "magazine", "reserve", "automatic", "speed"})
        if (name == n) return true;
    return false;
}

void changeStats(WeaponStats& w, const std::map<std::string, float>& to) {
    constexpr const char* kRegions[3] = {"body", "head", "leg"};
    const float close = std::max(1e-3f, curveValue(w.shot.damage.distance, 0));
    for (const auto& [name, v] : to) {
        for (size_t r = 0; r < 3; r++)
            if (name == kRegions[r]) {
                const float now = std::clamp(v, 0.f, 10000.f) / close, was = std::exchange(w.shot.damage.regions[r], now);
                w.alt.damage.regions[r] *= was > 0 ? now / was : 1;
            }
        if (name == "fire_rate") w.shot.fireRate = std::clamp(v, .1f, 60.f);
        else if (name == "range") w.shot.range = std::clamp(v, 50.f, 100000.f);
        else if (name == "magazine") w.magazine = int(std::clamp(v, 1.f, 999.f));
        else if (name == "reserve") w.reserve = int(std::clamp(v, 0.f, 999.f));
        else if (name == "automatic") w.automatic = v > 0;
        else if (name == "speed") w.speed = std::clamp(v, .1f, 3.f);
    }
}
