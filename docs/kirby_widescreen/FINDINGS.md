# Kirby's Adventure (USA) — Phase 1 Reverse-Engineering Findings

## 1. Level Representation in RAM

Kirby's Adventure uses cartridge WRAM (battery-backed SRAM, `$6000..$7FFF`, represented in the recomp runtime as `g_sram[addr - 0x6000]`) to store the active level layout.

### SRAM Memory Map for Active Room
- **Room Width:** `g_sram[0x67EE - 0x6000]` contains the number of screens in the current room (e.g. `5` screens for Vegetable Valley Stage 1).
- **Screen Sequence Table:** `g_sram[0x67F6 - 0x6000 + i]` contains the screen IDs for room column `i` (e.g. `00 01 02 03 04...`).
- **Screen Metatile Buffers:**
  - Each room screen consists of a grid of 16x16 metatiles: **16 columns wide by 12 rows high** = **192 (`0xC0`) bytes**.
  - 16 metatiles * 16 pixels = 256 pixels (1 full NES screen width).
  - 12 metatiles * 16 pixels = 192 pixels (scanlines 0..191, perfectly matching the playfield before the 48-pixel HUD at scanline 192).
  - Buffer base addresses:
    - Screen 0: `$68C8` (`g_sram[0x08C8]`)
    - Screen 1: `$6988` (`g_sram[0x0988]`)
    - Screen 2: `$6A48` (`g_sram[0x0A48]`)
    - Screen 3: `$6B08` (`g_sram[0x0B08]`)
    - Screen 4: `$6BC8` (`g_sram[0x0BC8]`)
    - Screen $N$: `$68C8 + N * 192`
  - Formula to fetch metatile ID at `(screen_id, row, col)`:
    ```c
    uint8_t metatile_id = g_sram[0x68C8 - 0x6000 + screen_id * 192 + row * 16 + col];
    ```

### Metatile Decomposition Tables ($7A00..$7FFF)
Each 16x16 metatile decomposes into four 8x8 NES CHR tiles and a 2-bit palette attribute, looked up via parallel tables indexed by `metatile_id`:
- **Top-Left 8x8 Tile:** `g_sram[0x7A00 - 0x6000 + metatile_id]`
- **Top-Right 8x8 Tile:** `g_sram[0x7B00 - 0x6000 + metatile_id]`
- **Bottom-Left 8x8 Tile:** `g_sram[0x7C00 - 0x6000 + metatile_id]`
- **Bottom-Right 8x8 Tile:** `g_sram[0x7D00 - 0x6000 + metatile_id]`
- **Palette Attribute:** `g_sram[0x7E00 - 0x6000 + metatile_id]` (bits 0-1 provide the BG sub-palette index 0..3).

---

## 2. Horizontal Scrolling and Camera Pipeline

- **World X Position:**
  - Maintained as a 16-bit unsigned integer across two zero-page RAM locations:
    ```c
    uint16_t world_x = g_ram[0xDD] | (g_ram[0xDE] << 8);
    ```
- **Fine Scroll:**
  - `fine_x = world_x & 7;` matches the PPU horizontal fine scroll register `$2005`.
- **World Tile Column:**
  - `tile_col = world_x >> 3;`
- **World Metatile Column:**
  - `wm_col = tile_col >> 1;`
  - Screen index in room: `screen_col = wm_col >> 4;`
  - Screen ID: `screen_id = g_sram[0x67F6 - 0x6000 + screen_col];`
  - Metatile column within screen: `col = wm_col & 15;`
  - Half-metatile horizontal sub-tile: `sub_x = tile_col & 1;` (0 = left tiles TL/BL, 1 = right tiles TR/BR).

---

## 3. Column Streaming Pipeline in Engine

- The stock engine runs its background tile streaming through a VRAM transfer buffer at `$0400` in CPU RAM during VBlank/NMI.
- As the camera scrolls horizontally, the engine reads metatiles from the active screen buffers (`$68C8..`), looks up 8x8 tile indices from `$7A00..$7D00`, and prepares 30-tile vertical columns in `$0400` to update the two PPU nametables (`$2000` / `$2400`).
- Because stock NES has only two nametables (512px total width) under horizontal mirroring (`mirroring == 3`), only 256px + scroll buffer is held in VRAM at any moment.

---

## 4. Offscreen Data Availability

- **Crucial Discovery:** The engine does **not** decompress level terrain on the fly per screen. Instead, when entering a room or stage, the decompression routine expands all screens of the entire room into SRAM screen buffers (`$68C8..`).
- Therefore, both the left margin (`world_x - 85`) and the right margin (`world_x + 256 + 85`) are **100% available in SRAM at every frame**!
- No guessing, extrapolation, or edge repeating is necessary. The renderer can fetch genuine world metatiles for any visible coordinate in the room.
- If a horizontal coordinate falls outside the room bounds (`world_x < 0` or `world_x >= num_screens * 256`), it is cleanly handled as empty backdrop / pillarbox.

---

## 5. CHR Banking and Palette Architecture

- **Mapper:** MMC3 (Mapper 4).
- **CHR Banking during Stage Play:**
  - MMC3 register select `$8000` is configured with bit 7 set (`chr_a12_inv = 1`).
  - Registers R2..R5 map 1KB banks into `$0000..$0FFF` (BG pattern table).
  - Registers R0..R1 map 2KB banks into `$1000..$1FFF` (Sprite pattern table).
  - PPUCTRL bit 4 is `0`, confirming BG tiles are fetched from `$0000..$0FFF`.
  - MMC3 bank switches for BG CHR are applied centrally into `g_chr_ram[0x0000..0x1FFF]`.
  - No mid-frame CHR bank switches occur across the playfield (scanlines 0..191); `g_render_irq_chr_changed == 0`.
  - BG pattern data is directly accessible at `g_chr_ram[tile_id * 16 + tile_row]`.
- **Palette Data:**
  - PPU palette RAM `g_ppu_pal[0..31]` contains the live palette assignments.
  - Sub-palette base: `pal_base = attr & 3;`
  - Color indices `1..3` map to `g_ppu_pal[pal_base * 4 + color_idx]`.
  - Color index `0` (transparent / background) maps to `g_ppu_pal[0]`.
  - Final ARGB pixels are retrieved via `g_nes_palette[nes_color & 0x3F]`.

---

## 6. Strategy Evaluation

- **Strategy 1 (Virtual Column Fetch from WRAM):**
  - **Status: 100% Viable.**
  - All room metatiles are fully resident in WRAM.
  - Constant-time random access for any world coordinate.
  - Read-only: zero game RAM mutations, 100% determinism preserved.
- **Strategy 2 (Ring Buffer Nametables):**
  - Unnecessary overhead and complexity given that WRAM already contains the ground truth data for the entire room.
- **Conclusion:** Strategy 1 is selected.
