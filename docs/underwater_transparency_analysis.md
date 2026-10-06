# Technical Analysis: Submerged Sprite & Entity Underwater Transparency

## Executive Summary

This document details the reverse-engineering analysis and architectural plan for implementing **authentic underwater translucency** for Kirby, stage enemies (e.g., Blipper, Glunk), and submerged entities in *Kirby's Adventure (USA)* on the native PC recompilation platform (`kirby_recomp`).

> [!NOTE]
> In accordance with project instructions, this document serves strictly as an analytical design and reference record. Underwater transparency is **not** applied to the active runtime rendering pipeline at this time, preserving bit-exact NES baseline visuals.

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
- **`$0200..$02FF` (Guest CPU OAM buffer):** Flushed to hardware PPU OAM (`g_ppu_oam`) on each NMI. When Kirby swims, slot 0–3 sprites use water swimming animations and surface splash particles are dynamically spawned into slots 4–7.

### 1.2 Water Tile Identification in Background Metatiles
Kirby constructs levels using 16x16 metatiles decompressed into Cartridge SRAM (`g_sram[$68C8..]`).
- Water body metatiles possess distinct collision and visual attributes defined in the metatile collision table.
- In PPU palette space, water surfaces and deep water consistently utilize palette sub-indices featuring NES palette colors:
  - Deep Water Body: `$12` (Medium Blue), `$02` (Dark Blue), `$22` (Cerulean / Cyan).
  - Water Highlight / Froth: `$30` (White), `$31` / `$32` (Light Sky Blue).
- In `ppu_renderer.c`, the universal background snapshot buffer `s_bg_color_snapshot[off]` contains the true 32-bit ARGB background pixel color directly behind every sprite pixel. When an entity is submerged, `s_bg_color_snapshot[py * g_render_width + fb_x]` directly captures the water body background color.

---

## 2. Rendering & Compositing Architecture

### 2.1 The Two Candidate Approaches

#### Approach A: Background-Color-Sampled Water Mask (Pixel-Level Waterline)
Instead of relying on coarse entity bounding boxes, the compositor inspects the background pixel behind each sprite pixel:
```c
/* In ppu_renderer.c during sprite rasterization */
uint32_t bg_pixel = s_bg_color_snapshot[py * g_render_width + fb_x];
int is_submerged_pixel = is_water_color(bg_pixel);
```
- **Advantages:**
  - Automatically achieves a razor-sharp, pixel-accurate waterline: when Kirby is half-submerged on the water surface, the upper half above water remains 100% opaque, while the submerged lower half immediately becomes translucent.
  - No complex geometric clipping planes or RAM synchronization needed.
- **Considerations:**
  - Requires maintaining a small table of stage water palette colors.

#### Approach B: Entity Physics State & Coordinate Gating (Actor-Level Gating)
The compositor samples Kirby's physics flag (`g_sram[0x60BC]` or `$05DF == 0x04`) and actor slots:
- Kirby and enemies in water state receive a target opacity $\alpha_{\text{water}} \in [0.70, 0.80]$.
- A waterline vertical coordinate $Y_{\text{water}}$ is calculated from the tile collision boundary.
- **Advantages:**
  - Directly matches engine semantics.

---

## 3. Mathematical Blending Formulation

Submerged sprite translucency should utilize true 32-bit linear alpha blending against `s_bg_color_snapshot`:

$$C_{\text{out}} = \alpha \cdot C_{\text{sprite}} + (1 - \alpha) \cdot C_{\text{bg}}$$

Where:
- $\alpha \approx 0.75$ (75% sprite opacity, 25% water background blend).
- Color channels (Red, Green, Blue) are extracted, interpolated, and packed back into `0xFFRRGGBB`.
- Palette highlights (e.g. eye whites or specular gleams with NES color `$30`) can optionally retain higher opacity ($\alpha = 0.90$) to preserve character contrast.

---

## 4. Integration Blueprint for Future Activation

When this enhancement is activated in the future, the integration points are:
1. **Config Option:** Add `[Enhancements] UnderwaterTranslucency = 1` in `config.ini` and `--underwater-translucency` in `extras.c`.
2. **Hook Extension:** In `kirby_sprite_interpolator.c`, expose a query `kirby_sprite_get_submerged_alpha(oam_slot, px, py)`.
3. **PPU Renderer Integration:** In `nesrecomp/runner/src/ppu_renderer.c`, modulate `spr_alpha` with the submerged water factor when the feature is enabled.
