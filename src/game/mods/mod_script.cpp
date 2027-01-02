#include "game/mods/mod_script.h"
#include "game/mods/mod_lists.h"
#include "game/settings/keys.h"
#include <lauxlib.h>
#include <lualib.h>
#include <algorithm>
#include <chrono>
#include <ctime>
#include <cmath>
#include <cstring>
#include <fstream>
#define NOMINMAX
#define WIN32_LEAN_AND_MEAN
#include <windows.h>

// Lua is compiled as C++: its errors are exceptions, and what is alive in these functions is released on the way out.
namespace {
    struct TookTooLong {};  // goes through every pcall of the mod (lua_errors.h)

    double seconds() { return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count(); }

    // What is easier to write in Lua itself.
    constexpr const char* kTools = R"(
function util.clamp(v, least, most) return math.max(least, math.min(most, v)) end
function util.lerp(a, b, part) return a + (b - a) * part end
function util.round(v, places) local k = 10 ^ (places or 0) return math.floor(v * k + 0.5) / k end
function util.distance(a, b) local x, y, z = a.x - b.x, a.y - b.y, (a.z or 0) - (b.z or 0) return math.sqrt(x * x + y * y + z * z) end
function util.ahead(yaw, pitch) local a, b = math.rad(yaw), math.rad(pitch or 0) return math.cos(a) * math.cos(b), math.sin(a) * math.cos(b), math.sin(b) end
function util.angles(from, to) local x, y, z = to.x - from.x, to.y - from.y, to.z - from.z return math.deg(math.atan(y, x)), math.deg(math.atan(z, math.sqrt(x * x + y * y))) end
function util.turn(from, to) return (to - from + 180) % 360 - 180 end
function util.pick(list) return list[math.random(#list)] end
function util.approach(now, target, rate, dt) return target + (now - target) * math.exp(-rate * dt) end
function util.mix(a, b, part)
    local r = '#'
    for k = 2, 6, 2 do r = r .. string.format('%02X', math.floor(util.clamp(util.lerp(tonumber(a:sub(k, k + 1), 16), tonumber(b:sub(k, k + 1), 16), part), 0, 255) + 0.5)) end
    return r
end
function util.rainbow(part)
    local h = part % 1 * 6
    local function one(n) local k = (n + h) % 6 return math.floor(255 * (1 - util.clamp(math.min(k, 4 - k), 0, 1)) + 0.5) end
    return string.format('#%02X%02X%02X', one(5), one(3), one(1))
end
function util.time(seconds) return string.format('%d:%02d', seconds // 60, math.floor(seconds % 60)) end
)";

    void push(lua_State* l, const ModValue& v) {
        if (const bool* is = std::get_if<bool>(&v)) lua_pushboolean(l, *is);
        else if (const double* n = std::get_if<double>(&v)) {
            if (*n == std::floor(*n) && std::abs(*n) < 1e15) lua_pushinteger(l, lua_Integer(*n));
            else lua_pushnumber(l, *n);
        } else {
            const std::string& t = std::get<std::string>(v);
            lua_pushlstring(l, t.data(), t.size());
        }
    }

    float real(lua_State* l, int at) {
        const double v = luaL_checknumber(l, at);
        if (!std::isfinite(v) || std::abs(v) > 1e7) luaL_argerror(l, at, "a number too large, or not one");
        return float(v);
    }
    float real(lua_State* l, int at, float missing) { return lua_isnoneornil(l, at) ? missing : real(l, at); }
    std::string words(lua_State* l, int at) {
        size_t n = 0;
        const char* t = luaL_checklstring(l, at, &n);
        return {t, n};
    }

    void set(lua_State* l, const char* name, const ModValue& v) {
        push(l, v);
        lua_setfield(l, -2, name);
    }
    void place(lua_State* l, const Vec3& p) {
        set(l, "x", double(p.x));
        set(l, "y", double(p.y));
        set(l, "z", double(p.z));
    }

    unsigned colorOf(lua_State* l, const std::string& t) {
        const bool right = (t.size() == 7 || t.size() == 9) && t[0] == '#' && t.find_first_not_of("0123456789abcdefABCDEF", 1) == t.npos;
        if (!right) luaL_error(l, "a color is \"#RRGGBB\" or \"#RRGGBBAA\", and not \"%s\"", t.c_str());
        const unsigned v = unsigned(std::strtoul(t.c_str() + 1, nullptr, 16));
        return t.size() == 7 ? v << 8 | 255 : v;
    }

    // The table at the end of every function that draws.
    ModPaint paint(lua_State* l, int at) {
        ModPaint p;
        if (lua_isnoneornil(l, at)) return p;
        luaL_checktype(l, at, LUA_TTABLE);
        const auto number = [&](const char* name, float missing, float least, float most) {
            lua_getfield(l, at, name);
            float r = missing;
            if (!lua_isnil(l, -1)) {
                if (!lua_isnumber(l, -1)) luaL_error(l, "%s has to be a number", name);
                const double v = lua_tonumber(l, -1);
                r = std::isfinite(v) ? float(std::clamp(v, double(least), double(most))) : missing;
            }
            lua_pop(l, 1);
            return r;
        };
        const auto text = [&](const char* name) {
            lua_getfield(l, at, name);
            const std::string r = lua_isstring(l, -1) ? lua_tostring(l, -1) : "";
            lua_pop(l, 1);
            return r;
        };
        if (const std::string c = text("color"); !c.empty()) p.color = colorOf(l, c);
        const float alpha = number("alpha", 1, 0, 1);
        p.color = (p.color & ~255u) | unsigned(float(p.color & 255) * alpha + .5f);
        if (const std::string c = text("color2"); !c.empty()) {
            p.color2 = colorOf(l, c);
            p.color2 = (p.color2 & ~255u) | std::max(1u, unsigned(float(p.color2 & 255) * alpha + .5f));
        }
        p.round = number("round", 0, 0, 500);
        p.angle = number("angle", 0, -36000, 36000);
        lua_getfield(l, at, "through");
        p.through = lua_toboolean(l, -1) != 0;
        lua_pop(l, 1);
        p.size = number("size", 14, 4, 200);
        p.thick = number("thick", 0, 0, 1000);
        const std::string align = text("align"), font = text("font");
        if (!align.empty()) {
            if (align != "left" && align != "center" && align != "right") luaL_error(l, "align is left, center or right");
            p.align = align == "center" ? 1 : align == "right" ? 2 : 0;
        }
        if (!font.empty()) {
            if (font != "regular" && font != "medium" && font != "bold" && font != "title") luaL_error(l, "font is regular, medium, bold or title");
            p.font = font;
        }
        return p;
    }
}

const std::array<ModRule, kModRules> kModRuleInfos{{{ModRule::Times, "speed", 1, .1f, 5}, {ModRule::Times, "gravity", 1, .05f, 5}, {ModRule::Times, "jump", 1, .1f, 10},
    {ModRule::Times, "damage", 1, 0, 100}, {ModRule::Times, "headshot", 1, 0, 100}, {ModRule::Times, "fire_rate", 1, .1f, 10}, {ModRule::Times, "recoil", 1, 0, 5},
    {ModRule::Times, "spread", 1, 0, 10}, {ModRule::Times, "reload", 1, .1f, 10}, {ModRule::Times, "hurt", 1, 0, 100}, {ModRule::Times, "time", 1, .05f, 3},
    {ModRule::Times, "fov", 1, .3f, 1.5f}, {ModRule::Times, "bot_speed", 1, 0, 5}, {ModRule::Times, "bot_reaction", 1, .05f, 10}, {ModRule::Times, "bot_spread", 1, 0, 10},
    {ModRule::Times, "bot_respawn", 1, 0, 20}, {ModRule::Switch, "infinite_ammo", 0, 0, 1}, {ModRule::Switch, "infinite_reserve", 0, 0, 1}, {ModRule::Switch, "invincible", 0, 0, 1},
    {ModRule::Switch, "no_hud", 0, 0, 1}, {ModRule::Switch, "no_crosshair", 0, 0, 1}, {ModRule::Switch, "no_weapon", 0, 0, 1}, {ModRule::Switch, "bots_peaceful", 0, 0, 1},
    {ModRule::Number, "bots", -1, 0, 12}, {ModRule::Number, "third_person", 0, 0, 800}, {ModRule::Switch, "own_movement", 0, 0, 1}, {ModRule::Switch, "no_fire", 0, 0, 1},
    {ModRule::Times, "crouch_height", 1, .3f, 1.25f}, {ModRule::Times, "crouch_speed", 1, .1f, 5}, {ModRule::Switch, "overlooked", 0, 0, 1}, {ModRule::Switch, "no_body", 0, 0, 1},
    {ModRule::Times, "acceleration", 1, .05f, 10}, {ModRule::Times, "friction", 1, 0, 10}, {ModRule::Times, "air_control", 1, 0, 20}, {ModRule::Times, "bot_health", 1, .01f, 100},
    {ModRule::Switch, "mute_weapon", 0, 0, 1}, {ModRule::Switch, "no_banner", 0, 0, 1}}};

ModRules standardRules() {
    ModRules r{};
    for (size_t k = 0; k < r.size(); k++) r[k] = kModRuleInfos[k].standard;
    return r;
}

void joinRules(ModRules& all, const ModRules& one) {
    for (size_t k = 0; k < all.size(); k++) {
        const ModRule& i = kModRuleInfos[k];
        if (i.kind == ModRule::Times) all[k] = std::clamp(all[k] * one[k], i.least, i.most);
        else if (one[k] != i.standard) all[k] = one[k];
    }
}

// The table of names that a function takes, read one name at a time.
struct Named {
    lua_State* l;
    int at;
    Named(lua_State* state, int index) : l(state), at(lua_absindex(state, index)) { luaL_checktype(l, at, LUA_TTABLE); }
    bool has(const char* name) const {
        const bool is = lua_getfield(l, at, name) != LUA_TNIL;
        lua_pop(l, 1);
        return is;
    }
    float number(const char* name, float missing, float least, float most) const {
        float r = missing;
        if (lua_getfield(l, at, name) != LUA_TNIL) {
            const double v = lua_tonumber(l, -1);
            if (!lua_isnumber(l, -1) || !std::isfinite(v)) luaL_error(l, "%s has to be a number", name);
            r = float(std::clamp(v, double(least), double(most)));
        }
        lua_pop(l, 1);
        return r;
    }
    bool flag(const char* name, bool missing = false) const {
        const bool r = lua_getfield(l, at, name) == LUA_TNIL ? missing : lua_toboolean(l, -1) != 0;
        lua_pop(l, 1);
        return r;
    }
    std::string text(const char* name) const {
        if (const int is = lua_getfield(l, at, name); is != LUA_TNIL && is != LUA_TSTRING) luaL_error(l, "%s has to be a text", name);
        size_t n = 0;
        const char* t = lua_tolstring(l, -1, &n);
        const std::string r = t ? std::string(t, n) : "";
        lua_pop(l, 1);
        return r;
    }
    std::optional<Vec3> point(const char* name) const {
        std::optional<Vec3> r;
        if (lua_getfield(l, at, name) == LUA_TTABLE) {
            const Named p(l, -1);
            constexpr float kFar = 1e7f;
            if (!p.has("x") || !p.has("y") || !p.has("z")) luaL_error(l, "%s needs x, y and z", name);
            r = {p.number("x", 0, -kFar, kFar), p.number("y", 0, -kFar, kFar), p.number("z", 0, -kFar, kFar)};
        } else if (!lua_isnil(l, -1)) luaL_error(l, "%s has to be a table with x, y and z", name);
        lua_pop(l, 1);
        return r;
    }
    // a name that is not one of these is a mistake of who wrote it
    void only(std::initializer_list<const char*> known) const {
        lua_pushnil(l);
        while (lua_next(l, at)) {
            const std::string name = lua_type(l, -2) == LUA_TSTRING ? lua_tostring(l, -2) : "a number";
            if (std::none_of(known.begin(), known.end(), [&](const char* k) { return name == k; })) luaL_error(l, "nobody knows what \"%s\" is here", name.c_str());
            lua_pop(l, 1);
        }
    }
};

struct ModApi {
    static ModScript& me(lua_State* l) { return **static_cast<ModScript**>(lua_getextraspace(l)); }

    static void* memory(void* who, void* was, size_t before, size_t after) {
        ModScript& m = *static_cast<ModScript*>(who);
        if (!was) before = 0;  // there it says the kind of what is made
        if (!after) {
            if (was) HeapFree(m.heap_, HEAP_NO_SERIALIZE, was);
            m.memory_ -= before;
            return nullptr;
        }
        if (after > before && m.memory_ + (after - before) > ModScript::kMemory) return nullptr;
        void* r = was ? HeapReAlloc(m.heap_, HEAP_NO_SERIALIZE, was, after) : HeapAlloc(m.heap_, HEAP_NO_SERIALIZE, after);
        if (r) m.memory_ += after - before;
        return r;
    }

    static void watch(lua_State* l, lua_Debug*) {
        if (seconds() >= me(l).until_) throw TookTooLong{};
    }

    static void needDraw(lua_State* l) {
        if (!me(l).drawing_) luaL_error(l, "draw only works inside on_draw");
    }
    static void paints(lua_State* l) {
        ModScript& m = me(l);
        needDraw(l);
        if (++m.paints_ > ModScript::kPaints) luaL_error(l, "more than %d drawings in one image", ModScript::kPaints);
    }

    // the name of a file of the mod, or an error
    static std::filesystem::path file(lua_State* l, const std::string& name) {
        const std::filesystem::path p = modPath(me(l).file.folder, name);
        if (p.empty()) luaL_error(l, "\"%s\" is not a file of the folder of the mod", name.c_str());
        return p;
    }

    static int print(lua_State* l) {
        std::string line;
        for (int k = 1, n = lua_gettop(l); k <= n; k++) {
            size_t size = 0;
            const char* t = luaL_tolstring(l, k, &size);
            line += (k > 1 ? "  " : "") + std::string(t, std::min<size_t>(size, 500));
            lua_pop(l, 1);
        }
        auto& log = me(l).log;
        log.push_back(line.substr(0, 1000));
        if (log.size() > 60) log.pop_front();
        return 0;
    }

    static bool load(lua_State* l, const std::filesystem::path& file, const std::string& name) {
        std::ifstream f(file, std::ios::binary);
        std::string code{std::istreambuf_iterator<char>(f), {}};
        if (!f) {
            lua_pushfstring(l, "%s could not be read", name.c_str());
            return false;
        }
        if (code.starts_with("\xEF\xBB\xBF")) code.erase(0, 3);
        return luaL_loadbufferx(l, code.data(), code.size(), ("@" + name).c_str(), "t") == LUA_OK;  // t: text, and never compiled code
    }

    static int include(lua_State* l) {
        const std::string name = words(l, 1);
        if (!load(l, file(l, name), name)) return lua_error(l);
        lua_call(l, 0, 1);
        return 1;
    }

    // game
    static int time(lua_State* l) { return lua_pushnumber(l, me(l).host_.time()), 1; }
    static int map(lua_State* l) { return lua_pushstring(l, me(l).host_.map().c_str()), 1; }
    static int say(lua_State* l) { return me(l).host_.say(me(l).file, words(l, 1).substr(0, 300)), 0; }
    static int score(lua_State* l) {
        const ModHost::Score s = me(l).host_.score();
        lua_newtable(l);
        set(l, "kills", double(s.kills));
        set(l, "deaths", double(s.deaths));
        set(l, "shots", double(s.shots));
        set(l, "hits", double(s.hits));
        set(l, "headshots", double(s.headshots));
        set(l, "accuracy", s.shots ? 100. * s.hits / s.shots : 0.);
        set(l, "seconds", s.seconds);
        return 1;
    }
    static int sees(lua_State* l) {
        const Vec3 a{real(l, 1), real(l, 2), real(l, 3)}, b{real(l, 4), real(l, 5), real(l, 6)};
        return lua_pushboolean(l, me(l).host_.clear(a, b)), 1;
    }
    static int onScreen(lua_State* l) {
        float x = 0, y = 0;
        if (!me(l).host_.onScreen({real(l, 1), real(l, 2), real(l, 3)}, x, y)) return lua_pushnil(l), 1;
        lua_pushnumber(l, x);
        lua_pushnumber(l, y);
        return 2;
    }

    // player
    static int player(lua_State* l) {
        const ModHost::Player p = me(l).host_.player();
        lua_newtable(l);
        place(l, p.pos);
        set(l, "health", double(p.health));
        set(l, "alive", p.alive);
        set(l, "on_ground", p.onGround);
        set(l, "vx", double(p.vel.x));
        set(l, "vy", double(p.vel.y));
        set(l, "vz", double(p.vel.z));
        set(l, "crouched", p.crouched);
        lua_newtable(l);
        place(l, p.drawn);
        lua_setfield(l, -2, "drawn");
        set(l, "aiming", double(p.aiming));
        set(l, "reloading", p.reloading);
        set(l, "reserve", double(p.reserve));
        set(l, "speed", double(std::sqrt(p.vel.x * p.vel.x + p.vel.y * p.vel.y)));
        set(l, "yaw", double(p.yaw * 57.2957795f));
        set(l, "pitch", double(p.pitch * 57.2957795f));
        set(l, "eye", double(p.eye));
        set(l, "recoil_yaw", double(p.recoilYaw));
        set(l, "recoil_pitch", double(p.recoilPitch));
        set(l, "spread", double(p.spread));
        set(l, "weapon", p.weapon);
        set(l, "ammo", double(p.ammo));
        set(l, "magazine", double(p.magazine));
        return 1;
    }
    static int setHealth(lua_State* l) { return me(l).host_.setHealth(real(l, 1)), 0; }
    static int hurt(lua_State* l) { return me(l).host_.hurt(std::clamp(real(l, 1), 0.f, 10000.f)), 0; }
    static int pushes(lua_State* l) { return me(l).host_.push({real(l, 1), real(l, 2), real(l, 3)}), 0; }
    static int teleport(lua_State* l) { return me(l).host_.teleport({real(l, 1), real(l, 2), real(l, 3)}), 0; }
    static void setRule(lua_State* l, size_t k, float v) { me(l).rules[k] = std::clamp(v, kModRuleInfos[k].least, kModRuleInfos[k].most); }
    static size_t ruleOf(lua_State* l) {
        const std::string name = words(l, 1);
        for (size_t k = 0; k < kModRules; k++)
            if (name == kModRuleInfos[k].name) return k;
        return size_t(luaL_error(l, "there is no rule called \"%s\"", name.c_str()));
    }
    static int ruleSet(lua_State* l) {
        const size_t k = ruleOf(l);
        if (lua_isnil(l, 2)) return me(l).rules[k] = kModRuleInfos[k].standard, 0;
        if (kModRuleInfos[k].kind == ModRule::Switch) {
            luaL_checktype(l, 2, LUA_TBOOLEAN);
            return me(l).rules[k] = lua_toboolean(l, 2) ? 1.f : 0.f, 0;
        }
        return setRule(l, k, real(l, 2)), 0;
    }
    static int ruleGet(lua_State* l) {
        const size_t k = ruleOf(l);
        if (kModRuleInfos[k].kind == ModRule::Switch) return lua_pushboolean(l, me(l).rules[k] > 0), 1;
        return push(l, double(me(l).rules[k])), 1;
    }
    static int ruleReset(lua_State* l) { return me(l).rules = standardRules(), 0; }

    // weapon
    static int weapons(lua_State* l) {
        const auto all = me(l).host_.weapons();
        lua_createtable(l, int(all.size()), 0);
        for (size_t k = 0; k < all.size(); k++) push(l, all[k]), lua_rawseti(l, -2, lua_Integer(k + 1));
        return 1;
    }
    static int give(lua_State* l) {
        const std::string name = words(l, 1);
        return lua_pushboolean(l, me(l).host_.giveWeapon(name)), 1;
    }
    static int ammo(lua_State* l) {
        const int a = lua_isnoneornil(l, 1) ? -1 : int(std::clamp(real(l, 1), 0.f, 999.f)), b = lua_isnoneornil(l, 2) ? -1 : int(std::clamp(real(l, 2), 0.f, 999.f));
        return me(l).host_.setAmmo(a, b), 0;
    }

    static std::string weaponAt(lua_State* l, int at) { return lua_isnoneornil(l, at) ? me(l).host_.player().weapon : words(l, at); }
    static int stats(lua_State* l) {
        const auto all = me(l).host_.stats(weaponAt(l, 1));
        if (all.empty()) return lua_pushnil(l), 1;
        lua_newtable(l);
        for (const auto& [name, v] : all)
            if (name == "automatic") set(l, name.c_str(), v > 0);
            else set(l, name.c_str(), std::round(double(v) * 1000) / 1000);
        return 1;
    }
    // the table is all that this mod changes in that weapon: another call begins from the numbers of the game
    static int change(lua_State* l) {
        ModScript& m = me(l);
        const std::string name = words(l, 1);
        if (m.host_.stats(name).empty()) return lua_pushboolean(l, false), 1;
        ModHost::Numbers to;
        if (!lua_isnoneornil(l, 2)) {
            luaL_checktype(l, 2, LUA_TTABLE);
            lua_pushnil(l);
            while (lua_next(l, 2)) {
                const std::string what = lua_type(l, -2) == LUA_TSTRING ? lua_tostring(l, -2) : "a number";
                if (!m.host_.changesStat(what)) luaL_error(l, "\"%s\" of a weapon cannot be changed", what.c_str());
                to[what] = lua_isboolean(l, -1) ? float(lua_toboolean(l, -1)) : real(l, -1);
                lua_pop(l, 1);
            }
        }
        return m.host_.changeStats(m.file, name, to), lua_pushboolean(l, true), 1;
    }
    static int shoot(lua_State* l) {
        ModHost::Shot s;
        s.from = point(l, 1);
        s.dir = point(l, 4);
        const float n = std::sqrt(dot(s.dir, s.dir));
        if (n < 1e-6f) luaL_argerror(l, 4, "a bullet needs a direction");
        s.dir = s.dir * (1 / n);
        if (!lua_isnoneornil(l, 7)) {
            const Named how(l, 7);
            how.only({"damage", "through", "weapon"});
            s.damage = how.number("damage", 1, 0, 1000);
            s.through = how.flag("through");
            s.weapon = how.text("weapon");
        }
        if (!me(l).host_.shoot(s)) luaL_error(l, "there is no weapon called \"%s\"", s.weapon.c_str());
        return 0;
    }

    // blocks
    static int block(lua_State* l) {
        ModScript& m = me(l);
        const int id = lua_istable(l, 1) ? 0 : int(luaL_checkinteger(l, 1)), at = id ? 2 : 1;
        ModHost::Block b;
        if (id) {
            const ModHost::Block* now = m.host_.blockOf(m.file, id);
            if (!now) return lua_pushnil(l), 1;
            b = *now;
        }
        const Named how(l, at);
        how.only({"x", "y", "z", "yaw", "pitch", "roll", "place", "width", "depth", "height", "color", "glow", "hidden", "stops"});
        constexpr float kFar = 1e6f, kLarge = 20000;
        if (how.has("place")) lua_getfield(l, at, "place"), b.place = placeAt(l, lua_gettop(l)), lua_pop(l, 1);
        else if (how.has("yaw") || how.has("pitch") || how.has("roll")) b.place = placeOf({b.place[12], b.place[13], b.place[14]}, how.number("yaw", 0, -36000, 36000), how.number("pitch", 0, -36000, 36000), how.number("roll", 0, -36000, 36000), 1);
        b.place[12] = how.number("x", b.place[12], -kFar, kFar);
        b.place[13] = how.number("y", b.place[13], -kFar, kFar);
        b.place[14] = how.number("z", b.place[14], -kFar, kFar);
        b.size = {how.number("width", b.size.x, 1, kLarge), how.number("depth", b.size.y, 1, kLarge), how.number("height", b.size.z, 1, kLarge)};
        b.glow = how.number("glow", b.glow, 0, 50);
        b.hidden = how.flag("hidden", b.hidden);
        if (const std::string c = how.text("color"); !c.empty()) b.color = lightOf(colorOf(l, c));
        if (const std::string s = how.text("stops"); !s.empty()) {
            if (s != "everything" && s != "people" && s != "bullets" && s != "nothing") luaL_error(l, "a block stops everything, people, bullets or nothing");
            b.stops = s == "people" ? b.People : s == "bullets" ? b.Bullets : s == "nothing" ? b.Nothing : b.Everything;
        }
        const int made = m.host_.block(m.file, id, b);
        if (!made) luaL_error(l, "more than %d blocks", ModHost::kBlocks);
        return lua_pushinteger(l, made), 1;
    }
    static int dropBlock(lua_State* l) { return me(l).host_.dropBlock(me(l).file, int(luaL_checkinteger(l, 1))), 0; }

    // camera
    static int view(lua_State* l) {
        const ModHost::View v = me(l).host_.view();
        lua_newtable(l);
        place(l, v.eye);
        set(l, "yaw", double(v.yaw * 57.2957795f));
        set(l, "pitch", double(v.pitch * 57.2957795f));
        return 1;
    }
    static int setView(lua_State* l) {
        const ModHost::View v{{real(l, 1), real(l, 2), real(l, 3)}, real(l, 4) / 57.2957795f, std::clamp(real(l, 5), -89.f, 89.f) / 57.2957795f,
            lua_isnoneornil(l, 6) ? 0.f : std::clamp(real(l, 6), 30.f, 150.f)};
        return me(l).host_.setView(&v), me(l).views_ = true, 0;
    }
    static int freeView(lua_State* l) { return me(l).host_.setView(nullptr), me(l).views_ = false, 0; }
    static int shake(lua_State* l) { return me(l).host_.shake(std::clamp(real(l, 1), 0.f, 10.f)), 0; }

    // world
    static int ray(lua_State* l) {
        const Vec3 a{real(l, 1), real(l, 2), real(l, 3)}, b{real(l, 4), real(l, 5), real(l, 6)};
        const ModHost::Ray r = me(l).host_.ray(a, b, lua_toboolean(l, 7) != 0);
        if (!r.found) return lua_pushnil(l), 1;
        lua_newtable(l);
        place(l, r.at);
        set(l, "nx", double(r.normal.x));
        set(l, "ny", double(r.normal.y));
        set(l, "nz", double(r.normal.z));
        const Vec3 d = r.at - a;
        set(l, "distance", double(std::sqrt(dot(d, d))));
        return 1;
    }
    static int touch(lua_State* l) {
        const ModHost::Touch t = me(l).host_.touch({real(l, 1), real(l, 2), real(l, 3)}, std::clamp(real(l, 4), 1.f, 300.f), std::clamp(real(l, 5), 2.f, 1000.f));
        if (!t.found) return lua_pushnil(l), 1;
        // the numbers alone: who moves something asks this many times in each step, and a table each time is slow
        for (const float v : {t.depth, t.normal.x, t.normal.y, t.normal.z}) lua_pushnumber(l, v);
        return 4;
    }

    // Places: where something is and how it is turned, as a list of 12 numbers: its front, its right and its up, and the point.
    static constexpr int kPlace = 12;
    static void pushPlace(lua_State* l, const Matrix& m) {
        lua_createtable(l, kPlace, 0);
        for (int k = 0; k < kPlace; k++) lua_pushnumber(l, m[size_t(k / 3 * 4 + k % 3)]), lua_rawseti(l, -2, k + 1);
    }
    static Matrix placeAt(lua_State* l, int at) {
        luaL_checktype(l, at, LUA_TTABLE);
        Matrix m{};
        m[15] = 1;
        for (int k = 0; k < kPlace; k++) {
            lua_rawgeti(l, at, k + 1);
            const double v = lua_tonumber(l, -1);
            if (!lua_isnumber(l, -1) || !std::isfinite(v) || std::abs(v) > 1e7) luaL_argerror(l, at, "not a place: they are made by place.at");
            m[size_t(k / 3 * 4 + k % 3)] = float(v);
            lua_pop(l, 1);
        }
        return m;
    }
    static Matrix movedTo(const Vec3& p) { return {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, p.x, p.y, p.z, 1}; }
    static Vec3 lightOf(unsigned c) {
        const auto light = [&](int shift) { return std::pow(float(c >> shift & 255) / 255, 2.2f); };
        return {light(24), light(16), light(8)};
    }
    static int placeNew(lua_State* l) { return pushPlace(l, placeOf(point(l, 1), real(l, 4, 0), real(l, 5, 0), real(l, 6, 0), real(l, 7, 1))), 1; }
    static Matrix placeOf(const Vec3& p, float yaw, float pitch, float roll, float size) {
        yaw /= 57.2957795f, pitch /= 57.2957795f, roll /= 57.2957795f;
        const float cy = std::cos(yaw), sy = std::sin(yaw), cp = std::cos(pitch), sp = std::sin(pitch), cr = std::cos(roll), sr = std::sin(roll);
        const Matrix rolls{size, 0, 0, 0, 0, cr * size, -sr * size, 0, 0, sr * size, cr * size, 0, 0, 0, 0, 1}, rises{cp, 0, sp, 0, 0, 1, 0, 0, -sp, 0, cp, 0, 0, 0, 0, 1},
            turns{cy, sy, 0, 0, -sy, cy, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
        return rolls * rises * turns * movedTo(p);
    }
    static int placeJoin(lua_State* l) {
        Matrix m = placeAt(l, 1);
        for (int k = 2, n = lua_gettop(l); k <= n; k++) m = m * placeAt(l, k);
        return pushPlace(l, m), 1;
    }
    static int placeInverse(lua_State* l) { return pushPlace(l, rigidInverse(placeAt(l, 1))), 1; }
    static int placePoint(lua_State* l) {
        const Vec3 p = transformPoint({real(l, 2), real(l, 3), real(l, 4)}, placeAt(l, 1));
        for (const float v : {p.x, p.y, p.z}) lua_pushnumber(l, v);
        return 3;
    }
    // turned around a line through a point; from front to right when the line goes up
    static int placeAround(lua_State* l) {
        const Vec3 at{real(l, 1), real(l, 2), real(l, 3)};
        Vec3 k{real(l, 4), real(l, 5), real(l, 6)};
        const float n = std::sqrt(dot(k, k)), g = real(l, 7) / 57.2957795f, c = std::cos(g), s = std::sin(g), o = 1 - c;
        if (n < 1e-6f) luaL_argerror(l, 4, "the line needs a direction");
        k = k * (1 / n);
        const Matrix turns{c + k.x * k.x * o, k.x * k.y * o + k.z * s, k.x * k.z * o - k.y * s, 0, k.x * k.y * o - k.z * s, c + k.y * k.y * o, k.y * k.z * o + k.x * s, 0,
            k.x * k.z * o + k.y * s, k.y * k.z * o - k.x * s, c + k.z * k.z * o, 0, 0, 0, 0, 1};
        return pushPlace(l, movedTo(at * -1) * turns * movedTo(at)), 1;
    }

    // 3D models
    static int mesh(lua_State* l) {
        needDraw(l);
        ModScript& m = me(l);
        if (++m.meshes_ > ModScript::kMeshes) luaL_error(l, "more than %d models in one image", ModScript::kMeshes);
        const std::string name = words(l, 1);
        const Matrix place = placeAt(l, 2);
        ModLook look;
        if (!lua_isnoneornil(l, 3)) {
            luaL_checktype(l, 3, LUA_TTABLE);
            if (lua_getfield(l, 3, "part") == LUA_TSTRING) look.part = lua_tostring(l, -1);
            if (lua_getfield(l, 3, "on") == LUA_TSTRING) {
                const std::string on = lua_tostring(l, -1);
                if (on != "eyes" && on != "weapon") luaL_error(l, "on can only be eyes or weapon");
                look.on = on == "eyes" ? ModLook::Eyes : ModLook::Weapon;
            }
            if (lua_getfield(l, 3, "color") == LUA_TSTRING) {
                const unsigned c = colorOf(l, lua_tostring(l, -1));
                look.tint = lightOf(c);
            }
            if (lua_getfield(l, 3, "glow") == LUA_TTABLE) {
                lua_pushnil(l);
                while (lua_next(l, -2)) {
                    if (lua_type(l, -2) != LUA_TSTRING || !lua_isnumber(l, -1)) luaL_error(l, "glow is a table such as { lamp = 2 }");
                    if (look.glow.size() < 32) look.glow.emplace_back(lua_tostring(l, -2), float(std::clamp(lua_tonumber(l, -1), 0., 50.)));
                    lua_pop(l, 1);
                }
            }
            lua_settop(l, 3);
        }
        const double from = seconds();
        const std::string why = m.host_.mesh(m.file, name, file(l, name), place, look);
        m.until_ += seconds() - from;  // reading a large one the first time is not the fault of the code
        if (!why.empty()) luaL_error(l, "%s: %s", name.c_str(), why.c_str());
        return 0;
    }
    static int shadow(lua_State* l) {
        needDraw(l);
        ModScript& m = me(l);
        if (++m.meshes_ > ModScript::kMeshes) luaL_error(l, "more than %d models in one image", ModScript::kMeshes);
        return m.host_.shadow(placeAt(l, 1), std::clamp(real(l, 2, 1), 0.f, 1.f)), 0;
    }

    // Points of things and little blocks
    static Vec3 point(lua_State* l, int at) { return {real(l, at), real(l, at + 1), real(l, at + 2)}; }
    static std::shared_ptr<ModHost::Points> held(lua_State* l, int at) {
        const int* id = static_cast<const int*>(luaL_checkudata(l, at, "model"));
        const auto p = me(l).points_.find(*id);
        if (p == me(l).points_.end()) luaL_argerror(l, at, "this model is gone");
        return p->second;
    }
    static int letGo(lua_State* l) { return me(l).points_.erase(*static_cast<const int*>(luaL_checkudata(l, 1, "model"))), 0; }
    static int points(lua_State* l) {
        constexpr size_t kHeld = 16;
        ModScript& m = me(l);
        ModHost::PointSource from;
        const std::string kind = words(l, 1);
        if (kind == "bot" || kind == "object") from.kind = kind == "bot" ? from.Bot : from.Object, from.id = int(luaL_checkinteger(l, 2));
        else if (kind == "weapon") from.kind = from.Weapon, from.name = words(l, 2);
        else if (kind != "player") luaL_error(l, "there are points of a player, bot, object or weapon, and not of \"%s\"", kind.c_str());
        if (m.points_.size() >= kHeld) lua_gc(l, LUA_GCCOLLECT);  // the ones it no longer uses
        if (m.points_.size() >= kHeld) luaL_error(l, "a mod holds the points of up to %d things", int(kHeld));
        std::shared_ptr<ModHost::Points> p;
        const double since = seconds();
        const int done = m.host_.points(m.file, from, p);
        m.until_ += seconds() - since;
        if (done < 0) return lua_pushboolean(l, 0), 1;
        if (!done || !p) return lua_pushnil(l), 1;
        const int n = int(p->list.size());
        lua_newtable(l);
        set(l, "count", double(n));
        set(l, "width", double(p->size.x));
        set(l, "depth", double(p->size.y));
        set(l, "height", double(p->size.z));
        const auto list = [&](const char* name, auto value) {
            float* o = lists::push(l, n);
            for (int i = 0; i < n; i++) o[i] = value(p->list[size_t(i)]);
            lua_setfield(l, -2, name);
        };
        list("x", [](const SkinPoint& s) { return s.p.x; });
        list("y", [](const SkinPoint& s) { return s.p.y; });
        list("z", [](const SkinPoint& s) { return s.p.z; });
        list("size", [](const SkinPoint& s) { return s.size; });
        *static_cast<int*>(lua_newuserdatauv(l, sizeof(int), 0)) = m.nextPoints_;
        m.points_[m.nextPoints_++] = std::move(p);
        if (luaL_newmetatable(l, "model")) {
            lua_pushcfunction(l, letGo);
            lua_setfield(l, -2, "__gc");
            lua_pushboolean(l, false);
            lua_setfield(l, -2, "__metatable");
        }
        lua_setmetatable(l, -2);
        lua_setfield(l, -2, "model");
        return 1;
    }
    static int posed(lua_State* l) {
        needDraw(l);
        const auto p = held(l, 1);
        std::vector<ModHost::Spot> at;
        if (!me(l).host_.onBody(*p, std::clamp(real(l, 2, 0), 0.f, 1.f), at)) return 0;
        const int n = int(at.size());
        float* o[7];
        for (float*& k : o) k = lists::push(l, n);
        for (int i = 0; i < n; i++) {
            const ModHost::Spot& s = at[size_t(i)];
            o[0][i] = s.p.x, o[1][i] = s.p.y, o[2][i] = s.p.z, o[3][i] = s.q.x, o[4][i] = s.q.y, o[5][i] = s.q.z, o[6][i] = s.q.w;
        }
        return 7;
    }
    static int pieces(lua_State* l) {
        needDraw(l);
        luaL_checktype(l, 1, LUA_TTABLE);
        ModScript& m = me(l);
        ModHost::Pieces r;
        if (lua_getfield(l, 1, "model") != LUA_TNIL) r.model = held(l, -1);
        int n = -1;
        // each one is a list, or the same number for all; what is given stays on the stack while it is read
        struct Many { const float* v; float all; } f[13];
        constexpr const char* kNames[13] = {"x", "y", "z", "size", "qx", "qy", "qz", "qw", "glow", "shade", "r", "g", "b"};
        constexpr float kMissing[13] = {0, 0, 0, 1, 0, 0, 0, 1, 0, 1, 1, 1, 1};
        luaL_checkstack(l, 20, nullptr);
        for (int k = 0; k < 13; k++) {
            lua_getfield(l, 1, kNames[k]);
            int many = 0;
            f[k] = {lists::at(l, -1, many), kMissing[k]};
            if (f[k].v) {
                if (n >= 0 && many != n) luaL_error(l, "%s has %d numbers, and the ones before it %d", kNames[k], many, n);
                n = many;
            } else if (!lua_isnil(l, -1)) f[k].all = real(l, -1);
        }
        if (n < 0) luaL_error(l, "at least one of x, y and z has to be a list");
        if (r.model && size_t(n) != r.model->list.size()) luaL_error(l, "the model has %d points, and there are %d pieces", int(r.model->list.size()), n);
        if (n > ModScript::kPieces || (m.pieces_ += n) > ModScript::kManyPieces) luaL_error(l, "more than %d pieces at once, or %d in one image", ModScript::kPieces, ModScript::kManyPieces);
        const auto light = [&](const char* name, Vec3& to) {
            const bool has = lua_getfield(l, 1, name) == LUA_TSTRING;
            if (has) {
                const unsigned c = colorOf(l, lua_tostring(l, -1));
                to = lightOf(c);
            }
            lua_pop(l, 1);
        };
        Vec3 tint{1, 1, 1};
        light("glow_color", r.light);
        light("color", tint);
        lua_getfield(l, 1, "glass");
        r.glass = lua_toboolean(l, -1);
        lua_getfield(l, 1, "strong");
        r.strong = lua_isnil(l, -1) ? .34f : std::clamp(real(l, -1), 0.f, 1.f);
        lua_getfield(l, 1, "clear");
        r.clear = lua_isnil(l, -1) ? 0 : std::clamp(real(l, -1), 0.f, 1000.f);
        r.list.resize(size_t(n));
        const auto at = [&](int k, int i) { const float v = f[k].v ? f[k].v[i] : f[k].all; return std::isfinite(v) ? std::clamp(v, -1e7f, 1e7f) : 0.f; };
        for (int i = 0; i < n; i++) {
            ModHost::Piece& p = r.list[size_t(i)];
            p.p = {at(0, i), at(1, i), at(2, i)};
            p.size = std::max(0.f, at(3, i));
            p.q = {at(4, i), at(5, i), at(6, i), at(7, i)};
            p.glow = at(8, i);
            p.shade = at(9, i);
            p.color = {at(10, i) * tint.x, at(11, i) * tint.y, at(12, i) * tint.z};
            if (r.model) p.u = r.model->list[size_t(i)].u, p.v = r.model->list[size_t(i)].v;
        }
        return m.host_.pieces(std::move(r)), 0;
    }
    static int whole(lua_State* l) {
        needDraw(l);
        if (!me(l).host_.whole(held(l, 1), point(l, 2))) luaL_argerror(l, 1, "only an object or a weapon can be drawn whole");
        return 0;
    }
    // many lines at once
    static int rays(lua_State* l) {
        ModScript& m = me(l);
        int n = 0;
        const float* v[7];
        for (int k = 0; k < 7; k++) {
            int many = 0;
            v[k] = lists::at(l, k + 1, many);
            if (k == 6 && lua_isnoneornil(l, 7)) break;
            if (!v[k]) luaL_argerror(l, k + 1, "a list was expected");
            if (k && many != n) luaL_error(l, "the lists have different lengths, %d and %d", n, many);
            n = many;
        }
        float* o[4];
        for (float*& k : o) k = lists::push(l, n);
        for (int i = 0; i < n; i++) {
            o[0][i] = 1, o[1][i] = o[2][i] = o[3][i] = 0;
            if (v[6] && v[6][i] == 0) continue;
            if (!(i & 63) && seconds() > m.until_) throw TookTooLong{};
            const Vec3 a{v[0][i], v[1][i], v[2][i]}, b{v[3][i], v[4][i], v[5][i]}, d = b - a;
            const float whole = dot(d, d);
            if (!(whole > 0 && whole < 1e12f) || !std::isfinite(dot(a, a))) continue;
            const ModHost::Ray r = m.host_.ray(a, b, false);
            if (!r.found) continue;
            o[0][i] = std::clamp(dot(r.at - a, d) / whole, 0.f, 1.f), o[1][i] = r.normal.x, o[2][i] = r.normal.y, o[3][i] = r.normal.z;
        }
        return 4;
    }
    static int object(lua_State* l) {
        ModScript& m = me(l);
        const double since = seconds();
        const ModHost::Object o = m.host_.object(point(l, 1), point(l, 4));
        m.until_ += seconds() - since;  // the first look at each one reads it
        if (o.id < 0) return lua_pushnil(l), 1;
        lua_newtable(l);
        set(l, "id", double(o.id));
        place(l, o.at);
        set(l, "width", double(o.size.x));
        set(l, "depth", double(o.size.y));
        set(l, "height", double(o.size.z));
        return 1;
    }
    static int doubting(lua_State* l) { return lua_pushinteger(l, me(l).host_.doubting()), 1; }

    static int drive(lua_State* l) {
        return me(l).host_.drive({real(l, 1), real(l, 2), real(l, 3)}, {real(l, 4, 0), real(l, 5, 0), real(l, 6, 0)}, lua_isnoneornil(l, 7) || lua_toboolean(l, 7)), 0;
    }
    static int between(lua_State* l) { return lua_pushnumber(l, me(l).host_.between()), 1; }
    static int pose(lua_State* l) {
        needDraw(l);
        const Matrix place = placeAt(l, 1);
        luaL_checktype(l, 2, LUA_TTABLE);
        const auto point = [&](const char* name, Vec3 missing) {
            if (lua_getfield(l, 2, name) == LUA_TTABLE) {
                float v[3]{};
                for (int k = 0; k < 3; k++) {
                    lua_rawgeti(l, -1, k + 1);
                    v[k] = real(l, -1);
                    lua_pop(l, 1);
                }
                missing = {v[0], v[1], v[2]};
            } else if (!lua_isnil(l, -1)) luaL_error(l, "%s has to be a point {x, y, z}", name);
            lua_pop(l, 1);
            return missing;
        };
        const auto angle = [&](const char* name) {
            lua_getfield(l, 2, name);
            const float r = lua_isnil(l, -1) ? 0 : std::clamp(real(l, -1), -120.f, 120.f) / 57.2957795f;
            lua_pop(l, 1);
            return r;
        };
        ModPose p;
        p.seat = point("seat", {0, 0, 80});
        p.hand[0] = point("left_hand", p.seat + Vec3{45, -25, 20});
        p.hand[1] = point("right_hand", p.seat + Vec3{45, 25, 20});
        p.along[0] = point("left_grip", {0, -1, 0});
        p.along[1] = point("right_grip", {0, 1, 0});
        p.foot[0] = point("left_foot", p.seat + Vec3{0, -23, -42});
        p.foot[1] = point("right_foot", p.seat + Vec3{0, 23, -42});
        p.bend = angle("bend");
        p.side = angle("side");
        p.look = angle("look");
        p.nod = angle("nod");
        return me(l).host_.pose(place, p), 0;
    }

    static int effect(lua_State* l) {
        const std::string kind = words(l, 1);
        if (kind != "blood" && kind != "sparks") luaL_error(l, "the effects are blood and sparks, and not \"%s\"", kind.c_str());
        return me(l).host_.effect(kind == "blood", {real(l, 2), real(l, 3), real(l, 4)}), 0;
    }
    static int soundAt(lua_State* l) {
        const std::string name = words(l, 1);
        const Vec3 at{real(l, 2), real(l, 3), real(l, 4)};
        if (!me(l).host_.soundAt(me(l).file, file(l, name), at, std::clamp(real(l, 5, 1), 0.f, 2.f))) luaL_error(l, "%s could not be played: it has to be a WAV of 16 bits", name.c_str());
        return 0;
    }
    // hurts the bots around, less the farther they are and nobody behind a wall; how many it got
    static int explode(lua_State* l) {
        const Vec3 at{real(l, 1), real(l, 2), real(l, 3)};
        const float radius = std::clamp(real(l, 4), 1.f, 10000.f), damage = std::clamp(real(l, 5), 0.f, 1000.f);
        ModHost& h = me(l).host_;
        int got = 0;
        for (const ModHost::Bot& b : h.bots()) {
            const Vec3 chest = b.pos + Vec3{0, 0, 100}, d = chest - at;
            const float away = std::sqrt(dot(d, d));
            if (away >= radius || !h.clear(at, chest)) continue;
            h.hurtBot(b.id, damage * (1 - .7f * away / radius));
            got++;
        }
        return lua_pushinteger(l, got), 1;
    }

    // In the map, seen by the camera. Lines are cut in pieces, and the ones behind something are left out.
    static bool seen(ModHost& h, const Vec3& eye, const Vec3& p) {
        const Vec3 d = eye - p;
        const float n = std::sqrt(dot(d, d));
        return n < 8 || h.clear(eye, p + d * (4 / n));
    }
    static void worldLine(lua_State* l, const Vec3& a, const Vec3& b, const ModPaint& p, int pieces) {
        ModHost& h = me(l).host_;
        const Vec3 eye = h.view().eye, d = b - a;
        for (int k = 0; k < pieces; k++) {
            const Vec3 from = a + d * (float(k) / float(pieces)), to = a + d * (float(k + 1) / float(pieces));
            float x = 0, y = 0, x2 = 0, y2 = 0;
            if (!h.onScreen(from, x, y) || !h.onScreen(to, x2, y2) || (!p.through && !seen(h, eye, (from + to) * .5f))) continue;
            paints(l);
            h.line(x, y, x2, y2, p);
        }
    }
    static int worldLine(lua_State* l) {
        needDraw(l);
        const Vec3 a{real(l, 1), real(l, 2), real(l, 3)}, b{real(l, 4), real(l, 5), real(l, 6)}, d = b - a;
        return worldLine(l, a, b, paint(l, 7), std::clamp(int(std::sqrt(dot(d, d)) / 120) + 1, 1, 24)), 0;
    }
    static int worldRing(lua_State* l) {
        needDraw(l);
        const Vec3 c{real(l, 1), real(l, 2), real(l, 3)};
        const float r = std::clamp(real(l, 4), 0.f, 10000.f);
        const ModPaint p = paint(l, 5);
        constexpr int kSides = 32;
        for (int k = 0; k < kSides; k++) {
            const float a = float(k) * 6.2831853f / kSides, b = float(k + 1) * 6.2831853f / kSides;
            worldLine(l, c + Vec3{std::cos(a) * r, std::sin(a) * r, 0}, c + Vec3{std::cos(b) * r, std::sin(b) * r, 0}, p, 1);
        }
        return 0;
    }
    static int worldBox(lua_State* l) {
        needDraw(l);
        const Vec3 a{real(l, 1), real(l, 2), real(l, 3)}, b{real(l, 4), real(l, 5), real(l, 6)};
        const ModPaint p = paint(l, 7);
        const auto corner = [&](int k) { return Vec3{k & 1 ? b.x : a.x, k & 2 ? b.y : a.y, k & 4 ? b.z : a.z}; };
        for (int k = 0; k < 8; k++)
            for (const int side : {1, 2, 4})
                if (!(k & side)) worldLine(l, corner(k), corner(k | side), p, 6);
        return 0;
    }
    static int worldText(lua_State* l) {
        needDraw(l);
        const std::string t = words(l, 1).substr(0, 500);
        const Vec3 at{real(l, 2), real(l, 3), real(l, 4)};
        ModPaint p = paint(l, 5);
        if (lua_isnoneornil(l, 5) || lua_getfield(l, 5, "align") == LUA_TNIL) p.align = 1;
        ModHost& h = me(l).host_;
        float x = 0, y = 0;
        const bool is = h.onScreen(at, x, y) && (p.through || seen(h, h.view().eye, at));
        if (is) paints(l), h.text(t, x, y, p);
        return lua_pushboolean(l, is), 1;
    }

    // util
    static void encode(lua_State* l, int at, std::string& to, int deep) {
        if (deep > 20 || to.size() > ModScript::kTextSaved * 4) luaL_error(l, "the table is too large, or has itself inside");
        luaL_checkstack(l, 6, "table");
        const auto text = [&](const std::string& t) {
            to += '"';
            for (const char c : t) {
                if (c == '"' || c == '\\') to += '\\', to += c;
                else if (c == '\n') to += "\\n";
                else if (c == '\t') to += "\\t";
                else if (static_cast<unsigned char>(c) < 32) to += ' ';
                else to += c;
            }
            to += '"';
        };
        switch (lua_type(l, at)) {
            case LUA_TNIL: to += "null"; return;
            case LUA_TBOOLEAN: to += lua_toboolean(l, at) ? "true" : "false"; return;
            case LUA_TNUMBER: {
                if (!std::isfinite(lua_tonumber(l, at))) luaL_error(l, "a broken number cannot be written");
                char n[40];
                lua_isinteger(l, at) ? std::snprintf(n, sizeof n, "%lld", static_cast<long long>(lua_tointeger(l, at))) : std::snprintf(n, sizeof n, "%.15g", lua_tonumber(l, at));
                to += n;
                return;
            }
            case LUA_TSTRING: text(words(l, at)); return;
            case LUA_TTABLE: break;
            default: luaL_error(l, "a %s cannot be written", luaL_typename(l, at));
        }
        at = lua_absindex(l, at);
        const lua_Integer n = lua_Integer(lua_rawlen(l, at));
        bool first = true;
        if (n > 0) {  // a list
            to += '[';
            for (lua_Integer k = 1; k <= n; k++) {
                if (!std::exchange(first, false)) to += ',';
                lua_rawgeti(l, at, k);
                encode(l, -1, to, deep + 1);
                lua_pop(l, 1);
            }
            to += ']';
            return;
        }
        to += '{';
        lua_pushnil(l);
        while (lua_next(l, at)) {
            if (!std::exchange(first, false)) to += ',';
            lua_pushvalue(l, -2);
            text(words(l, -1));
            lua_pop(l, 1);
            to += ':';
            encode(l, -1, to, deep + 1);
            lua_pop(l, 1);
        }
        to += '}';
    }
    struct Reader {
        const std::string& t;
        size_t p = 0;
        void blank() { while (p < t.size() && std::strchr(" \t\r\n", t[p])) p++; }
        bool take(char c) { return blank(), p < t.size() && t[p] == c ? p++, true : false; }
    };
    static std::string text(lua_State* l, Reader& r) {
        std::string s;
        if (!r.take('"')) luaL_error(l, "not a text of util.encode, at letter %d", int(r.p + 1));
        for (; r.p < r.t.size() && r.t[r.p] != '"'; r.p++) {
            char c = r.t[r.p];
            if (c == '\\' && r.p + 1 < r.t.size()) c = r.t[++r.p], c = c == 'n' ? '\n' : c == 't' ? '\t' : c;
            s += c;
        }
        r.p++;
        return s;
    }
    static void decode(lua_State* l, Reader& r, int deep) {
        if (deep > 20) luaL_error(l, "too many tables inside others");
        luaL_checkstack(l, 6, "table");
        r.blank();
        const auto word = [&](const char* w) { return r.t.compare(r.p, std::strlen(w), w) == 0 ? r.p += std::strlen(w), true : false; };
        if (r.take('[')) {
            lua_newtable(l);
            for (lua_Integer k = 1; !r.take(']'); k++) {
                if (k > 1 && !r.take(',')) luaL_error(l, "a comma is missing at letter %d", int(r.p + 1));
                decode(l, r, deep + 1);
                lua_rawseti(l, -2, k);
            }
        } else if (r.take('{')) {
            lua_newtable(l);
            for (bool first = true; !r.take('}'); first = false) {
                if (!first && !r.take(',')) luaL_error(l, "a comma is missing at letter %d", int(r.p + 1));
                push(l, text(l, r));
                if (!r.take(':')) luaL_error(l, "a colon is missing at letter %d", int(r.p + 1));
                decode(l, r, deep + 1);
                lua_rawset(l, -3);
            }
        } else if (r.p < r.t.size() && r.t[r.p] == '"') push(l, text(l, r));
        else if (word("true")) lua_pushboolean(l, 1);
        else if (word("false")) lua_pushboolean(l, 0);
        else if (word("null")) lua_pushnil(l);
        else {
            char* end = nullptr;
            const double v = std::strtod(r.t.c_str() + r.p, &end);
            const size_t n = size_t(end - (r.t.c_str() + r.p));
            if (!n || !std::isfinite(v)) luaL_error(l, "not a text of util.encode, at letter %d", int(r.p + 1));
            r.p += n;
            push(l, v);
        }
    }
    static int encode(lua_State* l) {
        luaL_checkany(l, 1);
        std::string t;
        encode(l, 1, t, 0);
        return push(l, t), 1;
    }
    static int decode(lua_State* l) {
        const std::string t = words(l, 1);
        Reader r{t};
        return decode(l, r, 0), 1;
    }
    static int readText(lua_State* l) {
        const std::string name = words(l, 1);
        std::ifstream f(file(l, name), std::ios::binary);
        if (!f) return lua_pushnil(l), 1;
        std::string t(1 << 20, 0);
        f.read(t.data(), std::streamsize(t.size()));
        t.resize(size_t(f.gcount()));
        return push(l, t), 1;
    }
    static int date(lua_State* l) {
        const std::time_t now = std::time(nullptr);
        std::tm d{};
        localtime_s(&d, &now);
        lua_newtable(l);
        for (const auto& [n, v] : {std::pair{"year", d.tm_year + 1900}, {"month", d.tm_mon + 1}, {"day", d.tm_mday}, {"weekday", d.tm_wday + 1}, {"hour", d.tm_hour}, {"minute", d.tm_min}, {"second", d.tm_sec}})
            set(l, n, double(v));
        return 1;
    }
    static int fps(lua_State* l) { return lua_pushnumber(l, me(l).host_.fps()), 1; }
    static int restart(lua_State* l) { return me(l).host_.restart(), 0; }
    static int send(lua_State* l) {
        const std::string name = words(l, 1);
        ModValue v = true;
        if (lua_type(l, 2) == LUA_TNUMBER) v = double(lua_tonumber(l, 2));
        else if (lua_type(l, 2) == LUA_TBOOLEAN) v = lua_toboolean(l, 2) != 0;
        else if (!lua_isnoneornil(l, 2)) v = words(l, 2).substr(0, ModScript::kTextSaved);
        return me(l).host_.send(me(l).file, name, v), 0;
    }

    // windows of the mod: a pointer, and what can be clicked with it
    static int cursor(lua_State* l) {
        ModScript& m = me(l);
        if (lua_isnone(l, 1)) {
            if (!m.cursor_) return lua_pushnil(l), 1;
            lua_pushnumber(l, m.cursorX_);
            lua_pushnumber(l, m.cursorY_);
            return 2;
        }
        luaL_checktype(l, 1, LUA_TBOOLEAN);
        const bool on = lua_toboolean(l, 1) != 0;
        if (on && !m.cursor_) m.cursorX_ = m.host_.width() / 2, m.cursorY_ = 540;
        return m.cursor_ = m.grabs = on, 0;
    }
    static bool over(const ModScript& m, float x, float y, float w, float h) { return m.cursor_ && m.cursorX_ >= x && m.cursorX_ < x + w && m.cursorY_ >= y && m.cursorY_ < y + h; }
    static ModPaint ink(unsigned color, float size = 12, int align = 0, const char* font = "medium") {
        ModPaint p;
        p.color = color;
        p.size = size;
        p.align = align;
        p.font = font;
        return p;
    }
    static ModPaint edge(unsigned color) {
        ModPaint p = ink(color);
        p.thick = 1.5f;
        return p;
    }
    static int panel(lua_State* l) {
        paints(l);
        ModHost& h = me(l).host_;
        const std::string t = words(l, 1);
        const float x = real(l, 2), y = real(l, 3), w = real(l, 4), tall = real(l, 5);
        h.rect(x, y, w, tall, ink(0x161C23EB));
        h.rect(x, y, w, tall, edge(0xFFFFFF30));
        h.rect(x, y, w, 3, ink(0x5FEEB7FF));
        h.text(t, x + 20, y + 32, ink(0xFFFFFFFF, 18, 0, "title"));
        return 0;
    }
    static int button(lua_State* l) {
        paints(l);
        ModScript& m = me(l);
        const std::string t = words(l, 1);
        const float x = real(l, 2), y = real(l, 3), w = real(l, 4), tall = real(l, 5, 40);
        const bool is = over(m, x, y, w, tall);
        m.host_.rect(x, y, w, tall, ink(is ? 0xFFFFFF48 : 0xFFFFFF20));
        m.host_.rect(x, y, w, tall, edge(is ? 0xFFFFFFC0 : 0xFFFFFF50));
        m.host_.text(t, x + w / 2, y + tall / 2, ink(0xFFFFFFFF, 11, 1));
        const bool hit = is && m.clicks_;
        if (hit) m.clicks_ = false, m.host_.cue("click");
        return lua_pushboolean(l, hit), 1;
    }
    static int toggle(lua_State* l) {
        paints(l);
        ModScript& m = me(l);
        const std::string t = words(l, 1);
        const float x = real(l, 2), y = real(l, 3), w = real(l, 4);
        bool on = lua_toboolean(l, 5) != 0;
        const bool is = over(m, x, y, w, 36);
        if (is && m.clicks_) on = !on, m.clicks_ = false, m.host_.cue("click");
        m.host_.rect(x, y, w, 36, ink(is ? 0xFFFFFF28 : 0xFFFFFF12));
        m.host_.text(t, x + 14, y + 18, ink(0xFFFFFFFF, 11, 0, "regular"));
        m.host_.rect(x + w - 62, y + 8, 48, 20, ink(on ? 0x5FEEB7FF : 0xFFFFFF38));
        m.host_.rect(x + w - 62 + (on ? 28.f : 2.f), y + 10, 18, 16, ink(on ? 0x161C23FF : 0xFFFFFFFF));
        return lua_pushboolean(l, on), 1;
    }
    static int slider(lua_State* l) {
        paints(l);
        ModScript& m = me(l);
        const std::string t = words(l, 1);
        const float x = real(l, 2), y = real(l, 3), w = real(l, 4), least = real(l, 6), most = real(l, 7);
        if (least >= most) luaL_argerror(l, 7, "the most has to be over the least");
        float v = std::clamp(real(l, 5), least, most);
        const float from = x + w * .45f, wide = w * .55f - 80;
        const std::string id = t + std::to_string(int(x)) + '/' + std::to_string(int(y));
        if (over(m, from - 10, y, wide + 20, 36) && m.clicks_) m.slides_ = id, m.clicks_ = false;
        if (!m.holds_) m.slides_.clear();
        if (m.slides_ == id) v = least + std::clamp((m.cursorX_ - from) / wide, 0.f, 1.f) * (most - least);
        const float at = (v - least) / (most - least);
        m.host_.rect(x, y, w, 36, ink(over(m, x, y, w, 36) ? 0xFFFFFF28 : 0xFFFFFF12));
        m.host_.text(t, x + 14, y + 18, ink(0xFFFFFFFF, 11, 0, "regular"));
        m.host_.rect(from, y + 16, wide, 4, ink(0xFFFFFF40));
        m.host_.rect(from, y + 16, wide * at, 4, ink(0x5FEEB7FF));
        m.host_.circle(from + wide * at, y + 18, 8, ink(0xFFFFFFFF));
        char n[24];
        std::snprintf(n, sizeof n, most - least > 20 ? "%.0f" : "%.2f", v);
        m.host_.text(n, x + w - 14, y + 18, ink(0xFFFFFFFF, 11, 2));
        return lua_pushnumber(l, v), 1;
    }

    static int look(lua_State* l) { return me(l).host_.look(real(l, 1) / 57.2957795f, real(l, 2) / 57.2957795f), 0; }
    static int setSpeed(lua_State* l) { return setRule(l, RuleSpeed, real(l, 1)), 0; }
    static int setGravity(lua_State* l) { return setRule(l, RuleGravity, real(l, 1)), 0; }

    // bots
    static int bots(lua_State* l) {
        const std::vector<ModHost::Bot> all = me(l).host_.bots();
        lua_createtable(l, int(all.size()), 0);
        for (size_t k = 0; k < all.size(); k++) {
            lua_newtable(l);
            set(l, "id", double(all[k].id));
            place(l, all[k].pos);
            lua_newtable(l);
            place(l, all[k].head);
            lua_setfield(l, -2, "head");
            set(l, "vx", double(all[k].vel.x));
            set(l, "vy", double(all[k].vel.y));
            set(l, "vz", double(all[k].vel.z));
            set(l, "yaw", double(all[k].yaw * 57.2957795f));
            set(l, "name", all[k].name);
            set(l, "weapon", all[k].weapon);
            set(l, "health", double(all[k].health));
            set(l, "sees_player", all[k].sees);
            set(l, "arrived", all[k].arrived);
            lua_rawseti(l, -2, lua_Integer(k + 1));
        }
        return 1;
    }
    static int hurtBot(lua_State* l) {
        const int id = int(luaL_checkinteger(l, 1));
        return me(l).host_.hurtBot(id, std::clamp(real(l, 2), 0.f, 1000.f)), 0;
    }

    static int id(lua_State* l) { return int(luaL_checkinteger(l, 1)); }
    static int healBot(lua_State* l) { return lua_pushboolean(l, me(l).host_.setBotHealth(id(l), std::clamp(real(l, 2), 1.f, 10000.f))), 1; }
    static int pushBot(lua_State* l) { return me(l).host_.pushBot(id(l), {real(l, 2), real(l, 3), real(l, 4)}), 0; }
    static int teleportBot(lua_State* l) { return me(l).host_.teleportBot(id(l), {real(l, 2), real(l, 3), real(l, 4)}), 0; }
    static int stunBot(lua_State* l) { return me(l).host_.stunBot(id(l), std::clamp(real(l, 2), 0.f, 60.f)), 0; }
    static int callBot(lua_State* l) {
        ModHost::Call c;
        c.at = point(l, 1);
        if (!lua_isnoneornil(l, 4)) {
            const Named how(l, 4);
            how.only({"yaw", "weapon", "health"});
            if (how.has("yaw")) c.yaw = how.number("yaw", 0, -36000, 36000) / 57.2957795f;
            c.weapon = how.text("weapon");
            c.health = how.number("health", 0, 1, 10000);
        }
        const int made = me(l).host_.callBot(c);
        if (made < 0) return lua_pushnil(l), 1;
        return lua_pushinteger(l, made), 1;
    }
    static int dismissBot(lua_State* l) { return me(l).host_.dismissBot(id(l)), 0; }
    static int armBot(lua_State* l) { return lua_pushboolean(l, me(l).host_.armBot(id(l), words(l, 2))), 1; }
    static int order(lua_State* l) {
        const int who = id(l);
        if (lua_isnoneornil(l, 2)) return lua_pushboolean(l, me(l).host_.order(who, nullptr)), 1;
        const Named how(l, 2);
        how.only({"go", "at", "look", "forward", "side", "speed", "still", "crouch", "walk", "jump", "fire"});
        ModHost::Order o;
        o.go = how.point("go");
        o.at = how.point("at");
        o.look = how.point("look");
        o.still = how.flag("still") || how.has("forward") || how.has("side");
        o.forward = how.number("forward", 0, -1, 1);
        o.side = how.number("side", 0, -1, 1);
        o.speed = how.number("speed", 1, 0, 5);
        o.crouch = how.flag("crouch");
        o.walk = how.flag("walk");
        o.jump = how.flag("jump");
        if (how.has("fire")) o.fire = how.flag("fire") ? o.Always : o.Never;
        return lua_pushboolean(l, me(l).host_.order(who, &o)), 1;
    }
    static int bone(lua_State* l) {
        const int who = lua_type(l, 1) == LUA_TSTRING && words(l, 1) == "player" ? -1 : id(l);
        const auto m = me(l).host_.bone(who, words(l, 2));
        if (!m) return lua_pushnil(l), 1;
        return pushPlace(l, *m), 1;
    }
    static int bones(lua_State* l) {
        const auto all = me(l).host_.bones();
        lua_createtable(l, int(all.size()), 0);
        for (size_t k = 0; k < all.size(); k++) push(l, all[k]), lua_rawseti(l, -2, lua_Integer(k + 1));
        return 1;
    }
    static int aimed(lua_State* l) {
        float away = 0;
        const int who = me(l).host_.aimedBot(away);
        if (who < 0) return lua_pushnil(l), 1;
        lua_pushinteger(l, who);
        lua_pushnumber(l, away);
        return 2;
    }

    // input
    static int keyDown(lua_State* l) {
        const std::string name = words(l, 1);
        const int k = keyCalled(name);
        if (!k) luaL_error(l, "nobody knows the key \"%s\"", name.c_str());
        return lua_pushboolean(l, me(l).host_.rawDown(k)), 1;
    }
    static int press(lua_State* l) {
        const std::string name = words(l, 1);
        isDown(l, name);  // an error when it is not one
        return me(l).host_.press(name), 0;
    }
    static int stop(lua_State* l) {
        const std::string name = words(l, 1);
        isDown(l, name);
        return me(l).host_.stop(name), 0;
    }
    static bool isDown(lua_State* l, const std::string& name) {
        ModScript& m = me(l);
        if (const auto k = m.keys_.find(name); k != m.keys_.end()) return k->second;
        static constexpr const char* kActions[]{"forward", "back", "left", "right", "jump", "crouch", "walk", "fire", "aim", "reload", "use", "inspect", "primary", "secondary", "melee"};
        if (std::none_of(std::begin(kActions), std::end(kActions), [&](const char* a) { return name == a; })) luaL_error(l, "there is no key called \"%s\" in mod.txt", name.c_str());
        return m.host_.down(name);
    }
    static int down(lua_State* l) {
        const std::string name = words(l, 1);
        return lua_pushboolean(l, isDown(l, name)), 1;
    }
    static int keyLabel(lua_State* l) {
        ModScript& m = me(l);
        const std::string name = words(l, 1);
        const ModOption* o = m.file.option(name);
        if (o && o->kind == ModOption::Key) return push(l, keyName(int(m.choices_.value(m.file, *o)))), 1;
        return push(l, m.host_.keyOf(name)), 1;
    }
    static int mouse(lua_State* l) {
        float x = 0, y = 0;
        int wheel = 0;
        me(l).host_.mouse(x, y, wheel);
        lua_pushnumber(l, x);
        lua_pushnumber(l, y);
        lua_pushinteger(l, wheel);
        return 3;
    }
    static int grab(lua_State* l) {
        luaL_checktype(l, 1, LUA_TBOOLEAN);
        return me(l).grabs = lua_toboolean(l, 1) != 0, 0;
    }

    static int sound(lua_State* l) {
        const std::string name = words(l, 1);
        const float volume = std::clamp(real(l, 2, 1), 0.f, 2.f);
        if (!me(l).host_.sound(me(l).file, file(l, name), volume)) luaL_error(l, "%s could not be played: it has to be a WAV of 16 bits", name.c_str());
        return 0;
    }
    static int cue(lua_State* l) {
        const std::string name = words(l, 1);
        if (!me(l).host_.cue(name)) luaL_error(l, "the sounds of the menu are hover, click, open, close and equip, and not \"%s\"", name.c_str());
        return 0;
    }

    static int loop(lua_State* l) {
        ModScript& m = me(l);
        const std::string name = words(l, 1);
        const int id = m.host_.loop(m.file, file(l, name));
        if (!id) luaL_error(l, "%s could not be played: it has to be a WAV of 16 bits, and a mod can have 32 loops", name.c_str());
        m.host_.shapeLoop(m.file, id, std::clamp(real(l, 2, 1), 0.f, 2.f), std::clamp(real(l, 3, 1), .5f, 2.f));
        return lua_pushinteger(l, id), 1;
    }
    static int shapeLoop(lua_State* l) { return me(l).host_.shapeLoop(me(l).file, id(l), std::clamp(real(l, 2), 0.f, 2.f), std::clamp(real(l, 3, 1), .5f, 2.f)), 0; }
    static int endLoop(lua_State* l) { return me(l).host_.endLoop(me(l).file, id(l)), 0; }

    static int playMusic(lua_State* l) {
        const std::string name = words(l, 1);
        return me(l).host_.playMusic(me(l).file, file(l, name)), 0;
    }
    static int stopMusic(lua_State* l) { return me(l).host_.playMusic(me(l).file, {}), 0; }
    static int shapeMusic(lua_State* l) { return me(l).host_.shapeMusic(me(l).file, std::clamp(real(l, 1), 0.f, 1.f), lua_toboolean(l, 2) != 0), 0; }
    static int getMusic(lua_State* l) {
        const ModHost::Music q = me(l).host_.music(me(l).file);
        lua_newtable(l);
        set(l, "playing", q.plays);
        set(l, "ended", q.ended);
        set(l, "time", q.time);
        set(l, "duration", q.duration);
        set(l, "beat", double(q.beat));
        set(l, "error", q.error);
        return 1;
    }

    // the names of what is in a folder of the mod, in order
    static int files(lua_State* l) {
        const std::string name = words(l, 1);
        std::error_code e;
        std::vector<std::string> all;
        for (auto i = std::filesystem::directory_iterator(file(l, name), e); !e && i != std::filesystem::directory_iterator() && all.size() < 500; i.increment(e)) {
            const std::u8string t = i->path().filename().u8string();
            if (i->is_regular_file(e)) all.emplace_back(t.begin(), t.end());
        }
        std::sort(all.begin(), all.end());
        lua_createtable(l, int(all.size()), 0);
        for (size_t k = 0; k < all.size(); k++) push(l, name + "/" + all[k]), lua_rawseti(l, -2, lua_Integer(k + 1));
        return 1;
    }

    // what it keeps from one day to another. A table is written as text, after this letter.
    static constexpr char kTable = 1;
    static int get(lua_State* l) {
        ModScript& m = me(l);
        const std::string name = words(l, 1);
        const auto& all = m.choices_.mods[m.file.id].saved;
        if (const auto v = all.find(name); v != all.end()) {
            const std::string* t = std::get_if<std::string>(&v->second);
            if (t && t->starts_with(kTable)) {
                const std::string inside = t->substr(1);
                Reader r{inside};
                decode(l, r, 0);
            } else push(l, v->second);
        }
        else lua_isnoneornil(l, 2) ? lua_pushnil(l) : lua_pushvalue(l, 2);
        return 1;
    }
    static int keep(lua_State* l) {
        ModScript& m = me(l);
        const std::string name = words(l, 1);
        auto& all = m.choices_.mods[m.file.id].saved;
        if (name.empty() || name.size() > 100) luaL_argerror(l, 1, "a name of up to 100 letters");
        ModValue v;
        switch (lua_type(l, 2)) {
            case LUA_TNIL: m.keeps |= all.erase(name) > 0; return 0;
            case LUA_TBOOLEAN: v = lua_toboolean(l, 2) != 0; break;
            case LUA_TNUMBER: v = double(real(l, 2)) == lua_tonumber(l, 2) ? double(real(l, 2)) : lua_tonumber(l, 2); break;
            case LUA_TSTRING: v = words(l, 2); break;
            case LUA_TTABLE: {
                std::string t(1, kTable);
                encode(l, 2, t, 0);
                v = std::move(t);
                break;
            }
            default: luaL_argerror(l, 2, "only numbers, texts, tables and true or false can be saved");
        }
        if (const std::string* t = std::get_if<std::string>(&v); t && t->size() > ModScript::kTextSaved) luaL_argerror(l, 2, "a text too long to save");
        if (!all.contains(name) && all.size() >= ModScript::kSaved) luaL_error(l, "a mod can save up to %d things", int(ModScript::kSaved));
        if (const auto was = all.find(name); was != all.end() && was->second == v) return 0;
        all[name] = std::move(v);
        m.keeps = true;
        return 0;
    }

    // timers
    static int timer(lua_State* l, bool again) {
        ModScript& m = me(l);
        const float after = std::max(real(l, 1), again ? .01f : 0.f);
        luaL_checktype(l, 2, LUA_TFUNCTION);
        if (m.timers_.size() >= 500) luaL_error(l, "more than 500 timers");
        lua_pushvalue(l, 2);
        const int f = luaL_ref(l, LUA_REGISTRYINDEX);
        m.timers_.push_back({m.nextTimer_, m.clock_ + after, again ? double(after) : 0., f});
        return lua_pushinteger(l, m.nextTimer_++), 1;
    }
    static int after(lua_State* l) { return timer(l, false); }
    static int every(lua_State* l) { return timer(l, true); }
    static int cancel(lua_State* l) {
        ModScript& m = me(l);
        const auto id = luaL_checkinteger(l, 1);
        for (size_t k = 0; k < m.timers_.size(); k++)
            if (m.timers_[k].id == id) {
                luaL_unref(l, LUA_REGISTRYINDEX, m.timers_[k].function);
                m.timers_.erase(m.timers_.begin() + std::ptrdiff_t(k));
                break;
            }
        return 0;
    }

    // options, which are read as option.name
    static int option(lua_State* l) {
        ModScript& m = me(l);
        const std::string name = words(l, 2);
        const ModOption* o = m.file.option(name);
        if (!o) return luaL_error(l, "there is no option called \"%s\" in mod.txt", name.c_str());
        const float v = m.choices_.value(m.file, *o);
        if (o->kind == ModOption::Switch) lua_pushboolean(l, v > 0);
        else if (o->kind == ModOption::Choice) lua_pushstring(l, o->choices[size_t(v)].c_str());
        else push(l, double(v));
        return 1;
    }
    static int fixed(lua_State* l) { return luaL_error(l, "the options are chosen by the player: a mod only reads them"); }

    // drawing
    static int width(lua_State* l) { return lua_pushnumber(l, me(l).host_.width()), 1; }
    static int textWidth(lua_State* l) {
        const std::string t = words(l, 1);
        return lua_pushnumber(l, me(l).host_.textWidth(t, paint(l, 2))), 1;
    }
    static int text(lua_State* l) {
        paints(l);
        const std::string t = words(l, 1).substr(0, 2000);
        const float x = real(l, 2), y = real(l, 3);
        return me(l).host_.text(t, x, y, paint(l, 4)), 0;
    }
    static int rect(lua_State* l) {
        paints(l);
        const float x = real(l, 1), y = real(l, 2), w = real(l, 3), h = real(l, 4);
        return me(l).host_.rect(x, y, w, h, paint(l, 5)), 0;
    }
    static int circle(lua_State* l) {
        paints(l);
        const float x = real(l, 1), y = real(l, 2), r = real(l, 3);
        return me(l).host_.circle(x, y, std::clamp(r, 0.f, 5000.f), paint(l, 4)), 0;
    }
    static int triangle(lua_State* l) {
        paints(l);
        std::vector<float> xy;
        for (int k = 1; k <= 6; k++) xy.push_back(real(l, k));
        return me(l).host_.polygon(xy, paint(l, 7)), 0;
    }
    static int polygon(lua_State* l) {
        paints(l);
        luaL_checktype(l, 1, LUA_TTABLE);
        const lua_Integer n = lua_Integer(lua_rawlen(l, 1));
        if (n < 6 || n > 400 || n % 2) luaL_argerror(l, 1, "a list {x, y, x, y, ...} of 3 to 200 points");
        std::vector<float> xy;
        for (lua_Integer k = 1; k <= n; k++) {
            lua_rawgeti(l, 1, k);
            xy.push_back(real(l, -1));
            lua_pop(l, 1);
        }
        return me(l).host_.polygon(xy, paint(l, 2)), 0;
    }
    static int arc(lua_State* l) {
        paints(l);
        const float x = real(l, 1), y = real(l, 2), r = real(l, 3), a = real(l, 4), b = real(l, 5);
        return me(l).host_.arc(x, y, std::clamp(r, 0.f, 5000.f), a, std::clamp(b, a - 360, a + 360), paint(l, 6)), 0;
    }
    static int line(lua_State* l) {
        paints(l);
        const float x = real(l, 1), y = real(l, 2), x2 = real(l, 3), y2 = real(l, 4);
        return me(l).host_.line(x, y, x2, y2, paint(l, 5)), 0;
    }
    static int image(lua_State* l) {
        paints(l);
        const std::string name = words(l, 1);
        const float x = real(l, 2), y = real(l, 3), w = real(l, 4), h = real(l, 5);
        if (!me(l).host_.image(me(l).file, name, file(l, name), x, y, w, h, paint(l, 6)))
            luaL_error(l, "%s could not be read: it has to be a PNG or a JPG", name.c_str());
        return 0;
    }

    static void open(lua_State* l) {
        for (const auto& [name, f] : {std::pair<const char*, lua_CFunction>{"_G", luaopen_base}, {LUA_TABLIBNAME, luaopen_table}, {LUA_STRLIBNAME, luaopen_string},
                 {LUA_MATHLIBNAME, luaopen_math}, {LUA_UTF8LIBNAME, luaopen_utf8}, {LUA_COLIBNAME, luaopen_coroutine}}) {
            luaL_requiref(l, name, f, 1);
            lua_pop(l, 1);
        }
        for (const char* name : {"dofile", "loadfile", "load", "collectgarbage", "warn"}) {  // files, code that is not text, and the memory
            lua_pushnil(l);
            lua_setglobal(l, name);
        }
        lua_getglobal(l, "string");
        lua_pushnil(l);
        lua_setfield(l, -2, "dump");
        lua_pop(l, 1);
        lua_register(l, "print", print);
        lua_register(l, "include", include);
        lists::open(l);
        const auto table = [&](const char* name, std::initializer_list<luaL_Reg> all) {
            lua_newtable(l);
            for (const luaL_Reg& f : all) {
                lua_pushcfunction(l, f.func);
                lua_setfield(l, -2, f.name);
            }
            lua_setglobal(l, name);
        };
        table("game", {{"time", time}, {"map", map}, {"score", score}, {"say", say}, {"sees", sees}, {"on_screen", onScreen}, {"fps", fps}, {"restart", restart}, {"send", send}, {"date", date}, {"between", between}});
        table("place", {{"at", placeNew}, {"join", placeJoin}, {"inverse", placeInverse}, {"point", placePoint}, {"around", placeAround}});
        table("player", {{"get", player}, {"set_health", setHealth}, {"hurt", hurt}, {"push", pushes}, {"teleport", teleport}, {"look", look}, {"set_speed", setSpeed}, {"set_gravity", setGravity}, {"aims_at", aimed}, {"drive", drive}, {"pose", pose}});
        table("bots", {{"list", bots}, {"hurt", hurtBot}, {"set_health", healBot}, {"push", pushBot}, {"teleport", teleportBot}, {"stun", stunBot}, {"doubting", doubting}, {"spawn", callBot}, {"remove", dismissBot}, {"give", armBot}, {"order", order}, {"bone", bone}, {"bones", bones}});
        table("rules", {{"set", ruleSet}, {"get", ruleGet}, {"reset", ruleReset}});
        table("weapon", {{"list", weapons}, {"give", give}, {"set_ammo", ammo}, {"stats", stats}, {"set", change}, {"shoot", shoot}});
        table("camera", {{"get", view}, {"set", setView}, {"reset", freeView}, {"shake", shake}});
        table("world", {{"ray", ray}, {"touch", touch}, {"object", object}, {"rays", rays}, {"points", points}, {"posed", posed}, {"pieces", pieces}, {"whole", whole}, {"mesh", mesh}, {"shadow", shadow}, {"effect", effect}, {"sound", soundAt}, {"explode", explode}, {"block", block}, {"remove_block", dropBlock}, {"line", worldLine}, {"ring", worldRing}, {"box", worldBox}, {"text", worldText}});
        table("ui", {{"panel", panel}, {"button", button}, {"toggle", toggle}, {"slider", slider}});
        table("util", {{"encode", encode}, {"decode", decode}, {"read", readText}, {"files", files}});
        table("input", {{"down", down}, {"mouse", mouse}, {"grab", grab}, {"cursor", cursor}, {"key", keyDown}, {"press", press}, {"stop", stop}, {"name", keyLabel}});
        table("sound", {{"play", sound}, {"menu", cue}, {"loop", loop}, {"set", shapeLoop}, {"stop", endLoop}});
        table("music", {{"play", playMusic}, {"stop", stopMusic}, {"set", shapeMusic}, {"get", getMusic}});
        table("save", {{"get", get}, {"set", keep}});
        table("timer", {{"after", after}, {"every", every}, {"cancel", cancel}});
        table("draw", {{"width", width}, {"text_width", textWidth}, {"text", text}, {"rect", rect}, {"circle", circle}, {"arc", arc}, {"line", line}, {"image", image}, {"triangle", triangle}, {"polygon", polygon}});
        lua_newtable(l);
        lua_newtable(l);
        lua_pushcfunction(l, option);
        lua_setfield(l, -2, "__index");
        lua_pushcfunction(l, fixed);
        lua_setfield(l, -2, "__newindex");
        lua_pushboolean(l, false);
        lua_setfield(l, -2, "__metatable");
        lua_setmetatable(l, -2);
        lua_setglobal(l, "option");
        if (luaL_loadbufferx(l, kTools, std::strlen(kTools), "@tools", "t") != LUA_OK) lua_error(l);
        lua_call(l, 0, 0);
    }
};

ModScript::ModScript(ModFile f, ModHost& host, ModChoices& choices) : file(std::move(f)), error(file.error), host_(host), choices_(choices) {}

// Its memory goes all at once, without closing Lua: that would run the code the mod left for the end.
ModScript::~ModScript() {
    if (heap_) HeapDestroy(heap_);
}

bool ModScript::open() {
    if (l_ || !error.empty()) return false;
    heap_ = HeapCreate(HEAP_NO_SERIALIZE, 0, 0);
    l_ = heap_ ? lua_newstate(ModApi::memory, this) : nullptr;
    if (!l_) return fail("there is no memory for it"), false;
    *static_cast<ModScript**>(lua_getextraspace(l_)) = this;
    running_ = true;
    lua_pushcclosure(l_, [](lua_State* l) { return ModApi::open(l), 0; }, 0);
    if (!call(0)) return false;
    for (const ModOption& o : file.options)
        if (o.kind == ModOption::Key) keys_[o.id] = false;
    if (ModApi::load(l_, file.folder / "main.lua", "main.lua")) return true;
    fail(lua_tostring(l_, -1));
    return false;
}

bool ModScript::start() {
    if (!open() || !call(0)) return false;
    event("on_start");
    return running_;
}

bool ModScript::check() {
    const bool good = open();
    running_ = false;
    return good;
}

void ModScript::fail(const std::string& why) {
    if (error.empty()) error = why.empty() ? "it stopped without saying why" : why;
    running_ = grabs = cursor_ = false;
    rules = standardRules();
    if (std::exchange(views_, false)) host_.setView(nullptr);
}

bool ModScript::call(int values, int results) {
    if (!depth_++) {
        until_ = seconds() + limit;
        lua_sethook(l_, ModApi::watch, LUA_MASKCOUNT, 1000);
    }
    int r = LUA_OK;
    try {
        r = lua_pcall(l_, values, results, 0);
    } catch (const TookTooLong&) {
        depth_--;
        fail("it took too long: more than " + std::to_string(int(limit * 1000)) + " ms in one call");  // and its Lua is not used again
        return false;
    }
    depth_--;
    if (r == LUA_OK) return true;
    const char* why = lua_tostring(l_, -1);
    fail(why ? why : "");
    lua_settop(l_, 0);
    return false;
}

void ModScript::event(const char* name, const std::vector<ModValue>& values, const Fields& table) {
    if (!running_) return;
    if (lua_getglobal(l_, name) != LUA_TFUNCTION) {
        lua_pop(l_, 1);
        return;
    }
    // what is made here counts in its memory too
    struct Given { const std::vector<ModValue>* values; const Fields* table; } given{&values, &table};
    lua_pushcclosure(l_, [](lua_State* l) {
        const Given& g = *static_cast<const Given*>(lua_touserdata(l, 2));
        lua_settop(l, 1);
        for (const ModValue& v : *g.values) push(l, v);
        if (!g.table->empty()) {
            lua_newtable(l);
            for (const auto& [n, v] : *g.table) set(l, n, v);
        }
        lua_call(l, lua_gettop(l) - 1, 0);
        return 0;
    }, 0);
    lua_insert(l_, -2);
    lua_pushlightuserdata(l_, &given);
    call(2);
}

bool ModScript::ask(const char* name, Question& q) {
    if (!running_) return true;
    if (lua_getglobal(l_, name) != LUA_TFUNCTION) {
        lua_pop(l_, 1);
        return true;
    }
    struct Asked { Question* q; bool happens; } asked{&q, true};
    lua_pushcclosure(l_, [](lua_State* l) {
        Asked& a = *static_cast<Asked*>(lua_touserdata(l, 2));
        Question& w = *a.q;
        lua_settop(l, 1);
        lua_newtable(l);
        for (const auto& [n, v] : w.table) set(l, n, v);
        if (w.many) {
            lua_createtable(l, int(w.list.size()), 0);
            for (size_t k = 0; k < w.list.size(); k++) {
                lua_newtable(l);
                for (const auto& [n, v] : w.list[k]) set(l, n, v);
                lua_rawseti(l, -2, lua_Integer(k + 1));
            }
            lua_setfield(l, -2, w.many);
        }
        lua_pushvalue(l, -1);
        lua_insert(l, 1);  // the table stays under the function
        lua_call(l, 1, 1);
        if (lua_isboolean(l, -1) && !lua_toboolean(l, -1)) return a.happens = false, 0;
        const auto back = [&](int at, Fields& to) {
            const Named from(l, at);
            for (auto& [n, v] : to)
                if (double* d = std::get_if<double>(&v)) *d = from.number(n, float(*d), -1e7f, 1e7f);
                else if (bool* is = std::get_if<bool>(&v)) *is = from.flag(n, *is);
        };
        back(1, w.table);
        if (!w.many) return 0;
        if (lua_getfield(l, 1, w.many) != LUA_TTABLE) luaL_error(l, "%s has to go on being a list", w.many);
        const size_t n = size_t(lua_rawlen(l, -1));
        if (n > kList) luaL_error(l, "up to %d %s", int(kList), w.many);
        w.list.assign(n, w.blank);
        for (size_t k = 0; k < n; k++) {
            lua_rawgeti(l, -1, lua_Integer(k + 1));
            back(-1, w.list[k]);
            lua_pop(l, 1);
        }
        return 0;
    }, 0);
    lua_insert(l_, -2);
    lua_pushlightuserdata(l_, &asked);
    return !call(2) || asked.happens;  // one that breaks here changes nothing
}

void ModScript::update(float dt) {
    if (!running_) return;
    clock_ += dt;
    const bool fires = host_.down("fire");
    clicks_ = fires && !wasFire_;
    wasFire_ = holds_ = fires;
    if (cursor_) {
        float x = 0, y = 0;
        int wheel = 0;
        host_.mouse(x, y, wheel);
        cursorX_ = std::clamp(cursorX_ + x * 1.2f, 0.f, host_.width());
        cursorY_ = std::clamp(cursorY_ + y * 1.2f, 0.f, 1080.f);
    }
    std::vector<int> due;
    for (const Timer& t : timers_)
        if (t.at <= clock_) due.push_back(t.id);
    for (const int id : due) {
        const auto t = std::find_if(timers_.begin(), timers_.end(), [&](const Timer& k) { return k.id == id; });
        if (t == timers_.end()) continue;  // another one cancelled it
        const int f = t->function;
        lua_rawgeti(l_, LUA_REGISTRYINDEX, f);
        if (t->every > 0) t->at = std::max(t->at + t->every, clock_);
        else {
            luaL_unref(l_, LUA_REGISTRYINDEX, f);
            timers_.erase(t);
        }
        if (!call(0)) return;
    }
    event("on_update", {double(dt)});
}

void ModScript::draw() {
    if (!running_) return;
    paints_ = meshes_ = pieces_ = 0;
    drawing_ = true;
    event("on_draw");
    drawing_ = false;
    clicks_ = false;
    if (!running_ || !cursor_) return;
    const float x = cursorX_, y = cursorY_;
    ModPaint dark, light;
    dark.color = 0x000000FF;
    host_.polygon({x - 2, y - 3, x + 20, y + 19, x - 2, y + 27}, dark);
    host_.polygon({x, y + 1, x + 15, y + 17, x, y + 22}, light);
}

void ModScript::release() {
    for (auto& [name, isDown] : keys_) isDown = false;
    event("on_pause");
    grabs = cursor_ = false;
}

void ModScript::press(const std::string& key, bool isDown) {
    const auto k = keys_.find(key);
    if (!running_ || k == keys_.end() || k->second == isDown) return;
    k->second = isDown;
    event("on_key", {key, isDown});
}
