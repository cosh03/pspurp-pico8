// FAKE-08 host for the Sony PSP (native pspsdk: sceGu, sceCtrl, sceAudio SRC channel).
// Notes on design decisions are in PSP_PORT.md at the repository root.

#include "pspurp_remote.h"
#include "pspurp_flip.h"
#include "pspurp_controls.h"
#include <pspkernel.h>
#include <pspdisplay.h>
#include <pspgu.h>
#include <pspctrl.h>
#include <pspaudio.h>
#include <pspsdk.h>

#include <stdio.h>
#include <string.h>
#include <dirent.h>
#include <sys/stat.h>
#include <unistd.h>

#include <string>
#include <vector>
#include <algorithm>

#include "../../../source/host.h"
#include "../../../source/hostVmShared.h"
#include "../../../source/filehelpers.h"
#include "../../../source/logger.h"
#include "psp_platform.h"
#include "lastrun.h"
#include "lua.h"

using namespace std;

namespace {

const int SCR_W = 480;
const int SCR_H = 272;
const int BUF_W = 512;

// ---- video ----------------------------------------------------------------------------------
unsigned int __attribute__((aligned(64))) gu_list[16384];
// PICO-8 screen as a 4 bit texture: PICO-8 stores the left pixel of each pair in the low nibble,
// the same order as GU_PSM_T4, so the screen memory is used as is (no per-pixel CPU work).
uint8_t __attribute__((aligned(64))) tex_t4[128 * 64];
uint32_t __attribute__((aligned(64))) clut[16];
uint32_t abgr_colors[144];
unsigned int last_swap_vcount = 0xFFFFFFFF;
// three 512x272 RGBA8888 screen buffers in VRAM (1.6 MB), latched at vblank (pspurp_flip.c): no tearing,
// and a tick never waits for the display (the third buffer is always free)
static PspurpFlip flip;

struct Vertex {
	float u, v;
	float x, y, z;
};

// ---- timing ---------------------------------------------------------------------------------
unsigned int next_vcount = 0;
int ticks_per_frame = 1; // vblanks per host tick (1 = 60 Hz loop)

bool tick_late = false;   // this tick started after its vblank
int skipped_run = 0;      // consecutive skipped _draw calls
int max_skip = 3;         // psp.ini maxskip=: 1 = PICO-8 behaviour (>= 30 drawn fps)

// ---- input ----------------------------------------------------------------------------------
unsigned int pad_now = 0, pad_prev = 0;
// players.txt pico8_buttons=: "match" (default) puts the symbols together: Cross = PICO-8 ❎ (X, button 5),
// Circle = 🅾️ (O, button 4), Square = 🅾️, Triangle = ❎. "primary" is the old layout: Cross = 🅾️ (the
// usual jump/confirm), Circle/Square = ❎, Triangle = 🅾️.
bool buttons_match = true;
const int STICK_DEAD = 48; // of 128
// Per-game controls.cfg (PSPURP, docs/CONTROLS.md in pspurp-launcher). ctl_active: the game has one; then
// ctl_p8[k] = PSP buttons that press PICO-8 button k (0 left 1 right 2 up 3 down 4 O 5 X 6 pause), ctl_stretch =
// buttons that cycle the stretch mode, ctl_stick = 0 when the stick is off. Without a file: today's layout.
static bool ctl_active = false, ctl_stick = true;
static unsigned int ctl_p8[7], ctl_stretch = PSP_CTRL_SELECT;

// ---- audio ----------------------------------------------------------------------------------
// PICO-8 synthesises at 22050 Hz; psp.ini audiorate=11025 halves the synth work. The hardware
// SRC channel converts either to 44.1 kHz. Blocks last ~23 ms at both rates.
int audio_rate = 11025;   // default: half the synth work (real PSP hardware needs it); psp.ini audiorate=22050
int audio_samples = 512;   // multiple of 64
int audio_bytes = 512 * 4; // stereo s16
uint32_t audio_block_us = 23219;
const int AUDIO_BYTES = 512 * 4; // buffer size (largest block)
const int RING_BLOCKS = 4;
const int DMA_BUFFERS = 4;

struct alignas(64) AudioBlock { uint8_t data[AUDIO_BYTES]; };
AudioBlock ring[RING_BLOCKS];
AudioBlock dma[DMA_BUFFERS];
SceUID ring_free = -1, ring_full = -1, audio_mutex = -1;
SceUID mixer_thread = -1, output_thread = -1;
volatile bool audio_term = false;
volatile bool audio_running = false;
Audio* audio_engine = nullptr;

int mixer_main(SceSize, void*) {
	pspSdkDisableFPUExceptions();
	int write = 0;
	while (!audio_term) {
		if (sceKernelWaitSema(ring_free, 1, nullptr) < 0 || audio_term) break;
		sceKernelWaitSema(audio_mutex, 1, nullptr);
		uint32_t start = sceKernelGetSystemTimeLow();
		audio_engine->FillAudioBuffer(ring[write].data, 0, audio_samples);
		uint32_t used = sceKernelGetSystemTimeLow() - start;
		sceKernelSignalSema(audio_mutex, 1);
		psp_stats.audio_blocks++;
		psp_stats.audio_us += used;
		if (used > psp_stats.audio_max_us) psp_stats.audio_max_us = used;
		// This thread outranks the game. If mixing cannot keep up the ring never fills and the game
		// would starve: give it time (sound gets gaps, game keeps running).
		if (used > audio_block_us * 6 / 10) sceKernelDelayThread(used / 2);
		sceKernelSignalSema(ring_full, 1);
		write = (write + 1) % RING_BLOCKS;
	}
	return 0;
}

int output_main(SceSize, void*) {
	pspSdkDisableFPUExceptions();
	if (sceAudioSRCChReserve(audio_samples, audio_rate, 2) < 0) {
		psp_stats.audio_error = 1;
		return 0;
	}
	int read = 0, di = 0;
	while (!audio_term) {
		AudioBlock& out = dma[di];
		SceUInt timeout = audio_block_us / 2;
		if (sceKernelWaitSema(ring_full, 1, &timeout) == 0) {
			if (audio_term) break;
			memcpy(out.data, ring[read].data, audio_bytes);
			sceKernelSignalSema(ring_free, 1);
			read = (read + 1) % RING_BLOCKS;
		} else {
			memset(out.data, 0, audio_bytes);
			psp_stats.audio_underruns++;
		}
		sceKernelDcacheWritebackRange(out.data, audio_bytes);
		sceAudioSRCOutputBlocking(PSP_AUDIO_VOLUME_MAX, out.data);
		di = (di + 1) % DMA_BUFFERS;
	}
	sceAudioSRCChRelease();
	return 0;
}

void audio_start() {
	if (audio_running) return;
	audio_term = false;
	ring_free = sceKernelCreateSema("f08 ring free", 0, RING_BLOCKS, RING_BLOCKS, nullptr);
	ring_full = sceKernelCreateSema("f08 ring full", 0, 0, RING_BLOCKS, nullptr);
	// game thread priority is 0x20; output must never wait for the game, mixer neither
	output_thread = sceKernelCreateThread("f08 audio out", output_main, 0x12, 0x2000, PSP_THREAD_ATTR_USER, nullptr);
	mixer_thread = sceKernelCreateThread("f08 audio mix", mixer_main, 0x14, 0x10000, PSP_THREAD_ATTR_USER, nullptr);
	if (output_thread >= 0) sceKernelStartThread(output_thread, 0, nullptr);
	if (mixer_thread >= 0) sceKernelStartThread(mixer_thread, 0, nullptr);
	audio_running = true;
}

void audio_stop() {
	if (!audio_running) return;
	audio_term = true;
	// wake both threads so they see audio_term
	sceKernelSignalSema(ring_free, 1);
	sceKernelSignalSema(ring_full, 1);
	SceUInt t = 500000;
	if (mixer_thread >= 0) { sceKernelWaitThreadEnd(mixer_thread, &t); sceKernelDeleteThread(mixer_thread); }
	t = 500000;
	if (output_thread >= 0) { sceKernelWaitThreadEnd(output_thread, &t); sceKernelDeleteThread(output_thread); }
	sceKernelDeleteSema(ring_free);
	sceKernelDeleteSema(ring_full);
	mixer_thread = output_thread = ring_free = ring_full = -1;
	audio_running = false;
}

uint8_t to_p8(unsigned int b) {
	uint8_t r = 0;
	if (ctl_active) {
		for (int k = 0; k < 7; k++) if (b & ctl_p8[k]) r |= 1 << k;
		return r;
	}
	if (b & PSP_CTRL_LEFT) r |= P8_KEY_LEFT;
	if (b & PSP_CTRL_RIGHT) r |= P8_KEY_RIGHT;
	if (b & PSP_CTRL_UP) r |= P8_KEY_UP;
	if (b & PSP_CTRL_DOWN) r |= P8_KEY_DOWN;
	if (buttons_match) {
		if (b & (PSP_CTRL_CIRCLE | PSP_CTRL_SQUARE)) r |= P8_KEY_O;
		if (b & (PSP_CTRL_CROSS | PSP_CTRL_TRIANGLE)) r |= P8_KEY_X;
	} else {
		// PICO-8 O (Z key, usually "jump/confirm") on Cross, X on Circle / Square
		if (b & (PSP_CTRL_CROSS | PSP_CTRL_TRIANGLE)) r |= P8_KEY_O;
		if (b & (PSP_CTRL_CIRCLE | PSP_CTRL_SQUARE)) r |= P8_KEY_X;
	}
	if (b & PSP_CTRL_START) r |= P8_KEY_PAUSE;
	return r;
}

bool dir_exists(const string& p) {
	struct stat st;
	return stat(p.c_str(), &st) == 0 && S_ISDIR(st.st_mode);
}

void list_carts_in(const string& dir, vector<string>& out) {
	DIR* d = opendir(dir.c_str());
	if (!d) return;
	struct dirent* e;
	while ((e = readdir(d)) != nullptr) {
		string n = e->d_name;
		if (n.empty() || n[0] == '.') continue;
		string lower = n;
		std::transform(lower.begin(), lower.end(), lower.begin(), ::tolower);
		if (hasEnding(lower, ".p8") || hasEnding(lower, ".p8.png") || hasEnding(lower, ".png"))
			out.push_back(dir + "/" + n);
	}
	closedir(d);
}

} // namespace

PspStats psp_stats;
int psp_tick_drew = -1;

// __f08_skipdraw() for the cart glue (60 fps carts), called before each _draw: when the loop runs
// late (at most max_skip times in a row) this _draw becomes a dry run: its Lua code runs but the
// pixel calls return at once (g_dry_draw, picoluaapi.cpp; cleared after the step). Carts that
// move things in _draw (Feathered Escape's saws) used to run those in slow motion when whole
// _draw calls were skipped. The default 3 keeps the game speed right on the real PSP at >= 15
// drawn fps (Dank Tomb's _draw alone takes about two frames there).
// Dry runs only pay off when the cart's _draw is mostly pixel work. When its Lua itself is the cost
// (Dank Tomb: a dry _draw ~34 ms vs ~38 ms drawn, so the game fell to 30 ticks/s), pspmain measures
// both and sets psp_dry_mode = 0: late _draw calls are then skipped entirely again (returns true).
extern int g_dry_draw;
int psp_dry_mode = 1;
extern "C++" int psp_lua_skipdraw(lua_State* L) {
	bool skip = tick_late && skipped_run < max_skip;
	g_dry_draw = skip && psp_dry_mode ? 1 : 0;
	psp_tick_drew = skip ? 0 : 1;
	skipped_run = skip ? skipped_run + 1 : 0;
	if (skip) psp_stats.cart_draw_skips++;
	lua_pushboolean(L, skip && !psp_dry_mode);
	return 1;
}
volatile int psp_exit_requested = 0;
std::string psp_eboot_dir = "ms0:/PSP/GAME/FAKE08";

void psp_audio_lock() { if (audio_mutex >= 0) sceKernelWaitSema(audio_mutex, 1, nullptr); }
void psp_audio_unlock() { if (audio_mutex >= 0) sceKernelSignalSema(audio_mutex, 1); }
void psp_audio_shutdown() { audio_stop(); }

Host::Host(int, int) {
	_logFilePrefix = psp_eboot_dir + "/";
	_cartDirectory = PSP_CART_ROOT;
	mkdir((_logFilePrefix + "cdata").c_str(), 0777);
	if (!dir_exists(_cartDirectory)) mkdir(_cartDirectory.c_str(), 0777);
}

void Host::setPlatformParams(int, int, uint32_t, uint32_t, uint32_t, std::string, std::string, std::string) {}

// Called by main with the game folder (direct launch only), and again (reload) when the HOME menu signals new
// controls (stage 3, live). Masks are built here, never per frame.
static char ctl_dir[256];
static unsigned int ctl_block = 0;   // after a reload: PSP inputs held at the swap, ignored until let go
static void build_controls(const char* game_dir, bool reload) {
	static pspurp_controls c;
	static const char* const keys[7] = { "left", "right", "up", "down", "o", "x", "pause" };
	ctl_active = false;
	ctl_stick = true;
	ctl_stretch = PSP_CTRL_SELECT;
	memset(ctl_p8, 0, sizeof ctl_p8);
	bool have = pspurp_controls_load(&c, game_dir, "pico8") != 0;
	if (have) {
		ctl_active = true;
		ctl_stretch = 0;
		for (int i = 0; i < PCTL_N; i++) {
			const char* v = c.act[i];
			pspurp_action a;
			while (pspurp_action_next(&v, &a)) {
				if (!strcmp(a.kind, "p8")) {
					for (int k = 0; k < 7; k++) if (pctl_strieq(a.arg, keys[k])) ctl_p8[k] |= pspurp_ctl_masks[i];
				} else if (!strcmp(a.kind, "sys") && pctl_strieq(a.arg, "stretch")) ctl_stretch |= pspurp_ctl_masks[i];
			}
		}
		ctl_stick = !pctl_strieq(c.stick, "off") && !pctl_strieq(c.stick, "none");
		char line[200];
		snprintf(line, sizeof line, "preset=%s stick=%s L=%x R=%x U=%x D=%x O=%x X=%x pause=%x stretch=%x", c.preset,
		         ctl_stick ? "dpad" : "off", ctl_p8[0], ctl_p8[1], ctl_p8[2], ctl_p8[3], ctl_p8[4], ctl_p8[5], ctl_p8[6], ctl_stretch);
		Logger_Write("controls.cfg: %s\n", line);
		lr_line("controls", line);
	}
	if (reload) {
		char line[128];
		snprintf(line, sizeof line, "controls: reloaded (preset %s)", have ? c.preset : "built-in");
		Logger_Write("%s\n", line);
		lr_line("note", line);
	}
}

void psp_load_controls(const char* game_dir) {
	build_controls(game_dir, false);
	snprintf(ctl_dir, sizeof ctl_dir, "%s", game_dir);
	pspurp_controls_watch(game_dir);
}

// ms0:/PSP/PSPURP/players.txt (written by the PSPURP launcher, may be missing): key=value lines.
static void read_players_txt() {
	if (FILE* f = fopen("ms0:/PSP/PSPURP/players.txt", "r")) {
		char line[128], val[32];
		while (fgets(line, sizeof line, f)) {
			if (sscanf(line, " pico8_buttons = %31[a-z]", val) == 1)
				buttons_match = strcmp(val, "primary") != 0;
		}
		fclose(f);
	}
	if (ctl_active) { lr_line("pico8_buttons", "controls.cfg"); return; }   // the game's controls.cfg wins
	const char* mode = buttons_match ? "match" : "primary";
	Logger_Write("pico8_buttons=%s (%s)\n", mode,
	             buttons_match ? "cross=X circle=O square=O triangle=X" : "cross=O circle=X square=X triangle=O");
	lr_line("pico8_buttons", mode);
}

void Host::oneTimeSetup(Audio* audio) {
	audio_engine = audio;
	read_players_txt();
	audio_mutex = sceKernelCreateSema("f08 audio lock", 0, 1, 1, nullptr);

	sceCtrlSetSamplingCycle(0);
	sceCtrlSetSamplingMode(PSP_CTRL_MODE_ANALOG);

	for (int i = 0; i < 144; i++) {
		Color c = _paletteColors[i];
		abgr_colors[i] = 0xFF000000u | ((uint32_t)c.Blue << 16) | ((uint32_t)c.Green << 8) | c.Red;
	}

	sceGuInit();
	// sceGuInit leaves the swap at PSP_DISPLAY_SETBUF_NEXTHSYNC (flip mid-scan: tearing). Flip at the
	// next vblank instead; drawFrame's last_swap_vcount check keeps it from drawing into the buffer
	// that is still on screen until then.
	guSwapBuffersBehaviour(PSP_DISPLAY_SETBUF_NEXTFRAME);
	sceGuStart(GU_DIRECT, gu_list);
	sceGuDrawBuffer(GU_PSM_8888, (void*)0, BUF_W);
	sceGuDispBuffer(SCR_W, SCR_H, (void*)(BUF_W * SCR_H * 4), BUF_W);
	sceGuOffset(2048 - SCR_W / 2, 2048 - SCR_H / 2);
	sceGuViewport(2048, 2048, SCR_W, SCR_H);
	sceGuScissor(0, 0, SCR_W, SCR_H);
	sceGuEnable(GU_SCISSOR_TEST);
	sceGuDisable(GU_DEPTH_TEST);
	sceGuDisable(GU_BLEND);
	sceGuEnable(GU_TEXTURE_2D);
	sceGuClearColor(0xFF000000);
	sceGuClear(GU_COLOR_BUFFER_BIT);
	sceGuFinish();
	sceGuSync(0, 0);
	sceDisplayWaitVblankStart();
	sceGuDisplay(GU_TRUE);
	{
		const unsigned fb = BUF_W * SCR_H * 4;
		void* bufs[3] = {(void*)0x44000000, (void*)(0x44000000 + fb), (void*)(0x44000000 + 2 * fb)};
		pspurp_flip_init(&flip, 3, bufs, BUF_W, PSP_DISPLAY_PIXEL_FORMAT_8888);   // shows the cleared buffer 0
	}

	loadSettingsIni();
	if (FILE* f = fopen((_logFilePrefix + "psp.ini").c_str(), "r")) {
		char line[128];
		while (fgets(line, sizeof line, f)) {
			int v;
			if (sscanf(line, "maxskip=%d", &v) == 1 && v >= 0 && v <= 8) max_skip = v;
			if (sscanf(line, "audiorate=%d", &v) == 1 && (v == 11025 || v == 22050)) audio_rate = v;
		}
		fclose(f);
	}
	if (stretch != PixelPerfect && stretch != StretchToFit && stretch != StretchToFill)
		stretch = PixelPerfect;

	audio_samples = audio_rate == 11025 ? 256 : 512;
	audio_bytes = audio_samples * 4;
	audio_block_us = (uint32_t)((uint64_t)audio_samples * 1000000 / audio_rate);
	audio->setRateShift(audio_rate == 11025 ? 1 : 0);
	Logger_Write("audio: %d Hz, %d-sample blocks, maxskip %d\n", audio_rate, audio_samples, max_skip);

	next_vcount = sceDisplayGetVcount();
	audio_start();
}

void Host::oneTimeCleanup() {
	audio_stop();
	saveSettingsIni();
	sceGuTerm();
}

void Host::setTargetFps(int targetFps) {
	ticks_per_frame = targetFps >= 60 ? 1 : 2;
}

void Host::changeStretch() {
	if (!stretchKeyPressed || resizekey != YesResize) return;
	stretchKeyPressed = false;
	if (stretch == PixelPerfect) stretch = StretchToFit;
	else if (stretch == StretchToFit) stretch = StretchToFill;
	else stretch = PixelPerfect;
}

void Host::forceStretch(StretchOption newStretch) {
	stretch = newStretch;
}

InputState_t Host::scanInput() {
	SceCtrlData pad;
	sceCtrlPeekBufferPositive(&pad, 1);
	pspurp_remote_apply(&pad);   /* PSPURP developer mode: buttons / stick sent from the PC (press.sh, stick.sh) */
	if (ctl_dir[0] && pspurp_controls_changed()) {   // the HOME menu saved new controls (stage 3): re-apply now
		build_controls(ctl_dir, true);
		ctl_block = ~0u;   // everything held now reads as released until let go (no stuck or phantom press)
	}
	unsigned int b = pad.Buttons;
	int ax = ctl_stick ? (int)pad.Lx - 128 : 0, ay = ctl_stick ? (int)pad.Ly - 128 : 0;
	if (ax < -STICK_DEAD) b |= PSP_CTRL_LEFT;
	if (ax > STICK_DEAD) b |= PSP_CTRL_RIGHT;
	if (ay < -STICK_DEAD) b |= PSP_CTRL_UP;
	if (ay > STICK_DEAD) b |= PSP_CTRL_DOWN;
	if (ctl_block) { ctl_block &= b; b &= ~ctl_block; }
	pad_prev = pad_now;
	pad_now = b;
	unsigned int down = pad_now & ~pad_prev;
	stretchKeyPressed = (down & ctl_stretch) != 0;
	// L + R + Start: quit like HOME (same exit path, also usable where HOME is not)
	const unsigned int quit_combo = PSP_CTRL_LTRIGGER | PSP_CTRL_RTRIGGER | PSP_CTRL_START;
	if ((pad_now & quit_combo) == quit_combo) psp_exit_requested = 1;

	currKDown = to_p8(down);
	currKHeld = to_p8(pad_now);
	return InputState_t{currKDown, currKHeld, 0, 0, 0};
}

bool Host::shouldQuit() {
	return psp_exit_requested != 0;
}

bool Host::shouldRunMainLoop() {
	return psp_exit_requested == 0;
}

// Paced on the display's vblank counter (59.94 Hz). When a tick runs late the next one starts
// right away (no sleep) instead of waiting for a vblank, so a heavy frame followed by light ones
// (skipped draws, 30 fps odd ticks) averages out. Only after a long stall (>8 vblanks, e.g.
// loading) does the schedule restart; dropping time earlier made heavy carts run in slow motion.
void Host::waitForTargetFps() {
	unsigned int vc = sceDisplayGetVcount();
	tick_late = (int)(vc - next_vcount) > 0;
	if ((int)(next_vcount - vc) > 0) {
		uint64_t idle0 = sceKernelGetSystemTimeWide();
		while ((int)(next_vcount - sceDisplayGetVcount()) > 0)
			sceDisplayWaitVblankStart();
		psp_stats.idle_us += (uint32_t)(sceKernelGetSystemTimeWide() - idle0);
	} else if ((int)(vc - next_vcount) > 8) {
		next_vcount = vc;
		psp_stats.resyncs++;
	}
	next_vcount += 1;
	psp_stats.ticks++;
}

void Host::drawFrame(uint8_t* picoFb, uint8_t* screenPaletteMap, uint8_t drawMode) {
	// a buffer that is neither on screen nor latched (triple buffering: never waits)
	void* draw_buf = pspurp_flip_next_draw(&flip);

	uint32_t draw_t0 = sceKernelGetSystemTimeLow();
	memcpy(tex_t4, picoFb, sizeof tex_t4);
	for (int i = 0; i < 16; i++) clut[i] = abgr_colors[screenPaletteMap[i] & 0x8f];
	sceKernelDcacheWritebackRange(tex_t4, sizeof tex_t4);
	sceKernelDcacheWritebackRange(clut, sizeof clut);

	float x0, y0, w, h;
	int filter = GU_NEAREST;
	if (stretch == PixelPerfect) { w = h = 256; }
	else { w = h = 272; if (stretch == StretchToFill) filter = GU_LINEAR; }
	x0 = (SCR_W - w) / 2;
	y0 = (SCR_H - h) / 2;

	// texture coordinates of the screen corners TL, TR, BL, BR
	float su = 128, sv = 128; // source size (stretch modes show a part)
	switch (drawMode) {
		case 1: su = 64; break;
		case 2: sv = 64; break;
		case 3: su = sv = 64; break;
	}
	float tl[2] = {0, 0}, tr[2] = {su, 0}, bl[2] = {0, sv}, br[2] = {su, sv};
	auto set = [](float* d, float a, float b) { d[0] = a; d[1] = b; };
	switch (drawMode) {
		case 129: set(tl, 128, 0); set(tr, 0, 0); set(bl, 128, 128); set(br, 0, 128); break;
		case 130: set(tl, 0, 128); set(tr, 128, 128); set(bl, 0, 0); set(br, 128, 0); break;
		case 131: case 134: set(tl, 128, 128); set(tr, 0, 128); set(bl, 128, 0); set(br, 0, 0); break;
		case 133: set(tl, 0, 128); set(tr, 0, 0); set(bl, 128, 128); set(br, 128, 0); break;
		case 135: set(tl, 128, 0); set(tr, 128, 128); set(bl, 0, 0); set(br, 0, 128); break;
	}

	sceGuStart(GU_DIRECT, gu_list);
	sceGuDrawBufferList(GU_PSM_8888, pspurp_flip_vram_off(draw_buf), BUF_W);
	sceGuClearColor(0xFF000000);
	sceGuClear(GU_COLOR_BUFFER_BIT);
	sceGuClutMode(GU_PSM_8888, 0, 0x0F, 0);
	sceGuClutLoad(2, clut); // 2 blocks of 8 colours
	sceGuTexMode(GU_PSM_T4, 0, 0, 0);
	sceGuTexImage(0, 128, 128, 128, tex_t4);
	sceGuTexFunc(GU_TFX_REPLACE, GU_TCC_RGB);
	sceGuTexFilter(filter, filter);
	sceGuTexWrap(GU_CLAMP, GU_CLAMP);
	sceGuTexFlush();

	Vertex* v = (Vertex*)sceGuGetMemory(4 * sizeof(Vertex));
	v[0] = {tl[0], tl[1], x0, y0, 0};
	v[1] = {tr[0], tr[1], x0 + w, y0, 0};
	v[2] = {bl[0], bl[1], x0, y0 + h, 0};
	v[3] = {br[0], br[1], x0 + w, y0 + h, 0};
	sceGuDrawArray(GU_TRIANGLE_STRIP, GU_TEXTURE_32BITF | GU_VERTEX_32BITF | GU_TRANSFORM_2D, 4, 0, v);
	sceGuFinish();
	sceGuSync(0, 0);
	pspurp_flip_present(&flip, draw_buf); // shown from the next vblank; a newer frame before it replaces it
	last_swap_vcount = sceDisplayGetVcount();
	psp_stats.draws++;
	psp_stats.draw_us += sceKernelGetSystemTimeLow() - draw_t0;
}

// The PSP host mixes audio on its own threads (see mixer_main), not from the game loop.
bool Host::shouldFillAudioBuff() { return false; }
void* Host::getAudioBufferPointer() { return nullptr; }
size_t Host::getAudioBufferSize() { return 0; }
void Host::playFilledAudioBuffer() {}

double Host::deltaTMs() { return 1000.0 / 60.0; }

vector<string> Host::listcarts() {
	vector<string> carts;
	list_carts_in(_cartDirectory, carts);
	// the top-level PICO-8 folder also shows the carts bundled next to the EBOOT
	if (_cartDirectory == PSP_CART_ROOT) list_carts_in(psp_eboot_dir + "/roms", carts);
	return carts;
}

const char* Host::logFilePrefix() { return _logFilePrefix.c_str(); }

std::string Host::customBiosLua() {
	return "cartpath = \"" PSP_CART_ROOT "/\"\n"
	       "selectbtn = \"circle\"\n"
	       "pausebtn = \"start\"\n"
	       "exitbtn = \"home\"\n"
	       "sizebtn = \"select to cycle screen sizes\"\n";
}

std::string Host::getCartDirectory() { return _cartDirectory; }

std::vector<std::string> Host::listdirs() {
	std::vector<std::string> dirs;
	DIR* d = opendir(_cartDirectory.c_str());
	if (!d) return dirs;
	struct dirent* e;
	while ((e = readdir(d)) != nullptr) {
		if (e->d_name[0] == '.') continue;
		if (dir_exists(_cartDirectory + "/" + e->d_name)) dirs.push_back(e->d_name);
	}
	closedir(d);
	return dirs;
}
