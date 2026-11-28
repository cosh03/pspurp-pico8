/* Inline lua_tonumber for C API functions called per pixel/per op by carts (band, bor, peek,
   poke, pset...): a direct stack read for positive indices holding a number; everything else
   goes through lua_tonumberx as before. */
#ifndef lfastapi_h
#define lfastapi_h
#include "lstate.h"
#include "lobject.h"
#include "lapi.h"

static inline lua_Number z8_tonumber(lua_State *L, int idx) {
  if (idx > 0) {
    TValue *o = L->ci->func + idx;
    if (o < L->top && ttisnumber(o)) return nvalue(o);
  }
  return lua_tonumberx(L, idx, NULL);
}
#endif
