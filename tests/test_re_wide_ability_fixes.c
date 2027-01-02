#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "kirby_column_oracle.h"
#include "kirby_emissive_lights.h"
#include "kirby_reflections.h"
#include "kirby_sprite_interpolator.h"
#include "kirby_widescreen_renderer.h"
#include "nes_runtime.h"
#include "nes_video.h"

/* Minimal runtime & renderer stubs for standalone testing of
 * kirby_widescreen_renderer.c and kirby_column_oracle.c */
uint8_t g_ram[0x0800];
uint8_t g_sram[0x2000];
uint8_t g_chr_ram[0x2000];
uint8_t g_ppu_oam[0x100];
uint8_t g_ppu_pal[0x20];
uint8_t g_ppu_nt[0x1000];
uint8_t g_ppuctrl = 0x08;
uint8_t g_ppumask = 0x1E;
uint8_t g_ppuscroll_x = 0;
uint8_t g_ppuscroll_y = 0;
uint64_t g_frame_count = 1;
int g_ws_oam_sidecar = 0;
int16_t g_oam_x16[64];

int g_render_irq_scanline = 175;
int g_render_irq_fired = 0;
uint8_t g_render_irq_ppuctrl_before = 0x08;
uint8_t g_render_irq_ppumask_before = 0x1E;
uint8_t g_render_irq_scrolly_before = 0;

const uint32_t g_nes_palette[64] = {
    0xFF545454,0xFF001E74,0xFF081090,0xFF300088,0xFF440064,0xFF5C0030,0xFF540400,0xFF3C1800,
    0xFF202A00,0xFF083A00,0xFF004000,0xFF003C00,0xFF00323C,0xFF000000,0xFF000000,0xFF000000,
    0xFF989698,0xFF084CC4,0xFF3032EC,0xFF5C1EE4,0xFF8814B0,0xFFA01464,0xFF982220,0xFF783C00,
    0xFF545A00,0xFF287200,0xFF087C00,0xFF007628,0xFF006678,0xFF000000,0xFF000000,0xFF000000,
    0xFFECEEEC,0xFF4C9AEC,0xFF787CEC,0xFFB062EC,0xFFE454EC,0xFFEC58B4,0xFFEC6A64,0xFFD48820,
    0xFFA0AA00,0xFF74C400,0xFF4CD020,0xFF38CC6C,0xFF38B4CC,0xFF3C3C3C,0xFF000000,0xFF000000,
    0xFFECEEEC,0xFFA8CCEC,0xFFBCBCEC,0xFFD4B2EC,0xFFECAEEC,0xFFECAED4,0xFFECB4B0,0xFFE4C490,
    0xFFCCD278,0xFFB4DE78,0xFFA8E290,0xFF98E2B4,0xFFA0D6E4,0xFFA0A2A0,0xFF000000,0xFF000000,
};

int mapper_get_mirroring(void) { return 3; }
int mapper_get_type(void) { return 4; }
const uint8_t *mapper_get_fixed_bank(void) { return NULL; }
int ppu_renderer_set_custom_render(NesCustomRenderFn fn, void *user) { (void)fn; (void)user; return 1; }
const uint8_t *ppu_renderer_get_pre_irq_chr(void) { return g_chr_ram; }
int ppu_renderer_get_scanline_scroll(int sy, PpuScanlineScroll *out) { (void)sy; (void)out; return 0; }
int ppu_renderer_get_sprite_palette_override(int oam_slot, int spr_pal, uint32_t out_argb[3]) {
    (void)oam_slot; (void)spr_pal; (void)out_argb;
    return 0;
}
int kirby_reflections_is_enabled(void) { return 0; }
int kirby_underwater_translucency_is_enabled(void) { return 0; }
int kirby_emissive_lights_is_enabled(void) { return 0; }
int kirby_env_effects_is_enabled(void) { return 0; }
float kirby_sprite_interpolator_get_alpha(int oam_idx, int x, int y, void *user) {
    (void)oam_idx; (void)x; (void)y; (void)user;
    return 1.0f;
}
void kirby_sprite_interpolator_render_ghosts(uint32_t *out, int out_w, int out_h, int native_x0) {
    (void)out; (void)out_w; (void)out_h; (void)native_x0;
}

static void fill_chr_tile_solid(int chr_base, uint8_t tile_id, int color_idx) {
    uint8_t lo = (color_idx & 1) ? 0xFFu : 0x00u;
    uint8_t hi = (color_idx & 2) ? 0xFFu : 0x00u;
    int off = chr_base + (int)tile_id * 16;
    for (int r = 0; r < 8; r++) {
        g_chr_ram[off + r] = lo;
        g_chr_ram[off + 8 + r] = hi;
    }
}

static void setup_stage(uint8_t num_screens, uint8_t total_v_screens) {
    memset(g_ram, 0, sizeof(g_ram));
    memset(g_sram, 0, sizeof(g_sram));
    memset(g_chr_ram, 0, sizeof(g_chr_ram));
    memset(g_ppu_oam, 0xF8, sizeof(g_ppu_oam)); /* all sprites offscreen */
    memset(g_ppu_pal, 0x0F, sizeof(g_ppu_pal));
    memset(g_ppu_nt, 0, sizeof(g_ppu_nt));
    memset(g_oam_x16, 0, sizeof(g_oam_x16));

    g_ppuctrl = 0x08; /* BG at $0000, 8x8 sprites at $1000 */
    g_ppumask = 0x1E;
    g_render_irq_fired = 1;
    g_render_irq_scanline = 175;
    g_render_irq_ppuctrl_before = 0x08;
    g_render_irq_ppumask_before = 0x1E;
    g_frame_count++;

    g_ram[0x055E] = 0x00;
    g_ram[0x055F] = 0x00; /* World 1 hub */
    g_ram[0x051E] = 0x00;
    g_ram[0x0180] = 0x01;

    g_sram[0x67EE - 0x6000] = num_screens;
    g_sram[0x67EF - 0x6000] = total_v_screens;

    /* Distinct BG palette 0 colors: bg=0x0F (black), c1=0x21 (blue), c2=0x26 (red), c3=0x2A (green) */
    g_ppu_pal[0] = 0x0F;
    g_ppu_pal[1] = 0x21;
    g_ppu_pal[2] = 0x26;
    g_ppu_pal[3] = 0x2A;
    /* Distinct Sprite palette 0 (index 4): c1=0x38 (yellow) */
    g_ppu_pal[17] = 0x38;

    /* Tile 0x10 = color 1 (blue), 0xFA = color 2 (red), 0xFE = color 3 (green) */
    fill_chr_tile_solid(0x0000, 0x10, 1);
    fill_chr_tile_solid(0x0000, 0xFA, 2);
    fill_chr_tile_solid(0x0000, 0xFE, 3);
    /* Sprite tile 0x01 at $1000 = color 1 (yellow) */
    fill_chr_tile_solid(0x1000, 0x01, 1);

    /* Metatile 1 -> all 4 subtiles = 0x10 (blue), palette 0 */
    g_sram[0x7A00 - 0x6000 + 1] = 0x10;
    g_sram[0x7B00 - 0x6000 + 1] = 0x10;
    g_sram[0x7C00 - 0x6000 + 1] = 0x10;
    g_sram[0x7D00 - 0x6000 + 1] = 0x10;
    g_sram[0x7E00 - 0x6000 + 1] = 0x00;

    /* Screen 0 filled with metatile 1 */
    for (int i = 0; i < 192; i++) {
        g_sram[0x68C8 - 0x6000 + i] = 1;
    }
    for (int s = 0; s < num_screens; s++) {
        g_sram[0x67F6 - 0x6000 + s] = 0;
    }

    kirby_widescreen_set_oob_style(KIRBY_OOB_STYLE_OFF);
    kirby_widescreen_set_expand_hud(0);
}

/* Bug W1: Main stage loop must use pre-IRQ play_mask (g_render_irq_ppumask_before),
 * not post-IRQ g_ppumask, for left-8px BG and sprite unclip. */
static void test_play_mask_vs_post_irq_ppumask(void) {
    static uint32_t fb[426 * 240];
    const int out_w = 426;
    const int out_h = 240;
    const int native_x0 = 85;
    const uint32_t sentinel = 0xFF123456u;
    const uint32_t blue = g_nes_palette[0x21];
    const uint32_t yellow = g_nes_palette[0x38];

    /* Case A: Pre-IRQ playfield clips left 8px BG & sprites (play_mask=0x18),
     * while post-IRQ HUD enables them (g_ppumask=0x1E). With CleanScrolling=0,
     * left 8px MUST still be unclipped (BG blue at y=0, sprite yellow at y=16). */
    setup_stage(4, 1);
    kirby_clean_scrolling_set_enabled(0);
    g_ram[0xDD] = 32; /* cam_x = 32 */
    g_render_irq_fired = 1;
    g_render_irq_ppumask_before = 0x18; /* playfield clips left 8px BG & sprites */
    g_ppumask = 0x1E;                   /* post-IRQ HUD unclipped */

    /* Place sprite 0 at screen_x=2, y=15 (renders at py=16..23) */
    g_ppu_oam[0] = 15;
    g_ppu_oam[1] = 0x01;
    g_ppu_oam[2] = 0x00;
    g_ppu_oam[3] = 2;

    for (int i = 0; i < out_w * out_h; i++) fb[i] = sentinel;
    assert(kirby_widescreen_render(fb, out_w, out_h, native_x0, NULL, NULL) == 1);
    assert(fb[0 * out_w + native_x0 + 2] == blue);
    assert(fb[16 * out_w + native_x0 + 2] == yellow);

    /* Case B (inverse): Pre-IRQ playfield does NOT clip left 8px (play_mask=0x1E),
     * while post-IRQ g_ppumask has clip bits clear (0x18). With CleanScrolling=0,
     * native interior pixels [native_x0..native_x0+7] MUST NOT be overwritten. */
    setup_stage(4, 1);
    kirby_clean_scrolling_set_enabled(0);
    g_ram[0xDD] = 32;
    g_render_irq_fired = 1;
    g_render_irq_ppumask_before = 0x1E; /* playfield unclipped */
    g_ppumask = 0x18;                   /* post-IRQ clips left 8px */

    g_ppu_oam[0] = 15;
    g_ppu_oam[1] = 0x01;
    g_ppu_oam[2] = 0x00;
    g_ppu_oam[3] = 2;

    for (int i = 0; i < out_w * out_h; i++) fb[i] = sentinel;
    assert(kirby_widescreen_render(fb, out_w, out_h, native_x0, NULL, NULL) == 1);
    assert(fb[0 * out_w + native_x0 + 2] == sentinel);
    assert(fb[16 * out_w + native_x0 + 2] == sentinel);

    printf("PASS: test_play_mask_vs_post_irq_ppumask\n");
}

/* Bug W2: CleanScrolling seam preservation and Column Oracle must accept both
 * hub door tiles 0xFA and 0xFE written directly to PPU nametable. */
static void test_hub_door_0xfa_and_0xfe_preservation(void) {
    static uint32_t fb[426 * 240];
    const int out_w = 426;
    const int out_h = 240;
    const int native_x0 = 85;
    const uint32_t blue  = g_nes_palette[0x21]; /* SRAM tile 0x10 */
    const uint32_t red   = g_nes_palette[0x26]; /* NT tile 0xFA */
    const uint32_t green = g_nes_palette[0x2A]; /* NT tile 0xFE */

    setup_stage(4, 1);
    kirby_clean_scrolling_set_enabled(1);
    /* cam_x = 0 -> base_wt_col = 0; clean_scroll right band covers sx 240..255 (tile_x 30..31),
     * and left band covers sx 0..15 (tile_x 0..1; check_fa requires tile_x > base_wt_col && < base_wt_col + 32,
     * so tile_x = 1 in left band and tile_x = 30, 31 in right band are checked). */
    g_ram[0xDD] = 0;
    g_ram[0xDE] = 0;

    /* Fill nametable 0 row 0 with 0x10 except nt_col=1 (0xFA) and nt_col=30 (0xFE) */
    memset(g_ppu_nt, 0x10, 0x3C0);
    g_ppu_nt[0 * 32 + 1]  = 0xFA;
    g_ppu_nt[0 * 32 + 30] = 0xFE;

    memset(fb, 0, sizeof(fb));
    assert(kirby_widescreen_render(fb, out_w, out_h, native_x0, NULL, NULL) == 1);

    /* Left seam tile_x=1 (sx=8..15) preserves 0xFA (red) */
    assert(fb[2 * out_w + native_x0 + 10] == red);
    /* Right seam tile_x=30 (sx=240..247) preserves 0xFE (green) */
    assert(fb[2 * out_w + native_x0 + 242] == green);
    /* Right seam tile_x=31 (sx=248..255) renders SRAM tile 0x10 (blue) */
    assert(fb[2 * out_w + native_x0 + 250] == blue);

    /* Column oracle must also match 0xFA and 0xFE without errors */
    kirby_column_oracle_check_frame(1);

    printf("PASS: test_hub_door_0xfa_and_0xfe_preservation\n");
}

/* Bug W3: Rotating tower rooms (bg_mode 2..6) decrement $67EF (total_v_screens)
 * so row 1 holds the collision map. kirby_decode_world_column_row() and
 * kirby_widescreen_render() must never read past total_v_screens. */
static void test_rotating_tower_total_v_screens_guard(void) {
    static uint32_t fb[426 * 240];
    const int out_w = 426;
    const int out_h = 240;
    const int native_x0 = 85;
    const uint32_t black = g_nes_palette[0x0F]; /* universal backdrop */
    const uint32_t blue  = g_nes_palette[0x21]; /* row 0 visual tile */

    /* 2 horizontal screens, 1 visual vertical row ($67EF = 1 after func_A38C_b9 DEC $67EF) */
    setup_stage(2, 1);
    g_ram[0x051E] = 0x02; /* Rotating tower bg_mode */
    kirby_clean_scrolling_set_enabled(1);

    /* Put distinct collision screen (screen_id = 1, metatile 2 -> tile 0xFA red) in row 1 of $67F6 */
    g_sram[0x7A00 - 0x6000 + 2] = 0xFA;
    g_sram[0x7B00 - 0x6000 + 2] = 0xFA;
    g_sram[0x7C00 - 0x6000 + 2] = 0xFA;
    g_sram[0x7D00 - 0x6000 + 2] = 0xFA;
    for (int i = 0; i < 192; i++) {
        g_sram[0x68C8 - 0x6000 + 192 + i] = 2;
    }
    g_sram[0x67F6 - 0x6000 + 2] = 1; /* row 1, col 0 -> collision screen 1 */
    g_sram[0x67F6 - 0x6000 + 3] = 1; /* row 1, col 1 -> collision screen 1 */

    uint8_t tiles[24], pals[24];
    assert(kirby_decode_world_column_row(0, 0, tiles, pals) == 1);
    assert(tiles[0] == 0x10);
    /* Row 1 >= total_v_screens (1) MUST be rejected */
    assert(kirby_decode_world_column_row(0, 1, tiles, pals) == 0);

    /* Render with world_y = 24 (e.g. $E0=16, positive shake $01A4=+8):
     * sy = 0..167 maps to wy = 24..191 (row 0 -> blue),
     * sy = 168..175 maps to wy = 192..199 (row 1 -> MUST be backdrop black, NOT red collision!). */
    g_ram[0xEB] = 32;
    g_ram[0xE0] = 16;
    g_ram[0x01A4] = 8;

    memset(fb, 0xFF, sizeof(fb));
    assert(kirby_widescreen_render(fb, out_w, out_h, native_x0, NULL, NULL) == 1);
    assert(fb[10 * out_w + native_x0 + 4] == blue);
    assert(fb[170 * out_w + native_x0 + 4] == black);

    printf("PASS: test_rotating_tower_total_v_screens_guard\n");
}

/* Bug W4: In bg_mode 1..6 vertical rooms (e.g. world_y=392, $EA=8), CleanScrolling
 * check_fa must index nametable rows from $EA with base NT 0 ($C3F1), not tr % 30. */
static void test_vertical_room_check_fa_uses_ea(void) {
    static uint32_t fb[426 * 240];
    const int out_w = 426;
    const int out_h = 240;
    const int native_x0 = 85;
    const uint32_t blue  = g_nes_palette[0x21]; /* SRAM tile 0x10 */
    const uint32_t red   = g_nes_palette[0x26]; /* NT tile 0xFA */
    const uint32_t green = g_nes_palette[0x2A]; /* NT tile 0xFE */

    setup_stage(1, 3);
    kirby_clean_scrolling_set_enabled(1);
    g_ram[0x051E] = 0x01; /* bg_mode = 1 -> $C3F1 uses $EA and base NT 0 */
    g_ram[0xEB]   = 0;
    g_ram[0xEC]   = 0;
    g_ram[0xE0]   = (uint8_t)(392 & 0xFF); /* sr=2, ltr=1..22; raw_base_tr=49 */
    g_ram[0xE1]   = (uint8_t)(392 >> 8);
    g_ram[0xEA]   = 8; /* hardware NT row 1 for sy=0..7 */
    g_ram[0x35]   = 0xAA; /* stale bit 1 must be ignored */

    /* Fill both NTs with 0x10, put real door tile 0xFA at NT0 row=1 col=1,
     * and put decoy 0xFE at old buggy location NT1 row=(49%30=19) col=1. */
    memset(g_ppu_nt, 0x10, sizeof(g_ppu_nt));
    g_ppu_nt[0 * 0x400 + 1 * 32 + 1]  = 0xFA;
    g_ppu_nt[1 * 0x400 + 19 * 32 + 1] = 0xFE;

    memset(fb, 0, sizeof(fb));
    assert(kirby_widescreen_render(fb, out_w, out_h, native_x0, NULL, NULL) == 1);
    /* Left seam tile_x=1 (sx=8..15), sy=2 -> MUST show red 0xFA from NT0 row 1,
     * not green 0xFE from NT1 row 19 and not blue 0x10. */
    assert(fb[2 * out_w + native_x0 + 10] == red);
    assert(fb[2 * out_w + native_x0 + 10] != green);
    assert(fb[2 * out_w + native_x0 + 10] != blue);

    printf("PASS: test_vertical_room_check_fa_uses_ea\n");
}

int main(void) {
    test_play_mask_vs_post_irq_ppumask();
    test_hub_door_0xfa_and_0xfe_preservation();
    test_rotating_tower_total_v_screens_guard();
    test_vertical_room_check_fa_uses_ea();
    printf("All RE Widescreen & Column Oracle tests PASSED.\n");
    return 0;
}
