// Long lists of numbers for the mods (list.* in docs/MODS.md): one operation goes over the whole list at once. Thousands of things
// that move cost a mod about fifteen times less this way than one by one.
#pragma once
#include <lua.h>

namespace lists {
    constexpr int kMost = 65536;
    void open(lua_State* l);               // the global "list"
    float* push(lua_State* l, int n);      // a new one on the stack, still without values
    const float* at(lua_State* l, int index, int& n);  // null when it is something else
}
