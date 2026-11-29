// FAKE-08 PSP entry point (replaces source/main.cpp on this platform).
//
// Start modes:
//   - no arguments, no rpgp-launch.txt: the FAKE-08 cart picker (ms0:/PICO8 + <EBOOT dir>/roms)
//   - argv[1] = cart path, argv[2] = EBOOT to start on exit (same convention as the TUPRP
//     RetroArch cores; argv[0] is this EBOOT)
//   - rpgp-launch.txt next to the EBOOT (TUPRP per-game icon):
//         kind=pico8
//         rom=dankrelease.p8.png        (relative to the EBOOT folder, or ms0:/...)
//         return=none                   (or an EBOOT path to start on exit)
//   In the direct modes leaving the cart (HOME, or the pause menu's "exit to menu") exits.

#include <pspkernel.h>
#include <psppower.h>
#include <pspdisplay.h>
#include <pspsdk.h>

#include <stdio.h>
#include <string.h>
#include <string>

#include "../../../source/vm.h"
#include "../../../source/logger.h"
#include "../../../source/host.h"
#include "../../../source/hostVmShared.h"
#include "../../../source/PicoRam.h"
#include "psp_platform.h"
#include "psp_exec.h"

PSP_MODULE_INFO("FAKE08", 0, 1, 0);
PSP_MAIN_THREAD_ATTR(THREAD_ATTR_USER | THREAD_ATTR_VFPU);
PSP_HEAP_SIZE_KB(-2048);

unsigned int psp_lua_ops = 0;
static const char DEFAULT_CART[] = "__FAKE08-DEFAULT.p8";
static char return_path[256] = "";

static int exit_callback(int, int, void*) {
	psp_exit_requested = 1;
	// the main loop saves cart data and exits; if it is stuck (endless Lua loop) leave anyway
	for (int i = 0; i < 40; i++) sceKernelDelayThread(100000);
	sceKernelExitGame();
	return 0;
}

static int callback_thread(SceSize, void*) {
	int cbid = sceKernelCreateCallback("f08 exit", exit_callback, nullptr);
	sceKernelRegisterExitCallback(cbid);
	sceKernelSleepThreadCB();
	return 0;
}

static void trim(char* s) {
	char* e = s + strlen(s);
	while (e > s && (e[-1] == '\n' || e[-1] == '\r' || e[-1] == ' ' || e[-1] == '\t')) *--e = 0;
}

static std::string resolve(const std::string& dir, const char* v) {
	if (strchr(v, ':') || v[0] == '/') return v;
	return dir + "/" + v;
}

// Reads rpgp-launch.txt; returns the cart path ("" if none)
static std::string read_launch_file(const std::string& dir) {
	std::string cart;
	FILE* f = fopen((dir + "/rpgp-launch.txt").c_str(), "r");
	if (!f) return cart;
	char line[320];
	while (fgets(line, sizeof line, f)) {
		trim(line);
		char* eq = strchr(line, '=');
		if (!eq || line[0] == '#') continue;
		*eq = 0;
		const char* v = eq + 1;
		if (!strcmp(line, "rom") && *v) cart = resolve(dir, v);
		else if (!strcmp(line, "return")) snprintf(return_path, sizeof return_path, "%s", v);
	}
	fclose(f);
	return cart;
}

int main(int argc, char* argv[]) {
	// 333 MHz before anything else (the default is 222 MHz)
	scePowerSetClockFrequency(333, 333, 166);
	pspSdkDisableFPUExceptions();

	SceUID th = sceKernelCreateThread("f08 callbacks", callback_thread, 0x11, 0x1000, PSP_THREAD_ATTR_USER, nullptr);
	if (th >= 0) sceKernelStartThread(th, 0, nullptr);

	if (argc > 0 && argv[0]) {
		std::string p = argv[0];
		size_t s = p.find_last_of('/');
		if (s != std::string::npos) psp_eboot_dir = p.substr(0, s);
	}

	std::string cart;
	if (argc > 1 && argv[1] && argv[1][0]) {
		cart = argv[1];
		if (argc > 2 && argv[2]) snprintf(return_path, sizeof return_path, "%s", argv[2]);
	} else {
		cart = read_launch_file(psp_eboot_dir);
	}
	if (!strcmp(return_path, "none")) return_path[0] = 0;
	const bool direct = !cart.empty();

	Host* host = new Host(0, 0);
	PicoRam* memory = new PicoRam();
	memory->Reset();
	Audio* audio = new Audio(memory);

	Logger_Initialize(host->logFilePrefix());
	Logger_Write("FAKE-08 PSP: argv0=%s cart=%s return=%s\n", argc > 0 ? argv[0] : "", cart.c_str(), return_path);
#ifdef PSP_COUNT_OPS
	{ // calibration: 10M iterations of a 4-instruction loop
		uint64_t t0 = sceKernelGetSystemTimeWide();
		volatile int sink = 0;
		for (int i = 0; i < 10000000; i++) sink = sink + i;
		Logger_Write("calibration: 10M loop = %u us\n", (unsigned)(sceKernelGetSystemTimeWide() - t0));
	}
#endif
	Vm* vm = new Vm(host, memory, nullptr, nullptr, audio);

	AudioLockHooks::lock = psp_audio_lock;
	AudioLockHooks::unlock = psp_audio_unlock;
	host->setUpPaletteColors();
	host->oneTimeSetup(audio);
	host->setTargetFps(60);
	vm->SetCartList(host->listcarts());

	if (direct) vm->LoadCart(cart, true);
	else vm->LoadBiosCart();
	vm->vm_run();

	bool cart_started = direct && vm->CurrentCartFilename() != DEFAULT_CART;
	uint64_t stat_t0 = sceKernelGetSystemTimeWide();
	uint64_t busy_us = 0;
	uint32_t stat_ticks0 = 0, stat_draws0 = 0, worst_us = 0;
	uint32_t audio_us0 = 0, audio_blocks0 = 0;
	uint64_t upd_draw_us = 0, upd_only_us = 0;
	uint32_t upd_draw_n = 0, upd_only_n = 0;

	while (host->shouldRunMainLoop()) {
		host->waitForTargetFps();
		if (host->shouldQuit()) break;
		uint64_t t0 = sceKernelGetSystemTimeWide();

		// Audio state (sfx/music) is changed by the cart; the mixer thread must not run meanwhile
		// No audio lock around the whole step (it took 35-60 ms on the PSP and starved the
		// mixer): sfx()/music()/reset take the lock themselves (AudioLock in Audio.cpp)
		psp_tick_drew = -1;
		uint32_t step0 = sceKernelGetSystemTimeLow();
		vm->Step();
		uint32_t step_us = sceKernelGetSystemTimeLow() - step0;
		// cost of a frame with and without _draw (60 fps carts); audio preemption included
		if (psp_tick_drew == 1) { upd_draw_us += step_us; upd_draw_n++; }
		else if (psp_tick_drew == 0) { upd_only_us += step_us; upd_only_n++; }
		host->changeStretch(); // Select, seen by the cart's last button scan

		if (direct) {
			bool on_menu = vm->CurrentCartFilename() == DEFAULT_CART;
			if (!on_menu) cart_started = true;
			else if (cart_started) break; // "exit to menu" in direct mode = leave
		}

		host->drawFrame(vm->GetPicoInteralFb(), vm->GetScreenPaletteMap(), memory->drawState.drawMode);

		uint32_t used = (uint32_t)(sceKernelGetSystemTimeWide() - t0);
		busy_us += used;
		if (used > worst_us) worst_us = used;
		uint64_t now = sceKernelGetSystemTimeWide();
		if (now - stat_t0 >= 5000000) {
			uint32_t dt = (uint32_t)(now - stat_t0);
			uint32_t ab = psp_stats.audio_blocks - audio_blocks0;
			uint32_t au = (uint32_t)psp_stats.audio_us - audio_us0;
#ifdef PSP_COUNT_OPS
			Logger_Write("lua ops/s=%u ", (unsigned)((uint64_t)psp_lua_ops * 1000000 / dt));
			psp_lua_ops = 0;
#endif
			Logger_Write("step_us: update+draw=%u update_only=%u ",
				upd_draw_n ? (unsigned)(upd_draw_us / upd_draw_n) : 0, upd_only_n ? (unsigned)(upd_only_us / upd_only_n) : 0);
			upd_draw_us = upd_only_us = 0;
			upd_draw_n = upd_only_n = 0;
			Logger_Write("draw=%u%% cart_draw_skips=%u ", (unsigned)(psp_stats.draw_us * 100 / dt), psp_stats.cart_draw_skips);
			psp_stats.cart_draw_skips = 0;
			psp_stats.draw_us = 0;
			Logger_Write("stats: ticks/s=%.1f draws/s=%.1f cart_fps=%d busy=%u%% worst_tick=%uus audio=%u%% (max block %uus, underruns %u) skips=%u resyncs=%u\n",
				(psp_stats.ticks - stat_ticks0) * 1e6f / dt, (psp_stats.draws - stat_draws0) * 1e6f / dt,
				vm->getFps(), (unsigned)(busy_us * 100 / dt), worst_us,
				ab ? (unsigned)((uint64_t)au * 100 / dt) : 0, psp_stats.audio_max_us,
				psp_stats.audio_underruns, psp_stats.draw_skips, psp_stats.resyncs);
			stat_t0 = now;
			busy_us = 0;
			worst_us = 0;
			stat_ticks0 = psp_stats.ticks;
			stat_draws0 = psp_stats.draws;
			audio_us0 = (uint32_t)psp_stats.audio_us;
			audio_blocks0 = psp_stats.audio_blocks;
			psp_stats.audio_max_us = 0;
		}
	}

	Logger_Write("exiting\n");
	psp_audio_shutdown(); // stop the audio threads before anything they use goes away
	vm->CloseCart();      // writes cartdata
	host->oneTimeCleanup();
	Logger_Exit();

	if (return_path[0]) {
		char err[256];
		psp_exec_eboot(return_path, psp_eboot_dir.c_str(), err, sizeof err);
		// only returns on failure: fall through to the XMB
	}
	sceKernelExitGame();
	return 0;
}
