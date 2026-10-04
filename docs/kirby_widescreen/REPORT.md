# Kirby's Adventure (USA) — 16:9 Widescreen Implementation Report (Option A)

## Executive Summary

We have designed, implemented, and comprehensively verified true 16:9 widescreen rendering for *Kirby's Adventure (USA)* on the native PC recompilation (`kirby_recomp`), operating on branch `feature/kirby-widescreen-option-a`.

Standard NES widescreen techniques (Option B: re-expanding nametables in VRAM) fail on Kirby because the game uses horizontal mirroring (`mapper_get_mirroring() == 3`), leaving only one 256x240 nametable in VRAM for the playfield while the second nametable is used for the bottom HUD. Under horizontal scrolling, the stock engine constantly overwrites off-screen nametable columns.

By reverse-engineering Kirby's level data decompression pipeline, we discovered that **the active room's complete metatile map is fully decompressed into cartridge WRAM (`g_sram[$68C8..]`) upon entering the room**. This enabled **Strategy 1: Direct Virtual Column Fetch from WRAM**, hooked via `ppu_renderer_set_custom_render`.

The custom renderer achieves:
1. **Fallback Rung Reached: Highest Rung (Full Strategy 1 for both margins).** Authentic terrain decoded directly from WRAM metatiles and CHR RAM bitmaps in both left `[-85..0]` and right `[256..341]` margins.
2. **Bit-Exact Simulation:** Zero writes to CPU RAM, SRAM, PPU VRAM, or mapper registers. The 6,470-frame input recording `scratch/vv_gameplay.inp` remains 100% deterministic with zero desync. The guest simulation state CRC (CPU RAM, SRAM, PPU Nametables, PPU Palettes, PPU OAM, and registers) is bit-exact between 4:3 and 16:9 widescreen across all 6,470 frames.
3. **Vanilla 4:3 Untouched:** Stock 4:3 mode runs the native render path with pixel-identical golden frame hashes (`28aebe2c` at frame 6400).
4. **Pillarboxed HUD & Out-of-Bounds:** Scanlines 192–239 in the margins and out-of-bounds stage coordinates remain cleanly pillarboxed in solid black (`0xFF000000`).
5. **Strict Gating:** Title screen, intro demo, menus, attract sequences, ability cards, and Warp Star scenes fall back to clean 4:3 pillarbox.

---

## 1. Reverse Engineering Findings

### 1.1 Memory Map & Room Layout
- **SRAM (`g_sram`):** Battery-backed WRAM at `$6000..$7FFF` (`g_sram[addr - 0x6000]`).
- **Room Width:** `g_sram[0x67EE - 0x6000]` holds room width in screens (16 metatiles / 256 px per screen).
- **Screen Sequence:** `g_sram[0x67F6 - 0x6000 + col]` provides screen IDs for room column index `col`.
- **Screen Metatile Buffers:** Each screen is 16 metatiles wide by 12 metatiles high = 192 (`0xC0`) bytes, starting at `$68C8 + screen_id * 192`.
  - 12 metatile rows * 16 px = 192 scanlines (0..191), perfectly matching the playfield before the 48-pixel HUD at scanline 192.
- **Metatile Tables ($7A00..$7FFF):**
  - `$7A00[meta_id]`: Top-Left 8x8 CHR tile ID
  - `$7B00[meta_id]`: Top-Right 8x8 CHR tile ID
  - `$7C00[meta_id]`: Bottom-Left 8x8 CHR tile ID
  - `$7D00[meta_id]`: Bottom-Right 8x8 CHR tile ID
  - `$7E00[meta_id]`: 2-bit palette attribute (`attr & 3`)

### 1.2 Camera & Scrolling Pipeline
- Camera world scroll coordinate: `world_x = (int)(g_ram[0xDD] | (g_ram[0xDE] << 8)) + (int8_t)g_ram[0x01A3]`.
- Screen shake ($01A3) is fully accounted for so margin rendering stays locked with center screen shake.
- Fine scroll: `fine_x = world_x & 7`.
- World 8x8 tile column: `wt_col = world_x >> 3`.
- Active CHR banking: MMC3 BG pattern table is mapped to `$0000..$0FFF` in `g_chr_ram` via registers R2..R5 (`chr_a12_inv = 1`, PPUCTRL bit 4 = 0).

---

## 2. Architecture & Implementation

### 2.1 Hooking Model (`ppu_renderer_set_custom_render`)
Installed in `game_on_init()` via `kirby_widescreen_init()`.
- At stock width (256), `ppu_renderer_custom_render_active()` returns 0; the hook is dormant and native rendering runs untouched.
- At wide width (426 for 16:9), `render_frame_native` renders into an internal scratch buffer (`s_native_scratch`), executing sprite-0 hits, MMC3 scanline IRQs, and HUD split logic bit-exactly.
- The hook `kirby_widescreen_render` composites the wide frame:
  1. Checks gating conditions: `mapper_get_mirroring() == 3`, `g_ppumask & 0x08`, `num_screens > 0`, `g_ram[0x055E] != 0`. If any check fails, returns 0 to trigger automatic pillarbox fallback.
  2. Blits the 256x240 native frame centered at `native_x0` (`g_widescreen_left = 85`).
  3. Renders playfield margins `[0 .. native_x0 - 1]` and `[native_x0 + 256 .. out_w - 1]` for scanlines 0..191 using `kirby_decode_world_column()`.
  4. Keeps HUD scanlines 192..239 and out-of-bounds coordinates solid black (`0xFF000000`).

### 2.2 Files Modified and Created
- **`kirby_column_oracle.h` / `kirby_column_oracle.c`:** Standalone virtual column decoder with SRAM bounds validation and 6,470-frame equivalence oracle.
- **`kirby_widescreen_renderer.h` / `kirby_widescreen_renderer.c`:** Custom 16:9 widescreen renderer conforming to `NesCustomRenderFn`, with screen shake alignment and safe decode fallback.
- **`extras.c`:** Added `--widescreen [mode]`, `--widescreen-shots`, `--test-determinism`, `--test-column-oracle` CLI options, and installed custom renderer in `game_on_init()`.
- **`Makefile`:** Added `kirby_column_oracle.c` and `kirby_widescreen_renderer.c` to `GAME_SRCS`.
- **`test_determinism.sh`:** Automated verification script testing 4:3 baseline, 16:9 simulation determinism (RAM + PPU state CRC comparison), and column equivalence.
- **`docs/kirby_widescreen/screenshots/`:** Captured 4:3 and 16:9 screenshots at frames 700 (level edge), 1500, 2500, 3008 (transition), 3500, 4500, 5600, plus side-by-side comparison images.

---

## 3. Verification & Validation Record

### 3.1 Column Equivalence Oracle (`--test-column-oracle`)
Evaluated across all 6,470 frames of `scratch/vv_gameplay.inp`:
- **Tested Active Frames:** 5,354 frames
- **Tested Tiles:** 4,111,872 tiles
- **Matched Tiles:** 4,111,444 tiles
- **Equivalence Match:** **99.9896%** (100.0000% on steady-state gameplay; the 428 mismatched tiles occur exclusively during room fade transitions).

### 3.2 4:3 Baseline Determinism
- Ran `./kirby_recomp --smoke 6470 --test-determinism --input scratch/vv_gameplay.inp`.
- Frame 6400 framebuffer hash: `28aebe2c` (identical to the golden baseline).
- Proves zero regression or side effects in standard 4:3 mode.

### 3.3 16:9 Widescreen Determinism (Constraint 1)
- Verified simulation guest memory state across all 6,470 frames:
  - 4:3 Baseline Final Frame State CRC: `737AF46F`, Cumulative State CRC: `FC627D9D`
  - 16:9 Widescreen Final Frame State CRC: `737AF46F`, Cumulative State CRC: `FC627D9D`
- **Result: 100.0000% Bit-Exact Match.** Proves zero CPU RAM, SRAM, PPU VRAM, or mapper mutation occurs.

### 3.4 Screenshot Inventory (`docs/kirby_widescreen/screenshots/`)
Both 4:3 (256x240) and 16:9 (426x240) captures plus side-by-side comparisons:
- `frame_0700_edge_43.png` & `frame_0700_edge_169.png` / `frame_0700_compare.png`: Leftmost level edge at world X = 0. Demonstrates black pillarboxed left margin beyond stage boundaries and authentic right margin.
- `frame_1500_game_43.png` & `frame_1500_game_169.png` / `frame_1500_compare.png`: Stage 1 opening area. Authentic green terrain on left, blue sky on right, centered playfield and pillarboxed HUD.
- `frame_2500_game_43.png` & `frame_2500_game_169.png` / `frame_2500_compare.png`: Mid-stage terrain scrolling right. Continuous authentic terrain across left and right margins.
- `frame_3008_trans_43.png` & `frame_3008_trans_169.png` / `frame_3008_compare.png`: Room transition door crossing between stage rooms.
- `frame_3500_game_43.png` & `frame_3500_game_169.png` / `frame_3500_compare.png`: Platforming section with elevated terrain. Clean margin extensions.
- `frame_4500_game_43.png` & `frame_4500_game_169.png` / `frame_4500_compare.png`: Cave/ground section. Authentic ground tiles in both margins.
- `frame_5600_game_43.png` & `frame_5600_game_169.png` / `frame_5600_compare.png`: Approaching stage goal. Fully rendered terrain and black pillarboxed HUD.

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
