// Goes before each file of Lua (CMakeLists.txt). Its own errors stop where the code asks, in pcall; any other exception goes through: it is how a
// mod that takes too long is stopped, whatever it catches.
#pragma once
#define LUAI_THROW(L, c) throw(c)
#define LUAI_TRY(L, c, a) try { a } catch (struct lua_longjmp*) { if ((c)->status == 0) (c)->status = -1; }
#define luai_jmpbuf int
