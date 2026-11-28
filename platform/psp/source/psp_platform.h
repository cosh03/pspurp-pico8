// Shared between the PSP host (PspHost.cpp) and the PSP main loop (pspmain.cpp).
#pragma once
#include <stdint.h>
#include <string>

#define PSP_CART_ROOT "ms0:/PICO8"

struct PspStats {
	uint32_t cart_draw_skips = 0, ticks = 0, draws = 0, draw_skips = 0, resyncs = 0;
	uint64_t idle_us = 0, draw_us = 0;
	uint32_t audio_blocks = 0, audio_max_us = 0, audio_underruns = 0, audio_error = 0;
	uint64_t audio_us = 0;
};

extern PspStats psp_stats;
extern volatile int psp_exit_requested;
extern std::string psp_eboot_dir;

void psp_audio_lock();
void psp_audio_unlock();
void psp_audio_shutdown();
