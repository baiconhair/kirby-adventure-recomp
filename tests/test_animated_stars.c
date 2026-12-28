#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "kirby_animated_stars.h"

/* Minimal runtime stubs for standalone unit testing of kirby_animated_stars.c */
uint8_t  g_ram[0x0800];
uint8_t  g_sram[0x2000];
uint8_t  g_chr_ram[0x2000];
uint8_t  g_ppu_oam[0x100];
uint8_t  g_ppu_pal[0x20];
uint8_t  g_ppu_nt[0x1000];
uint8_t  g_ppuctrl = 0;
uint8_t  g_ppumask = 0x1E;
uint64_t g_frame_count = 0;
int      g_render_irq_scanline = 175;
int      g_render_irq_fired = 1;
uint8_t  g_render_irq_ppuctrl_before = 0;
uint8_t  g_render_irq_ppumask_before = 0x1E;
int      g_ws_oam_sidecar = 0;
int16_t  g_oam_x16[64];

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

static float s_stub_alpha = -1.0f;
static uint32_t s_snap_color[240][256];
static uint8_t  s_snap_opaque[240][256];
static int      s_ws_snap_updates = 0;

int mapper_get_mirroring(void) { return 3; }

float kirby_sprite_interpolator_get_alpha(int oam_idx, int sx, int sy, int *out_ghost) {
    (void)oam_idx; (void)sx; (void)sy; (void)out_ghost;
    return s_stub_alpha;
}

int ppu_renderer_get_sprite_palette_override(int oam_idx, int spr_pal, uint32_t out_argb[3]) {
    (void)oam_idx; (void)spr_pal; (void)out_argb;
    return 0;
}

const uint8_t *ppu_renderer_get_pre_irq_chr(void) {
    return g_chr_ram;
}

const uint8_t *ppu_renderer_get_bg_opaque_snapshot(int *out_width) {
    if (out_width) *out_width = 256;
    return &s_snap_opaque[0][0];
}

void ppu_renderer_set_bg_pixel_snapshot(int framebuffer_x, int y, uint32_t color, int opaque) {
    if (y >= 0 && y < 240 && framebuffer_x >= 0 && framebuffer_x < 256) {
        s_snap_color[y][framebuffer_x] = color;
        s_snap_opaque[y][framebuffer_x] = opaque ? 1 : 0;
    }
}

void kirby_widescreen_set_bg_pixel(int fb_x, int sy, uint32_t color, int opaque) {
    (void)fb_x; (void)sy; (void)color; (void)opaque;
    s_ws_snap_updates++;
}

#define COLOR_SKY      0xFF000000u
#define COLOR_STAR     0xFFE4C490u  /* pal[13] = 0x37 */
#define COLOR_SENTINEL 0xFF123456u
#define COLOR_SPR_BLK  0xFF000000u  /* black sprite outline */
#define COLOR_SPR_BG   0xFFFF00FFu  /* behind-BG sprite sentinel */

static void setup_room_7_5(void) {
    memset(g_ram, 0, sizeof(g_ram));
    memset(g_sram, 0, sizeof(g_sram));
    memset(g_chr_ram, 0, sizeof(g_chr_ram));
    memset(g_ppu_oam, 0xFF, sizeof(g_ppu_oam));
    memset(g_ppu_pal, 0x0F, sizeof(g_ppu_pal));
    memset(s_snap_color, 0, sizeof(s_snap_color));
    memset(s_snap_opaque, 0, sizeof(s_snap_opaque));
    s_ws_snap_updates = 0;
    s_stub_alpha = -1.0f;

    g_ram[0x055E] = 0xA5;
    g_ram[0x055F] = 0x00;
    g_ram[0x051E] = 0x01; /* bg_mode = 1 */
    g_ram[0x0180] = 0x01; /* stage IRQ active */
    g_ram[0x44] = 0x00;
    g_ram[0x45] = 0x35;
    g_ram[0x46] = 0x36;
    g_ram[0x47] = 0x1C;
    g_ram[0xEA] = 0;      /* world_y = 0 for clean arithmetic */
    g_ram[0xEB] = 0;      /* world_x = 0 */
    g_ram[0xEC] = 0;

    g_ppuctrl = 0x00;     /* BG at $0000, SPR at $0000, 8x8 */
    g_ppumask = 0x1E;
    g_render_irq_fired = 1;
    g_render_irq_scanline = 175;
    g_render_irq_ppuctrl_before = 0x00;
    g_render_irq_ppumask_before = 0x1E;
    g_ws_oam_sidecar = 0;
    g_frame_count = 1;

    /* BG palette 3 (stars) and SPR palette 0 (Kirby bright row 3) */
    g_ppu_pal[0]  = 0x0F;
    g_ppu_pal[12] = 0x0F;
    g_ppu_pal[13] = 0x37;
    g_ppu_pal[14] = 0x27;
    g_ppu_pal[15] = 0x07;
    g_ppu_pal[17] = 0x36;
    g_ppu_pal[18] = 0x26;
    g_ppu_pal[19] = 0x0F;

    /* 1-screen room (256x192):
     *   mc=2 -> DOWN current (prop 0x09)
     *   mc=4 -> UP current   (prop 0x03)
     *   all others -> air    (prop 0xFF) */
    g_sram[0x67EE - 0x6000] = 1; /* num_screens = 1 */
    g_sram[0x67ED - 0x6000] = 1;
    g_sram[0x67F6 - 0x6000] = 0;

    /* Metatile IDs:
     *   0 = empty air (prop 0xFF, tile 0)
     *   1 = DOWN empty (prop 0x09, tile 0)
     *   2 = DOWN star  (prop 0x09, tile 1 in TL)
     *   3 = UP empty   (prop 0x03, tile 0)
     *   4 = UP star    (prop 0x03, tile 1 in TL) */
    g_sram[0x7F00 - 0x6000 + 0] = 0xFF;
    g_sram[0x7F00 - 0x6000 + 1] = 0x09;
    g_sram[0x7F00 - 0x6000 + 2] = 0x09;
    g_sram[0x7F00 - 0x6000 + 3] = 0x03;
    g_sram[0x7F00 - 0x6000 + 4] = 0x03;

    g_sram[0x7A00 - 0x6000 + 2] = 1; /* TL tile 1 */
    g_sram[0x7A00 - 0x6000 + 4] = 1; /* TL tile 1 */
    for (int m = 1; m <= 4; m++) g_sram[0x7E00 - 0x6000 + m] = 3;

    /* CHR tile 1: single pixel at (x=0, y=0) with color index 1 (0x37). */
    g_chr_ram[1 * 16 + 0] = 0x80;
    /* CHR tile 2: full 8x8 solid block (color index 1) for sprite tests. */
    for (int r = 0; r < 8; r++) g_chr_ram[2 * 16 + r] = 0xFF;
    /* CHR tile 3: 8x16 bottom tile pixel at (x=7, y=7) for flip_h/flip_v test. */
    g_chr_ram[3 * 16 + 7] = 0x01;

    for (int mr = 0; mr < 12; mr++) {
        for (int mc = 0; mc < 16; mc++) {
            uint8_t mid = 0;
            if (mc == 2) mid = (mr == 0 || mr == 2) ? 2 : 1; /* stars at wy=0, wy=32 */
            if (mc == 4) mid = (mr == 0 || mr == 2) ? 4 : 3; /* stars at wy=0, wy=32 */
            g_sram[0x68C8 - 0x6000 + mr * 16 + mc] = mid;
        }
    }

    kirby_animated_stars_init();
    kirby_animated_stars_set_enabled(1);
}

static void fill_fb(uint32_t *fb, int w, int h, uint32_t c) {
    for (int i = 0; i < w * h; i++) fb[i] = c;
}

static int assert_true(int cond, const char *msg) {
    if (!cond) {
        fprintf(stderr, "FAIL: %s\n", msg);
        return 0;
    }
    return 1;
}

int main(void) {
    static uint32_t fb[240 * 426];
    int ok = 1;

    /* 1. Disabled by default draws nothing */
    setup_room_7_5();
    kirby_animated_stars_set_enabled(0);
    fill_fb(fb, 256, 240, COLOR_SENTINEL);
    kirby_animated_stars_render(fb, 256, 240, 0);
    ok &= assert_true(kirby_animated_stars_rendered_pixels() == 0, "disabled draws 0 pixels");
    ok &= assert_true(fb[0] == COLOR_SENTINEL, "disabled preserves framebuffer");

    /* 2. Suppressed outside room 0x00A5 */
    setup_room_7_5();
    g_ram[0x055E] = 0x00;
    fill_fb(fb, 256, 240, COLOR_SENTINEL);
    kirby_animated_stars_render(fb, 256, 240, 0);
    ok &= assert_true(kirby_animated_stars_rendered_pixels() == 0, "other room draws 0 pixels");

    /* 3. Suppressed when paused */
    setup_room_7_5();
    g_ram[0x051E] = 0x07;
    fill_fb(fb, 256, 240, COLOR_SENTINEL);
    kirby_animated_stars_render(fb, 256, 240, 0);
    ok &= assert_true(kirby_animated_stars_rendered_pixels() == 0, "paused draws 0 pixels");

    /* 4. Suppressed on mismatched BG CHR banks */
    setup_room_7_5();
    g_ram[0x46] = 0x37;
    fill_fb(fb, 256, 240, COLOR_SENTINEL);
    kirby_animated_stars_render(fb, 256, 240, 0);
    ok &= assert_true(kirby_animated_stars_rendered_pixels() == 0, "mismatched CHR draws 0 pixels");

    /* 5. Suppressed during fade-out (both HUD and sprite below row 3) */
    setup_room_7_5();
    g_ppu_pal[13] = 0x17;
    g_ppu_pal[14] = 0x07;
    g_ppu_pal[17] = 0x16;
    g_ppu_pal[18] = 0x06;
    fill_fb(fb, 256, 240, COLOR_SENTINEL);
    kirby_animated_stars_render(fb, 256, 240, 0);
    ok &= assert_true(kirby_animated_stars_rendered_pixels() == 0, "fade-out draws 0 pixels");

    /* 5b. Gray $3D (row 3) must NOT be misclassified as black fade-out */
    setup_room_7_5();
    g_ppu_pal[13] = 0x3D;
    g_ppu_pal[14] = 0x0F;
    g_ppu_pal[15] = 0x0F;
    g_ppu_pal[17] = 0x0F;
    g_ppu_pal[18] = 0x0F;
    fill_fb(fb, 256, 240, COLOR_SENTINEL);
    kirby_animated_stars_render(fb, 256, 240, 0);
    ok &= assert_true(kirby_animated_stars_rendered_pixels() > 0, "gray $3D counts as row 3");

    /* 6 & 7. Scroll direction + wrap + same-frame idempotence + BG snapshot sync */
    setup_room_7_5();
    const int x_down = 2 * 16; /* 32 */
    const int x_up   = 4 * 16; /* 64 */

    fill_fb(fb, 256, 240, COLOR_SENTINEL);
    kirby_animated_stars_render(fb, 256, 240, 0);
    ok &= assert_true(fb[32 * 256 + x_down] == COLOR_STAR, "frame1 down star at y=32");
    ok &= assert_true(fb[32 * 256 + x_up]   == COLOR_STAR, "frame1 up star at y=32");
    ok &= assert_true(fb[176 * 256 + x_down] == COLOR_SENTINEL, "HUD untouched");
    ok &= assert_true(fb[32 * 256 + 0] == COLOR_SENTINEL, "non-current col untouched");
    ok &= assert_true(s_snap_opaque[32][x_down] == 1 && s_snap_color[32][x_down] == COLOR_STAR,
                      "BG snapshot updated for moved star");
    ok &= assert_true(s_ws_snap_updates > 0, "WS BG snapshot updated");

    /* Same frame call must not advance phase */
    fill_fb(fb, 256, 240, COLOR_SENTINEL);
    kirby_animated_stars_render(fb, 256, 240, 0);
    ok &= assert_true(fb[32 * 256 + x_down] == COLOR_STAR, "same-frame call keeps down star at y=32");
    ok &= assert_true(fb[32 * 256 + x_up]   == COLOR_STAR, "same-frame call keeps up star at y=32");

    /* Frame 2: scroll_px = 1 -> DOWN star moves 32->33, UP star moves 32->31 */
    g_frame_count = 2;
    fill_fb(fb, 256, 240, COLOR_SENTINEL);
    kirby_animated_stars_render(fb, 256, 240, 0);
    ok &= assert_true(fb[33 * 256 + x_down] == COLOR_STAR, "frame2 down star moved 32->33");
    ok &= assert_true(fb[32 * 256 + x_down] == COLOR_SKY,  "frame2 down old y=32 cleared to sky");
    ok &= assert_true(s_snap_opaque[32][x_down] == 0 && s_snap_color[32][x_down] == COLOR_SKY,
                      "BG snapshot cleared for sky pixel");
    ok &= assert_true(fb[31 * 256 + x_up]   == COLOR_STAR, "frame2 up star moved 32->31");
    ok &= assert_true(fb[32 * 256 + x_up]   == COLOR_SKY,  "frame2 up old y=32 cleared to sky");
    ok &= assert_true(fb[1 * 256 + x_down]  == COLOR_STAR, "frame2 down star wrapped 0->1");

    /* Pause / unpause must preserve s_scroll_px (must NOT reset to 0) */
    g_ram[0x051E] = 0x07;
    g_frame_count = 3;
    fill_fb(fb, 256, 240, COLOR_SENTINEL);
    kirby_animated_stars_render(fb, 256, 240, 0);
    ok &= assert_true(kirby_animated_stars_rendered_pixels() == 0, "pause draws 0");
    g_ram[0x051E] = 0x01;
    g_frame_count = 4;
    fill_fb(fb, 256, 240, COLOR_SENTINEL);
    kirby_animated_stars_render(fb, 256, 240, 0);
    ok &= assert_true(fb[34 * 256 + x_down] == COLOR_STAR, "unpause preserves phase and advances 33->34");

    /* $05FB & 0x80 freezes phase without resetting */
    g_ram[0x05FB] = 0x80;
    g_frame_count = 5;
    fill_fb(fb, 256, 240, COLOR_SENTINEL);
    kirby_animated_stars_render(fb, 256, 240, 0);
    ok &= assert_true(kirby_animated_stars_rendered_pixels() == 0, "transition flag draws 0");
    g_ram[0x05FB] = 0x00;
    g_frame_count = 6;
    fill_fb(fb, 256, 240, COLOR_SENTINEL);
    kirby_animated_stars_render(fb, 256, 240, 0);
    ok &= assert_true(fb[35 * 256 + x_down] == COLOR_STAR, "after transition preserves phase 34->35");

    /* Frame 32 total step check */
    for (uint64_t f = 7; f <= 34; f++) {
        g_frame_count = f;
        kirby_animated_stars_render(fb, 256, 240, 0);
    }
    /* At this point scroll_px = 31 (1->2->3->31 across 30 active ticks after initial) */
    ok &= assert_true(fb[161 * 256 + x_up] == COLOR_STAR, "up star wrapped 0->161");
    ok &= assert_true(fb[1 * 256 + x_up]   == COLOR_STAR, "up star moved 32->1");
    ok &= assert_true(fb[63 * 256 + x_down] == COLOR_STAR, "down star moved 32->63");

    /* 8. Front sprite occlusion (even black outline pixels) */
    setup_room_7_5();
    g_ppu_oam[0] = 31;     /* py = 32..39 */
    g_ppu_oam[1] = 2;      /* solid 8x8 tile 2 */
    g_ppu_oam[2] = 0x00;   /* priority = 0 (front), sprite pal 0 */
    g_ppu_oam[3] = (uint8_t)x_down;
    fill_fb(fb, 256, 240, COLOR_SPR_BLK);
    kirby_animated_stars_render(fb, 256, 240, 0);
    ok &= assert_true(fb[32 * 256 + x_down] == COLOR_SPR_BLK, "front sprite occludes animated star");

    /* 8b. SmoothSprites: alpha=0.0005f skipped; alpha=0.5f blends over star */
    setup_room_7_5();
    g_ppu_oam[0] = 31;
    g_ppu_oam[1] = 2;
    g_ppu_oam[2] = 0x00;   /* front, pal 0 -> c1 = 0xEC6A64 (pal[17]=0x36 -> 0xEC6A64? No pal 0x36) */
    g_ppu_oam[3] = (uint8_t)x_down;
    s_stub_alpha = 0.0005f;
    fill_fb(fb, 256, 240, COLOR_SENTINEL);
    kirby_animated_stars_render(fb, 256, 240, 0);
    ok &= assert_true(fb[32 * 256 + x_down] == COLOR_STAR, "ultra-low alpha sprite does not carve hole");

    setup_room_7_5();
    g_ppu_oam[0] = 31;
    g_ppu_oam[1] = 2;
    g_ppu_oam[2] = 0x00;
    g_ppu_oam[3] = (uint8_t)x_down;
    s_stub_alpha = 0.5f;
    fill_fb(fb, 256, 240, COLOR_SENTINEL);
    kirby_animated_stars_render(fb, 256, 240, 0);
    ok &= assert_true(fb[32 * 256 + x_down] != COLOR_STAR && fb[32 * 256 + x_down] != COLOR_SENTINEL,
                      "translucent front sprite blends over animated star");
    ok &= assert_true(s_snap_color[32][x_down] == COLOR_STAR,
                      "BG snapshot stores unblended star color");

    /* 9. Behind-BG sprite: visible over sky (ci==0), hidden under star (ci!=0) */
    setup_room_7_5();
    g_ppu_oam[0] = 31;
    g_ppu_oam[1] = 2;
    g_ppu_oam[2] = 0x20;   /* priority = 1 (behind BG) */
    g_ppu_oam[3] = (uint8_t)x_down;
    fill_fb(fb, 256, 240, COLOR_SPR_BG);
    kirby_animated_stars_render(fb, 256, 240, 0);
    ok &= assert_true(fb[32 * 256 + x_down] == COLOR_STAR,   "opaque star covers behind-BG sprite");
    ok &= assert_true(fb[33 * 256 + x_down] == COLOR_SPR_BG, "behind-BG sprite shows through transparent sky");

    /* 9b. Lower-OAM-index behind-BG sprite blocks higher-OAM-index front sprite */
    setup_room_7_5();
    g_ppu_oam[0] = 31; g_ppu_oam[1] = 2; g_ppu_oam[2] = 0x20; g_ppu_oam[3] = (uint8_t)x_down; /* OAM 0 behind-BG */
    g_ppu_oam[4] = 31; g_ppu_oam[5] = 2; g_ppu_oam[6] = 0x00; g_ppu_oam[7] = (uint8_t)x_down; /* OAM 1 front */
    fill_fb(fb, 256, 240, COLOR_SPR_BG);
    kirby_animated_stars_render(fb, 256, 240, 0);
    ok &= assert_true(fb[32 * 256 + x_down] == COLOR_STAR, "OAM 0 behind-BG claims priority over OAM 1 front");

    /* 9c. Non-contiguous current segment wraps within its own run (no frozen static stars) */
    setup_room_7_5();
    /* Put a solid block (prop 0x0D -> meta 5) at mc=2, mr=3 so rows 0..2 form a 48px run */
    g_sram[0x7F00 - 0x6000 + 5] = 0x0D;
    g_sram[0x68C8 - 0x6000 + 3 * 16 + 2] = 5;
    fill_fb(fb, 256, 240, COLOR_SENTINEL);
    kirby_animated_stars_render(fb, 256, 240, 0); /* frame 1: scroll=0 */
    g_frame_count = 2;
    fill_fb(fb, 256, 240, COLOR_SENTINEL);
    kirby_animated_stars_render(fb, 256, 240, 0); /* frame 2: scroll=1 */
    ok &= assert_true(fb[48 * 256 + x_down] == COLOR_SENTINEL, "solid gap untouched");
    ok &= assert_true(fb[33 * 256 + x_down] == COLOR_STAR, "segment wraps inside 0..47");
    for (uint64_t f = 3; f <= 49; f++) {
        g_frame_count = f;
        fill_fb(fb, 256, 240, COLOR_SENTINEL);
        kirby_animated_stars_render(fb, 256, 240, 0);
    }
    /* After 48 steps, DOWN segment [0,48) returns to original positions (0 and 32) */
    ok &= assert_true(fb[0 * 256 + x_down] == COLOR_STAR && fb[32 * 256 + x_down] == COLOR_STAR,
                      "non-contiguous 48px segment wraps cleanly");

    /* 9d. sid == 22, mr == 11, mc >= 8 ($7A00 upper-bound guard) */
    setup_room_7_5();
    g_sram[0x67F6 - 0x6000] = 22;
    /* Place a bogus prop-0x03 marker at $7A00+0..7 to prove it is NOT read as metatile */
    for (int i = 0; i < 8; i++) g_sram[0x7A00 - 0x6000 + i] = 4;
    fill_fb(fb, 256, 240, COLOR_SENTINEL);
    kirby_animated_stars_render(fb, 256, 240, 0);
    ok &= assert_true(kirby_animated_stars_rendered_pixels() == 0, "sid=22 mr=11 mc>=8 guarded against $7A00 overrun");

    /* 10. Widescreen margin alignment (out_w=426, native_x0=85, world_x=48 -> left margin shows mc=2) */
    setup_room_7_5();
    g_ram[0xEB] = 48;
    fill_fb(fb, 426, 240, COLOR_SENTINEL);
    kirby_animated_stars_render(fb, 426, 240, 85);
    ok &= assert_true(fb[32 * 426 + 69] == COLOR_STAR, "widescreen left margin animates star col");
    ok &= assert_true(fb[32 * 426 + 0]  == COLOR_SENTINEL, "OOB left margin untouched");
    ok &= assert_true(fb[32 * 426 + 400] == COLOR_SENTINEL, "OOB right margin untouched");

    /* 10b. Sidecar negative X + 8x16 flip_h/flip_v */
    setup_room_7_5();
    g_ram[0xEB] = 48;
    g_ws_oam_sidecar = 1;
    g_oam_x16[0] = -16; /* fb_x = 85 - 16 = 69 */
    g_render_irq_ppuctrl_before = 0x20; /* 8x16 */
    g_ppu_oam[0] = 31; /* py = 32..47 */
    g_ppu_oam[1] = 0x02; /* tiles 2 (top) and 3 (bottom) */
    g_ppu_oam[2] = 0xC0; /* flip_h | flip_v, front -> tile 3 row 7 bit 0 lands at (col=0, row=0) = (69, 32) */
    g_ppu_oam[3] = 0;
    fill_fb(fb, 426, 240, COLOR_SPR_BLK);
    kirby_animated_stars_render(fb, 426, 240, 85);
    ok &= assert_true(fb[32 * 426 + 69] == COLOR_SPR_BLK, "8x16 flipped sidecar negative-X sprite occludes star");

    /* 11. Leftmost-8px BG clip in 4:3 */
    setup_room_7_5();
    g_sram[0x68C8 - 0x6000 + 2 * 16 + 0] = 2; /* star at mc=0, x=0, y=32 */
    g_render_irq_ppumask_before = 0x1C; /* BG left-8 clipped */
    fill_fb(fb, 256, 240, COLOR_SENTINEL);
    kirby_animated_stars_render(fb, 256, 240, 0);
    ok &= assert_true(fb[32 * 256 + 0] == COLOR_SENTINEL, "4:3 leftmost 8px BG clip respected");

    if (!ok) return 1;
    printf("PASS: test_animated_stars (all checks passed)\n");
    return 0;
}
