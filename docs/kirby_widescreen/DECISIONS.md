# Kirby's Adventure (USA) — Architecture Decisions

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
