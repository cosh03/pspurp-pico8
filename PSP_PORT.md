# FAKE-08 on the PSP (PSPURP, PSP Ultimate Revival Project)

Fork of [jtothebell/fake-08](https://github.com/jtothebell/fake-08) (branch `upstream` = 814991a)
with a native PSP platform layer in `platform/psp`. Target: PSP-1000 (32 MB, 333 MHz, CFW).

## Licences (checked 2026-11-28)

Everything in this repository may be redistributed, source and binary, with notices kept:

| Part | Licence | Notes |
|---|---|---|
| fake-08 | MIT | `LICENSE.MD` lists all third-party parts with their licence texts |
| z8lua (`libs/z8lua`, vendored from jtothebell/z8lua e6928578) | MIT (Lua 5.2, PUC-Rio), Eris MIT (F. Nuecke), `fix32.h`/`lpico8lib.c` WTFPL 2 (Sam Hocevar) | |
| zepto8-derived code (synth, filter, emoji, PXA decompressor) | WTFPL 2 | |
| tac08-derived code (font, blitters, cart parsing) | MIT | |
| lodepng | zlib | |
| miniz | MIT | |
| simpleini | MIT | |
| oval drawing (`graphics.cpp`, StackOverflow answer 8448181) | CC BY-SA 3.0 | a few lines; attribution is in the source and LICENSE.MD |
| pspsdk / newlib / libstdc++ | BSD / newlib licences / GPL + runtime exception | normal homebrew linking, no obligation on our code |

Not in this repository:
- `kernel_functions.prx` (used only for "return to the launcher", loaded from the game folder or
  `ms0:/PSP/GAME/RetroArch`): part of RetroArch, GPLv3. Ship it as RetroArch's own file, not
  inside our binary.
- PICO-8 itself (Lexaloffle) is not used or needed. fake-08 is unrelated to Lexaloffle.
- Carts: each cart has its own licence. Dank Tomb (krajzeg) is a free download on itch.io; it has no
  explicit redistribution licence, so the hardware-test kit is for the owner's own use. Don't bundle
  it in a public PSPURP release without the author's OK.

## Architecture

- `platform/psp/source/PspHost.cpp`: the `Host` for the PSP.
  - Video: the PICO-8 screen (128x128, 4 bit, left pixel in the low nibble) is uploaded as is as a
    `GU_PSM_T4` texture with a 16-colour CLUT built from the screen palette: no per-pixel CPU work.
    One textured quad is drawn. Screen modes 1/2/3 (stretch), 129-131 (flip), 133-135 (rotate) are UV
    changes. Select cycles 2x (256x256, sharp) / 272x272 nearest / 272x272 smooth.
  - Timing: paced on the vblank counter. A late tick starts at once; after >4 vblanks late the
    schedule restarts. A swap is never done twice in the same vblank (no tearing).
  - Audio: our proven threaded design from the EasyRPG port. Output thread (prio 0x12) feeds a
    22050 Hz stereo `sceAudioSRC` channel; mixer thread (0x14) runs `Audio::FillAudioBuffer` into a
    4 x 512-sample ring. The cart's `sfx()`/`music()` calls happen inside `Vm::Step`, so the main
    loop holds an audio lock around `Step` (the PSP has one core; this only orders work). Audio
    threads never log or open files. If mixing ever takes >60% of a block the mixer yields so the
    game is never starved.
  - Input: d-pad or analog stick (dead zone 48/128); Cross/Triangle = PICO-8 O, Circle/Square = X,
    Start = pause menu, Select = screen size, L+R+Start = quit (same as HOME).
- `platform/psp/source/pspmain.cpp`: replaces `source/main.cpp`. 333 MHz first, HOME exit callback
  (saves and exits; forced exit after 4 s if a cart hangs), start modes, own main loop (same steps
  as `Vm::GameLoop` plus the audio lock and direct-mode exit), stats every 5 s to `pico.log`.
- `platform/psp/source/psp_lua_alloc.cpp`: Lua allocator with size-class free lists (8-byte
  classes to 256 B, 64-byte classes to 2 KB). Lua passes the old size, so blocks need no header and
  there is no lock.
- `platform/psp/source/psp_exec.c`: start another EBOOT on exit via `kernel_functions.prx`
  (`sceKernelLoadExecVSHMs2`, like RetroArch / retro-launcher), fallback `sceKernelLoadExec`.

### Start modes (PSPURP conventions, same as retro-launcher)
1. No arguments, no `pspurp-launch.txt`: FAKE-08's cart picker. It lists `ms0:/PICO8/*.p8, *.png`
   (subfolders via Up/Down) plus the carts in `<EBOOT folder>/roms`.
2. `argv[1]` = cart path, `argv[2]` = EBOOT to start on exit (like our patched RetroArch cores).
3. `pspurp-launch.txt` next to the EBOOT:
   ```
   kind=pico8
   rom=roms/dankrelease.p8.png     (relative to the EBOOT folder, or ms0:/...)
   return=none                     (or an EBOOT path, e.g. the PSPURP launcher)
   ```
In modes 2/3, leaving the cart (HOME, L+R+Start, or pause menu > "exit to menu") exits to `return`
or the XMB. A cart that fails to load shows the picker with the error instead.

Files next to the EBOOT: `pico.log` (log + stats), `settings.ini` (screen size), `cdata/` (cartdata
saves), optional `psp.ini` with `maxskip=N` (see below).

## Build

pspdev toolchain (GCC 15, same as the EasyRPG port). `platform/psp/sync.sh` (laptop) rsyncs to
the build host (`BUILD_HOST`, `<workspace>/fake08`) or, if unreachable, an optional `FALLBACK_HOST`,
runs `build.sh`, fetches `EBOOT.PBP` + `fake08.elf`. Hosts, workspace and job counts live in the
untracked `local.env` at the repo root (copy `local.env.example`).
`build.sh` runs `check-imports.py`; it must print "89 stubs, each in exactly one library".
Makefile flags: `-O2 -g -G0 -fwrapv -DZ8LUA_WRAPV`; the link uses the `-Wl,-u,<ThreadMan/Utils
funcs>` import-table fix from the EasyRPG port (libc/pthread pull those stubs in a later link pass,
psp-fixup-imports would then mis-assign them and LwMutex would never link).
Debug: `EXTRA_CFLAGS=-DPSP_COUNT_OPS` adds Lua op counting and a CPU calibration line.

## Performance work (emulator: PPSSPP, PSP-1000 model, 333 MHz; Dank Tomb, walking)

Dank Tomb is a 60 fps cart (`_update60`) with dynamic lighting/shadows in Lua: it is CPU-heavy
even on real PICO-8.

| Step | Lua ticks/s | Note |
|---|---|---|
| first build | 11-14 | profile: interpreter 36%, malloc 22%, audio ~18% |
| Lua size-class allocator, synth without double math | 14 | malloc 22% -> 5%, audio 18% -> 6% of samples |
| **z8lua `luaV_execute` was compiled at -O0** (upstream `__attribute__((optimize("O0")))`) | 37-40 | see below |
| `(int)fix32` without double, fast `lua_tonumber` in the API | ~43 | |
| draw skipping like PICO-8 | **60** (35-52 drawn fps) | |

Findings:
1. **-O0 interpreter.** Upstream z8lua forces `optimize("O0")` on `luaV_execute` to stop GCC from
   deleting the FORLOOP wrap-around check (fix32 add overflow is signed-overflow UB). Building
   with `-fwrapv` makes overflow defined, so the attribute is skipped (`Z8LUA_WRAPV`). Verified:
   `for i=0x7ff0,0x7fff`, `for i=-0x7ff0,-0x7fff,-1` and `for i=32760,32767,2` terminate with
   16/16/4 iterations. Simple Lua loops got ~3.5x faster.
2. **Soft-float doubles.** The PSP FPU is single precision. On the PSP `int32_t` is `long`, so
   `(int)fix32` (every numeric table key in `luaH_get`, `luaV_gettable`, peek, shifts) picked the
   implicit `operator double` path: 3 soft-float calls per conversion. Added `explicit operator
   int` for `__PSP__` (same floor result as other platforms). `int x = lua_tonumber(L, n)` in the
   API did the same; `picoluaapi.cpp` wraps `lua_tonumber` in a converter with truncation, the same
   result as before.
3. **Synth.** Positions (`offset`, `time`, music offset) were doubles advanced per sample per
   channel (soft-float adds, divides, floor, fmod, exp2 per sample). Now `p8pos`: 32.32 fixed point
   (exact, integer adds), note-step and note-frequency tables, `frac1()` instead of `fmodf`, int end
   checks. Silent channels (input 0 for >1024 samples, longer than the reverb buffers, filters
   decayed) are skipped. Checked natively against upstream's synth (`tools/audiocmp`, Dank Tomb
   music, 40 s): same loudness; loudness envelope correlation 0.97-0.9999 per 5 s and back to 0.997+
   at pattern boundaries (no cumulative timing drift). The remaining sample differences are
   oscillator phase rounding (float vs double phase increment), which can't be heard.
4. **malloc.** newlib malloc takes a lock per call; Lua allocates constantly. The size-class
   allocator removed most of it. `print()` no longer allocates two std::strings per call.
5. **Draw skipping.** Like PICO-8, a 60 fps cart that runs late keeps calling `_update60` every
   frame and skips `_draw`. PICO-8 never skips two in a row (>= 30 drawn fps); we allow `maxskip`
   in a row (default 2, so >= 20 drawn fps) because real hardware is likely slower than PPSSPP's
   cycle estimate. Set `maxskip=1` in `psp.ini` for PICO-8 behaviour.
6. -O3 instead of -O2: no measurable gain. Lua generational GC or a larger GC pause: no gain.

Current profile (emulator, Dank Tomb): Lua interpreter and table access are most of the time, audio
~15% (all 4 channels in use by the music), drawing (GU) ~0%.

### Frog08 comparison
Frog08 is a libretro frontend running the **retro8** core (strings: `PSP_LIBRETRO`,
`retro8_color_depth`), not fake-08. In PPSSPP it needs the PSP-2000 model (it allocates a 20 MB
heap and loops on the PSP-1000 model). There it shows 60 flips/s and ~11% idle, and its hottest
spot is right after the malloc lock call. Its import table is broken (NO_SUCH_LWMUTEX), so every
malloc makes a failing kernel call. PPSSPP charges almost nothing for that; on the real PSP it is
expensive and fits "far too slow". So PPSSPP numbers don't predict real-hardware speed for
these builds; the hardware test decides.

### Exit
Tested in PPSSPP: pause menu > "exit to menu" in direct mode -> LoadExec of the `return` EBOOT
(works); L+R+Start in picker mode -> cartdata + settings saved, clean exit to the XMB (PPSSPP
menu). HOME uses the same path (sets the same flag) but PPSSPP can't send HOME.

## Round 2 (2026-11-29): real PSP-1000 results and fixes

Hardware test 1 (`hwtest-pico8/pico-hw1.log`, Dank Tomb via its own icon): ticks/s 34-55,
draws/s 19-27, busy 96-99%, audio 21-29%. The real PSP is roughly 1.8x slower than PPSSPP's
cycle estimate. Per-frame cost split (new `step_us` stats): `_update60` ~1.1 ms, `_update60` +
`_draw` 11-18 ms in the emulator, so Dank Tomb's `_draw` (lighting) takes about two frames on the
real PSP. With max 2 skipped draws the loop fell more than 4 vblanks behind, the pacing reset and
dropped that time: slow motion.

**"Crash" when leaving the first room = upstream fake-08 bug, fixed.** z8lua's OP_GETTABLE had a
"sandbox fallback": any table read with a string key that gave nil returned the global with that
name. Dank Tomb's `ex(fw,"id",e)` does `fw[k]=fw[k] or {}`, so `fw.id` became the global map grid
`id`; at the room change `ge.qj*0.125` failed on a grid row, and fake-08 silently loaded the
default cart (direct mode then exited). Reproduced with pristine upstream fake-08 (native headless
runner) too. Fix: fall back only when the indexed register is a local named `_ENV` (debug info),
which is the Ex-Terra case the fallback was written for. Test cart: `t[k]` -> nil, `local _ENV`
lookups still find builtins.

**Runtime errors** now show a PICO-8-style "runtime error" screen with the message (logged to
pico.log as `printh: runtime error: ...`); the cart stops; Start opens the pause menu (reset cart,
exit). No more silent switch to the cart loader.

**Speed** (all verified bit-identical: FNV hash of screen + audio every frame over 3000 frames of
Dank Tomb incl. room changes, fast paths on vs off vs the old -O0 interpreter):
- OP_CALL intrinsics: when the called value is still the original builtin C function (pointer
  compare via a 64-entry hash), the argument count is plain and all arguments are numbers,
  `band bor bxor shl shr flr min max abs peek(addr) poke(addr,v)` are computed in the
  interpreter, also for nested calls (`B=0`). Call frames per frame in Dank Tomb: ~15k -> ~4k.
- Lua 5.3-style inline fast paths for GETTABLE/GETTABUP/SELF/SETTABLE on plain tables.
- `z8_tonumber` (lfastapi.h): inline stack read for the API functions.
- Plain-text glyph fast path (no per-pixel division/call); inline `setPixelNibble`.
- `-ffast-math` for Audio/synth/filter only.
- Synth rate selectable: `Audio::setRateShift(1)` = 11025 Hz (reverb delays, filter coefficients,
  steps scaled). PSP default **11025** (`psp.ini audiorate=22050` for the original). Checked
  against upstream 22 kHz output: loudness +2%, envelope correlation 0.91-0.98 (aliasing/beats,
  timing does not drift). Audio CPU in the emulator 14% -> 7%.
- Pacing restarts only after >8 vblanks behind (was 4); `maxskip` default 3 (>= 15 drawn fps).

Results: native instruction count (callgrind, 700 frames) 4.85G -> 4.14G with audio at 22 kHz;
call setup/teardown 671M -> 158M. Emulator (Dank Tomb walk): drawn fps 46.5 -> 59.6 average at 60
ticks/s, audio 7%. Expected on the real PSP (from the hw1 split): full game speed (60 ticks/s)
with roughly 30-35 drawn fps (was 34-55 ticks/s, 19-27 draws/s); this needs hardware test 2.

Tools: `tools/headless/` (native runner with stub host, fixed RNG seed, frame hashes; build.sh),
`tools/roomtest.sh` (emulator: walk out of the first room), `tools/audiocmp/` (F08_RATESHIFT=1
compares the 11 kHz synth). callgrind (valgrind) is installed on the build host.

## Round 3 (2026-11-29): hardware test 2 + button repeat bug

Hardware test 2 (`hwtest-pico8/pico-hw2.log`): Dank Tomb at 60 ticks/s, 26-33 drawn fps, busy
99%, audio 12-16% (11 kHz); `_draw`+update 25-35 ms, update alone ~3 ms. Underruns kept growing
in play (46 -> 296).

**Buttons "click several times".** The cart glue called `_update_buttons()` before
`_update60()` and again through `flip()` at the end of the frame: two scans per frame, so btnp's
held-frame counter ran at double speed (repeat after 7.5 instead of 15 frames) and the second scan
overwrote repeats flagged by the first (then no repeats at all). Upstream bug (30 fps carts were
affected the same way). Fix: the glue ends a frame with a plain `yield()` (a cart's own `flip()`
still reads the buttons), `_update_buttons(n)` passes the frames per 30 fps frame and the repeat
delays are scaled by it (PICO-8's delays are in 30 fps frames), and the repeat formula is
`held >= delay && (held - delay) % interval == 0`. Measured (emulator, `tests/btntest.p8` and
`btn30.p8`): tap -> 1 press, 0.35 s hold -> 1 press, long hold -> first repeat after 0.5 s, then
every 8 ticks at 60 fps / every 4 frames at 30 fps.

**Audio gaps.** The main loop held the audio lock for the whole `Vm::Step` (35-60 ms on the PSP,
~0.5 s on room loads), so the mixer stalled. Now `Audio::api_sfx`, `api_music` and
`resetAudioState` take the lock themselves (`AudioLock`, hooks set by the platform); the mixer
takes it around each fill. Emulator: 0 underruns through cart load and room changes (was 13-15).

## Round 4 (2026-11-29): Into Ruins

"Into Ruins" (sparsegamedev) stopped in its main cart with `attempt to concatenate field '?'`
at `entdata[n]..=entdata[e]`. Cause: the starter cart stores a 10019-byte data string in upper
RAM (`?"\^!8002"..entstr`, length at 0x8000) and the main cart reads it back with
`chr(peek(0x8002, %0x8000))`. fake-08 capped `peek(addr, n)` and `chr(...)` at 8192 values
(from the PICO-8 manual), so the string was cut and the last entries were missing. PICO-8 runs the
game, so it does not enforce that. Fix: `peek` count limited only by the 64 KB address space,
`chr` builds strings of any length (luaL_Buffer instead of an 8 KB array). Also the `\^!`
print-poke wrote one byte past the string. split()/..=/tonum were fine.
Checked in PPSSPP: Into Ruins starter -> main cart -> gameplay (moves, no error); Dank Tomb
(walk + room change), PICOHOT (menus, in-game app) and Moss Moss still run.

## Upstream-worthy fixes in shared code
- `hostCommonFunctions.cpp`: settings/cartdata files were opened with `freopen(..., stderr)`, which
  closes the logger's stream (it is also stderr); later log writes went to a closed FILE. Now
  `fopen`. The PSP logger also opens its own stream.
- `lvm.c`: the OP_GETTABLE sandbox fallback broke `t[k]` for every table (see round 2).
- `peek(addr, n)`/`chr()` 8192-value caps and the `\^!` off-by-one (see round 4).
- Buttons read twice per frame (glue + flip) -> wrong btnp repeat (see round 3).
- `Input.cpp`: btnp auto-repeat applied to the pause button (holding Start >15 frames re-toggled
  the menu); the repeat interval read the delay register.
- `-fwrapv` instead of `optimize("O0")` (see above); `print()` allocations.

## Testing in the emulator
On the build host (laptop runs no emulator): `platform/psp/tools/emutest.sh <localdir> [prof]` copies
the EBOOT to `ms/PSP/GAME/PSPURP-PICO8`, runs `tools/play2.sh` (Xvfb :78) there, starts Dank Tomb
from the picker, walks, and prints the stats lines and the average drawn fps.
`tools/rplay.sh` runs any key script. `tools/symprof.py` symbolises `prof.mjs` samples.
Emulator memstick root `ms0:/` = `emu-home2/.config/ppsspp` (test carts in `PICO8/tests`);
`ms0:/PSP` links to `ms/PSP`.

## Left to do
- Real-hardware numbers (hwtest kit `<workspace>/hwtest-pico8`): read the `stats:` lines in
  `pico.log`.
- Pause-menu "exit to settings" and FAKE-08's other screen modes 5-7 (mirroring) are not done
  (upstream doesn't do them on 3DS either).
- PSPURP integration: per-cart EBOOT + icon (pspurp-launch.txt, kind=pico8), launcher entry.
