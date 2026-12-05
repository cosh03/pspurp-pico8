
#ifdef __PSP__
extern "C" void psp_report_error(const char* msg);   // lastrun.log (platform/psp)
#endif
#include <string>
#include <vector>
#include <tuple>
#include <cstdio>
using namespace std;

#include "picoluaapi.h"
#include "graphics.h"
#include "Input.h"
#include "vm.h"
#include "logger.h"
#include "printHelper.h"
#include "emojiconversion.h"
#include "cartio.h"
#ifdef __PSP__
#include <pspkernel.h>
extern uint32_t psp_step_start_us;   // pspmain.cpp: when the current host step (cart update + draw) began
#endif

#if defined(__PSP__) && !defined(PSP_NO_FASTNUM)
// lua_tonumber returns a fix32. Assigning it to an int goes through fix32's implicit double
// conversion, which is soft-float on the PSP (several per API call: pset, spr, rectfill...).
// This wrapper converts directly, with the same result (truncation toward zero).
namespace {
struct FastLuaNum {
    z8::fix32 v;
    static int trunc(z8::fix32 f) {
        int32_t b = f.bits();
        return b >= 0 ? (int)(b >> 16) : -(int)((uint32_t)(-(int64_t)b) >> 16);
    }
    operator z8::fix32() const { return v; }
    operator double() const { return (double)v; }
    operator float() const { return (float)v.bits() * (1.0f / 65536.0f); }
    operator bool() const { return v.bits() != 0; }
    operator signed char() const { return (signed char)trunc(v); }
    operator unsigned char() const { return (unsigned char)trunc(v); }
    operator short() const { return (short)trunc(v); }
    operator unsigned short() const { return (unsigned short)trunc(v); }
    operator int() const { return trunc(v); }
    operator unsigned int() const { return (unsigned int)trunc(v); }
    operator long() const { return trunc(v); }
    operator unsigned long() const { return (unsigned long)trunc(v); }
};
}
#include "lfastapi.h"
#undef lua_tonumber
#define lua_tonumber(L,i) (FastLuaNum{z8_tonumber(L,(i))})
#endif

//extern "C" {
  #include <lua.h>
  #include <lualib.h>
  #include <lauxlib.h>
//}

Graphics* _graphicsForLuaApi;
Input* _inputForLuaApi;
Vm* _vmForLuaApi;
Audio* _audioForLuaApi;
PicoRam* _ramForLuaApi;

void initPicoApi(PicoRam* memory, Graphics* graphics, Input* input, Vm* vm, Audio* audio){
    _graphicsForLuaApi = graphics;
    _inputForLuaApi = input;
    _vmForLuaApi = vm;
    _audioForLuaApi = audio;
    _ramForLuaApi = memory;

    initPrintHelper(_ramForLuaApi, _graphicsForLuaApi, _vmForLuaApi, _audioForLuaApi);
}

int noop(const char * name) {
    //todo log name of unimplemented functions?
    return 0;
}

int noopreturns(lua_State *L, const char * name) {
    //todo log name of unimplemented functions?
    lua_pushnumber(L, 0);

    return 1;
}

/*functions to expose to lua*/
// Dry draw (PSP frame skipping): while set, the pixel-writing calls return at once. The cart's
// _draw still runs, so state it advances there (animations, moving hazards, rnd() calls) keeps
// real-time speed even when the picture is skipped.
int g_dry_draw = 0;
//Graphics
int cls(lua_State *L){
    if (g_dry_draw) return 0;
    if (lua_gettop(L) == 0) {
        _graphicsForLuaApi->cls();
    }
    else {
        int c = lua_tonumber(L,1);
        _graphicsForLuaApi->cls(c);
    }

    return 0;
}

int pset(lua_State *L){
    if (g_dry_draw) return 0;
    int x = lua_tonumber(L,1);
    int y = lua_tonumber(L,2);

    if (lua_gettop(L) <= 2) {
        _graphicsForLuaApi->pset(x, y);
        return 0;
    }

    int c = lua_tonumber(L,3);

    _graphicsForLuaApi->pset(x, y, (uint8_t)c);

    return 0;
}

int pget(lua_State *L){
    fix32 x = lua_tonumber(L,1);
    fix32 y = lua_tonumber(L,2);

    uint8_t color = _graphicsForLuaApi->pget((int)x, (int)y);

    lua_pushinteger(L, color);

    return 1;
}

int color(lua_State *L){
    uint8_t prev = 0;
    int16_t c = 0;
    if (lua_gettop(L) > 0) {
        c = lua_tonumber(L,1);
        prev = _graphicsForLuaApi->color(c);
    }
    else {
        prev = _graphicsForLuaApi->color();
    }

    lua_pushinteger(L, prev);

    return 1;
}

int line (lua_State *L){
    if (g_dry_draw) return 0;
    if (lua_gettop(L) == 0) {
        _graphicsForLuaApi->line();
    }
    else if (lua_gettop(L) == 1) {
        fix32 c = lua_tonumber(L,1);

        _graphicsForLuaApi->line(c);
    }
    else if (lua_gettop(L) == 2) {
        int x1 = lua_tonumber(L,1);
        int y1 = lua_tonumber(L,2);

        _graphicsForLuaApi->line(x1, y1);
    }
    else if (lua_gettop(L) == 3) {
        int x1 = lua_tonumber(L,1);
        int y1 = lua_tonumber(L,2);
        int16_t c = lua_tonumber(L,3);

        _graphicsForLuaApi->line(x1, y1, c);
    }
    else if (lua_gettop(L) == 4) {
        int x1 = lua_tonumber(L,1);
        int y1 = lua_tonumber(L,2);
        int x2 = lua_tonumber(L,3);
        int y2 = lua_tonumber(L,4);

        _graphicsForLuaApi->line(x1, y1, x2, y2);
    }
    else {
        int x1 = lua_tonumber(L,1);
        int y1 = lua_tonumber(L,2);
        int x2 = lua_tonumber(L,3);
        int y2 = lua_tonumber(L,4);
        int16_t c = lua_tonumber(L,5);

        _graphicsForLuaApi->line(x1, y1, x2, y2, c);
    }

    return 0;
}

int tline (lua_State *L){
    if (g_dry_draw) return 0;
    int x0 = 0, y0 = 0, x1 = 0, y1 = 0;
    fix32 mx = 0, my = 0, mdx = fix32::frombits(0x2000), mdy = 0;

    if (lua_gettop(L) >= 6) {
        x0 = lua_tonumber(L,1);
        y0 = lua_tonumber(L,2);
        x1 = lua_tonumber(L,3);
        y1 = lua_tonumber(L,4);
        mx = lua_tonumber(L,5);
        my = lua_tonumber(L,6);
    }
    if (lua_gettop(L) > 7){
        mdx = lua_tonumber(L,7);
        mdy = lua_tonumber(L,8);
    }

    _graphicsForLuaApi->tline(x0, y0, x1, y1, mx, my, mdx, mdy);

    return 0;
}

int circ(lua_State *L){
    if (g_dry_draw) return 0;
    int ox = lua_tonumber(L,1);
    int oy = lua_tonumber(L,2);

    if (lua_gettop(L) == 2) {
        _graphicsForLuaApi->circ(ox, oy);
    } 
    else if (lua_gettop(L) == 3){
        fix32 rf = lua_tonumber(L,3);
        int r = rf < fix32(0) ? -1 : (int)rf; // negative radius: not drawn (even -0.5)
        _graphicsForLuaApi->_circHalfRadius = r >= 0 && (rf.bits() & 0x8000);
        _graphicsForLuaApi->circ(ox, oy, r);
    }
    else if (lua_gettop(L) > 3){
        fix32 rf = lua_tonumber(L,3);
        int r = rf < fix32(0) ? -1 : (int)rf; // negative radius: not drawn (even -0.5)
        _graphicsForLuaApi->_circHalfRadius = r >= 0 && (rf.bits() & 0x8000);
        int16_t c = lua_tonumber(L,4);

        _graphicsForLuaApi->circ(ox, oy, r, c);
    }

    _graphicsForLuaApi->_circHalfRadius = false;
    return 0;
}

int circfill(lua_State *L){
    if (g_dry_draw) return 0;
    int ox = lua_tonumber(L,1);
    int oy = lua_tonumber(L,2);

    if (lua_gettop(L) == 2) {
        _graphicsForLuaApi->circfill(ox, oy);
    } 
    else if (lua_gettop(L) == 3){
        fix32 rf = lua_tonumber(L,3);
        int r = rf < fix32(0) ? -1 : (int)rf; // negative radius: not drawn (even -0.5)
        _graphicsForLuaApi->_circHalfRadius = r >= 0 && (rf.bits() & 0x8000);
        _graphicsForLuaApi->circfill(ox, oy, r);
    }
    else if (lua_gettop(L) > 3){
        fix32 rf = lua_tonumber(L,3);
        int r = rf < fix32(0) ? -1 : (int)rf; // negative radius: not drawn (even -0.5)
        _graphicsForLuaApi->_circHalfRadius = r >= 0 && (rf.bits() & 0x8000);
        int16_t c = lua_tonumber(L,4);

        _graphicsForLuaApi->circfill(ox, oy, r, c);
    }

    _graphicsForLuaApi->_circHalfRadius = false;
    return 0;
}

int oval(lua_State *L){
    if (g_dry_draw) return 0;

    if (lua_gettop(L) >= 4) {
        int x1 = lua_tonumber(L,1);
        int y1 = lua_tonumber(L,2);
        int x2 = lua_tonumber(L,3);
        int y2 = lua_tonumber(L,4);

        if (lua_gettop(L) == 4){
            _graphicsForLuaApi->oval(x1, y1, x2, y2);

        }
        else {
            int16_t c = lua_tonumber(L,5);

            _graphicsForLuaApi->oval(x1, y1, x2, y2, c);
        }
    }

    return 0;
}

int ovalfill(lua_State *L){
    if (g_dry_draw) return 0;
    if (lua_gettop(L) >= 4) {
        int x1 = lua_tonumber(L,1);
        int y1 = lua_tonumber(L,2);
        int x2 = lua_tonumber(L,3);
        int y2 = lua_tonumber(L,4);

        if (lua_gettop(L) == 4){
            _graphicsForLuaApi->ovalfill(x1, y1, x2, y2);

        }
        else {
            int16_t c = lua_tonumber(L,5);

            _graphicsForLuaApi->ovalfill(x1, y1, x2, y2, c);
        }
    }

    return 0;
}

int rect(lua_State *L){
    if (g_dry_draw) return 0;

    if (lua_gettop(L) >= 4) {
        int x1 = lua_tonumber(L,1);
        int y1 = lua_tonumber(L,2);
        int x2 = lua_tonumber(L,3);
        int y2 = lua_tonumber(L,4);

        if (lua_gettop(L) == 4){
            _graphicsForLuaApi->rect(x1, y1, x2, y2);

        }
        else {
            int16_t c = lua_tonumber(L,5);

            _graphicsForLuaApi->rect(x1, y1, x2, y2, c);
        }
    }

    return 0;
}

int rectfill(lua_State *L){
    if (g_dry_draw) return 0;
    if (lua_gettop(L) >= 4) {
        int x1 = lua_tonumber(L,1);
        int y1 = lua_tonumber(L,2);
        int x2 = lua_tonumber(L,3);
        int y2 = lua_tonumber(L,4);

        if (lua_gettop(L) == 4){
            _graphicsForLuaApi->rectfill(x1, y1, x2, y2);

        }
        else {
            int16_t c = lua_tonumber(L,5);

            _graphicsForLuaApi->rectfill(x1, y1, x2, y2, c);
        }
    }

    return 0;
}

int rrect(lua_State *L){
    if (g_dry_draw) return 0;

    if (lua_gettop(L) >= 5) {
        int x = lua_tonumber(L,1);
        int y = lua_tonumber(L,2);
        int w = lua_tonumber(L,3);
        int h = lua_tonumber(L,4);
        int r = lua_tonumber(L,5);

        if (lua_gettop(L) == 5){
            _graphicsForLuaApi->rrect(x, y, w, h, r);
        }
        else {
            int16_t c = lua_tonumber(L,6);

            _graphicsForLuaApi->rrect(x, y, w, h, r, c);
        }
    }

    return 0;
}

int rrectfill(lua_State *L){
    if (g_dry_draw) return 0;
    if (lua_gettop(L) >= 5) {
        int x = lua_tonumber(L,1);
        int y = lua_tonumber(L,2);
        int w = lua_tonumber(L,3);
        int h = lua_tonumber(L,4);
        int r = lua_tonumber(L,5);

        if (lua_gettop(L) == 5){
            _graphicsForLuaApi->rrectfill(x, y, w, h, r);
        }
        else {
            int16_t c = lua_tonumber(L,6);

            _graphicsForLuaApi->rrectfill(x, y, w, h, r, c);
        }
    }

    return 0;
}

int print(lua_State *L){
    int numArgs = lua_gettop(L);
    if (numArgs == 0){
        return 0;
    }

    const char * charArray = "";
    size_t len = 0;
    int newx = 0;

    //todo: handle other cases, maybe move this somewhere else
    //learned this from zepto8 https://github.com/samhocevar/zepto8/blob/27f83fe0626d4823fe2a33568d8310d8def84ae9/src/pico8/vm.cpp
    if (lua_isnil(L, 1)){
        charArray = "[nil]";
        len = 5;
    }
    else if (lua_isstring(L, 1)){
        charArray = lua_tolstring(L, 1, &len);
    }
    else if (lua_isnumber(L, 1)){
        charArray = lua_tolstring(L, 1, &len);
    }
    else if (lua_isboolean(L, 1)){
        int boolVal = lua_toboolean(L, 1);
        charArray = boolVal ? "true" : "false";
        len = boolVal ? 4 : 5;
    }
    else if (lua_isfunction(L, 1)){
        charArray = "[function]";
        len = 10;
    }

    // reused buffer: no heap allocation per print() call once it is big enough
    static std::string str;
    str.assign(charArray, len);

    if (numArgs < 2) {
        newx = print(str);
    }
    else if (numArgs == 2) {
        int16_t c = lua_tonumber(L,2);

        _graphicsForLuaApi->color(c);
        newx = print(str);
    }
    else if (numArgs == 3) {
        int x = lua_tonumber(L,2);
        int y = lua_tonumber(L,3);

        newx = print(str, x, y);
    }
    else {
        int x = lua_tonumber(L,2);
        int y = lua_tonumber(L,3);

        int16_t c = lua_tonumber(L,4);

        newx = print(str, x, y, c);
    }

    lua_pushinteger(L, newx);
    return 1;
}

int spr(lua_State *L) {
    if (g_dry_draw) return 0;
    if (lua_gettop(L) < 3) {
        return 0;
    }

    int n = lua_tonumber(L,1);
    int x = lua_tonumber(L,2);
    int y = lua_tonumber(L,3);
    fix32 w = 1.0;
    fix32 h = 1.0;
    bool flip_x = false;
    bool flip_y = false;


    if (lua_gettop(L) > 3){
        w = lua_tonumber(L,4);
    }
    if (lua_gettop(L) > 4) {
        h = lua_tonumber(L,5);
    }
    if (lua_gettop(L) > 5) {
        flip_x = lua_toboolean(L,6);
    }
    if (lua_gettop(L) > 6) {
        flip_y = lua_toboolean(L,7);
    }

    _graphicsForLuaApi->spr(n, x, y, w, h, flip_x, flip_y);

    return 0;
}

int sspr(lua_State *L) {
    if (g_dry_draw) return 0;
    if (lua_gettop(L) < 6) {
        return 0;
    }

    int sx = lua_tonumber(L,1);
    int sy = lua_tonumber(L,2);
    int sw = lua_tonumber(L,3);
    int sh = lua_tonumber(L,4);
    int dx = lua_tonumber(L,5);
    int dy = lua_tonumber(L,6);

    int dw = sw;
    int dh = sh;
    bool flip_x = false;
    bool flip_y = false;

    if (lua_gettop(L) > 6){
        dw = lua_tonumber(L,7);
    }
    if (lua_gettop(L) > 7){
        dh = lua_tonumber(L,8);
    }
    if (lua_gettop(L) > 8){
        flip_x = lua_toboolean(L,9);
    }
    if (lua_gettop(L) > 9){
        flip_y = lua_toboolean(L,10);
    }

    _graphicsForLuaApi->sspr(
        sx,
        sy,
        sw,
        sh,
        dx,
        dy,
        dw,
        dh,
        flip_x,
        flip_y);

    return 0;
}

int fget(lua_State *L) {
    fix32 n = lua_tonumber(L,1);

    if (lua_gettop(L) == 1) {
        uint8_t result = _graphicsForLuaApi->fget((uint8_t)n);
        lua_pushinteger(L, result);
    }
    else {
        fix32 f = lua_tonumber(L,2);
        bool result = _graphicsForLuaApi->fget((uint8_t)n, (uint8_t)f);
        lua_pushboolean(L, result);
    }

    return 1;
}

int fset(lua_State *L) {
    fix32 n = lua_tonumber(L,1);

    if (lua_gettop(L) > 2) {
        fix32 f = lua_tonumber(L,2);
        bool v = lua_toboolean(L,3);
        _graphicsForLuaApi->fset((uint8_t)n, (uint8_t)f, v);
    }
    else {
        fix32 v = lua_tonumber(L,2);
        _graphicsForLuaApi->fset((uint8_t)n, (uint8_t)v);
    }

    return 0;
}

int sget(lua_State *L) {
    int x = lua_tonumber(L,1);
    int y = lua_tonumber(L,2);
    uint8_t result = _graphicsForLuaApi->sget((uint8_t)x, (uint8_t)y);
    lua_pushinteger(L, result);

    return 1;
}

int sset(lua_State *L) {
    int x = lua_tonumber(L,1);
    int y = lua_tonumber(L,2);
    int16_t c = lua_tonumber(L,3);
    _graphicsForLuaApi->sset(x, y, c);

    return 0;
}

int camera(lua_State *L) {
    int16_t x = 0;
    int16_t y = 0;
    if (lua_gettop(L) > 0) {
        x = lua_tointeger(L,1);
    }
    if (lua_gettop(L) > 1) {
        y = lua_tointeger(L,2);
    }
    
    auto prev = _graphicsForLuaApi->camera(x, y);

    lua_pushnumber(L, get<0>(prev));
    lua_pushnumber(L, get<1>(prev));

    return 2;
}

int clip(lua_State *L) {

    std::tuple<uint8_t, uint8_t, uint8_t, uint8_t> prev;

    if (lua_gettop(L) >= 4) {
        int x = lua_tonumber(L,1);
        int y = lua_tonumber(L,2);
        int w = lua_tonumber(L,3);
        int h = lua_tonumber(L,4);

        prev = _graphicsForLuaApi->clip(x, y, w, h);
    }
    else {
        prev = _graphicsForLuaApi->clip();
    }

    lua_pushnumber(L, get<0>(prev));
    lua_pushnumber(L, get<1>(prev));
    lua_pushnumber(L, get<2>(prev));
    lua_pushnumber(L, get<3>(prev));

    return 4;
}

int mget(lua_State *L) {
    int celx = lua_tonumber(L,1);
    int cely = lua_tonumber(L,2);

    uint8_t result = _graphicsForLuaApi->mget(celx, cely);
    lua_pushnumber(L, result);

    return 1;
}

int mset(lua_State *L) {
    int celx = lua_tonumber(L,1);
    int cely = lua_tonumber(L,2);
    int16_t snum = lua_tonumber(L, 3);

    _graphicsForLuaApi->mset(celx, cely, snum);

    return 0;
}

int gfx_map(lua_State *L) {
    if (g_dry_draw) return 0;
    const bool bigMap = _ramForLuaApi->hwState.mapMemMapping >= 0x80;
	const int bigMapLocation = _ramForLuaApi->hwState.mapMemMapping << 8;
	const int mapSize = bigMap 
		? 0x10000 - bigMapLocation
		: 8192;

	const int mapW = _ramForLuaApi->hwState.widthOfTheMap == 0 ? 256 : _ramForLuaApi->hwState.widthOfTheMap;
	const int mapH = mapSize / mapW;

    int celx = 0, cely = 0, sx = 0, sy = 0, celw = mapW, celh = mapH, argc;
    argc = lua_gettop(L);
    if (argc > 0) {
        celx = lua_tonumber(L,1);
    }
    if (argc > 1) {
        cely = lua_tonumber(L,2);
    }
    if (argc > 2) {
        sx = lua_tonumber(L,3);
    }
    if (argc > 3) {
        sy = lua_tonumber(L,4);
    }
    if (argc > 4) {
        celw = lua_tonumber(L,5);
    }
    if (argc > 5) {
        celh = lua_tonumber(L,6);
    }
    int16_t layer = 0;

    if (argc > 6){
        layer = lua_tonumber(L,7);
    }

    _graphicsForLuaApi->map(celx, cely, sx, sy, celw, celh, layer);

    return 0;
}

int pal(lua_State *L) {
    int numArgs = lua_gettop(L);
    if (numArgs == 0) {
        _graphicsForLuaApi->pal();

        return 0;
    }

    int16_t p = 0;
    int16_t c0 = 0;
    int16_t c1 = 0;

    if (lua_istable(L, 1)){
        if (numArgs > 1) {
            p = lua_tonumber(L,2);
        }

        /* table is in the stack at index 't' */
        lua_pushnil(L);  /* first key */
        while (lua_next(L, 1) != 0) {
            if (lua_isnumber(L, -2) && lua_isnumber(L, -1)) {
                c0 = lua_tonumber(L, -2);
                c1 = lua_tonumber(L, -1);

                _graphicsForLuaApi->pal(c0, c1, p);
            }
            lua_pop(L, 1);
        }

        return 0;
    } else if (numArgs == 1) {
        p = lua_tonumber(L, 1);
        
        _graphicsForLuaApi->pal(p);

        return 0;
    }


    c0 = lua_tonumber(L,1);
    c1 = c0;
    if (lua_gettop(L) > 1) {
        c1 = lua_tonumber(L,2);
    }

    if (lua_gettop(L) > 2){
        p = lua_tonumber(L,3);
    }

    uint8_t prev =_graphicsForLuaApi->pal(c0, c1, p);

    lua_pushnumber(L, prev);

    return 1;
}

int palt(lua_State *L) {
    int16_t prev = 0;
    //only 0th color is set to transparent if called with no args
    int16_t c = 0;
    c |= 1UL << 15;
    if (lua_gettop(L) < 2) {
        if (lua_gettop(L) == 1){
            c = lua_tonumber(L,1);
        }
        //c is a bitfield of what colors should be transparent
        for (int i = 0; i < 16; i++){
            //get single bit
            bool bit = (c >> (15 - i)) & 1U;
            auto singlePrev = _graphicsForLuaApi->palt(i, bit);
            //update prev single bit
            if (singlePrev) {
                prev |= 1UL << (15 - i);
            }
        }
    }
    else {
        c = lua_tonumber(L,1);
        bool t = lua_toboolean(L,2);
        prev = _graphicsForLuaApi->palt(c, t);
    }

    lua_pushnumber(L, prev);

    return 1;
}

int cursor(lua_State *L) {
    int x = lua_tonumber(L,1);
    int y = lua_tonumber(L,2);

    std::tuple<uint8_t, uint8_t> prev;

    if (lua_gettop(L) < 3) {
        prev = _graphicsForLuaApi->cursor(x, y);
    }
    else{
        int16_t c = lua_tonumber(L,3);

        prev =_graphicsForLuaApi->cursor(x, y, c);
    }

    lua_pushnumber(L, get<0>(prev));
    lua_pushnumber(L, get<1>(prev));

    return 2;
}

int fillp(lua_State *L) {
    fix32 pat = 0;
    if (lua_gettop(L) > 0) {
        pat = lua_tonumber(L, 1);
    }

    fix32 prev = _graphicsForLuaApi->fillp(pat);

    lua_pushnumber(L, prev);

    return 1;
}

// int flip(lua_State *L) {
//     _vmForLuaApi->vm_flip();

//     return 0;
// }

//Input

//input api
int btn(lua_State *L){
    int numArgs = lua_gettop(L);
    if (numArgs == 0) {
        uint8_t btnstate = _inputForLuaApi->btn();

        lua_pushnumber(L, btnstate);
    }
    else {
        fix32 i = lua_tonumber(L,1);
        int p = 0;
        if (numArgs > 1){
            p = lua_tonumber(L,2);
        };

        bool pressed = _inputForLuaApi->btn((int)i, p);

        lua_pushboolean(L, pressed);
    }

    return 1;
}
int btnp(lua_State *L){
    int numArgs = lua_gettop(L);
    if (numArgs == 0) {
        uint8_t btnpstate = _inputForLuaApi->btnp();

        lua_pushnumber(L, btnpstate);
    }
    else {
        fix32 i = lua_tonumber(L,1);
        int p = 0;
        if (numArgs > 1){
            p = lua_tonumber(L,2);
        };

        bool pressed = _inputForLuaApi->btnp((int)i, p);

        lua_pushboolean(L, pressed);
    }

    return 1;
}

//System
int time(lua_State *L) {
    int frameCount = _vmForLuaApi->GetFrameCount();
    int targetFps = _vmForLuaApi->GetTargetFps();

    fix32 seconds = (fix32)frameCount / (fix32)targetFps;

    lua_pushnumber(L, seconds);

    return 1;
}

int stat(lua_State *L) {
    int n = (int)lua_tonumber(L, 1);

    switch(n){
        //0 memory usage
        case 0:
            // KiB of Lua memory the cart uses (counted from the cart's start, see Vm::vm_run)
            lua_pushnumber(L, fix32::frombits(_vmForLuaApi->luaMemBits()));
            return 1;
        break;
        //cpu usage: fraction of the cart's frame (1/30 or 1/60 s) used so far this frame
        case 1:
        //cpu usage (without system calls): the same here
        case 2:
#ifdef __PSP__
        {
            uint32_t us = sceKernelGetSystemTimeLow() - psp_step_start_us;
            if (us > 10000000u) us = 10000000u;
            lua_pushnumber(L, fix32::frombits((int32_t)((uint64_t)us * _vmForLuaApi->getCartFps() * 65536u / 1000000u)));
        }
#else
            lua_pushnumber(L, 0.5);
#endif
            return 1;
        break;
        //clipboard contents
        case 4:
            // the clipboard: what the cart wrote with printh(s, "@clip")
            lua_pushlstring(L, cartio_get_clip().data(), cartio_get_clip().size());
            return 1;
        break;
        //version
        case 5:
            // no clipboard support currently
            lua_pushnumber(L, 22);
            return 1;
        break;
        //argument
        case 6:
            // no args or loading other cards currently supported
            lua_pushstring(L, _vmForLuaApi->getCartParam().c_str());
            return 1;
        break;
        //frame rate
        case 7:
            lua_pushnumber(L, _vmForLuaApi->getCartFps());
            return 1;
        break;
        //target framerate
        case 8:
            lua_pushnumber(L, _vmForLuaApi->getCartFps());
            return 1;
        break;
        //16-19 audio sfx currently playing
        case 16:
        case 46:
            lua_pushnumber(L, _audioForLuaApi->getCurrentSfxId(0));
            return 1;
        break;
        case 17:
        case 47:
            lua_pushnumber(L, _audioForLuaApi->getCurrentSfxId(1));
            return 1;
        break;
        case 18:
        case 48:
            lua_pushnumber(L, _audioForLuaApi->getCurrentSfxId(2));
            return 1;
        break;
        case 19:
        case 49:
            lua_pushnumber(L, _audioForLuaApi->getCurrentSfxId(3));
            return 1;
        break;
        //20-23 note idx of sfx currently playing
        case 20:
        case 50:
            lua_pushnumber(L, _audioForLuaApi->getCurrentNoteNumber(0));
            return 1;
        break;
        case 21:
        case 51:
            lua_pushnumber(L, _audioForLuaApi->getCurrentNoteNumber(1));
            return 1;
        break;
        case 22:
        case 52:
            lua_pushnumber(L, _audioForLuaApi->getCurrentNoteNumber(2));
            return 1;
        break;
        case 23:
        case 53:
            lua_pushnumber(L, _audioForLuaApi->getCurrentNoteNumber(3));
            return 1;
        break;
        //current music pattern
        case 24:
        case 54:
            lua_pushnumber(L, _audioForLuaApi->getCurrentMusic());
            return 1;
        break;
        //current music count
        case 25:
        case 55:
            lua_pushnumber(L, _audioForLuaApi->getMusicPatternCount());
            return 1;
        break;
        //current music tick count
        case 56:
        case 26:
            lua_pushnumber(L, _audioForLuaApi->getMusicTickCount());
            return 1;
        break;
        //if SDL scancode is pressed. always false for now
        case 28:
            lua_pushboolean(L, false);
            return 1;
        break;
        //unknown. appears to always be 0
        case 29:
            lua_pushnumber(L, 0);
            return 1;
        break;
        //was a key pressed 
        case 30:
            lua_pushboolean(L, _inputForLuaApi->getKeyDown());			
            return 1;
        break;
        //string of key pressed
        case 31:
            lua_pushstring(L, _inputForLuaApi->getKey());
            return 1;
        break;
        //mouse x
        case 32:
            lua_pushnumber(L, _inputForLuaApi->getMouseX());
            return 1;
        break;
        //mouse y
        case 33:
            lua_pushnumber(L, _inputForLuaApi->getMouseY());
            return 1;
        break;
        //mouse btn state
        case 34:
            lua_pushnumber(L, _inputForLuaApi->getMouseBtnState());
            return 1;
        break;
        //Current Year
        case 90:
            lua_pushnumber(L, _vmForLuaApi->getYear());
            return 1;
        break;
        //Current month
        case 91:
            lua_pushnumber(L, _vmForLuaApi->getMonth());
            return 1;
        break;
        //Current day
        case 92:
            lua_pushnumber(L, _vmForLuaApi->getDay());
            return 1;
        break;
        //Current Hour
        case 93:
            lua_pushnumber(L, _vmForLuaApi->getHour());
            return 1;
        break;
        //Current Minute
        case 94:
            lua_pushnumber(L, _vmForLuaApi->getMinute());
            return 1;
        break;
        //Current second
        case 95:
            lua_pushnumber(L, _vmForLuaApi->getSecond());
            return 1;
        break;
        case 100:
            lua_pushstring(L, _vmForLuaApi->getCartBreadcrumb().c_str());
            return 1;
        //101 and 102 are something to do with the bbs - 
        case 101:
            lua_pushnil(L);
            return 1;
        case 102:
            lua_pushnumber(L, 0);
            return 1;
        //unknown? used by serial carts
        case 108:
            lua_pushnumber(L, 32);
            return 1;
        break;
        //bytestream availability (dropped file or image. not supported)
        case 120:
            lua_pushboolean(L, false);
            return 1;
        break;
        case 121:
            lua_pushboolean(L, false);
            return 1;
        break;
        case 122:
            lua_pushboolean(L, false);
            return 1;
        break;
    }


    return noopreturns(L, "stat");
}

//Audio
int music(lua_State *L) {
    int n = lua_tonumber(L,1);
    int fadems = 0;
    if (lua_gettop(L) > 1) {
        fadems = (int)lua_tonumber(L, 2);
    }
    int channelmask = 0;
    if (lua_gettop(L) > 2) {
        channelmask = (int)lua_tonumber(L, 3);
    }

    _audioForLuaApi->api_music(n, fadems, channelmask);
    return 0;
}

int sfx(lua_State *L) {
    fix32 n = lua_tonumber(L,1);
    int channel = -1;
    if (lua_gettop(L) > 1) {
        channel = (int)lua_tonumber(L, 2);
    }
    int offset = 0;
    if (lua_gettop(L) > 2) {
        offset = (int)lua_tonumber(L, 3);
    }
    int length = -1;
    if (lua_gettop(L) > 3) {
        length = (int)lua_tonumber(L, 4);
    }

    int result = _audioForLuaApi->api_sfx((int)n, channel, offset, length);
    lua_pushnumber(L, result);

    return 1;
}

//Memory
// cstore(dest, src, len, [filename]): RAM -> cart ROM; persisted in <cart>.cstore (cartio.h), so reload()
// and the next run of the cart see it, as with PICO-8 writing the cart file
int cstore(lua_State *L) {
    int dest = 0, src = 0, len = 0x4300;
    const char* fn = "";
    int n = lua_gettop(L);
    if (n > 0) dest = (int)lua_tointeger(L, 1);
    if (n > 1) src = (int)lua_tointeger(L, 2);
    if (n > 2) len = (int)lua_tointeger(L, 3);
    if (n > 3 && lua_isstring(L, 4)) fn = lua_tostring(L, 4);
    _vmForLuaApi->vm_cstore(dest, src, len, fn);
    return 0;
}

// serial(channel, address, length): 0x805 = stdout (pico.log), 0x807 = serial.out in the cart's folder;
// input channels (0x800 dropped file, 0x802 image, 0x804 stdin, 0x806) have no source on the PSP: 0 bytes
int serial(lua_State *L) {
    int chan = (int)lua_tointeger(L, 1);
    int addr = (int)lua_tointeger(L, 2);
    int len = (int)lua_tointeger(L, 3);
    if (addr < 0 || len <= 0 || addr >= 0x10000) { lua_pushinteger(L, 0); return 1; }
    if (addr + len > 0x10000) len = 0x10000 - addr;
    const char* p = (const char*)&_vmForLuaApi->getPicoRam()->data[addr];
    if (chan == 0x805) {
        std::string s(p, len);
        printf("%s", s.c_str());
        Logger_Write("serial: %s\n", s.c_str());
    } else if (chan == 0x807) {
        cartio_append_raw(_vmForLuaApi->cartFolder(), "serial.out", p, len);
    } else {
        len = 0;
    }
    lua_pushinteger(L, len);
    return 1;
}

// ls([folder]): the files of the cart's folder (or a folder inside it); folders end in "/"
int ls(lua_State *L) {
    std::string sub = lua_isstring(L, 1) ? lua_tostring(L, 1) : "";
    std::vector<std::string> names;
    if (!cartio_ls(_vmForLuaApi->cartFolder(), sub, names)) { lua_pushnil(L); return 1; }
    lua_createtable(L, names.size(), 0);
    for (size_t i = 0; i < names.size(); i++) {
        lua_pushstring(L, names[i].c_str());
        lua_rawseti(L, -2, i + 1);
    }
    return 1;
}

// for info(): the cart's file name and code size
int cartinfo(lua_State *L) {
    lua_pushstring(L, _vmForLuaApi->cartFileName().c_str());
    lua_pushinteger(L, (int)_vmForLuaApi->cartCodeSize());
    return 2;
}

int api_memcpy(lua_State *L) {
    uint16_t dest = (uint16_t)lua_tointeger(L,1);
    uint16_t src = (uint16_t)lua_tointeger(L,2);
    uint16_t len = (uint16_t)lua_tointeger(L,3);

    _vmForLuaApi->vm_memcpy(dest, src, len);

    return 0;
}

int api_memset(lua_State *L) {
    uint16_t dest = (uint16_t)lua_tointeger(L,1);
    uint16_t val = (uint16_t)lua_tointeger(L,2);
    uint16_t len = (uint16_t)lua_tointeger(L,3);

    _vmForLuaApi->vm_memset(dest, val, len);

    return 0;
}

int peek(lua_State *L) {
    int numArgs = lua_gettop(L);
    int numToReturn = 1;

    uint16_t addr = (uint16_t)lua_tointeger(L,1);

    if (numArgs > 1) {
        int tmpNumToReturn = lua_tonumber(L,2);
        // The PICO-8 manual says "max 8192", but PICO-8 returns more: Into Ruins reads a
        // 10019-byte string with peek(0x8002, n) and works there. Limit to the address space.
        if (tmpNumToReturn > 0) {
            numToReturn = tmpNumToReturn > 0x10000 ? 0x10000 : tmpNumToReturn;
        }
    }

    // Ensure Lua stack has enough space for the values we're about to push
    lua_checkstack(L, numToReturn);

    for(int i = 0; i < numToReturn; i++) {
        uint8_t val = _vmForLuaApi->vm_peek(addr + i);

        lua_pushinteger(L, val);
    }

    return numToReturn;
}

int poke(lua_State *L) {
    int numArgs = lua_gettop(L);

    uint16_t dest = (uint16_t)lua_tointeger(L,1);
    uint8_t val = 0;
    if (numArgs > 1) {
        val = lua_tonumber(L,2);
    }

    _vmForLuaApi->vm_poke(dest, val);

    if (numArgs > 2) {
        //pico 8 docs say up to 8192
        int effectiveNumArgs = numArgs - 2;
        if (effectiveNumArgs > 8192) {
            effectiveNumArgs = 8192;
        }
        for(int i = 1; i <= effectiveNumArgs; i++) {
            val = lua_tonumber(L, 2 + i);
            _vmForLuaApi->vm_poke(dest + i, val);
        }
    }

    return 0;
}

int peek2(lua_State *L) {
    uint16_t addr = (uint16_t)lua_tointeger(L,1);

    int16_t val = _vmForLuaApi->vm_peek2(addr);

    lua_pushinteger(L, val);

    return 1;
}

int poke2(lua_State *L) {
    int numArgs = lua_gettop(L);

    uint16_t dest = (uint16_t)lua_tointeger(L,1);

    int val = 0;
    if (numArgs > 1) {
        val = lua_tonumber(L,2);
    }

    _vmForLuaApi->vm_poke2(dest, (int16_t)val);

    if (numArgs > 2) {
        for(int i = 1; i <= (numArgs - 2); i++) {
            val = lua_tonumber(L, 2 + i);
            _vmForLuaApi->vm_poke2(dest + i, (int16_t)val);
        }
    }

    return 0;
}

int peek4(lua_State *L) {
    uint16_t addr = (uint16_t)lua_tointeger(L,1);

    fix32 val = _vmForLuaApi->vm_peek4(addr);

    lua_pushnumber(L, val);

    return 1;
}

int poke4(lua_State *L) {
    int numArgs = lua_gettop(L);

    uint16_t dest = (uint16_t)lua_tointeger(L,1);

    fix32 val = 0;
    if (numArgs > 1) {
        val = lua_tonumber(L,2);
    }

    _vmForLuaApi->vm_poke4(dest, val);

    if (numArgs > 2) {
        for(int i = 1; i <= (numArgs - 2); i++) {
            val = lua_tonumber(L, 2 + i);
            _vmForLuaApi->vm_poke4(dest + i, val);
        }
    }

    return 0;
}

int reload(lua_State *L) {
    uint16_t dest = 0;
    uint16_t src = 0;
    uint16_t len = 0x4300;
    const char * str = "";
    if (lua_gettop(L) > 0) {
        dest = (uint16_t)lua_tointeger(L,1);
    }
    if (lua_gettop(L) > 1) {
        src = (uint16_t)lua_tointeger(L,2);
    }
    if (lua_gettop(L) > 2) {
        len = (uint16_t)lua_tointeger(L,3);
    }
    if (lua_gettop(L) > 3) {
        str = lua_tolstring(L, 4, nullptr);
        if (str == nullptr) {
            str = "";
        }
    }

    _vmForLuaApi->vm_reload(dest, src, len, str);

    return 0;
}

//cart data
int cartdata(lua_State *L) {
    bool result = false;

    if (lua_gettop(L) > 0 && lua_isstring(L, 1)) {
        std::string key = lua_tolstring(L, 1, nullptr);
        result = _vmForLuaApi->vm_cartdata(key);
    }

    lua_pushboolean(L, result);

    return 1;
}

int dget(lua_State *L) {
    int addr = lua_tonumber(L,1);

    fix32 val = _vmForLuaApi->vm_dget(addr);

    lua_pushnumber(L, val);

    return 1;
}

int dset(lua_State *L) {
    int dest = lua_tonumber(L,1);
    fix32 val = lua_tonumber(L,2);

    _vmForLuaApi->vm_dset(dest, val);

    return 0;
}

int printh(lua_State *L) {
    if (lua_isstring(L, 1)){
        const char * str = "";
        size_t slen = 0;
        str = lua_tolstring(L, 1, &slen);
        // printh(str, filename, overwrite): to a file in the cart's folder, or "@clip" (stat(4))
        if (lua_gettop(L) > 1 && lua_isstring(L, 2)) {
            std::string fn = lua_tostring(L, 2);
            bool overwrite = lua_toboolean(L, 3);
            if (fn == "@clip") cartio_set_clip(std::string(str, slen));
            else cartio_printh_file(_vmForLuaApi->cartFolder(), fn, charset::pico8_to_utf8(str), overwrite);
            return 0;
        }
        std::string utf8str = charset::pico8_to_utf8(str);
        printf("%s\n", utf8str.c_str());
#ifdef __PSP__
        Logger_Write("printh: %s\n", utf8str.c_str());
#ifdef __PSP__
        // the runtime error screen (p8GlobalLuaFunctions.h) reports the error with printh
        if (utf8str.compare(0, 15, "runtime error: ") == 0) psp_report_error(utf8str.c_str());
#endif
#endif
    }
    return 0;
}

int rnd(lua_State *L) {
    if (lua_gettop(L) == 0) {
        fix32 val = _vmForLuaApi->api_rnd();

        lua_pushnumber(L, val);
    }
    else {
        if (lua_istable(L, 1)){
            size_t len = lua_rawlen(L,1);
            fix32 range = (fix32)len;
            int idx = (int)(_vmForLuaApi->api_rnd(range)) + 1;
            
            lua_rawgeti(L, 1, idx);
        }
        else {
            fix32 range = lua_tonumber(L,1);
            fix32 val = _vmForLuaApi->api_rnd(range);

            lua_pushnumber(L, val);
        }
    }

    return 1;
}

int srand(lua_State *L) {
    fix32 seed = lua_tonumber(L,1);
    _vmForLuaApi->api_srand(seed);

    return 0;
}

int _update_buttons(lua_State *L) {
    // optional argument: cart frames per 30 fps frame (2 for _update60), scales btnp's repeat
    if (lua_gettop(L) >= 1 && lua_isnumber(L, 1)) {
        _vmForLuaApi->setButtonRepeatScale((int)lua_tonumber(L, 1));
    }
    _vmForLuaApi->update_buttons();
    
    return 0;
}

int run(lua_State *L) {
    _vmForLuaApi->vm_run();
    
    return 0;
}

int extcmd(lua_State *L){
    const char * str = "";

    if (lua_isstring(L, 1)){
        str = lua_tolstring(L, 1, nullptr);
    }

    std::string cmd = str;
    if (cmd == "screen" || cmd == "label") {
        // screenshot (2x) into the cart's folder: <cart>_<n>.png, or <cart>_label.png
        _vmForLuaApi->saveScreenPng(cmd == "label");
    } else if (cmd == "go_back") {
        _vmForLuaApi->vm_goBack();
    } else if (cmd == "set_title") {
        Logger_Write("extcmd set_title: %s\n", lua_isstring(L, 2) ? lua_tostring(L, 2) : "");
    } else {
        // reset, pause, shutdown; rec / video / audio_rec / folder / set_filename: nothing to do on the PSP
        _vmForLuaApi->vm_extcmd(cmd);
    }

    return 0;
}

int load(lua_State *L) {
    const char* filename = "";
    const char* breadcrumb = "";
    const char* param = "";
    int argC = lua_gettop(L);
    if (argC > 0 && lua_isstring(L, 1)){
        filename = lua_tolstring(L, 1, nullptr);
        if (argC > 1 && lua_isstring(L, 2)){
            breadcrumb = lua_tolstring(L, 2, nullptr);
        }
        if (argC > 2 && lua_isstring(L, 3)){
            param = lua_tolstring(L, 3, nullptr);
        }

        bool result = _vmForLuaApi->vm_load(filename, breadcrumb, param);
        if (result) {
            //todo: abort current cart?
        }
        lua_pushboolean(L, result);

        return 1;
    }

    return 0;
}

int reset(lua_State *L) {
    _vmForLuaApi->vm_reset();

    return 0;
}

int setFps(lua_State *L){
    // the glue code reports the cart's frame rate (30, or 60 with _update60): stat(1), stat(7), stat(8)
    int fps = (int)lua_tointeger(L, 1);
    if (fps == 30 || fps == 60) _vmForLuaApi->setCartFps(fps);

    return 0;
}

int listcarts(lua_State *L) {
    //get cart list from VM (who should get it from host)
    vector<string> carts = _vmForLuaApi->GetCartList();

    lua_createtable(L, carts.size(), 0);
    int newTable = lua_gettop(L);
    int index = 1;

    for(size_t i = 0; i < carts.size(); i++){
        lua_pushstring(L, carts[i].c_str());
        lua_rawseti(L, newTable, index);
        
        ++index;
    }

    return 1;
}

int listdirs(lua_State *L) {
    vector<string> dirs = _vmForLuaApi->GetDirList();

    lua_createtable(L, dirs.size(), 0);
    int newTable = lua_gettop(L);
    int index = 1;

    for(size_t i = 0; i < dirs.size(); i++){
        lua_pushstring(L, dirs[i].c_str());
        lua_rawseti(L, newTable, index);
        
        ++index;
    }

    return 1;
}

int cd(lua_State *L) {
    const char* dir = "";
    if (lua_gettop(L) > 0 && lua_isstring(L, 1)){
        dir = lua_tolstring(L, 1, nullptr);
    }

    bool result = _vmForLuaApi->ChangeDirectory(dir);
    lua_pushboolean(L, result);

    return 1;
}

int pwd(lua_State *L) {
    string dir = _vmForLuaApi->GetCurrentDirectory();
    lua_pushstring(L, dir.c_str());

    return 1;
}



int getbioserror(lua_State *L) {
    string error = _vmForLuaApi->GetBiosError();

    lua_pushstring(L, error.c_str());

    return 1;
}

int loaddefaultcart(lua_State *L) {
    _vmForLuaApi->QueueCartChange("__FAKE08-DEFAULT.p8");

    return 0;
}

int loadsettingscart(lua_State *L) {
    _vmForLuaApi->QueueCartChange("__FAKE08-SETTINGS.p8");

    return 0;
}

int togglepausemenu(lua_State *L) {
    _vmForLuaApi->togglePauseMenu();

    return 0;
}

int ispaused(lua_State *L) {
    lua_pushboolean(L, _vmForLuaApi->IsPaused());

    return 1;
}

int resetcart(lua_State *L) {
    _vmForLuaApi->QueueCartChange(_vmForLuaApi->CurrentCartFilename());

    return 0;
}


int getsetting(lua_State *L) {
    //get setting from host
	
	const char * str = "";
	if (lua_isstring(L, 1)){
        str = lua_tolstring(L, 1, nullptr);
    }
	Logger_Write("loading setting ");
	Logger_Write(str);
	Logger_Write("\n");
	//std::string sname = str;
	
	int val = _vmForLuaApi->getSetting(str);
	
	lua_pushnumber(L, val);

    return 1;
}

int setsetting(lua_State *L) {
    //get setting from host
	const char * str = "";
	if (lua_isstring(L, 1)){
        str = lua_tolstring(L, 1, nullptr);
    }
	Logger_Write("setting setting ");
	Logger_Write(str);
	Logger_Write("\n");
	
	int sval = lua_tonumber(L,2);
	
	_vmForLuaApi->setSetting(str,sval);
	
    return 1;
}



int installpackins(lua_State *L) {
    #if LOAD_PACK_INS
	_vmForLuaApi->installPackins();
	#endif
    return 1;
}


int loadlabel(lua_State *L) {
	
	const char * cartname = "";
	if (lua_isstring(L, 1)){
        cartname = lua_tolstring(L, 1, nullptr);
    }
	std::string filename = cartname;
	
	bool mini = lua_toboolean(L,2);
	int minioffset = lua_tonumber(L,3);
	
	_vmForLuaApi->loadLabel(filename, mini, minioffset);
	return 1;
}


int getlualine(lua_State *L) {	
	const char * cartname = "";
	if (lua_isstring(L, 1)){
        cartname = lua_tolstring(L, 1, nullptr);
    }
	std::string filename = cartname;
	
	int linenumber = lua_tonumber(L,2);
	
	std::string resultstring = _vmForLuaApi->getLuaLine(filename, linenumber);
	
	lua_pushstring(L, resultstring.c_str());
	
	return 1;
}
