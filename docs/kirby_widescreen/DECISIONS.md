# Kirby's Adventure (USA) — Architecture Decisions

> [!NOTE]
> **Historical Record (Commit `0b190f7`, 2026-10-05):** The core architectural choice (**Strategy 1: Direct Virtual Column Fetch from WRAM** via `ppu_renderer_set_custom_render`) remains intact, but several implementation details below were superseded across 151 subsequent commits (through `v0.4.0` / `3920310`). See [README.md](../../README.md), [CHANGELOG.md](../../CHANGELOG.md), and [BENCHMARK_BASELINE.md](../../BENCHMARK_BASELINE.md) for current documentation.
>
> **What changed since this document:**
> - **Section 2 (Scratch Buffer & 4:3 Hook):** `render_frame_native(s_native_scratch)` and the intermediate 256×240 scratch buffer were removed (`64c36b1` / `nesrecomp` `8c729aa`). `ppu_render_frame()` now renders strided directly into `framebuf + g_widescreen_left` with stride `g_render_width`. When `out_w <= 256`, `ppu_render_frame()` still invokes `s_custom_render_fn` (`nesrecomp` `e9ad33d`) so `CleanScrolling` runs in 4:3 (`d63ae15`).
> - **Section 3 (Compositing Plan):** Row-by-row `memcpy` of `native` into `out` is obsolete (`native` is now unused in `kirby_widescreen_render`), and per-frame buffer clears were replaced by epoch tagging (`1c67c5f`). HUD margins and out-of-bounds areas are no longer strictly black (`0xFF000000`); they are configurable via `ExpandHud` and `MarginStyle` (`0..4`, default `1` = fade) (`a3d99de`, `3d05cb6`), and `hud_split_y` derives from `g_render_irq_scanline + 1` (fallback `184`). Margin decoding reads `ppu_renderer_get_pre_irq_chr()` rather than `g_chr_ram`, supports 2D vertical scrolling (`$E0`/`$E1` + shake `$01A4`, `cf4c048`), and reads visual BG scroll `$EB`/`$EC` when `$051E` is `1..6` (`682b55f`).
> - **Section 4 (Gating Conditions):** The `g_ram[0x055E]` check was replaced by `kirby_is_in_active_room()` in `kirby_room_state.h` (`88ae4be`, `8433acb`, `bbfdc64`, `3ddf79f`), using the `$055F == 0xFF` sentinel (fixing World 1 hub `0x0000`) and excluding pause (`$051E == 0x07`) and non-stage IRQ modes (`$0180 == 0 || 6`). Non-stage screens no longer unconditionally return `0` for pillarbox: dedicated widescreen handlers exist for Pause, Title/File Select, Intro, Story, subgame explanations, Crane Fever, Egg Catcher, and Quick Draw (including Bonus / No Bonus). Rooms with non-horizontal mirroring (`mapper_get_mirroring() != 3`) still fall back to pillarbox.
> - **Beyond BG Terrain:** Optional `WideActors` (`kirby_wide_actors.c`, with selective demo mode in `870c0c2` / `124359a`), `SmoothSprites` (`kirby_sprite_interpolator.c`), water reflections, and `UnderwaterTranslucency` (`kirby_reflections.c`, `7197c4d`) now layer on top of Strategy 1.

## 1. Strategy Selection: Strategy 1 (Virtual Column Fetch from WRAM)

Based on Phase 1 reverse-engineering findings, the entire room metatile map is decompressed and retained in SRAM (`g_sram[$68C8..]`) for the lifetime of the room.
- We select **Strategy 1: Direct Virtual Column Fetch from WRAM**.
- **Advantages:**
  - Bit-exact simulation: Zero writes to NES CPU RAM, PPU VRAM, or mapper registers.
  - Complete world coverage: Both left and right margins render authentic room terrain without heuristics.
  - Zero performance overhead: O(1) direct tile and attribute lookups per margin pixel/tile span.

---

## 2. Hooking Architecture: `ppu_renderer_set_custom_render`

- We install the custom renderer using `ppu_renderer_set_custom_render(kirby_widescreen_render, NULL)`.
- When custom render is active:
  1. The runner executes `render_frame_native(s_native_scratch)` into an internal 256x240 buffer. This guarantees all stock PPU behaviors (sprite-0 hits, MMC3 scanline IRQs, HUD splits) run bit-exactly.
  2. The runner fills the widescreen framebuffer `out` (`out_w x 240`) with opaque black `0xFF000000`.
  3. The hook `kirby_widescreen_render` is invoked with:
     - `uint32_t *out`: Target framebuffer (e.g. 426x240 for 16:9).
     - `int out_w`: Target width.
     - `int native_x0`: Horizontal offset of the native screen (equals `g_widescreen_left`, e.g. 85).
     - `const uint32_t *native`: Read-only 256x240 native frame.

---

## 3. Frame Compositing Plan

1. **Center Region Copy:**
   - Copy the native 256x240 frame row by row into `out` at `native_x0`:
     `memcpy(&out[y * out_w + native_x0], &native[y * 256], 256 * sizeof(uint32_t));`
   - This ensures 100% pixel-perfection for the stock playfield and HUD.

2. **Left and Right Margin Rendering:**
   - Left margin: columns `x` from `0` to `native_x0 - 1`.
   - Right margin: columns `x` from `native_x0 + 256` to `out_w - 1`.
   - Playfield rows: scanlines `0..191`.
   - HUD rows: scanlines `192..239` in the margins remain black (`0xFF000000`), preserving the clean pillarboxed status bar.

3. **Coordinate Transformation:**
   - For any column `x` in `out`:
     `int screen_rel_x = x - native_x0;`
     `int world_col_x = (int)world_x + screen_rel_x;`
   - If `world_col_x < 0` or `world_col_x >= room_width_in_screens * 256`, fill with background color or black.
   - Otherwise, resolve metatile from SRAM and render the appropriate 8x8 CHR tile using `g_chr_ram` and `g_ppu_pal`.

---

## 4. Gating Conditions

Widescreen margin rendering is active **only** when all of the following hold:
1. Custom render width > 256.
2. Cartridge mirroring is horizontal (`mapper_get_mirroring() == 3`).
3. Stage gameplay is active:
   - Valid room width in SRAM (`num_screens > 0 && num_screens <= 32`).
   - Kirby in-stage game state (checking room ID `g_ram[0x055E]` and gameplay flags).
4. If gating conditions are not met (title screen, pause menu, HAL room, attract demo):
   - Return `0` from the custom render hook. The runner then performs clean pillarboxed fallback of the native frame.
