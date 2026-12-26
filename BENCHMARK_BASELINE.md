# Performance & Determinism Baseline — Kirby's Adventure Recomp

**Date:** December 25, 2026  
**Revision:** `perf/stage7-cpu-runtime` @ `4e7589e` (`nesrecomp` @ `704c125`)  
**Environment:** Linux `x86_64` (kernel `7.0.0-48-generic`), `Intel(R) Core(TM) i5-7200U CPU @ 2.50GHz` (2 cores / 4 threads, base/turbo clock step)  
**Compiler & Flags:** `gcc (Ubuntu 15.2.0-16ubuntu1) 15.2.0`, `-O2 -std=c11 -flto=auto` (selective LTO + selective `-O3` on `kirby_emissive_lights.o`, `kirby_widescreen_renderer.o`, `kirby_reflections.o`, `apu.o`, `runtime.o`, `ppu_renderer.o`; no PGO)  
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
| **Post Stage 7 (Sub 7.1–7.6 — Dec 25, 2026)** | **15,511.6 FPS** (Minimal) / **3,516.5 FPS** (SDL present 4:3) / **2,206.2 FPS** (SDL present 16:9) | **0.064 ms** / **0.284 ms** / **0.453 ms** | **+5,323.6% (54.24×)** Minimal / **+1,129.5% (12.30×)** SDL 4:3 | `b88a820`, `4a8b7b1`, `8f9b3e1`, `d18f5f4`, `f26ab34`, `4e7589e` (`nesrecomp@704c125`) |

**Per-run range (Dec 25, 2026, 3 runs each, `./kirby_recomp`):**
- **Minimal 4:3 (`--benchmark`):** `15,464.1 – 15,526.0 FPS` (`final_frame_crc32: 644b46ed`, `render_width: 256`; **`7.85×` faster** than Stage 6, `guest+nmi`: `0.498 ms → 0.061 ms`).
- **SDL present 4:3 (`--benchmark-sdl`, `offscreen/opengl`):** `3,299.4 – 3,534.6 FPS` (`final_frame_crc32: 875dfb3b`, `render_width: 256`; **`2.54×` faster** than Stage 6).
- **SDL present 16:9 (`--benchmark-sdl --widescreen`, `offscreen/opengl`):** `2,204.4 – 2,210.9 FPS` (`final_frame_crc32: 9754528b`, `render_width: 426`; **`2.26×` faster** than Stage 6; `ppu_render` is now `4.02×` larger than `guest_between_callbacks`).

> *Methodology caveat:* In Stage 5 (`67906f6`), commit `4fbc9fc` was already present, so the historical `1,139.1 FPS (SDL*)` label also skipped SDL initialization and ran `ppu_simulate_frame_minimal()` rather than real SDL rendering/present. It is therefore **not** directly comparable to the `--benchmark-sdl` (`sdl_present`) numbers above. In addition, Stages 1–5 did not record CPU model, compiler version, or hermetic `RECOMPLAUNCHER_DATA` isolation. On this laptop CPU (`i5-7200U`), bimodal base/turbo frequency scaling (~2.5 GHz vs. ~3.1 GHz, ~1.24× ratio) accounts for the ~20–25% jumps seen across runs; for PPU comparisons, the clock-invariant **`ppu/guest`** ratio is therefore reported alongside wall-clock FPS.

### Additional Modes (Dec 25, 2026 — Median of 3 Runs, `./kirby_recomp`)

| Mode | Flags / Env | Width | Median FPS (Range) | Frame Time | `ppu_render` (`ppu/guest`) | `final_frame_crc32` |
| :--- | :--- | :---: | :---: | :---: | :---: | :---: |
| **Minimal 4:3** | `--clean-scrolling 0` | 256 | **15,511.6 FPS** (15,464.1 – 15,526.0) | **0.064 ms** | 0.002 ms (0.050×) | `644b46ed` |
| **Fast APU (minimal)** | `--fast-apu 1 --clean-scrolling 0` | 256 | **14,951.6 FPS** (14,312.9 – 15,392.7) | **0.067 ms** | 0.002 ms (0.050×) | `644b46ed` |
| **Overclock 100% (minimal)** | `NESRECOMP_OVERCLOCK=100 --clean-scrolling 0` | 256 | **10,206.5 FPS** (10,193.8 – 10,294.4) | **0.098 ms** | 0.002 ms (0.029×) | `644b46ed` |
| **Full Render 4:3 (CS=0, no present)** | `NESRECOMP_FORCE_RENDER=1 --clean-scrolling 0` | 256 | **5,983.2 FPS** (5,959.1 – 6,079.9) | **0.167 ms** | 0.101 ms (**2.150×**) | `875dfb3b` |
| **Full Render 4:3 (CS=1, no present)** | `NESRECOMP_FORCE_RENDER=1 --clean-scrolling 1` | 256 | **5,400.2 FPS** (5,361.2 – 5,447.6) | **0.185 ms** | 0.119 ms (**2.538×**) | `283e5b39` |
| **Full Render 16:9 (CS=0, no present)** | `NESRECOMP_FORCE_RENDER=1 --widescreen --clean-scrolling 0` | 426 | **3,705.6 FPS** (3,701.8 – 3,759.9) | **0.270 ms** | 0.202 ms (**4.206×**) | `9754528b` |
| **Full Render 16:9 (CS=1, no present)** | `NESRECOMP_FORCE_RENDER=1 --widescreen --clean-scrolling 1` | 426 | **3,612.5 FPS** (3,600.2 – 3,627.0) | **0.277 ms** | 0.210 ms (**4.408×**) | `62b6dd66` |
| **Full Render 21:9 (CS=1, no present)** | `NESRECOMP_FORCE_RENDER=1 --widescreen 21:9 --clean-scrolling 1` | 560 | **2,827.9 FPS** (2,811.1 – 2,845.8) | **0.354 ms** | 0.287 ms (**6.060×**) | `dc5011d5` |
| **Full Render 16:9 + VFX (no present)** | `NESRECOMP_FORCE_RENDER=1 --widescreen --clean-scrolling 1 --water-reflections 1 --smooth-sprites 1` | 426 | **3,027.7 FPS** (3,023.3 – 3,037.9) | **0.330 ms** | 0.240 ms (**4.942×**) | `506daa87` |
| **SDL Present 4:3** (`offscreen/opengl`) | `--benchmark-sdl --clean-scrolling 0` | 256 | **3,516.5 FPS** (3,299.4 – 3,534.6) | **0.284 ms** | 0.102 ms (**2.106×**) | `875dfb3b` |
| **SDL Present 16:9** (`offscreen/opengl`) | `--benchmark-sdl --widescreen --clean-scrolling 0` | 426 | **2,206.2 FPS** (2,204.4 – 2,210.9) | **0.453 ms** | 0.202 ms (**4.020×**) | `9754528b` |
| **SDL Present 16:9 + WideActors** (`offscreen/opengl`) | `--benchmark-sdl --widescreen --clean-scrolling 0 --wide-actors 1` | 426 | **1,786.9 FPS** (1,776.0 – 2,193.4)* | **0.560 ms** | 0.250 ms (**4.033×**) | `9754528b` |
| **SDL Present 16:9 + VFX** (`offscreen/opengl`) | `--benchmark-sdl --widescreen --clean-scrolling 1 --water-reflections 1 --smooth-sprites 1` | 426 | **1,559.8 FPS** (1,551.7 – 1,671.7)† | **0.641 ms** | 0.302 ms (**4.850×**) | `506daa87` |

- *\*Clock note:* In the `SDL Present 16:9 + WideActors` batch, 2 of 3 runs stepped down to base clock (`2.50 GHz`, `guest = 0.062 ms`, `ppu/guest = 4.033×`); at turbo (`3.10 GHz`), the same path hits **2,193.4 FPS**, matching `SDL Present 16:9` (`2,206.2 FPS`, `ppu/guest = 4.020×`).
- *†VFX note:* `SDL Present 16:9 + VFX` executed at `2.50 GHz`; `post_render` (`kirby_reflections_render`) dropped from `0.112 ms/frame` (Stage 6) to **`0.021 ms/frame` (turbo) / `0.027 ms/frame` (2.5 GHz)** — a **~4.2–4.4×** reduction.
- **Real-Audio Active Gameplay (`FastApu=0`, full 1.79 MHz oversampling, `SDL_AUDIODRIVER=dummy`, 300 frames):** SIGPROF main-binary samples dropped from `290` (`66.2%` APU) on Stage 6 to **`77`** (`3.9%` APU) on Stage 7 (**3.77× / -73.4% total main-binary CPU**, **0 LSB** diff across 264,166 `RECOMP_AUDIO_DEBUG` WAV samples).
- **Interpreter reduction (5,950-frame `vv_gameplay.inp`):** `interp_instrs` dropped from `14,793,167` to **`1,419,296`** (**-90.4% / 10.4× fewer interpreted instructions**); in the 1,000-frame benchmark window, `interp_instrs = 364,463`.

### Frame Time Breakdown (`--benchmark-breakdown`, Median Run — Dec 25, 2026)

| Phase | Minimal 4:3 | Force Render 4:3 | Force Render 16:9 | SDL Present 4:3 | SDL Present 16:9 | SDL Present 16:9 + WA* |
| :--- | :---: | :---: | :---: | :---: | :---: | :---: |
| `guest_between_callbacks` | 0.045 ms (69.7%) | 0.047 ms (28.2%) | 0.048 ms (17.8%) | 0.048 ms (17.0%) | 0.050 ms (11.1%) | 0.062 ms (11.1%) |
| `nmi` | 0.016 ms (24.5%) | 0.017 ms (10.1%) | 0.018 ms (6.6%) | 0.018 ms (6.5%) | 0.019 ms (4.2%) | 0.023 ms (4.0%) |
| `ppu_render` | 0.002 ms (3.5%) | **0.101 ms (60.6%)** | **0.202 ms (74.8%)** | **0.102 ms (35.8%)** | **0.202 ms (44.5%)** | **0.250 ms (44.7%)** |
| `sdl_present` | — | — | — | 0.110 ms (38.6%) | 0.176 ms (38.9%) | 0.217 ms (38.7%) |
| `post_nmi` | <0.001 ms (0.2%) | <0.001 ms (0.1%) | <0.001 ms (0.0%) | <0.001 ms (0.1%) | <0.001 ms (0.0%) | 0.001 ms (0.1%) |
| `sprite0_predict` | <0.001 ms (0.4%) | <0.001 ms (0.1%) | <0.001 ms (0.1%) | <0.001 ms (0.1%) | <0.001 ms (0.1%) | <0.001 ms (0.1%) |
| `post_render` | 0.000 ms (0.0%) | <0.001 ms (0.0%) | <0.001 ms (0.0%) | <0.001 ms (0.0%) | <0.001 ms (0.0%) | <0.001 ms (0.0%) |
| `callback_other` | 0.001 ms (1.8%) | 0.001 ms (0.8%) | 0.002 ms (0.6%) | 0.005 ms (1.9%) | 0.006 ms (1.3%) | 0.007 ms (1.3%) |

### Applied Optimizations (Stages 1 to 7)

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
- **Sub-stage 7.1 (`b88a820` / `nesrecomp@e95e820`):** Inlined MMC3 `g_mmc3_prg_win` fetch into `interp_fetch()`, fixed exact `(gen_addr, bank)` hotspot attribution, exposed `"interp_instrs"` in `--benchmark` JSON, and scoped the `func_CD24_body` jump-assist hook in `patches/patch_generated.py`.
- **Sub-stage 7.2 (`4a8b7b1` / `nesrecomp@27d71c5`):** Overhauled `apu.c` with integer channel timers, scalar stereo mixing (eliminating the 248-byte stack frame & canary), lazy APU catch-up (`s_apu_pending` vs next Frame IRQ/DMC event), O(1) milestone-to-milestone silent stepping, and event-driven run-length active audio mixing preserving exact 1.79 MHz oversampling (0 LSB WAV diff, 2.6× minimal / 6.4× APU active reduction).
- **Sub-stage 7.3 (`8f9b3e1` / `nesrecomp@bec9059`):** Added countdown instruction-boundary fast-path (`s_fast_cyc_avail` / `runtime_sync_fast_cycles`) in `runtime.c` collapsing `nes_instruction_boundary`, `nes_cpu_instruction_boundary`, and `maybe_trigger_vblank` (including Overclock `s_oc_free`) into a ~10-instruction leaf check (Minimal 4:3: `5,061 → 13,299 FPS`).
- **Sub-stage 7.4 (`d18f5f4`):** Optimized `kirby_reflections.c` with precomputed displacement (`s_disp_lut`) and depth-fade (`s_fade_lut`) LUTs, `col_has_active[]` dry-column skip, and 16-row metatile strip loops (~4.3× faster `post_render`: `0.096 ms → 0.021 ms`), and extended selective `-O3` in `Makefile` to `kirby_reflections.o`, `apu.o`, `runtime.o`, and `ppu_renderer.o`.
- **Sub-stage 7.5 (`f26ab34` / `nesrecomp@9359d11` — A6):** Added 8-entry 8 KB direct PRG/SRAM read page table (`g_fast_read_8k[8]`) across all mappers, narrowed OAM-sidecar slow-path trap in `nes_write()` to `(addr & 0xFE03) == 0x0203 && g_ws_oam_sidecar`, inlined SRAM writes with deferred per-frame timestamping (`g_sram_dirty_pending` in `save_ram_tick()` eliminating per-write `clock_gettime()` syscalls) (Minimal 4:3: `13,140 → 14,033 FPS`, bit-exact).
- **Sub-stage 7.6 (`4e7589e` / `nesrecomp@704c125`):** Fixed `interp.c` to charge hardware-accurate `+1` taken-branch cycle (`+2` on page crossing) matching `code_generator.c`, promoted 69 clean switchable-bank ROM entrypoints to `game.toml` (reducing `interp_instrs` by 90.4%: `14.79M → 1.42M`, pushing Minimal 4:3 to **15,511.6 FPS** and Column Equivalence Oracle to **99.9174%**), and re-baselined `tests/determinism_baselines.env`.

---

## 2. Verified Determinism Invariants (5,950 Frames)

Verified live via `./test_determinism.sh --full` (12/12 cases, 5,950 frames, ~24 s total runtime, zero desyncs, `dispatch_miss_count == 0` on all cases, matching `tests/determinism_baselines.env`):

- **4:3 Baseline (`BASE_43`):**
  - Framebuffer Hash (Frame 5600): `87cf2eaa`
  - Final Frame State CRC: `9D8F7F50`
  - Cumulative State CRC: `3DE8F89D`
- **16:9 Widescreen (`WS_169`):**
  - Framebuffer Hash (Frame 5600): `7ae593df`
  - Final Frame State CRC: `9D8F7F50` (100% bit-exact with 4:3)
  - Cumulative State CRC: `3DE8F89D` (100% bit-exact with 4:3)
- **Column Equivalence Oracle (`ORACLE`, 5,253 tested frames):**
  - Total Tiles Tested: `3,530,144` (`3,527,229` matched, `2,915` mismatched)
  - Tile Equivalence: **99.9174%** *(improved from 99.8999%)*
  - Palette Equivalence: **99.8664%** (`3,525,427 / 3,530,144`, *improved from 99.8602%*)
- **WideActors Simulation (`WIDE_ACTORS`):**
  - Framebuffer Hash (Frame 5600): `79e9044d`
  - Final Frame State CRC: `76198063`
  - Cumulative State CRC: `F41B47A4`
  - Telemetry: `margin_frames=3814`, `wide_spawns=6`
- **CleanScrolling (4:3 + 16:9), WaterReflections + SmoothSprites, 21:9 Ultrawide, HUD/Border, `NESRECOMP_FORCE_RENDER=1`:** verified bit-exact with `BASE_43` (Constraint 1).
- **Overclock 100% / NoSlowdown (`OC_43` == `OC_169`):**
  - Final Frame State CRC: `7F5CA33B`
  - Cumulative State CRC: `C1E60B57`
- **JumpBuffer + CoyoteTime (`JA_43` == `JA_169`):**
  - Final Frame State CRC: `7BF1FCFA`
  - Cumulative State CRC: `9D449447`
- **FastAPU (`FA_43` == `FA_169`):**
  - Final Frame State CRC: `9D8F7F50` (100% bit-exact with `BASE_43`)
  - Cumulative State CRC: `3DE8F89D`

> *Note on Stage 7 re-baseline (Dec 25, 2026):* Sub-stages 7.1–7.5 (APU rewrite, countdown boundary fast-path, water reflections LUT/strip pass, selective `-O3`, and A6 direct PRG/SRAM read + OAM/SRAM write fast-paths) were each verified **100% bit-exact** against the prior `AB833336` / `CB2BD85A` baselines. Sub-stage 7.6 intentionally updated `tests/determinism_baselines.env` after fixing `interp.c` to charge real 6502 `+1`/`+2` taken-branch cycles (matching native C codegen) and promoting 69 switchable-bank ROM entrypoints to `game.toml`, improving both hardware timing fidelity and Column Equivalence Oracle accuracy (`99.8999% → 99.9174%`) while preserving every structural invariant (`4:3 == 16:9` Constraint 1, `FORCE_RENDER=1` parity, Overclock, JumpBuffer, FastAPU, and WideActors).
