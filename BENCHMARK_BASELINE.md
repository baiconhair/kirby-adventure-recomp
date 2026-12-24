# Performance & Determinism Baseline — Kirby's Adventure Recomp

**Date:** December 23, 2026  
**Revision:** `master` @ `35e7e17` (`nesrecomp` @ `3985a92`)  
**Environment:** Linux `x86_64` (kernel `7.0.0-48-generic`), `Intel(R) Core(TM) i5-7200U CPU @ 2.50GHz` (2 cores / 4 threads, base/turbo clock step)  
**Compiler & Flags:** `gcc (Ubuntu 15.2.0-16ubuntu1) 15.2.0`, `-O2 -std=c11 -flto=auto` (selective LTO, no PGO)  
**Workload:** `tests/inputs/vv_gameplay.inp` (1,023 input commands; 1,024 lines including header comment)  
**SRAM Fixture:** `tests/fixtures/vv_gameplay.srm`  
**Isolation:** Hermetic temp directory via `RECOMPLAUNCHER_DATA` with `env -i` and `NESRECOMP_NO_LAUNCHER=1` (no local `config.ini` leakage)  
**Measurement Command:** `--benchmark 1000 --benchmark-warmup 300 --input tests/inputs/vv_gameplay.inp --benchmark-breakdown` (median of 3 runs per mode; `dispatch_miss_count == 0` across all runs)

> **Benchmark mode note:** Default `--benchmark` runs headless with `ppu_simulate_frame_minimal()` and skips SDL initialization on both binaries. Passing `--benchmark-sdl` (non-headless builds only, with `NESRECOMP_TEST_HIDDEN=1` here) initializes real SDL2 video with **VSync off and audio disabled**, executing full `ppu_render_frame()` + `SDL_UpdateTexture()` + `SDL_RenderCopy()` + `SDL_RenderPresent()` (measured below with SDL `offscreen` driver / `opengl` renderer).

---

## 1. Performance Metrics

### Historical Progression & Current Re-measurement

| Stage | Avg / Median FPS | Frame Time | Gain vs. Stage 1 Baseline | Git Commits |
| :--- | :---: | :---: | :---: | :--- |
| **Baseline (Stage 1)** | **286.0 FPS** | **3.496 ms** | *Initial baseline* | `b9e059e` |
| **Post Stage 2 (Sub 2.1, 2.2, 2.3)** | **360.1 FPS** | **2.777 ms** | **+25.9%** | `828ea97`, `8df567e`, `c5baead`, `15be8b9` |
| **Post Stage 3 (Sub 3.1, 3.2, 3.3)** | **720.3 FPS** | **1.388 ms** | **+151.9%** | `72e0ed6`, `289b3e6`, `2f865cd` |
| **Post Stage 4 (Sub 4.1, 4.2, 4.3, 4.4)** | **1,213.1 FPS** (Headless) | **0.824 ms** | **+324.2% (4.24×)** | `8e4f7ac`, `86e751d`, `f79886d`, `4fbc9fc` |
| **Post Stage 5 (Sub 5.1, 5.2, 5.3)** | **1,376.3 FPS** (Headless) / **1,139.1 FPS** (SDL*) | **0.727 ms** / **0.878 ms** | **+381.2% (4.81×)** | `0472b49`, `9d5b168`, `0d57e35` |
| **Pre-Stage 6 Re-measurement (Dec 22, 2026)** | **1,900.0 FPS** (Headless minimal) / **859.8 FPS** (SDL present 4:3) | **0.526 ms** / **1.163 ms** | **+564.3% (6.64×)** Minimal / **+200.6% (3.01×)** SDL 4:3 | `818f1ae` (`nesrecomp@61a08f5`) |
| **Post Stage 6 (Sub 6.1, 6.2 — Dec 23, 2026)** | **1,976.4 FPS** (Minimal) / **1,383.0 FPS** (SDL present 4:3) / **977.9 FPS** (SDL present 16:9) | **0.506 ms** / **0.723 ms** / **1.023 ms** | **+591.0% (6.91×)** Minimal / **+383.6% (4.84×)** SDL 4:3 | `09d223a` (`nesrecomp@3985a92`), `35e7e17` |

**Per-run range (Dec 23, 2026, 3 runs each, `./kirby_recomp`, build `Dec 23 2026 12:12:34`):**
- **Minimal 4:3 (`--benchmark`):** `1,969.3 – 2,004.8 FPS` (`final_frame_crc32: 644b46ed`, `render_width: 256`).
- **SDL present 4:3 (`--benchmark-sdl`, `offscreen/opengl`):** `1,110.1 – 1,387.0 FPS` (`final_frame_crc32: c9d77f0b`, `render_width: 256`; `ppu_render` **3.13× faster** vs. Dec 22, clock-invariant `ppu/guest`: `0.760× → 0.243×`).
- **SDL present 16:9 (`--benchmark-sdl --widescreen`, `offscreen/opengl`):** `912.2 – 1,106.8 FPS` (`final_frame_crc32: 7a8d7c66`, `render_width: 426`; `ppu_render` **2.80× faster** vs. Dec 22, `ppu/guest`: `1.308× → 0.467×`).

> *Methodology caveat:* In Stage 5 (`67906f6`), commit `4fbc9fc` was already present, so the historical `1,139.1 FPS (SDL*)` label also skipped SDL initialization and ran `ppu_simulate_frame_minimal()` rather than real SDL rendering/present. It is therefore **not** directly comparable to the `--benchmark-sdl` (`sdl_present`) numbers above. In addition, Stages 1–5 did not record CPU model, compiler version, or hermetic `RECOMPLAUNCHER_DATA` isolation. On this laptop CPU (`i5-7200U`), bimodal base/turbo frequency scaling (~2.5 GHz vs. ~3.1 GHz, ~1.24× ratio) accounts for the ~20–25% jumps seen across runs; for PPU comparisons, the clock-invariant **`ppu/guest`** ratio is therefore reported alongside wall-clock FPS.

### Additional Modes (Dec 23, 2026 — Median of 3 Runs, `./kirby_recomp`)

| Mode | Flags / Env | Width | Median FPS (Range) | Frame Time | `ppu_render` (`ppu/guest`) | `final_frame_crc32` |
| :--- | :--- | :---: | :---: | :---: | :---: | :---: |
| **Minimal 4:3** | `--clean-scrolling 0` | 256 | **1,976.4 FPS** (1,969.3 – 2,004.8) | **0.506 ms** | 0.005 ms (0.013×) | `644b46ed` |
| **Fast APU (minimal)** | `--fast-apu 1 --clean-scrolling 0` | 256 | **1,675.6 FPS** (1,426.7 – 1,852.6) | **0.597 ms** | 0.007 ms (0.014×) | `644b46ed` |
| **Full Render 4:3 (CS=0, no present)** | `NESRECOMP_FORCE_RENDER=1 --clean-scrolling 0` | 256 | **1,339.9 FPS** (1,310.3 – 1,500.1)* | **0.746 ms** | 0.129 ms (**0.243×**) | `c9d77f0b` |
| **Full Render 4:3 (CS=1, no present)** | `NESRECOMP_FORCE_RENDER=1 --clean-scrolling 1` | 256 | **1,597.1 FPS** (1,291.1 – 1,604.6) | **0.626 ms** | 0.127 ms (**0.296×**) | `10ce0b62` |
| **Full Render 16:9 (CS=0, no present)** | `NESRECOMP_FORCE_RENDER=1 --widescreen --clean-scrolling 0` | 426 | **1,422.6 FPS** (1,092.3 – 1,427.6) | **0.703 ms** | 0.203 ms (**0.471×**) | `7a8d7c66` |
| **Full Render 16:9 (CS=1, no present)** | `NESRECOMP_FORCE_RENDER=1 --widescreen --clean-scrolling 1` | 426 | **1,167.1 FPS** (1,130.7 – 1,409.3) | **0.857 ms** | 0.255 ms (**0.490×**) | `7a8d7c66` |
| **Full Render 21:9 (CS=1, no present)** | `NESRECOMP_FORCE_RENDER=1 --widescreen 21:9 --clean-scrolling 1` | 560 | **1,030.0 FPS** (1,028.5 – 1,265.5) | **0.971 ms** | 0.351 ms (**0.657×**) | `dfe33713` |
| **SDL Present 4:3** (`offscreen/opengl`) | `--benchmark-sdl --clean-scrolling 0` | 256 | **1,383.0 FPS** (1,110.1 – 1,387.0) | **0.723 ms** | 0.106 ms (**0.243×**) | `c9d77f0b` |
| **SDL Present 16:9** (`offscreen/opengl`) | `--benchmark-sdl --widescreen --clean-scrolling 0` | 426 | **977.9 FPS** (912.2 – 1,106.8) | **1.023 ms** | 0.239 ms (**0.479×**) | `7a8d7c66` |
| **SDL Present 16:9 + WideActors** (`offscreen/opengl`) | `--benchmark-sdl --widescreen --clean-scrolling 0 --wide-actors 1` | 426 | **949.6 FPS** (915.8 – 966.1) | **1.053 ms** | 0.238 ms (**0.465×**) | `7a8d7c66` |
| **SDL Present 16:9 + VFX** (`offscreen/opengl`) | `--benchmark-sdl --widescreen --clean-scrolling 1 --water-reflections 1 --smooth-sprites 1` | 426 | **764.1 FPS** (762.2 – 768.8)† | **1.309 ms** | 0.342 ms (**0.631×**) | `41abbfb5` |

- *\*Clock note:* In the Dec 23 `Force Render 4:3 (CS=0)` batch, all 3 runs executed at base/mixed CPU clock (`2.50 GHz`, `guest = 0.533 ms`); at turbo (`3.10 GHz`, `guest = 0.429 ms`, measured immediately after Sub-stage 6.1), the same path reaches **1,664.7 FPS** (`0.601 ms`, `ppu = 0.104 ms`, `ppu/guest = 0.243×`).
- *†VFX note:* All 3 `SDL Present 16:9 + VFX` runs executed at `2.50 GHz`; `post_render` (`kirby_reflections_render`) accounts for `0.112 ms/frame` (`8.6%`).
- **WideActors / 16:9 note:** `sdl_169` and `sdl_169_wa` remain virtually identical in phase percentages (`ppu_render` `23.4%` vs. `22.6%`, `sdl_present` `19.6%` vs. `20.3%`) and share `final_frame_crc32: 7a8d7c66` at frame 1,300 because WideActors margin activity occurs later in `vv_gameplay.inp`.

### Frame Time Breakdown (`--benchmark-breakdown`, Median Run — Dec 23, 2026)

| Phase | Minimal 4:3 | Force Render 4:3 | Force Render 16:9 | SDL Present 4:3 | SDL Present 16:9 | SDL Present 16:9 + WA |
| :--- | :---: | :---: | :---: | :---: | :---: | :---: |
| `guest_between_callbacks` | 0.433 ms (85.6%) | 0.533 ms (71.4%) | 0.432 ms (61.5%) | 0.435 ms (60.2%) | 0.499 ms (48.8%) | 0.511 ms (48.6%) |
| `nmi` | 0.065 ms (12.8%) | 0.081 ms (10.9%) | 0.066 ms (9.4%) | 0.066 ms (9.1%) | 0.077 ms (7.5%) | 0.081 ms (7.6%) |
| `ppu_render` | 0.005 ms (1.1%) | **0.129 ms (17.3%)** | **0.203 ms (28.9%)** | **0.106 ms (14.6%)** | **0.239 ms (23.4%)** | **0.238 ms (22.6%)** |
| `sdl_present` | — | — | — | 0.111 ms (15.4%) | 0.201 ms (19.6%) | 0.214 ms (20.3%) |
| `post_nmi` | <0.001 ms (0.03%) | <0.001 ms (0.03%) | <0.001 ms (0.03%) | <0.001 ms (0.05%) | <0.001 ms (0.06%) | 0.001 ms (0.06%) |
| `sprite0_predict` | <0.001 ms (0.07%) | <0.001 ms (0.05%) | <0.001 ms (0.04%) | <0.001 ms (0.05%) | <0.001 ms (0.04%) | <0.001 ms (0.04%) |
| `post_render` | 0.000 ms (0.00%) | <0.001 ms (0.01%) | <0.001 ms (0.01%) | <0.001 ms (0.01%) | <0.001 ms (0.01%) | <0.001 ms (0.01%) |
| `callback_other` | 0.002 ms (0.38%) | 0.002 ms (0.29%) | 0.002 ms (0.26%) | 0.005 ms (0.69%) | 0.007 ms (0.68%) | 0.008 ms (0.81%) |

### Applied Optimizations (Stages 1 to 6)

- **Stage 1 (`b9e059e`):** Fixed `s_open_bus` pollution in `kirby_wide_actors.c` (direct `g_ram`/`g_sram` access), removed unconditional `"C:/temp/ppu_trace.csv"` I/O, and added an early return in `mod_audio.c`.
- **Sub-stage 2.1 (`828ea97`):** Added `static inline` fast-paths in `nes_runtime.h` for `nes_read16zp`, `nes_read`, and `nes_write` on internal RAM (`addr < 0x2000`), and branchless `FLAG_NZ` macros in `kirby_full_decls.h`.
- **Sub-stage 2.2 (`8df567e`):** Eliminated 32 KB `memcpy` per PRG bank switch using O(1) pointer windows (`s_mmc3_prg_win[4]`) and selective/dirty-checked CHR updates (`s_mmc3_chr_epoch`).
- **Sub-stage 2.3 (`c5baead`, `15be8b9`):** Cached mapper type (`s_cached_mapper_type`), skipped `mapper_clock_cpu` when Mapper != 40, guarded the weak `game_on_cpu_boundary` hook, and unified APU stall cycle accounting.
- **Sub-stage 3.1 (`72e0ed6` / `7f58915`):** Precomputed IEEE-754 LUTs for the APU mixer (`s_pulse_lut`, `s_tnd_lut`) eliminating ~120,000 float divisions/frame; cached `sweep_mute`; advanced the Frame Sequencer in O(1) steps between milestones.
- **Sub-stage 3.2 (`289b3e6` / `6b0cb65`):** Bypassed IIR filtering and PCM mixing when audio output is inactive (headless, turbo, rollback replay), keeping timer and Frame Sequencer clocks 100% bit-exact.
- **Sub-stage 3.3 (`2f865cd` / `d7eee46`):** Added optional `--fast-apu` / `FastApu=1` mode with sample-rate batching (~40.58 CPU cycles per output sample).
- **Sub-stage 4.1 (`8e4f7ac` / `4361614`):** O(1) CHR bank-switch detection in the MMC3 Scanline IRQ via epoch (`mapper_get_chr_epoch()`), eliminating 16 KB `memcpy`/`memcmp` per IRQ, plus lazy copy-on-write snapshot for `s_chr_pre_irq`.
- **Sub-stage 4.2 (`86e751d` / `8c729aa`):** Direct strided rendering of `render_frame_native` into the centered widescreen viewport, eliminating the 245 KB `s_native_scratch` buffer and 240 `memcpy` calls/frame.
- **Sub-stage 4.3 (`f79886d` / `b23f3b6`):** Replaced `wy / 192` and `wy % 192` divisions with incremental counters in the widescreen column loop; replaced 384 KB of `memset`/frame with epoch tagging (`s_ws_epoch`); added an IEEE-754 edge LUT for `smoothstep(d / 24.0f)`.
- **Sub-stage 4.4 (`4fbc9fc`):** Added minimal PPU simulation (`ppu_simulate_frame_minimal`) for `--benchmark`, rollback replay, and non-captured intermediate `--smoke` frames.
- **Sub-stage 5.1 (`0472b49`):** Partitioned dispatch table by bank (`dispatch_bank_00` .. `dispatch_bank_31`) indexed by the O(1) `s_bank_dispatchers[32]` array, replacing the monolithic 14,167-case `switch` (>1.1 MB reduction in dispatch source size and eliminating I-cache overflow).
- **Sub-stage 5.2 (`9d5b168`):** Added selective LTO (`-flto=auto` on runner and game objects without blowing up the 102 bank translation units), automated 2-stage `make pgo` target, and `make headless` producing a standalone binary with no runtime `libSDL2` dependency.
- **Sub-stage 5.3 (`0d57e35`):** Implemented optional recompiler codegen flags: `--opt-coalesce-cycles` (basic-block cycle coalescing) and `--opt-dead-flags` (omitting `FLAG_NZ` when unconditionally overwritten within the same basic block).
- **Sub-stage 6.1 (`09d223a` / `nesrecomp@3985a92`):** Optimized `ppu_renderer.c` with an unrolled 8-pixel BG span fast-path (`render_bg_span8_fast`, `restrict` pointers, endian-safe interleave/opacity LUTs, zero-mask sky shortcut), per-scanline nametable/attribute row pointer precomputation, dead pre-BG fill/copy elimination when BG covers 100% of the active framebuffer width, 64-bit lateral-margin-only pre-clear in `ppu_render_frame()`, and cached `getenv("NESRECOMP_SPLIT_DEBUG")` (~3.1× faster native 4:3 `ppu_render`).
- **Sub-stage 6.2 (`35e7e17`):** Optimized `kirby_widescreen_renderer.c` by pre-applying `apply_oob_style()` once per column across the 16 BG palette entries, grouping the inner vertical loop into 8-pixel tile rows (hoisting column decode and CleanScrolling `0xFA` `/30` checks), hoisting frame/column invariants, gating `s_ws_bg_color`/`s_ws_bg_written` writes on `WaterReflections`/`UnderwaterTranslucency`, and moving `fill_hud_margin` to a sequential row-major pass (~2.8–2.9× total `ppu_render` speedup in 16:9 and ~2.75× in 21:9 combined with 6.1).

---

## 2. Verified Determinism Invariants (5,950 Frames)

Verified live via `./test_determinism.sh --full` (12/12 cases, 5,950 frames, zero desyncs, `dispatch_miss_count == 0` on all cases, matching `tests/determinism_baselines.env`):

- **4:3 Baseline (`BASE_43`):**
  - Framebuffer Hash (Frame 5600): `09e481be`
  - Final Frame State CRC: `AB833336`
  - Cumulative State CRC: `CB2BD85A`
- **16:9 Widescreen (`WS_169`):**
  - Framebuffer Hash (Frame 5600): `ea5b17e4`
  - Final Frame State CRC: `AB833336` (100% bit-exact with 4:3)
  - Cumulative State CRC: `CB2BD85A` (100% bit-exact with 4:3)
- **Column Equivalence Oracle (`ORACLE`, 5,254 tested frames):**
  - Total Tiles Tested: `3,530,816` (`3,527,281` matched, `3,535` mismatched)
  - Tile Equivalence: **99.8999%**
  - Palette Equivalence: **99.8602%** (`3,525,880 / 3,530,816`)
- **WideActors Simulation (`WIDE_ACTORS`):**
  - Framebuffer Hash (Frame 5600): `2ff78a06`
  - Final Frame State CRC: `4A9FAE78`
  - Cumulative State CRC: `B14E7E64`
  - Telemetry: `margin_frames=3754`, `wide_spawns=7`
- **CleanScrolling (4:3 + 16:9), WaterReflections + SmoothSprites:** verified bit-exact with `BASE_43` (Constraint 1).
- **Overclock 100% / NoSlowdown (`OC_43` == `OC_169`):**
  - Final Frame State CRC: `88CB59A9`
  - Cumulative State CRC: `FE546433`

> *Note on CRC update since October 24, 2026:* The 4:3 / 16:9 simulation State CRCs changed from `F5269A40` / `182C58D8` to `AB833336` / `CB2BD85A` after commit `0b39a6a` expanded determinism hashing in `extras.c` to cover the full V7 savestate and subsystem state (while Frame 5600 framebuffer hashes `09e481be` / `ea5b17e4` and the Column Equivalence Oracle remained unchanged). WideActors hashes changed from `de9b4f28` / `1820DEE7` / `8D6E90D6` due to subsequent WideActors culling, lock, and attract-demo refinements.
