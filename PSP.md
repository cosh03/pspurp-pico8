<p align="center"><a href="https://github.com/cosh03/pspurp"><img src="https://raw.githubusercontent.com/cosh03/pspurp/main/assets/brand/pspurp-logo-horizontal-2x.png" width="568" alt="PSPURP – PSP Ultimate Revival Project"></a></p>

# PSPURP – FAKE-08 PICO-8 player for PSP

**PICO-8 on PSP.** Play PICO-8 carts (`.p8` and `.p8.png`) on a custom firmware PSP with a native PSP port
of [FAKE-08](https://github.com/jtothebell/fake-08), the open-source PICO-8 compatible player by
jtothebell. PSP homebrew, tested on real hardware. Not related to or supported by Lexaloffle Software;
PICO-8 itself is not needed.

This file documents the PSP branch of [cosh03/pspurp-pico8](https://github.com/cosh03/pspurp-pico8/tree/psp).
The rest of the repository is upstream FAKE-08 (see [README.md](README.md)). Detailed technical notes
(architecture, performance rounds, hardware results) are in **[PSP_PORT.md](PSP_PORT.md)**.

## Part of PSPURP

PSPURP (PSP Ultimate Revival Project) turns a custom-firmware PSP into a pocket player for indie and
homebrew game engines. The desktop app imports games (folders, zips, itch.io downloads), converts them
for the PSP and syncs them to the Memory Stick; on the PSP a cover launcher starts each game in the right
player and comes back when you quit. Website: **https://pspurp.quire-studio.com**

| Component | Repo |
|---|---|
| Desktop app (Windows/Linux) | [cosh03/pspurp](https://github.com/cosh03/pspurp) |
| PSP cover launcher | [cosh03/pspurp-launcher](https://github.com/cosh03/pspurp-launcher) |
| HOME-menu plugin (PRO/ARK) | [cosh03/pspurp-menu](https://github.com/cosh03/pspurp-menu) |
| RPG Maker 2000/2003 (EasyRPG Player fork) | [cosh03/pspurp-easyrpg, branch psp-pspurp](https://github.com/cosh03/pspurp-easyrpg/tree/psp-pspurp) |
| PICO-8 (FAKE-08 fork) | [cosh03/pspurp-pico8, branch psp](https://github.com/cosh03/pspurp-pico8/tree/psp) |
| TIC-80 | [cosh03/pspurp-tic80](https://github.com/cosh03/pspurp-tic80) |
| LÖVE (love2d) | [cosh03/pspurp-love](https://github.com/cosh03/pspurp-love) |
| Bitsy | [cosh03/pspurp-bitsy](https://github.com/cosh03/pspurp-bitsy) |
| Adventure Game Studio (AGS fork) | [cosh03/pspurp-ags, branch psp](https://github.com/cosh03/pspurp-ags/tree/psp) |
| GBA/GB/GBC/NES via RetroArch | [cosh03/pspurp-retro](https://github.com/cosh03/pspurp-retro) |
| PSPLink fork (USB debugging) | [cosh03/pspurp-psplink, branch pspurp](https://github.com/cosh03/pspurp-psplink/tree/pspurp) |
| Community backend | [cosh03/pspurp-community](https://github.com/cosh03/pspurp-community) |

Most people never build this repo: the PSPURP app ships a tested build and installs it on the Memory
Stick for you. Download the app from the [PSPURP releases](https://github.com/cosh03/pspurp/releases).

In PSPURP this is the shared PICO-8 player `PSP/GAME/PSPURP/players/pico8/` started by the cover
launcher, or a per-game EBOOT with its own XMB icon. It also has its own cart picker when started alone.

## Status and compatibility

- **Tested on real hardware** (PSP-1000 and PSP Street E1000 with CFW): Dank Tomb runs at full logic speed
  (60 updates/s) with 26–33 drawn frames/s; Into Ruins, SUPER World of Goo, Feathered Escape and other
  carts play. The real PSP is about 1.8x slower than PPSSPP, so heavy carts skip draws.
- Like PICO-8 itself, `_draw` is skipped when the cart falls behind (`psp.ini` `maxskip`, default 3);
  skipped draws run "dry" so carts that move objects inside `_draw` keep correct speed.
- Synth at 11 kHz by default (`psp.ini` `audiorate=22050` for more quality, more CPU).
- PICO-8 0.2.6 features covered by FAKE-08, plus `rrect`/`rrectfill` and even-diameter circles matched to
  PICO-8. CPU-heavy carts (3D, big particle systems) can be slow on a 333 MHz PSP.
- Generic engine fixes only: no per-cart patches.

## What this fork changes

- **`platform/psp`:** native PSP host (sceGu/sceCtrl/sceAudio, no SDL). The 128x128 4-bit screen is
  uploaded as a `GU_PSM_T4` texture with a CLUT (no per-pixel CPU work); vblank pacing with triple
  buffering; threaded audio. Select cycles 2x sharp / 272x272 nearest / 272x272 smooth.
- **Speed:** z8lua had `optimize("O0")` on the VM loop (fixed with `-fwrapv`, about 3.5x); fix32 to
  int without soft doubles; synth in 32.32 fixed point; Lua size-class allocator; VM intrinsics for
  band/bor/peek/poke; table fast paths.
- **Fixes in shared code** (upstream-worthy): the z8lua sandbox fallback no longer turns `t[k]` into
  a global lookup (room-change error in Dank Tomb, SUPER World of Goo); `peek(addr, n)`/`chr()` past 8192
  values (Into Ruins); `btnp` scanned twice per frame; audio lock scope.
- **PICO-8 style error screen** in the PSPURP theme instead of silently loading the default cart.
- **PSPURP launch protocol:** `argv[1]` = cart, `argv[2]` = EBOOT to return to (or `pspurp-launch.txt`
  with `kind=pico8`, `rom=`, `return=`). Quit with HOME, L + R + Start, or the pause menu
  "exit to menu"; returns through `kernel_functions.prx` and passes `pspurp-return=<reason>`.
  HOME → Yes exits to the XMB.
- **`lastrun.log`** (start, stats, exit reason) and `pico.log` next to the player; `cdata/` saves,
  `psp.ini`, `settings.ini` next to the shared player EBOOT.
- Developer mode / remote input used by the PSPURP HOME-menu plugin.

## Building

Needs the [pspdev](https://github.com/pspdev/pspdev) toolchain on a Linux build host.

```sh
cd platform/psp
JOBS=8 PSPDEV=/path/to/pspdev ./build.sh   # make + import-table check
```

`build.sh` unpacks the EBOOT and runs `check-imports.py`, which must report every stub in exactly one
library (the link forces the ThreadMan/Utils stubs into the first pass, the same fix as the EasyRPG
port). Output: `platform/psp/EBOOT.PBP` and the unstripped `fake08.elf`. `sync.sh` is our helper that
copies the tree to a build host and runs `build.sh` there; adjust its host names for your setup.
Debug option: `EXTRA_CFLAGS=-DPSP_COUNT_OPS` (Lua op counts and a CPU calibration line).

Standalone use: copy `EBOOT.PBP` to `ms0:/PSP/GAME/<name>/` and the carts to a folder next to it (the
picker lists them). `kernel_functions.prx` (from RetroArch, GPL) is only needed for returning to a launcher
and is not part of this repo.

## Testing

- **PPSSPP:** good for correctness, but it runs about 1.8x faster than hardware and allows unaligned
  memory access; check speed on a real PSP. `platform/psp/tools/` has our emulator scripts.
- **Hardware with PSPLink:** the [PSPURP PSPLink fork](https://github.com/cosh03/pspurp-psplink/tree/pspurp)
  runs the EBOOT over USB; resolve crash addresses with `psp-addr2line -e fake08.elf`.
- Upstream's unit tests: `test/` (host build, see upstream docs).

## Based on / credits

- **[FAKE-08](https://github.com/jtothebell/fake-08)** by **jtothebell** (Jon Bell) and contributors:
  the PICO-8 compatible engine this player is. Please support the original project.
- **z8lua** by Sam Hocevar (Lua 5.2 with PICO-8 extensions), vendored in `libs/z8lua` from
  [jtothebell/z8lua](https://github.com/jtothebell/z8lua).
- Code derived from [zepto8](https://github.com/samhocevar/zepto8) (Sam Hocevar) and
  [tac08](https://github.com/0xcafed00d/tac08); lodepng, miniz, simpleini. Full list and licence texts in
  [LICENSE.MD](LICENSE.MD).
- PICO-8 is a product of [Lexaloffle Games](https://www.lexaloffle.com/pico-8.php); buy it to make carts.
- The carts in `carts/` and `test/carts/` are upstream's (included with their authors' permission).
  No other carts are distributed here.

## License

MIT, the same as upstream FAKE-08: see [LICENSE.MD](LICENSE.MD), which also lists the third-party parts
(MIT, WTFPL 2, zlib, and a few CC BY-SA 3.0 lines in `graphics.cpp`). The PSP changes are MIT too,
Copyright (c) 2026 PSPURP contributors; upstream copyright notices are unchanged.
