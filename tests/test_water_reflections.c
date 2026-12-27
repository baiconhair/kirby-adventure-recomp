#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "kirby_reflections.h"

/* Minimal runtime stubs for standalone unit testing of kirby_reflections.c */
uint8_t g_ram[0x0800];
uint8_t g_sram[0x2000];
uint8_t g_chr_ram[0x2000];
uint8_t g_ppu_oam[0x100];
uint8_t g_ppu_pal[0x20];
uint8_t g_ppu_nt[0x1000];
uint8_t g_ppuctrl = 0;
uint8_t g_ppumask = 0x1E;
uint64_t g_frame_count = 0;
int g_render_irq_scanline = 183;
int g_render_irq_fired = 1;
uint8_t g_render_irq_ppuctrl_before = 0;
uint8_t g_render_irq_ppumask_before = 0x1E;
int g_ws_oam_sidecar = 0;
int16_t g_oam_x16[64];

const uint32_t g_nes_palette[64] = {
    0xFF545454, 0xFF001E74, 0xFF081090, 0xFF300088,
    0xFF440064, 0xFF5C0030, 0xFF540400, 0xFF3C1800,
    0xFF202A00, 0xFF083A00, 0xFF004000, 0xFF003C00,
    0xFF00323C, 0xFF000000, 0xFF000000, 0xFF000000,
    0xFF989698, 0xFF084CC4, 0xFF3032EC, 0xFF5C1EE4,
    0xFF8814B0, 0xFFA01464, 0xFF982220, 0xFF783C00,
    0xFF545A00, 0xFF287200, 0xFF087C00, 0xFF007628,
    0xFF006678, 0xFF000000, 0xFF000000, 0xFF000000,
    0xFFECEEEC, 0xFF4C9AEC, 0xFF787CEC, 0xFFB062EC,
    0xFFE454EC, 0xFFEC58B4, 0xFFEC6A64, 0xFFD48820,
    0xFFA0AA00, 0xFF74C400, 0xFF4CD020, 0xFF38CC6C,
    0xFF38B4CC, 0xFF3C3C3C, 0xFF000000, 0xFF000000,
    0xFFECEEEC, 0xFFA8CCEC, 0xFFBCBCEc, 0xFFD4B2EC,
    0xFFECAEEC, 0xFFECAED4, 0xFFECB4B0, 0xFFE4C490,
    0xFFCCD278, 0xFFB4DE78, 0xFFA8E290, 0xFF98E2B4,
    0xFFA0D6E4, 0xFFA0A2A0, 0xFF000000, 0xFF000000,
};

static uint32_t s_bg_col[240 * 256];
static uint8_t  s_bg_opq[240 * 256];
static uint32_t s_fb[240 * 256];

int mapper_get_mirroring(void) { return 3; }

int kirby_widescreen_get_bg_pixel(int fb_x, int y, uint32_t *out_color, int *out_opaque) {
    (void)fb_x; (void)y; (void)out_color; (void)out_opaque;
    return 0;
}

float kirby_sprite_interpolator_get_alpha(int oam_idx, int sx, int sy, int *out_ghost) {
    (void)oam_idx; (void)sx; (void)sy; (void)out_ghost;
    return -1.0f;
}

const uint32_t *ppu_renderer_get_bg_color_snapshot(int *out_w) {
    if (out_w) *out_w = 256;
    return s_bg_col;
}

const uint8_t *ppu_renderer_get_bg_opaque_snapshot(int *out_w) {
    if (out_w) *out_w = 256;
    return s_bg_opq;
}

const uint8_t *ppu_renderer_get_pre_irq_chr(void) {
    return g_chr_ram;
}

int ppu_renderer_get_sprite_palette_override(int oam_idx, int spr_pal, uint32_t out_argb[3]) {
    (void)oam_idx; (void)spr_pal; (void)out_argb;
    return 0;
}

#define COLOR_SKY   0xFF000000u
#define COLOR_ABOVE 0xFFE0B040u
#define COLOR_WATER 0xFF1060B0u

/* Builds a 1-screen room (16x12 metatiles) where:
 * - rows 0..5 are dry air (prop 0xFF),
 * - row 6 has `above_prop` at column `test_col` (and 0x0D solid elsewhere),
 * - rows 7..11 have open water (prop 0x30) at column `test_col` (and 0x0D solid elsewhere).
 * Opaque BG pixels exist above row 7 (y < 112) and inside water (y >= 112). */
static int run_single_column_case_ex(uint8_t above_prop, uint8_t water_prop, int *out_changed_in_col) {
    memset(g_ram, 0, sizeof(g_ram));
    memset(g_sram, 0, sizeof(g_sram));
    memset(g_ppu_oam, 0xFF, sizeof(g_ppu_oam));
    memset(g_ppu_pal, 0x0F, sizeof(g_ppu_pal));

    /* Active stage room (not paused, not title/menu) */
    g_ram[0x055E] = 0x05;
    g_ram[0x055F] = 0x00;
    g_ram[0x051E] = 0x01; /* bg_mode = 1 */
    g_ram[0x0180] = 0x01; /* stage IRQ active */
    g_ppumask = 0x1E;
    g_render_irq_fired = 1;
    g_render_irq_scanline = 183;
    g_render_irq_ppumask_before = 0x1E;
    g_frame_count = 10;

    /* 1-screen room: num_screens=1, total_screens=1, screen 0 uses sid=0 */
    g_sram[0x67EE - 0x6000] = 1;
    g_sram[0x67ED - 0x6000] = 1;
    g_sram[0x67EF - 0x6000] = 0;
    g_sram[0x67F6 - 0x6000] = 0;

    /* Map metatile IDs 0..3 -> air, solid, water_prop, above_prop */
    g_sram[0x7F00 - 0x6000 + 0] = 0xFF;
    g_sram[0x7F00 - 0x6000 + 1] = 0x0D;
    g_sram[0x7F00 - 0x6000 + 2] = water_prop;
    g_sram[0x7F00 - 0x6000 + 3] = above_prop;

    const int test_col = 8;
    for (int mr = 0; mr < 12; mr++) {
        for (int mc = 0; mc < 16; mc++) {
            uint8_t meta = 1; /* solid elsewhere */
            if (mc == test_col) {
                if (mr < 6) meta = 0;
                else if (mr == 6) meta = 3;
                else meta = 2;
            }
            g_sram[(0x68C8 - 0x6000) + mr * 16 + mc] = meta;
        }
    }

    for (int y = 0; y < 240; y++) {
        for (int x = 0; x < 256; x++) {
            uint32_t c = (y < 112) ? COLOR_ABOVE : COLOR_WATER;
            s_bg_col[y * 256 + x] = c;
            s_bg_opq[y * 256 + x] = 1;
            s_fb[y * 256 + x] = c;
        }
    }

    kirby_reflections_init();
    kirby_reflections_set_enabled(1);
    kirby_underwater_translucency_set_enabled(0);
    kirby_reflections_render(s_fb, 256, 240, 0);

    int changed = 0;
    for (int y = 112; y < 184; y++) {
        for (int x = test_col * 16; x < (test_col + 1) * 16; x++) {
            if (s_fb[y * 256 + x] != COLOR_WATER) changed++;
        }
    }
    if (out_changed_in_col) *out_changed_in_col = changed;
    return kirby_reflections_rendered_pixels();
}

static int g_failures = 0;

static void expect_reflected_ex(const char *label, uint8_t above_prop, uint8_t water_prop, int should_reflect) {
    int changed = 0;
    int px = run_single_column_case_ex(above_prop, water_prop, &changed);
    int ok = should_reflect ? (px > 0 && changed > 0) : (px == 0 && changed == 0);
    if (!ok) {
        fprintf(stderr, "FAIL [%s] above=0x%02X water=0x%02X: expected reflect=%d, got refl_px=%d changed=%d\n",
                label, above_prop, water_prop, should_reflect, px, changed);
        g_failures++;
    } else {
        printf("PASS [%s] above=0x%02X water=0x%02X -> refl_px=%d\n", label, above_prop, water_prop, px);
    }
}

static void expect_reflected(const char *label, uint8_t prop, int should_reflect) {
    expect_reflected_ex(label, prop, 0x30, should_reflect);
}

int main(void) {
    /* Valid water surfaces */
    expect_reflected("dry open air",               0xFF, 1);
    expect_reflected("dry open air (0x00)",        0x00, 1);
    expect_reflected("dry one-way platform",       0x0F, 1);
    expect_reflected("dry semisoft platform",      0x0E, 1);
    expect_reflected("ice one-way platform",       0x62, 1);
    expect_reflected("ice semisoft platform",      0x61, 1);
    expect_reflected("passable special (col 0x30)",0x77, 1);
    expect_reflected("ladder top (col 0x01)",      0x22, 1);
    expect_reflected("ladder body (col 0x21)",     0x23, 1);
    expect_reflected("ice ladder (col 0x41)",      0x75, 1);

    /* Invalid water surfaces (must NOT produce ceiling reflections) */
    expect_reflected("solid rock ceiling",         0x0D, 0);
    expect_reflected("solid ice ceiling",          0x60, 0);
    expect_reflected("solid breakable block",      0x2A, 0);
    expect_reflected("submerged solid ceiling",    0x3D, 0);
    expect_reflected("submerged one-way platform", 0x3F, 0);
    expect_reflected("submerged spikes ceiling",   0x54, 0);
    expect_reflected("dry spikes",                 0x24, 0);
    expect_reflected("dry slope",                  0x10, 0);

    /* Submerged doors must NOT receive reflections over their door art */
    expect_reflected_ex("submerged door (0x58)",   0xFF, 0x58, 0);
    expect_reflected_ex("submerged door (0x59)",   0xFF, 0x59, 0);

    if (g_failures > 0) {
        fprintf(stderr, "%d test(s) failed\n", g_failures);
        return 1;
    }
    printf("All water reflection surface tests passed!\n");
    return 0;
}
