// FAKE-08 PSP entry point (replaces source/main.cpp on this platform).
//
// Start modes:
//   - no arguments, no pspurp-launch.txt: the FAKE-08 cart picker (ms0:/PICO8 + <EBOOT dir>/roms)
//   - argv[1] = cart path, argv[2] = EBOOT to start on exit (same convention as the PSPURP
//     RetroArch cores; argv[0] is this EBOOT)
//   - pspurp-launch.txt next to the EBOOT (PSPURP per-game icon):
//         kind=pico8
//         rom=dankrelease.p8.png        (relative to the EBOOT folder, or ms0:/...)
//         return=none                   (or an EBOOT path to start on exit)
//   In the direct modes leaving the cart (HOME, or the pause menu's "exit to menu") exits.

#include <pspkernel.h>
#include <psppower.h>
#include <pspdisplay.h>
#include <pspsdk.h>
#include <pspdebug.h>
#include <pspctrl.h>
#include <pspgu.h>

#include <stdio.h>
#include <string.h>
#include <string>
#include <new>

#include "../../../source/vm.h"
#include "../../../source/logger.h"
#include "../../../source/host.h"
#include "../../../source/hostVmShared.h"
#include "../../../source/PicoRam.h"
#include "psp_platform.h"
#include "psp_exec.h"
#include "lastrun.h"
#include "cardfile.h"
#include "cartio.h"
#include "pspurp_remote.h"

PSP_MODULE_INFO("FAKE08", 0, 1, 0);
PSP_MAIN_THREAD_ATTR(THREAD_ATTR_USER | THREAD_ATTR_VFPU);
PSP_HEAP_SIZE_KB(-2048);
PSP_HEAP_THRESHOLD_SIZE_KB(3072);   // this PSPSDK ignores a negative heap size: the heap is the largest free block minus
                                    // this threshold (default 512 KB). 3 MB stay outside it: thread stacks, audio and the
                                    // PSPURP HOME menu's 272 KB overlay (without it HOME fell through to the XMB dialog)

unsigned int psp_lua_ops = 0;
static const char DEFAULT_CART[] = "__FAKE08-DEFAULT.p8";
static char return_path[256] = "";

static volatile int psp_home_requested = 0;
static volatile int leaving = 0;
static SceUID home_sema = -1;

// Leave the player: the ONE exit path. Ends lastrun.log, stops audio, then chain-loads the return EBOOT
// (the PSPURP launcher gets argv[1] = "pspurp-return=<reason>") or goes back to the XMB. Runs once; a second
// caller (HOME watchdog vs main thread) parks. reason: quit | error | home | oom
extern "C" __attribute__((noreturn)) void psp_leave(const char* reason) {
	int intr = sceKernelCpuSuspendIntr();
	int already = leaving;
	leaving = 1;
	sceKernelCpuResumeIntr(intr);
	if (already) for (;;) sceKernelSleepThread();
	if (!reason) reason = "quit";
	// HOME -> "Quit game? Yes" goes to the XMB like every PSP game (exit=home + leave=xmb, sceKernelExitGame), never to
	// the launcher: the system stays in its exiting state after a HOME quit, so a chain-loaded launcher would get the
	// leftover request and hang on "Please wait" at its own HOME.
	if (psp_home_requested || !strcmp(reason, "home")) lr_home_exit_game();
	lr_exit(reason);
	psp_audio_shutdown();
	if (return_path[0]) {
		static char tag[48], err[256];
		snprintf(tag, sizeof tag, "pspurp-return=%s", reason);
		lr_leave(return_path);
		psp_exec_eboot2(return_path, tag, psp_eboot_dir.c_str(), err, sizeof err);
		lr_printf("note", "chain-load failed: %s", err);
	}
	lr_leave(NULL);
	sceKernelExitGame();
	for (;;) sceKernelSleepThread();
}

// Fatal error screen in the debug font straight into VRAM (no heap, no GU state). Message to lastrun.log first.
extern "C" __attribute__((noreturn)) void psp_fatal(const char* msg) {
	static int in_fatal;
	if (in_fatal++) psp_leave("error");
	if (!msg || !*msg) msg = "Error (details in lastrun.log)";
	if (!lr_has_error()) lr_line("error", msg);
	sceGuSync(0, 0);
	pspDebugScreenInitEx((void*)0x44000000, PSP_DISPLAY_PIXEL_FORMAT_8888, 1);
	pspDebugScreenSetBackColor(0xFF1E1212);   /* PSPURP theme bg #12121E (pspurp-theme/theme.json) */
	pspDebugScreenSetTextColor(0xFFF2ECEC);
	pspDebugScreenClear();
	pspDebugScreenSetXY(0, 1);
	pspDebugScreenPrintf(" The game stopped with an error:\n\n ");
	int col = 0, rows = 0;
	for (const char* c = msg; *c && rows < 27; c++) {
		if (*c == '\r') continue;
		if (*c == '\n' || col >= 58) {
			pspDebugScreenPrintf("\n ");
			col = 0; rows++;
			if (*c == '\n') continue;
		}
		pspDebugScreenPrintf("%c", *c == '\t' ? ' ' : *c);
		col++;
	}
	pspDebugScreenSetXY(0, 32);
	pspDebugScreenPrintf(" Details in lastrun.log.   Press any button to leave.");
	SceCtrlData pad;
	for (int i = 0; i < 3600; i++) {
		sceDisplayWaitVblankStart();
		if (psp_home_requested) psp_leave("home");
		if (i > 60) {
			sceCtrlPeekBufferPositive(&pad, 1);
			if (pad.Buttons & 0xF3F9) break;
		}
	}
	psp_leave("error");
}

// libc exit()/abort() and C++ terminate (an exception, a failed new) must not go straight to the XMB:
// linked with -Wl,--wrap=exit,--wrap=abort
extern "C" void __wrap_exit(int) {
	lr_line("note", "exit() called");
	psp_leave(psp_home_requested ? "home" : "quit");
}
extern "C" void __wrap_abort(void) { psp_fatal("abort() called (an assertion, an uncaught C++ exception or a fatal library error)"); }
static void on_new_failure() {
	lr_line("oom", "C++ allocation failed");
	psp_fatal("Out of memory (C++ allocation failed)");
}
// called by the VM / printh hooks (psp_platform.h) for errors the cart or the loader hit
extern "C" void psp_report_error(const char* msg) { lr_line("error", msg); }
extern "C" void psp_report_oom(const char* what) { lr_line("oom", what); }

// HOME -> "Quit game? Yes": the callback raises the flags and returns; the main loop saves cart data and leaves.
// If it is stuck (endless Lua loop), the watchdog thread leaves after 3 s.
static int exit_callback(int, int, void*) {
	psp_home_requested = 1;
	psp_exit_requested = 1;
	if (home_sema >= 0) sceKernelSignalSema(home_sema, 1);
	return 0;
}
static int home_watchdog(SceSize, void*) {
	sceKernelWaitSema(home_sema, 1, nullptr);
	sceKernelDelayThread(3000000);
	lr_line("note", "HOME: the main loop did not leave within 3 s");
	psp_leave("home");
}

// Sleep (power switch / auto-sleep): no card write may run across it (HW 2026-12-04: a write across a suspend + wake
// lost the card's whole free space). lr_suspend takes the card locks, syncs and keeps them until resume + 500 ms.
static int power_callback(int, int flags, void*) {
	if (flags & (PSP_POWER_CB_SUSPENDING | PSP_POWER_CB_STANDBY)) lr_suspend(1);
	else if (flags & PSP_POWER_CB_RESUME_COMPLETE) lr_suspend(0);
	return 0;
}
static int callback_thread(SceSize, void*) {
	int cbid = sceKernelCreateCallback("f08 exit", exit_callback, nullptr);
	sceKernelRegisterExitCallback(cbid);
	int pcb = sceKernelCreateCallback("f08 power", power_callback, nullptr);
	if (scePowerRegisterCallback(-1, pcb) < 0)
		for (int slot = 0; slot < 16; slot++) if (scePowerRegisterCallback(slot, pcb) >= 0) break;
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

// Reads pspurp-launch.txt; returns the cart path ("" if none)
static std::string read_launch_file(const std::string& dir) {
	std::string cart;
	FILE* f = fopen((dir + "/pspurp-launch.txt").c_str(), "r");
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

extern int g_dry_draw;
extern int psp_dry_mode;
uint32_t psp_step_start_us;

int main(int argc, char* argv[]) {
	// 333 MHz before anything else (the default is 222 MHz)
	scePowerSetClockFrequency(333, 333, 166);
	pspSdkDisableFPUExceptions();
	lr_measure_heap_kb();

	home_sema = sceKernelCreateSema("f08 home", 0, 0, 1, nullptr);
	SceUID wd = sceKernelCreateThread("f08 home wd", home_watchdog, 0x12, 0x2000, PSP_THREAD_ATTR_USER, nullptr);
	if (wd >= 0) sceKernelStartThread(wd, 0, nullptr);
	SceUID th = sceKernelCreateThread("f08 callbacks", callback_thread, 0x11, 0x1000, PSP_THREAD_ATTR_USER, nullptr);
	if (th >= 0) sceKernelStartThread(th, 0, nullptr);
	std::set_new_handler(on_new_failure);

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

	std::string gdir = psp_eboot_dir;
	{	// lastrun.log next to the cart (the game folder), else next to the EBOOT
		std::string gname = "FAKE-08";
		if (direct) {
			size_t sl = cart.find_last_of('/');
			if (sl != std::string::npos) gdir = cart.substr(0, sl);
			gname = sl != std::string::npos ? cart.substr(sl + 1) : cart;
		}
		lr_start((gdir + "/lastrun.log").c_str(), "pico8", VER_STR " " PSP_GIT_VERSION, gname.c_str(), gdir.c_str(), return_path);
		{	// developer mode: the game id (its folder name) in host0:/pspurp-status
			size_t sl = gdir.find_last_of('/');
			pspurp_remote_set_game((sl != std::string::npos ? gdir.substr(sl + 1) : gdir).c_str(), "pico8");
		}
		lr_printf("mem", "free_kb=%u max_kb=%u total_kb=%u heap_kb=%u", (unsigned)sceKernelTotalFreeMemSize() / 1024,
		          (unsigned)sceKernelMaxFreeMemSize() / 1024, lr_heap_kb_value() + (unsigned)sceKernelTotalFreeMemSize() / 1024, lr_heap_kb_value());
	}

	Host* host = new Host(0, 0);
	PicoRam* memory = new PicoRam();
	memory->Reset();
	Audio* audio = new Audio(memory);

	Logger_Initialize(host->logFilePrefix());
	if (direct) psp_load_controls(gdir.c_str());   // the game's controls.cfg (PSPURP), before oneTimeSetup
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

	lr_milestone("booted");
	if (direct) vm->LoadCart(cart, true);
	else vm->LoadBiosCart();
	if (direct && vm->CurrentCartFilename() != DEFAULT_CART) lr_milestone("game_loaded");
	lr_printf("mem", "after_init free_kb=%u max_kb=%u (the HOME menu overlay needs a 272 KB block)",
	          (unsigned)sceKernelTotalFreeMemSize() / 1024, (unsigned)sceKernelMaxFreeMemSize() / 1024);
	vm->vm_run();
	bool first_frame = false;
	uint64_t lr_t0 = sceKernelGetSystemTimeWide();
	uint32_t lr_ticks0 = psp_stats.ticks, lr_draws0 = psp_stats.draws, lr_worst = 0;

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
		card_write_retry(0);   // memory floor poll + deferred cartdata / settings writes (cardfile.c)
		cartio_flush(false);   // coalesced cstore / printh / serial / screenshot writes, at most once a second
		psp_tick_drew = -1;
		uint32_t step0 = sceKernelGetSystemTimeLow();
		psp_step_start_us = step0;   // stat(1)
		vm->Step();
		g_dry_draw = 0; // a dry _draw ends with the step (also when the cart errored inside it)
		uint32_t step_us = sceKernelGetSystemTimeLow() - step0;
		// cost of a frame with and without _draw (60 fps carts); audio preemption included
		if (psp_tick_drew == 1) { upd_draw_us += step_us; upd_draw_n++; }
		else if (psp_tick_drew == 0) { upd_only_us += step_us; upd_only_n++; }
		{	// dry runs vs full skips: decided once per session from the first 120 dry + 40 drawn steps
			static uint64_t dry_us, full_us;
			static uint32_t dry_n, full_n;
			static bool decided;
			if (!decided && psp_dry_mode) {
				if (psp_tick_drew == 1) { full_us += step_us; full_n++; }
				else if (psp_tick_drew == 0) { dry_us += step_us; dry_n++; }
				if (dry_n >= 120 && full_n >= 40) {
					decided = true;
					uint32_t d = (uint32_t)(dry_us / dry_n), f = (uint32_t)(full_us / full_n);
					if (d * 2 > f) psp_dry_mode = 0;   // a dry _draw costs over half a drawn one
					Logger_Write("skipdraw: dry step %u us, drawn step %u us -> %s\n", d, f, psp_dry_mode ? "dry runs" : "full skips");
					lr_printf("skipdraw", "dry_us=%u drawn_us=%u mode=%s", d, f, psp_dry_mode ? "dry" : "skip");
				}
			}
		}
		host->changeStretch(); // Select, seen by the cart's last button scan

		if (direct) {
			bool on_menu = vm->CurrentCartFilename() == DEFAULT_CART;
			if (!on_menu) cart_started = true;
			else if (cart_started) break; // "exit to menu" in direct mode = leave
		}

		host->drawFrame(vm->GetPicoInteralFb(), vm->GetScreenPaletteMap(), memory->drawState.drawMode);
		if (!first_frame) { first_frame = true; lr_milestone("first_frame"); }

		uint32_t used = (uint32_t)(sceKernelGetSystemTimeWide() - t0);
		busy_us += used;
		if (used > worst_us) worst_us = used;
		uint64_t now = sceKernelGetSystemTimeWide();
		if (used > lr_worst) lr_worst = used;
		if (now - lr_t0 >= 30000000) {   // lastrun.log stats every 30 s (tenths, no float printf)
			uint32_t dt = (uint32_t)(now - lr_t0);
			char st[160];
			snprintf(st, sizeof st, "fps=%u.%u ticks=%u.%u cart_fps=%d worst_ms=%u underruns=%u free_kb=%u",
				(unsigned)((uint64_t)(psp_stats.draws - lr_draws0) * 10000000 / dt) / 10, (unsigned)((uint64_t)(psp_stats.draws - lr_draws0) * 10000000 / dt) % 10,
				(unsigned)((uint64_t)(psp_stats.ticks - lr_ticks0) * 10000000 / dt) / 10, (unsigned)((uint64_t)(psp_stats.ticks - lr_ticks0) * 10000000 / dt) % 10,
				vm->getFps(), (unsigned)(lr_worst / 1000), (unsigned)psp_stats.audio_underruns, (unsigned)sceKernelTotalFreeMemSize() / 1024);
			lr_stats(st);
			lr_t0 = now; lr_ticks0 = psp_stats.ticks; lr_draws0 = psp_stats.draws; lr_worst = 0;
		}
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
	card_write_retry(1);  // a save deferred by the card-write safety gets one more chance before leaving
	if (card_write_pending()) lr_printf("error", "%d card write(s) still deferred at exit (asleep or low memory)", card_write_pending());
	Logger_Exit();

	// quit: HOME -> Yes, L+R+Start, or the pause menu's "exit to menu"; error: left from the runtime error screen
	psp_leave(psp_home_requested ? "home" : (lr_has_error() ? "error" : "quit"));
}
