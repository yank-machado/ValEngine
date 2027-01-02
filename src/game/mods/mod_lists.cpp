#include "game/mods/mod_lists.h"
#include <lauxlib.h>
#include <algorithm>
#include <cmath>
#include <numeric>
#include <vector>

namespace {
    constexpr const char* kName = "list";
    struct List { int n; float v[1]; };

    List* read(lua_State* l, int k) { return static_cast<List*>(luaL_testudata(l, k, kName)); }
    List* need(lua_State* l, int k) {
        List* a = read(l, k);
        if (!a) luaL_argerror(l, k, "a list was expected");
        return a;
    }
    float number(lua_State* l, int k) { return float(luaL_checknumber(l, k)); }

    template <class F> int one(lua_State* l, F f) {
        const List* a = need(l, 1);
        float* o = lists::push(l, a->n);
        for (int i = 0; i < a->n; i++) o[i] = f(a->v[i]);
        return 1;
    }
    // two lists of the same length, or a list and a number
    template <class F> int two(lua_State* l, F f) {
        const List *a = read(l, 1), *b = read(l, 2);
        if (!a && !b) return luaL_argerror(l, 1, "a list was expected");
        if (a && b && a->n != b->n) return luaL_error(l, "the lists have different lengths, %d and %d", a->n, b->n);
        const int n = a ? a->n : b->n;
        const float x = a ? 0 : number(l, 1), y = b ? 0 : number(l, 2);
        float* o = lists::push(l, n);
        if (a && b) for (int i = 0; i < n; i++) o[i] = f(a->v[i], b->v[i]);
        else if (a) for (int i = 0; i < n; i++) o[i] = f(a->v[i], y);
        else for (int i = 0; i < n; i++) o[i] = f(x, b->v[i]);
        return 1;
    }

    int add(lua_State* l) { return two(l, [](float a, float b) { return a + b; }); }
    int take(lua_State* l) { return two(l, [](float a, float b) { return a - b; }); }
    int times(lua_State* l) { return two(l, [](float a, float b) { return a * b; }); }
    int over(lua_State* l) { return two(l, [](float a, float b) { return a / b; }); }
    int rest(lua_State* l) { return two(l, [](float a, float b) { return a - std::floor(a / b) * b; }); }
    int power(lua_State* l) { return two(l, [](float a, float b) { return std::pow(a, b); }); }
    int minus(lua_State* l) { return one(l, [](float a) { return -a; }); }
    int least(lua_State* l) { return two(l, [](float a, float b) { return a < b ? a : b; }); }
    int most(lua_State* l) { return two(l, [](float a, float b) { return a > b ? a : b; }); }
    int above(lua_State* l) { return two(l, [](float a, float b) { return a > b ? 1.f : 0.f; }); }
    int below(lua_State* l) { return two(l, [](float a, float b) { return a < b ? 1.f : 0.f; }); }
    int angle(lua_State* l) { return two(l, [](float y, float x) { return std::atan2(y, x); }); }
    int sine(lua_State* l) { return one(l, [](float a) { return std::sin(a); }); }
    int cosine(lua_State* l) { return one(l, [](float a) { return std::cos(a); }); }
    int grows(lua_State* l) { return one(l, [](float a) { return std::exp(a); }); }
    int root(lua_State* l) { return one(l, [](float a) { return std::sqrt(a); }); }
    int size(lua_State* l) { return one(l, [](float a) { return std::fabs(a); }); }
    int whole(lua_State* l) { return one(l, [](float a) { return std::floor(a); }); }
    int clamp(lua_State* l) {
        const float a = number(l, 2), b = number(l, 3);
        return one(l, [&](float v) { return v < a ? a : v > b ? b : v; });
    }

    // where the list is not 0, a; where it is, b
    int pick(lua_State* l) {
        const List *m = need(l, 1), *a = read(l, 2), *b = read(l, 3);
        if ((a && a->n != m->n) || (b && b->n != m->n)) return luaL_error(l, "the lists have different lengths");
        const float x = a ? 0 : number(l, 2), y = b ? 0 : number(l, 3);
        float* o = lists::push(l, m->n);
        for (int i = 0; i < m->n; i++) o[i] = m->v[i] != 0 ? a ? a->v[i] : x : b ? b->v[i] : y;
        return 1;
    }

    int sum(lua_State* l) {
        const List* a = need(l, 1);
        return lua_pushnumber(l, std::accumulate(a->v, a->v + a->n, 0.)), 1;
    }
    int lowest(lua_State* l) {
        const List* a = need(l, 1);
        if (!a->n) return lua_pushnil(l), 1;
        return lua_pushnumber(l, *std::min_element(a->v, a->v + a->n)), 1;
    }
    int highest(lua_State* l) {
        const List* a = need(l, 1);
        if (!a->n) return lua_pushnil(l), 1;
        return lua_pushnumber(l, *std::max_element(a->v, a->v + a->n)), 1;
    }

    int place(lua_State* l, float v, int n) {
        if (!(v >= 1 && v <= float(n))) luaL_error(l, "a list of %d has no place %f", n, double(v));
        return int(v) - 1;
    }
    // the places of its values, from the lowest to the highest
    int order(lua_State* l) {
        const List* a = need(l, 1);
        float* o = lists::push(l, a->n);
        for (int i = 0; i < a->n; i++) o[i] = float(i + 1);
        const auto value = [&](float k) { const float v = a->v[int(k) - 1]; return std::isnan(v) ? 1e38f : v; };
        std::sort(o, o + a->n, [&](float x, float y) { return value(x) != value(y) ? value(x) < value(y) : x < y; });
        return 1;
    }
    // the values that are in those places
    int from(lua_State* l) {
        const List *a = need(l, 1), *at = need(l, 2);
        float* o = lists::push(l, at->n);
        for (int i = 0; i < at->n; i++) o[i] = a->v[place(l, at->v[i], a->n)];
        return 1;
    }
    // the other way: each of its values goes to that place of a list as long
    int into(lua_State* l) {
        const List *a = need(l, 1), *at = need(l, 2);
        if (a->n != at->n) return luaL_error(l, "the lists have different lengths, %d and %d", a->n, at->n);
        float* o = lists::push(l, a->n);
        std::fill(o, o + a->n, 0.f);
        for (int i = 0; i < a->n; i++) o[place(l, at->v[i], a->n)] = a->v[i];
        return 1;
    }

    int length(lua_State* l) { return lua_pushinteger(l, need(l, 1)->n), 1; }
    int get(lua_State* l) {
        const List* a = need(l, 1);
        if (lua_type(l, 2) == LUA_TNUMBER) {
            const lua_Number k = lua_tonumber(l, 2);
            if (!(k >= 1 && k <= a->n)) return 0;
            return lua_pushnumber(l, a->v[int(k) - 1]), 1;
        }
        luaL_getmetafield(l, 1, "does");
        lua_pushvalue(l, 2);
        return lua_rawget(l, -2), 1;
    }
    int put(lua_State* l) {
        List* a = need(l, 1);
        a->v[place(l, number(l, 2), a->n)] = number(l, 3);
        return 0;
    }

    int make(lua_State* l) {
        if (lua_istable(l, 1)) {
            const lua_Unsigned n = lua_rawlen(l, 1);
            if (n > lists::kMost) return luaL_error(l, "a list has up to %d numbers", lists::kMost);
            float* o = lists::push(l, int(n));
            for (int i = 0; i < int(n); i++) {
                lua_rawgeti(l, 1, i + 1);
                if (!lua_isnumber(l, -1)) return luaL_error(l, "item %d is not a number", i + 1);
                o[i] = float(lua_tonumber(l, -1));
                lua_pop(l, 1);
            }
            return 1;
        }
        const float v = float(luaL_optnumber(l, 2, 0));
        const int n = int(std::clamp<lua_Integer>(luaL_checkinteger(l, 1), -1, lists::kMost + 1));
        float* o = lists::push(l, n);
        std::fill(o, o + n, v);
        return 1;
    }
    int count(lua_State* l) {
        const int n = int(std::clamp<lua_Integer>(luaL_checkinteger(l, 1), -1, lists::kMost + 1));
        float* o = lists::push(l, n);
        for (int i = 0; i < n; i++) o[i] = float(i + 1);
        return 1;
    }
    int chance(lua_State* l) {
        const int n = int(std::clamp<lua_Integer>(luaL_checkinteger(l, 1), -1, lists::kMost + 1));
        unsigned s = unsigned(luaL_optinteger(l, 2, 1)) * 2654435761u ^ 2463534242u;
        if (!s) s = 1;
        float* o = lists::push(l, n);
        for (int i = 0; i < n; i++) {
            s ^= s << 13, s ^= s >> 17, s ^= s << 5;
            o[i] = float(s & 0xFFFFFF) / float(0x1000000);
        }
        return 1;
    }
}

float* lists::push(lua_State* l, int n) {
    if (n < 0 || n > kMost) luaL_error(l, "a list has up to %d numbers", kMost);
    List* a = static_cast<List*>(lua_newuserdatauv(l, sizeof(List) + sizeof(float) * size_t(n), 0));
    a->n = n;
    luaL_setmetatable(l, kName);
    return a->v;
}

const float* lists::at(lua_State* l, int index, int& n) {
    const List* a = read(l, index);
    n = a ? a->n : 0;
    return a ? a->v : nullptr;
}

void lists::open(lua_State* l) {
    luaL_newmetatable(l, kName);
    const luaL_Reg signs[] = {{"__add", add}, {"__sub", take}, {"__mul", times}, {"__div", over}, {"__mod", rest}, {"__pow", power}, {"__unm", minus}, {"__len", length}, {"__index", get}, {"__newindex", put}, {nullptr, nullptr}};
    luaL_setfuncs(l, signs, 0);
    const luaL_Reg does[] = {{"min", least}, {"max", most}, {"clamp", clamp}, {"above", above}, {"below", below}, {"pick", pick}, {"sin", sine}, {"cos", cosine}, {"atan", angle}, {"exp", grows}, {"sqrt", root}, {"abs", size}, {"floor", whole},
        {"sum", sum}, {"lowest", lowest}, {"highest", highest}, {"order", order}, {"from", from}, {"into", into}, {nullptr, nullptr}};
    lua_newtable(l);
    luaL_setfuncs(l, does, 0);
    lua_setfield(l, -2, "does");
    lua_pushboolean(l, false);
    lua_setfield(l, -2, "__metatable");
    lua_pop(l, 1);
    lua_newtable(l);
    const luaL_Reg makes[] = {{"new", make}, {"count", count}, {"random", chance}, {nullptr, nullptr}};
    luaL_setfuncs(l, makes, 0);
    lua_setglobal(l, kName);
}
