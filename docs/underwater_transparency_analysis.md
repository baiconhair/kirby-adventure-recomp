# Technical Analysis: Submerged Sprite & Entity Underwater Transparency

## Executive Summary

This document details the reverse-engineering analysis and architectural plan for implementing **authentic underwater translucency** for Kirby, stage enemies (e.g., Blipper, Glunk), and submerged entities in *Kirby's Adventure (USA)* on the native PC/Android recompilation platform (`kirby_recomp`).

> [!NOTE]
> In accordance with project instructions, this document serves strictly as an analytical design and reference record. Underwater sprite translucency is **not** applied to the active runtime rendering pipeline at this time, preserving bit-exact NES baseline visuals.
>
> **Update (2026-12):** The planar **Water Reflections** subsystem (`kirby_reflections.c`) is now implemented and shares the exact water-detection, background-snapshot, and pre-IRQ `PPUMASK` infrastructure required for underwater translucency.

---

## 1. Engine & Simulation Mechanics for Water

### 1.1 Actor Physics & Water Detection RAM
*Kirby's Adventure* manages player and entity physics via zero-page and cartridge WRAM status structures indexed by actor slot $X \in [0..17]$:
- **Slot 0:** Kirby (player character).
- **Slots 1–17:** Stage enemies, interactive objects, and items.

Key status and environment markers in RAM:
- **`$603E + X` / `$6074 + X`:** Primary entity state and active flags.
- **`$60BC + X` (Submerged / Water State Flag):** Set to non-zero when actor $X$ has penetrated a water surface. For Kirby (slot 0), this flags the swimming physics state (flapping flippers, buoyancy, spitting water puffs instead of inhaling).
- **`$05DE` / `$05DF`:** Player movement mode (`$05DF == 0x04` corresponds to swimming state).
- **`$0200..$02FF` (Guest CPU OAM buffer):** Flushed to hardware PPU OAM (`g_ppu_oam`) on each NMI, with 16-bit widescreen X coordinates mirrored in `g_oam_x16[64]` when `g_ws_oam_sidecar` is active.

### 1.2 Authentic Water Tile Identification (`$83D3` in 8KB PRG Bank `0x12`)
Kirby constructs levels using 16×16 metatiles decompressed into Cartridge SRAM (`g_sram[$68C8..]`), indexed by a multi-row screen map (`g_sram[$67F6..]`, with `num_screens = g_sram[$67EE]` and `total_screens = g_sram[$67ED]`):
- **Collision Property Lookup (`func_EF90` / `func_F025`):**
  - The 6502 engine switches MMC3 R6 (`$8000-$9FFF`) to **8KB PRG Bank `0x12`** (18 decimal) and indexes the 128-byte collision table at `$83D3`.
  - Raw metatile property `prop = g_sram[0x7F00 - 0x6000 + meta_id]`.
  - If `prop >= 0x7F`, it decodes as index `0x00` (`0x20`, open air).
  - Otherwise, `col = s_kirby_terrain_table_b12[prop]`:
    - **Bit 7 (`col & 0x80`):** Submerged / water flag.
    - **Bits `0..4` (`col & 0x1F`):** Surface/solid type (`0x00` = open air / open water; `0x01` = thin one-way platform; `>= 0x02` = solid block, slope, or submerged terrain).
  - Therefore, **open water** is strictly `(col & 0x80) != 0 && (col & 0x1F) == 0`.
- **Multi-Row, `bg_mode`, and Bottom-Repeat Rules:**
  - Vertical rooms (`wy >= 192`) index `screen_row = wy / 192` via `screen_row * num_screens + screen_col`.
  - Rooms with `bg_mode >= 2` (`g_ram[0x051E]`) offset `map_index` by `+num_screens`.
  - Below the final screen row (`screen_row * num_screens >= total_screens`), the engine repeats the water flag of row 11 of the bottom screen (`$EFEC..$F021`).
- **Why palette-only detection is insufficient:**
  - *Kirby's Adventure* uses stage-dependent water palettes (blue in Vegetable Valley/Ice Cream Island, purple in Yogurt Yard, orange/amber in underwater caverns, etc.), while background waterfalls and skies often reuse water-like hues with `prop = 0xFF` (open air). Using the authentic `$83D3` collision table eliminates both missed palettes and false positives.

---

## 2. Rendering & Compositing Architecture

### 2.1 Candidate Approaches

#### Approach A: Background-Color-Sampled Water Mask (Legacy Heuristic)
Inspects `s_bg_color_snapshot` against a hardcoded list of NES water palette colors.
- **Limitations:** Breaks on stages with non-blue water (Yogurt Yard purple pool, orange/dark underwater stages) and produces false positives on blue skies or decorative waterfalls.

#### Approach B: Entity Physics State & Coordinate Gating (`$60BC + X`)
Samples Kirby's/actors' submerged RAM flags (`g_sram[0x60BC + X]`) and applies uniform actor-level alpha.
- **Limitations:** Does not handle partial submersion pixel-accurately at the waterline without also computing metatile surface bounds, and misses non-actor decorative sprites/particles.

#### Approach C (Recommended): Authentic `$83D3` Metatile Water Mask + Snapshot Compositing
Reuses the exact infrastructure built for `kirby_reflections.c`:
1. **Per-pixel water mask:** Classify visible metatiles using `s_kirby_terrain_table_b12` (`is_open_water_col`), refining the top wave crest by advancing through transparent BG pixels (`bg_opaque == 0`) at the surface metatile.
2. **Pure BG access across 4:3 and Widescreen:**
   - Native viewport: `ppu_renderer_get_bg_color_snapshot()` and `ppu_renderer_get_bg_opaque_snapshot()`.
   - Widescreen margins & `CleanScrolling` seam bands: `kirby_widescreen_get_bg_pixel()`.
3. **Pre-IRQ Sprite State:** Use `g_render_irq_ppumask_before` (because Kirby's MMC3 scanline IRQ disables bit `0x10` sprite rendering for the bottom HUD) and `ppu_renderer_get_pre_irq_chr()`, respecting OAM priority and `kirby_sprite_interpolator_get_alpha()` (`SmoothSprites`).
- **Advantages:**
  - Pixel-accurate waterline clipping: when Kirby is half-submerged, pixels above the surface stay 100% opaque while submerged pixels blend smoothly into the local water background.
  - Palette-agnostic (works identically in blue, purple, and orange water).
  - Compatible with 4:3, 16:9, 21:9, Fit, `CleanScrolling`, `WideActors`, and `SmoothSprites`.
  - Cleanly composes with `kirby_reflections`: water reflections render behind real sprites (`dst_spr_a == 0` / re-composited beneath `dst_spr_a`), and submerged translucency modulates the foreground sprite layer against the water/reflection composite.

---

## 3. Mathematical Blending Formulation

Submerged sprite translucency should utilize 32-bit linear alpha blending against the underlying water pixel $C_{\text{bg}}$:

$$C_{\text{out}} = \alpha \cdot C_{\text{sprite}} + (1 - \alpha) \cdot C_{\text{bg}}$$

Where:
- $\alpha \approx 0.75$ (75% sprite opacity, 25% water background blend).
- Color channels (Red, Green, Blue) are extracted, interpolated (integer fixed-point `>> 8`), and packed back into `0xFFRRGGBB`.
- Palette highlights (e.g., eye whites or specular gleams with NES color `$30`) can optionally retain higher opacity ($\alpha \approx 0.90$) to preserve character readability.

---

## 4. Integration Blueprint for Future Activation

When this enhancement is activated in the future, the integration points match the existing enhancement pattern:
1. **Config & CLI:**
   - Add `underwater_translucency` (default `0`, opt-in) to `NesConfig` in `nesrecomp/runner/include/config.h` and `config.c` (`[Enhancements] UnderwaterTranslucency`).
   - Parse in `extras.c` (`read_config_enhancements()`, `NESRECOMP_UNDERWATER_TRANSLUCENCY`, `--underwater-translucency [0|1]`).
2. **Shared Water Grid / Hook:**
   - Extract or share the `$83D3` Bank `0x12` open-water grid helper from `kirby_reflections.c` so both planar reflections and underwater translucency use one single source of truth with O(1) per-room caching.
3. **Compositor Ordering (`game_post_render()`):**
   - Run planar water reflections first (`kirby_reflections_render()`), then apply submerged sprite translucency (or combine both in a unified water pass) so real submerged sprites blend cleanly over both the water background and any surface reflections.
4. **Android UI:**
   - Expose `nativeSetUnderwaterTranslucency` / `nativeGetUnderwaterTranslucency` in `kirby_android_bridge.c` and `KirbyBridge.kt`, and surface it in `QuickMenuDialog.kt`.
