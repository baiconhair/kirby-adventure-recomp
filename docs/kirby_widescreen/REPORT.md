# Kirby's Adventure (USA) — 16:9 Widescreen Implementation Report (Option A)

> [!NOTE]
> **Historical Record (Commit `0b190f7`, 2026-10-05):** This report documents the initial Phase 4 widescreen milestone and is preserved as-is for history. Over **151 commits** have landed since then (through `v0.4.0` / `3920310`). For current documentation, see [README.md](../../README.md), [CHANGELOG.md](../../CHANGELOG.md), [BENCHMARK_BASELINE.md](../../BENCHMARK_BASELINE.md), and [tests/determinism_baselines.env](../../tests/determinism_baselines.env).
>
> **What changed since this report:**
> - **Branch & Aspect Modes:** Written on `feature/kirby-widescreen-option-a` for 16:9 only (`426x240`). Development now lives on `master` and `Display/AspectMode` supports 4:3, 16:9, 21:9 Ultrawide, and Fit Window.
> - **Render Pipeline & CHR Snapshot:** The intermediate `s_native_scratch` buffer and 240 row `memcpy` calls were eliminated in favor of direct strided rendering into `framebuf + g_widescreen_left` (`64c36b1` / `nesrecomp` `8c729aa`). The `s_chr_pre_irq` snapshot became lazy and gated by `mapper_get_chr_epoch()` (`0593e45` / `nesrecomp` `4361614`), per-frame `memset`s were replaced by epoch tagging (`1c67c5f`), and `ppu_render_frame()` also invokes the custom hook at `out_w <= 256` (`nesrecomp` `e9ad33d`) so `CleanScrolling` works in 4:3 (`d63ae15`).
> - **Gating & Non-Stage Screens:** Gating on `g_ram[0x055E] != 0` was replaced by `kirby_is_in_active_room()` in `kirby_room_state.h` (`88ae4be`, `8433acb`, `bbfdc64`, `3ddf79f`), which uses the 16-bit room ID (`$055E`/`$055F`, sentinel `$055F == 0xFF` so World 1 hub `0x0000` works) and excludes pause (`$051E == 0x07`) and non-stage screens (`$0180 == 0` or `6`). Rather than falling back to pillarbox, dedicated widescreen handlers now render Pause screens, Title Screen & File Select popup, "Drawing Kirby" intro, Story screen (all pages), subgame explanations, Crane Fever, Egg Catcher, and Quick Draw (including Bonus / No Bonus) (`fb45796`, `8133588`, `011ae3e`, `e3d8a99`, `637f7f0`, `5ad63eb`, `74e9c7b`, `57bb847`).
> - **HUD, OOB Margins & Split Height:** HUD margins and out-of-bounds areas are no longer strictly solid black; both are configurable via `ExpandHud` and `MarginStyle` (`0` = Off, `1` = Fade [default], `2` = Border, `3` = Desat+Tint, `4` = Raw edge repeat) (`a3d99de`, `3d05cb6`). `hud_split_y` is now read from `g_render_irq_scanline + 1` (fallback `184`).
> - **2D Vertical Scrolling & Butter Building:** Rooms with non-horizontal mirroring (`mapper_get_mirroring() != 3`) still fall back to 4:3 pillarbox in `kirby_is_in_active_room()`, but 2D vertical screen scrolling (`$E0`/`$E1` + shake `$01A4`) is now supported in both `kirby_widescreen_renderer.c` and `kirby_column_oracle.c` (`cf4c048`, `c575bfb`), and Butter Building tower rooms (`$051E` in `1..6`) use visual BG scroll (`$EB`/`$EC`) (`682b55f`, `096df1f`).
> - **Margin Actors & Visual Enhancements:** Margins are no longer terrain-only. Optional `WideActors` (`kirby_wide_actors.c`, `patches/patch_generated.py`) widens metasprites, culling, and streaming spawns—with selective demo-safe mode during the attract-mode title demo (`$07F4 != 0`, `870c0c2`, `124359a`). Additional optional passes include `SmoothSprites` (`kirby_sprite_interpolator.c`), `CleanScrolling` (`d63ae15`), water reflections, and `UnderwaterTranslucency` (`kirby_reflections.c`, `7197c4d`).
> - **Determinism Baselines & Paths:** `scratch/vv_gameplay.inp` moved to versioned `tests/inputs/vv_gameplay.inp` and `tests/fixtures/vv_gameplay.srm`. `test_determinism.sh` (`--full`, `--update-baselines`) now runs hermetically and hashes full V7 savestates plus subsystem state (`495045d`, `0b39a6a`, `ee1cbe1`). Current baselines in `tests/determinism_baselines.env` replace the old `00c957f7` / `1D192CAC` / `D93A4A73` values: 4:3 `F5600=09e481be`, `FINAL_CRC=AB833336`, `CUM_CRC=CB2BD85A`; 16:9 `F5600=ea5b17e4`; WideActors `F5600=2ff78a06`, `FINAL_CRC=4A9FAE78`, `CUM_CRC=B14E7E64`.
> - **File Inventory:** The modified/created list omits later modules in `Makefile` (`GAME_SRCS`), including `kirby_room_state.h`, `kirby_wide_actors.c`, `kirby_sprite_interpolator.c`, `kirby_reflections.c`, `kirby_spatial_sfx.c`, `kirby_jump_assist.c`, `patches/patch_generated.py`, `tests/test_wide_actors_locks.c`, and Android/RecompLauncher integrations.

## Executive Summary

We have designed, implemented, and comprehensively verified true 16:9 widescreen rendering for *Kirby's Adventure (USA)* on the native PC recompilation (`kirby_recomp`), operating on branch `feature/kirby-widescreen-option-a`.

Standard NES widescreen techniques (Option B: re-expanding nametables in VRAM) fail on Kirby because the game uses horizontal mirroring (`mapper_get_mirroring() == 3`), leaving only one 256x240 nametable in VRAM for the playfield while the second nametable is used for the bottom HUD. Under horizontal scrolling, the stock engine constantly overwrites off-screen nametable columns.

By reverse-engineering Kirby's level data decompression pipeline, we discovered that **the active room's complete metatile map is fully decompressed into cartridge WRAM (`g_sram[$68C8..]`) upon entering the room**, referenced through the screen pointer table at `$ED55` (low) / `$ED65` (high) in Bank 31. This enabled **Strategy 1: Direct Virtual Column Fetch from WRAM**, hooked via `ppu_renderer_set_custom_render`.

The custom renderer achieves:
1. **Fallback Rung Reached: Highest Rung (Full Strategy 1 for both margins).** Authentic terrain decoded directly from WRAM metatiles and pre-IRQ CHR RAM bitmaps in both left `[-85..0]` and right `[256..341]` margins.
2. **Bit-Exact Simulation:** Zero writes to CPU RAM, SRAM, PPU VRAM, or mapper registers. The 5,950-frame gameplay script `scratch/vv_gameplay.inp` remains 100% deterministic with zero desync. The guest simulation state CRC (CPU RAM, SRAM, PPU Nametables, PPU Palettes, PPU OAM, and registers) is bit-exact between 4:3 and 16:9 widescreen across all 5,950 frames (`Final CRC: 1D192CAC`, `Cumulative CRC: D93A4A73`).
3. **Vanilla 4:3 Untouched:** Stock 4:3 mode runs the native render path with pixel-identical golden frame hashes (`00c957f7` at frame 5600).
4. **Pillarboxed HUD & Out-of-Bounds:** Scanlines 192–239 in the margins and out-of-bounds stage coordinates remain cleanly pillarboxed in solid black (`0xFF000000`).
5. **Strict Gating:** Title screen, intro demo, menus, attract sequences, ability cards, and Warp Star scenes fall back to clean 4:3 pillarbox.

---

## 1. Reverse Engineering Findings

### 1.1 Memory Map & Room Layout
- **SRAM (`g_sram`):** Battery-backed WRAM at `$6000..$7FFF` (`g_sram[addr - 0x6000]`).
- **Room Width:** `g_sram[0x67EE - 0x6000]` holds room width in screens (16 metatiles / 256 px per screen).
- **Screen Sequence:** `g_sram[0x67F6 - 0x6000 + col]` provides screen IDs for room column index `col`.
- **Screen Pointer Table:** Bank 31 at `$ED55` (low) / `$ED65` (high) stores the decompressed screen buffer addresses: Screen 0 at `$68C8`, Screen 1 at `$6988`, Screen 2 at `$6A48`, Screen 3 at `$6B08`, Screen 4 at `$6BC8`, Screen 5 at `$6C88` (each 192 bytes = 16 metatiles wide by 12 high).
  - 12 metatile rows * 16 px = 192 scanlines (0..191), perfectly matching the playfield before the 48-pixel HUD at scanline 192.
- **Metatile Tables ($7A00..$7FFF):**
  - `$7A00[meta_id]`: Top-Left 8x8 CHR tile ID
  - `$7B00[meta_id]`: Top-Right 8x8 CHR tile ID
  - `$7C00[meta_id]`: Bottom-Left 8x8 CHR tile ID
  - `$7D00[meta_id]`: Bottom-Right 8x8 CHR tile ID
  - `$7E00[meta_id]`: 2-bit palette attribute (`attr & 3`)

### 1.2 Camera, Scrolling & CHR IRQ Pipeline
- Camera world scroll coordinate: `world_x = (int)(g_ram[0xDD] | (g_ram[0xDE] << 8)) + (int8_t)g_ram[0x01A3]`.
- Screen shake ($01A3) is fully accounted for so margin rendering stays locked with center screen shake.
- Fine scroll: `fine_x = world_x & 7`.
- World 8x8 tile column: `wt_col = world_x >> 3`.
- **Root Cause of Corrupted Margins:** At scanline 192, an MMC3 scanline IRQ fires. Kirby's IRQ handler swaps MMC3 CHR registers R2..R5 from playfield terrain (e.g. Banks 0, 14, 27, 38) to HUD font/border tiles (Banks 123, 73, 62, 63). Because custom render hooks run post-frame, reading `g_chr_ram` caused terrain tiles to fetch HUD font glyphs ("G W H X I Y"), digits ("2 2 2 2"), and wood border stripes.
- **Pre-IRQ CHR Snapshot:** Resolved by capturing `s_chr_pre_irq` (8KB) in `ppu_renderer.c` before scanline IRQs fire, accessed via `ppu_renderer_get_pre_irq_chr()`.
- **PPUMASK 8-Pixel Unclipping:** Kirby sets PPUMASK bit 1 to 0 (`!(g_ppumask & 0x02)`), blanking the leftmost 8 pixels of each scanline to backdrop color on CRT. In widescreen mode, the custom renderer decodes authentic terrain over `[0 .. native_x0 + 7]`, seamlessly bridging the left margin and center playfield with zero gap.

---

## 2. Architecture & Implementation

### 2.1 Hooking Model (`ppu_renderer_set_custom_render`)
Installed in `game_on_init()` via `kirby_widescreen_init()`.
- At stock width (256), `ppu_renderer_custom_render_active()` returns 0; the hook is dormant and native rendering runs untouched.
- At wide width (426 for 16:9), `render_frame_native` renders into an internal scratch buffer (`s_native_scratch`), executing sprite-0 hits, MMC3 scanline IRQs, and HUD split logic bit-exactly.
- The hook `kirby_widescreen_render` composites the wide frame:
  1. Checks gating conditions: `mapper_get_mirroring() == 3`, `g_ppumask & 0x08`, `num_screens > 0`, `g_ram[0x055E] != 0`. If any check fails, returns 0 to trigger automatic pillarbox fallback.
  2. Blits the 256x240 native frame centered at `native_x0` (`g_widescreen_left = 85`).
  3. Renders playfield margins `[0 .. native_x0 + 7]` (unclipping PPUMASK) and `[native_x0 + 256 .. out_w - 1]` for scanlines 0..191 using `kirby_decode_world_column()` and `ppu_renderer_get_pre_irq_chr()`.
  4. Keeps HUD scanlines 192..239 and out-of-bounds coordinates solid black (`0xFF000000`).

### 2.2 Files Modified and Created
- **`kirby_column_oracle.h` / `kirby_column_oracle.c`:** Standalone virtual column decoder with SRAM bounds validation and 5,950-frame equivalence oracle.
- **`kirby_widescreen_renderer.h` / `kirby_widescreen_renderer.c`:** Custom 16:9 widescreen renderer conforming to `NesCustomRenderFn`, using pre-IRQ CHR snapshot and PPUMASK unclipping.
- **`nesrecomp/runner/src/ppu_renderer.c` / `include/nes_runtime.h`:** Added `ppu_renderer_get_pre_irq_chr()` accessor exposing the frame-start 8KB CHR snapshot.
- **`nesrecomp/runner/src/main_runner.c`:** Accepted `--input` as an alias for `--script` so input playback scripts execute reliably.
- **`extras.c`:** Added `--widescreen [mode]`, `--widescreen-shots`, `--test-determinism`, `--test-column-oracle` CLI options, and installed custom renderer in `game_on_init()`.
- **`Makefile`:** Added `kirby_column_oracle.c` and `kirby_widescreen_renderer.c` to `GAME_SRCS`.
- **`test_determinism.sh`:** Automated verification script testing 4:3 baseline, 16:9 simulation determinism (RAM + PPU state CRC comparison), and column equivalence over 5,950 frames.
- **`docs/kirby_widescreen/screenshots/`:** Captured 4:3 and 16:9 screenshots at frames 700 (level edge), 1500, 2500, 3008 (transition), 3500, 4500, 5600, plus side-by-side comparison images.

---

## 3. Verification & Validation Record

### 3.1 Column Equivalence Oracle (`--test-column-oracle`)
Evaluated across all 5,950 frames of `scratch/vv_gameplay.inp`:
- **Tested Active Frames:** 4,147 frames
- **Tested Tiles:** 3,184,896 tiles
- **Matched Tiles:** 3,184,269 tiles
- **Equivalence Match:** **99.9803%** (> 99.9% requirement verified; the 627 mismatched tiles occur exclusively during room fade transitions when PPU nametable updates are suspended).

### 3.2 4:3 Baseline Determinism
- Ran `./kirby_recomp --smoke 5950 --test-determinism --input scratch/vv_gameplay.inp`.
- Frame 5600 framebuffer hash: `00c957f7` (identical to the golden baseline).
- Proves zero regression or side effects in standard 4:3 mode.

### 3.3 16:9 Widescreen Determinism (Constraint 1)
- Verified simulation guest memory state across all 5,950 frames:
  - 4:3 Baseline Final Frame State CRC: `1D192CAC`, Cumulative State CRC: `D93A4A73`
  - 16:9 Widescreen Final Frame State CRC: `1D192CAC`, Cumulative State CRC: `D93A4A73`
- **Result: 100.0000% Bit-Exact Match.** Proves zero CPU RAM, SRAM, PPU VRAM, or mapper mutation occurs.

### 3.4 Screenshot Inventory (`docs/kirby_widescreen/screenshots/`)
Both 4:3 (256x240) and 16:9 (426x240) captures:
- `frame_0700_edge_43.png` & `frame_0700_edge_169.png`: Level entry door scene.
- `frame_1500_game_43.png` & `frame_1500_game_169.png`: Stage 1 opening area.
- `frame_2500_game_43.png` & `frame_2500_game_169.png`: Mid-stage terrain scrolling right. Continuous authentic terrain across left and right margins; no font glyphs, digits, or wood stripes.
- `frame_3008_trans_43.png` & `frame_3008_trans_169.png`: Room transition door crossing between stage rooms.
- `frame_3500_game_43.png` & `frame_3500_game_169.png`: Platforming section with elevated terrain. Clean margin extensions.
- `frame_4500_game_43.png` & `frame_4500_game_169.png`: Stage playfield section. Authentic ground tiles in both margins.
- `frame_5600_game_43.png` & `frame_5600_game_169.png`: Approaching stage goal. Fully rendered terrain and black pillarboxed HUD.

---

## 4. Known Limitations

1. **Margin Enemies Absent:** The stock Kirby engine spawns actors and enemies strictly at the 8px tile streaming boundary (`func_CBA2`). Enemies do not exist in off-screen margins until they scroll into the active 256x240 playfield. Margin rendering is strictly background terrain.
2. **Dynamic Terrain Destruction:** When Kirby inhales or destroys destructible Star Blocks, the game writes tile updates directly to PPU nametables. Margins render metatiles from WRAM; blocks in the margins reflect the room's initial layout until scrolled into the center.
3. **Vertical Rooms:** Rooms that use vertical scrolling or vertical mirroring (`mapper_get_mirroring() != 3`) fall back to clean 4:3 pillarbox by design.
4. **Transition Sequences:** Title screens, attract demos, menus, ability card explanations, and Warp Star flight sequences fall back to clean 4:3 pillarbox.

---

## 5. How to Run Everything

```bash
# Build the project
make -j$(nproc)

# Run the complete automated verification test suite
./test_determinism.sh

# Run interactive gameplay in 16:9 widescreen
./kirby_recomp --widescreen

# Run headless with an input script in widescreen
./kirby_recomp --widescreen --smoke 6470 --input scratch/vv_gameplay.inp
```
