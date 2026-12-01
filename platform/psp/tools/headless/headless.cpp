// Native headless runner (for debugging the VM off the PSP): loads a cart, plays a fixed input
// script, prints printh output. Usage: headless <cart> <frames> [script]
// script: comma list of <startframe>:<buttons hex>, e.g. "60:10,70:0,120:10,130:0,200:4"
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include "vm.h"
#include "PicoRam.h"
#include "Audio.h"
#include "logger.h"
#include "stubhost.h"
#include "cart.h"
#include "hostVmShared.h"
#include "lodepng.h"

// HL_PNG=<prefix> HL_PNG_AT=f1,f2,..: write <prefix>-<frame>.png (128x128, screen palette applied
// like the hosts do: palette entry & 0x8f, 128-143 = secret colours). HL_LUA=<file>: dump cart code.
static void dumpPng(Vm* vm, const std::string& path) {
    static const Color pal[32] = {COLOR_00,COLOR_01,COLOR_02,COLOR_03,COLOR_04,COLOR_05,COLOR_06,COLOR_07,
        COLOR_08,COLOR_09,COLOR_10,COLOR_11,COLOR_12,COLOR_13,COLOR_14,COLOR_15,
        COLOR_128,COLOR_129,COLOR_130,COLOR_131,COLOR_132,COLOR_133,COLOR_134,COLOR_135,
        COLOR_136,COLOR_137,COLOR_138,COLOR_139,COLOR_140,COLOR_141,COLOR_142,COLOR_143};
    uint8_t* fb = vm->GetPicoInteralFb();
    uint8_t* map = vm->GetScreenPaletteMap();
    std::vector<unsigned char> img(128 * 128 * 4);
    for (int i = 0; i < 128 * 128; i++) {
        uint8_t px = (fb[i >> 1] >> ((i & 1) * 4)) & 15;
        uint8_t m = map[px] & 0x8f;
        Color c = pal[(m & 15) + ((m & 0x80) ? 16 : 0)];
        img[i*4] = c.Red; img[i*4+1] = c.Green; img[i*4+2] = c.Blue; img[i*4+3] = 255;
    }
    lodepng::encode(path, img, 128, 128);
}

#ifdef HEADLESS_SKIPDRAW
// HL_DRY=1: like the PSP host when it runs late, 3 of 4 _draw calls are dry runs (g_dry_draw).
// The screen at the drawn frames must match a run without HL_DRY (cart state kept).
#include "lua.h"
extern int g_dry_draw;
static int hl_frame = 0;
int psp_lua_skipdraw(lua_State* L) {
    bool skip = getenv("HL_DRY") && (hl_frame % 4) != 0;
    g_dry_draw = skip;
    lua_pushboolean(L, 0);   // dry run, never a full skip (the PSP host may return 1: see PspHost.cpp)
    return 1;
}
#endif
int main(int argc, char** argv) {
    StubHost* host = new StubHost();
    PicoRam* memory = new PicoRam();
    memory->Reset();
    Audio* audio = new Audio(memory);
    Vm* vm = new Vm(host, memory, nullptr, nullptr, audio);
    if (getenv("HL_LUA")) { Cart c(argv[1], ""); FILE* lf = fopen(getenv("HL_LUA"), "w"); fputs(c.LuaString.c_str(), lf); fclose(lf); }
    vm->LoadCart(argv[1], false);
    vm->vm_run();
    vm->api_srand(z8::fix32(1)); // deterministic runs (vm_run seeds from the clock)
    uint32_t hash = 2166136261u;
    int frames = atoi(argv[2]);
    std::string script = argc > 3 ? argv[3] : "";
    uint8_t held = 0, prev = 0;
    static int16_t abuf[368];
    for (int f = 0; f < frames; f++) {
        size_t p = 0;
        while (p < script.size()) {
            size_t c = script.find(',', p); if (c == std::string::npos) c = script.size();
            int sf; unsigned b;
            if (sscanf(script.c_str() + p, "%d:%x", &sf, &b) == 2 && sf == f) held = b;
            p = c + 1;
        }
        host->stubInput(held & ~prev, held);
        prev = held;
        if (getenv("HL_TRACE")) fprintf(stderr, "-- frame %d\n", f);
#ifdef HEADLESS_SKIPDRAW
        hl_frame = f;
#endif
        // HL_EXEC_AT=<frame> HL_EXEC=<lua>: run Lua in the cart sandbox before that frame (test setup)
        if (getenv("HL_EXEC") && getenv("HL_EXEC_AT") && atoi(getenv("HL_EXEC_AT")) == f)
            vm->ExecuteLua(getenv("HL_EXEC"), "");
        vm->Step();
#ifdef HEADLESS_SKIPDRAW
        g_dry_draw = 0;
        static uint32_t dhash = 2166136261u;
        if (f % 4 == 0) for (int k = 0x6000; k < 0x8000; k++) dhash = (dhash ^ memory->data[k]) * 16777619u;
        if (f % 300 == 299) printf("frame %d drawn-frames screen hash %08x\n", f, dhash);
#endif
        if (getenv("HL_PNG") && getenv("HL_PNG_AT")) {
            std::string at = std::string(",") + getenv("HL_PNG_AT") + ",";
            if (at.find("," + std::to_string(f) + ",") != std::string::npos)
                dumpPng(vm, std::string(getenv("HL_PNG")) + "-" + std::to_string(f) + ".png");
        }
        audio->FillMonoAudioBuffer(abuf, 0, 368);
        // FNV-1a over the screen (0x6000-0x7fff) and the audio block
        for (int k = 0x6000; k < 0x8000; k++) hash = (hash ^ memory->data[k]) * 16777619u;
        for (int k = 0; k < 368; k++) hash = (hash ^ (uint16_t)abuf[k]) * 16777619u;
        if (f % 300 == 299) printf("frame %d hash %08x\n", f, hash);
        std::string cur = vm->CurrentCartFilename();
        if (cur.find("DEFAULT") != std::string::npos) { printf("frame %d: switched to default cart\n", f); return 1; }
    }
    if (getenv("HL_DUMP8000")) {
        int len = memory->data[0x8000] | (memory->data[0x8001] << 8);
        printf("0x8000 length %d, text: %.120s\n", len, (const char*)&memory->data[0x8002]);
    }
    printf("ok, %d frames\n", frames);
    return 0;
}
