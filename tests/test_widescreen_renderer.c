/*
 * test_widescreen_renderer.c — comprehensive standalone unit tests for
 * kirby_widescreen_renderer.c.
 *
 * Covers viewport/aspect geometry, OOB margin fill styles, HUD expansion vs
 * stock HUD region handling, BG written-flag epoch packing & 16-bit wraparound,
 * color recording gating, scroll/seam edge cases, margin sprites, parallax IRQ
 * & special non-stage screens, and reset/mode switching.
 *
 * Zero SDL2 / ROM dependency.
 */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "kirby_widescreen_renderer.h"
#include "kirby_column_oracle.h"
#include "kirby_reflections.h"
#include "kirby_emissive_lights.h"
#include "kirby_sprite_interpolator.h"
#include "nes_runtime.h"
#include "nes_video.h"
#include "mapper.h"

/* ---- Runtime / PPU / subsystem stubs ---- */
uint8_t  g_ram[0x0800];
uint8_t  g_sram[0x2000];
uint8_t  g_chr_ram[0x2000];
uint8_t  g_ppu_oam[0x100];
uint8_t  g_ppu_pal[0x20];
uint8_t  g_ppu_nt[0x1000];
uint8_t  g_ppuctrl = 0;
uint8_t  g_ppumask = 0x1E;
uint8_t  g_ppuscroll_x = 0;
uint8_t  g_ppuscroll_y = 0;
uint64_t g_frame_count = 1;
int      g_ws_oam_sidecar = 0;
int16_t  g_oam_x16[64];

int      g_render_irq_fired = 1;
int      g_render_irq_scanline = 183; /* hud_split_y = 184 */
uint8_t  g_render_irq_ppuctrl_before = 0;
uint8_t  g_render_irq_ppumask_before = 0x1E;
uint8_t  g_render_irq_scrolly_before = 0;

const uint32_t g_nes_palette[64] = {
    0xFF545454u, 0xFF001E74u, 0xFF081090u, 0xFF300088u,
    0xFF440064u, 0xFF5C0030u, 0xFF540400u, 0xFF3C1800u,
    0xFF202A00u, 0xFF083A00u, 0xFF004000u, 0xFF003C00u,
    0xFF00323Cu, 0xFF000000u, 0xFF000000u, 0xFF000000u,
    0xFF989698u, 0xFF084CC4u, 0xFF3032ECu, 0xFF5C1EE4u,
    0xFF8814B0u, 0xFFA01464u, 0xFF982220u, 0xFF783C00u,
    0xFF545A00u, 0xFF287200u, 0xFF087C00u, 0xFF007628u,
    0xFF006678u, 0xFF000000u, 0xFF000000u, 0xFF000000u,
    0xFFECEEECu, 0xFF4C9AECu, 0xFF787CECu, 0xFFB062ECu,
    0xFFE454ECu, 0xFFEC58B4u, 0xFFEC6A64u, 0xFFD48820u,
    0xFFA0AA00u, 0xFF74C400u, 0xFF4CD020u, 0xFF38CC6Cu,
    0xFF38B4CCu, 0xFF3C3C3Cu, 0xFF000000u, 0xFF000000u,
    0xFFECEEECu, 0xFFA8CCECu, 0xFFBCBCECu, 0xFFD4B2ECu,
    0xFFECAEECu, 0xFFECAED4u, 0xFFECB4B0u, 0xFFE4C490u,
    0xFFCCD278u, 0xFFB4DE78u, 0xFFA8E290u, 0xFF98E2B4u,
    0xFFA0D6E4u, 0xFFA0A2A0u, 0xFF000000u, 0xFF000000u,
};

static int s_mirroring = 3;
static int s_custom_render_accept = 1;
static NesCustomRenderFn s_registered_render_fn = NULL;
static int s_reflections_on = 0;
static int s_underwater_on = 0;
static int s_emissive_on = 0;
static int s_ghost_render_calls = 0;

static float s_stub_spr_alpha[64];
static int   s_stub_spr_pal_override[64];
static uint32_t s_stub_spr_pal_argb[64][3];

static int s_oracle_valid = 1;
static int s_oracle_use_custom = 0;
static uint8_t s_oracle_tile = 1;
static uint8_t s_oracle_pal = 0;
static int s_oracle_row1_tile = 2;
static int s_oracle_invalid_col = -999;

static PpuScanlineScroll s_scanline_scroll[240];
static int s_scanline_scroll_valid[240];

static int s_fake_mapper_type = 4;
static const uint8_t *s_fake_fixed_bank = NULL;

int mapper_get_mirroring(void) { return s_mirroring; }
int mapper_get_type(void) { return s_fake_mapper_type; }
const uint8_t *mapper_get_fixed_bank(void) { return s_fake_fixed_bank; }

int ppu_renderer_set_custom_render(NesCustomRenderFn fn, void *user) {
    (void)user;
    if (!s_custom_render_accept) return 0;
    s_registered_render_fn = fn;
    return 1;
}

const uint8_t *ppu_renderer_get_pre_irq_chr(void) {
    return g_chr_ram;
}

int ppu_renderer_get_sprite_palette_override(int oam_idx, int spr_pal, uint32_t out_argb[3]) {
    (void)spr_pal;
    if (oam_idx >= 0 && oam_idx < 64 && s_stub_spr_pal_override[oam_idx]) {
        out_argb[0] = s_stub_spr_pal_argb[oam_idx][0];
        out_argb[1] = s_stub_spr_pal_argb[oam_idx][1];
        out_argb[2] = s_stub_spr_pal_argb[oam_idx][2];
        return 1;
    }
    return 0;
}

int ppu_renderer_get_scanline_scroll(int sy, PpuScanlineScroll *out) {
    if (sy < 0 || sy >= 240 || !out || !s_scanline_scroll_valid[sy]) return 0;
    *out = s_scanline_scroll[sy];
    return 1;
}

int kirby_reflections_is_enabled(void) { return s_reflections_on; }
int kirby_underwater_translucency_is_enabled(void) { return s_underwater_on; }
int kirby_emissive_lights_is_enabled(void) { return s_emissive_on; }
int kirby_env_effects_is_enabled(void) { return 0; }

float kirby_sprite_interpolator_get_alpha(int oam_slot, int x, int y, void *user) {
    (void)x; (void)y; (void)user;
    if (oam_slot >= 0 && oam_slot < 64) return s_stub_spr_alpha[oam_slot];
    return -1.0f;
}

void kirby_sprite_interpolator_render_ghosts(uint32_t *out, int out_w, int out_h, int native_x0) {
    (void)out; (void)out_w; (void)out_h; (void)native_x0;
    s_ghost_render_calls++;
}

int kirby_decode_world_column_row(int world_tile_col, int screen_row,
                                  uint8_t out_tiles[24], uint8_t out_palettes[24]) {
    if (!s_oracle_valid || world_tile_col == s_oracle_invalid_col || screen_row < 0) {
        return 0;
    }
    if (s_oracle_use_custom) {
        /* Distinct tile/palette per screen_row and column parity */
        uint8_t tid = (screen_row == 0) ? (uint8_t)((world_tile_col & 1) ? 2 : 1)
                                        : (uint8_t)s_oracle_row1_tile;
        uint8_t pal = (uint8_t)(screen_row & 3);
        for (int r = 0; r < 24; r++) {
            out_tiles[r] = tid;
            out_palettes[r] = pal;
        }
        return 1;
    }
    for (int r = 0; r < 24; r++) {
        out_tiles[r] = (screen_row == 0) ? s_oracle_tile : (uint8_t)s_oracle_row1_tile;
        out_palettes[r] = s_oracle_pal;
    }
    return 1;
}

/* ---- Test harness ---- */
static int s_checks = 0;
static int s_fails = 0;

#define CHECK(cond, msg) do { \
    s_checks++; \
    if (!(cond)) { \
        fprintf(stderr, "FAIL [%s:%d]: %s\n", __FILE__, __LINE__, (msg)); \
        s_fails++; \
    } \
} while (0)

static uint32_t s_fb[240 * NES_MAX_RENDER_WIDTH];
static const uint32_t SENTINEL = 0xFF112233u;

/* Fill an 8x8 CHR tile in table base (0x0000 or 0x1000) with uniform color index ci (0..3). */
static void make_solid_tile(int chr_base, uint8_t tile_id, int ci) {
    uint8_t lo = (ci & 1) ? 0xFFu : 0x00u;
    uint8_t hi = (ci & 2) ? 0xFFu : 0x00u;
    int off = chr_base + (int)tile_id * 16;
    for (int r = 0; r < 8; r++) {
        g_chr_ram[off + r] = lo;
        g_chr_ram[off + 8 + r] = hi;
    }
}

static void fill_fb(uint32_t *buf, int w, int h, uint32_t color) {
    for (int i = 0; i < w * h; i++) buf[i] = color;
}

static void reset_env(void) {
    memset(g_ram, 0, sizeof(g_ram));
    memset(g_sram, 0, sizeof(g_sram));
    memset(g_chr_ram, 0, sizeof(g_chr_ram));
    memset(g_ppu_oam, 0xFF, sizeof(g_ppu_oam));
    memset(g_ppu_pal, 0x0F, sizeof(g_ppu_pal));
    memset(g_ppu_nt, 0, sizeof(g_ppu_nt));
    memset(g_oam_x16, 0, sizeof(g_oam_x16));
    memset(s_stub_spr_pal_override, 0, sizeof(s_stub_spr_pal_override));
    memset(s_stub_spr_pal_argb, 0, sizeof(s_stub_spr_pal_argb));
    memset(s_scanline_scroll, 0, sizeof(s_scanline_scroll));
    memset(s_scanline_scroll_valid, 0, sizeof(s_scanline_scroll_valid));
    for (int i = 0; i < 64; i++) s_stub_spr_alpha[i] = -1.0f;

    g_ppuctrl = 0;
    g_ppumask = 0x1E;
    g_ppuscroll_x = 0;
    g_ppuscroll_y = 0;
    g_ws_oam_sidecar = 0;
    g_frame_count++;

    g_render_irq_fired = 1;
    g_render_irq_scanline = 183; /* hud_split_y = 184 */
    g_render_irq_ppuctrl_before = 0;
    g_render_irq_ppumask_before = 0x1E;
    g_render_irq_scrolly_before = 0;

    s_mirroring = 3;
    s_custom_render_accept = 1;
    s_registered_render_fn = NULL;
    s_reflections_on = 0;
    s_underwater_on = 0;
    s_emissive_on = 0;
    s_ghost_render_calls = 0;
    s_oracle_valid = 1;
    s_oracle_use_custom = 0;
    s_oracle_tile = 1;
    s_oracle_pal = 0;
    s_oracle_row1_tile = 2;
    s_oracle_invalid_col = -999;

    /* Active 4-screen room */
    g_ram[0x0180] = 0x04;
    g_ram[0x051E] = 0x00;
    g_ram[0x055E] = 0x01;
    g_ram[0x055F] = 0x00;
    g_sram[0x67EE - 0x6000] = 4; /* 4 screens = 1024px wide */

    /* Palette setup:
     * bg_color = pal[0] = 0x21 (0xFF4C9AEC sky blue)
     * pal 0: ci1=0x16 (red 0xFF982220), ci2=0x2A (green 0xFF4CD020), ci3=0x30 (white 0xFFECEEEC)
     * pal 1: ci1=0x27 (orange 0xFFD48820), ci2=0x12 (blue 0xFF3032EC), ci3=0x37 (cream 0xFFE4C490)
     * pal 2: ci1=0x14, ci2=0x35 (pause pink 0xFFECAED4), ci3=0x30
     * pal 3: ci1=0x24, ci2=0x28, ci3=0x38
     * spr pal 0 (index 16..19): ci1=0x16, ci2=0x30, ci3=0x28
     */
    g_ppu_pal[0] = 0x21;
    g_ppu_pal[1] = 0x16; g_ppu_pal[2] = 0x2A; g_ppu_pal[3] = 0x30;
    g_ppu_pal[5] = 0x27; g_ppu_pal[6] = 0x12; g_ppu_pal[7] = 0x37;
    g_ppu_pal[9] = 0x14; g_ppu_pal[10] = 0x35; g_ppu_pal[11] = 0x30;
    g_ppu_pal[13] = 0x24; g_ppu_pal[14] = 0x28; g_ppu_pal[15] = 0x38;
    g_ppu_pal[17] = 0x16; g_ppu_pal[18] = 0x30; g_ppu_pal[19] = 0x28;

    /* Tiles in CHR 0x0000:
     * tile 0 -> transparent (ci=0)
     * tile 1 -> opaque ci=1
     * tile 2 -> opaque ci=2
     * tile 3 -> opaque ci=3
     * tile 0xFA -> opaque ci=3 (destructible/empty overlay test)
     */
    make_solid_tile(0x0000, 0, 0);
    make_solid_tile(0x0000, 1, 1);
    make_solid_tile(0x0000, 2, 2);
    make_solid_tile(0x0000, 3, 3);
    make_solid_tile(0x0000, 0xFA, 3);

    kirby_clean_scrolling_set_enabled(1);
    kirby_widescreen_set_expand_hud(1);
    kirby_widescreen_set_oob_style(KIRBY_OOB_STYLE_FADE);
}

static int luma(uint32_t c) {
    return (int)(((c >> 16) & 0xFFu) + ((c >> 8) & 0xFFu) + (c & 0xFFu));
}

/* 1. Accessors, parsers, defaults, and init registration */
static void test_accessors_and_parsers(void) {
    /* Defaults before any mutation */
    CHECK(kirby_clean_scrolling_is_enabled() == 1, "default clean_scrolling == 1");
    CHECK(kirby_widescreen_is_expand_hud() == 1, "default expand_hud == 1");
    CHECK(kirby_widescreen_get_oob_style() == KIRBY_OOB_STYLE_FADE, "default oob_style == FADE");

    /* Normalization & clamping */
    kirby_clean_scrolling_set_enabled(0);
    CHECK(kirby_clean_scrolling_is_enabled() == 0, "clean_scrolling set 0");
    kirby_clean_scrolling_set_enabled(42);
    CHECK(kirby_clean_scrolling_is_enabled() == 1, "clean_scrolling normalizes non-zero to 1");

    kirby_widescreen_set_expand_hud(0);
    CHECK(kirby_widescreen_is_expand_hud() == 0, "expand_hud set 0");
    kirby_widescreen_set_expand_hud(-7);
    CHECK(kirby_widescreen_is_expand_hud() == 1, "expand_hud normalizes non-zero to 1");

    kirby_widescreen_set_oob_style(KIRBY_OOB_STYLE_RAW);
    CHECK(kirby_widescreen_get_oob_style() == KIRBY_OOB_STYLE_RAW, "oob_style set RAW");
    kirby_widescreen_set_oob_style(-1);
    CHECK(kirby_widescreen_get_oob_style() == KIRBY_OOB_STYLE_OFF, "oob_style < 0 clamps to OFF");
    kirby_widescreen_set_oob_style(KIRBY_OOB_STYLE_COUNT);
    CHECK(kirby_widescreen_get_oob_style() == KIRBY_OOB_STYLE_OFF, "oob_style >= COUNT clamps to OFF");

    /* Style names */
    CHECK(strstr(kirby_widescreen_oob_style_name(KIRBY_OOB_STYLE_OFF), "Off") != NULL, "name OFF");
    CHECK(strstr(kirby_widescreen_oob_style_name(KIRBY_OOB_STYLE_FADE), "fade") != NULL, "name FADE");
    CHECK(strstr(kirby_widescreen_oob_style_name(KIRBY_OOB_STYLE_BORDER), "divider") != NULL, "name BORDER");
    CHECK(strstr(kirby_widescreen_oob_style_name(KIRBY_OOB_STYLE_DESAT_TINT), "Desaturate") != NULL, "name DESAT");
    CHECK(strstr(kirby_widescreen_oob_style_name(KIRBY_OOB_STYLE_RAW), "Raw") != NULL, "name RAW");
    CHECK(strcmp(kirby_widescreen_oob_style_name(99), "Unknown") == 0, "name invalid -> Unknown");

    /* Style parser */
    int st = -1;
    CHECK(kirby_widescreen_parse_oob_style("off", &st) && st == KIRBY_OOB_STYLE_OFF, "parse off");
    CHECK(kirby_widescreen_parse_oob_style("BLACK", &st) && st == KIRBY_OOB_STYLE_OFF, "parse BLACK");
    CHECK(kirby_widescreen_parse_oob_style("none", &st) && st == KIRBY_OOB_STYLE_OFF, "parse none");
    CHECK(kirby_widescreen_parse_oob_style("0", &st) && st == KIRBY_OOB_STYLE_OFF, "parse 0");
    CHECK(kirby_widescreen_parse_oob_style("Fade", &st) && st == KIRBY_OOB_STYLE_FADE, "parse Fade");
    CHECK(kirby_widescreen_parse_oob_style("1", &st) && st == KIRBY_OOB_STYLE_FADE, "parse 1");
    CHECK(kirby_widescreen_parse_oob_style("border", &st) && st == KIRBY_OOB_STYLE_BORDER, "parse border");
    CHECK(kirby_widescreen_parse_oob_style("DIVIDER", &st) && st == KIRBY_OOB_STYLE_BORDER, "parse DIVIDER");
    CHECK(kirby_widescreen_parse_oob_style("2", &st) && st == KIRBY_OOB_STYLE_BORDER, "parse 2");
    CHECK(kirby_widescreen_parse_oob_style("mist", &st) && st == KIRBY_OOB_STYLE_DESAT_TINT, "parse mist");
    CHECK(kirby_widescreen_parse_oob_style("tint", &st) && st == KIRBY_OOB_STYLE_DESAT_TINT, "parse tint");
    CHECK(kirby_widescreen_parse_oob_style("DESAT", &st) && st == KIRBY_OOB_STYLE_DESAT_TINT, "parse DESAT");
    CHECK(kirby_widescreen_parse_oob_style("3", &st) && st == KIRBY_OOB_STYLE_DESAT_TINT, "parse 3");
    CHECK(kirby_widescreen_parse_oob_style("raw", &st) && st == KIRBY_OOB_STYLE_RAW, "parse raw");
    CHECK(kirby_widescreen_parse_oob_style("repeat", &st) && st == KIRBY_OOB_STYLE_RAW, "parse repeat");
    CHECK(kirby_widescreen_parse_oob_style("4", &st) && st == KIRBY_OOB_STYLE_RAW, "parse 4");

    st = 2;
    CHECK(!kirby_widescreen_parse_oob_style(NULL, &st) && st == 2, "parse NULL leaves out unchanged");
    CHECK(!kirby_widescreen_parse_oob_style("", &st) && st == 2, "parse empty leaves out unchanged");
    CHECK(!kirby_widescreen_parse_oob_style("fade", NULL), "parse NULL out_style");
    CHECK(!kirby_widescreen_parse_oob_style("bogus", &st) && st == 2, "parse bogus");
    CHECK(!kirby_widescreen_parse_oob_style("-1", &st) && st == 2, "parse -1");
    CHECK(!kirby_widescreen_parse_oob_style("5", &st) && st == 2, "parse 5");
    CHECK(!kirby_widescreen_parse_oob_style("1px", &st) && st == 2, "parse trailing junk");

    /* Custom render init registration */
    s_custom_render_accept = 1;
    s_registered_render_fn = NULL;
    kirby_widescreen_init();
    CHECK(s_registered_render_fn == kirby_widescreen_render, "init registers kirby_widescreen_render");
}

/* 2. Viewport / aspect geometry and gating */
static void test_viewport_and_gating(void) {
    reset_env();
    fill_fb(s_fb, 426, 240, SENTINEL);

    /* Non-240 height refused */
    CHECK(kirby_widescreen_render(s_fb, 426, 224, 85, NULL, NULL) == 0, "out_h != 240 returns 0");
    CHECK(kirby_widescreen_render(s_fb, 426, 0, 85, NULL, NULL) == 0, "out_h == 0 returns 0");

    /* 256-wide with clean_scrolling OFF returns 0 */
    kirby_clean_scrolling_set_enabled(0);
    CHECK(kirby_widescreen_render(s_fb, 256, 240, 0, NULL, NULL) == 0, "256-wide + clean_scroll=0 returns 0");

    /* 256-wide with clean_scrolling ON renders 16px seam bands [0..15] and [240..255], leaves [16..239] untouched */
    kirby_clean_scrolling_set_enabled(1);
    g_ram[0xDD] = 0x00; g_ram[0xDE] = 0x01; /* world_x = 256 (middle of 4-screen room) */
    fill_fb(s_fb, 256, 240, SENTINEL);
    CHECK(kirby_widescreen_render(s_fb, 256, 240, 0, NULL, NULL) == 1, "256-wide + clean_scroll=1 renders");
    CHECK(s_fb[10 * 256 + 0] == g_nes_palette[0x16], "256-wide left seam px rendered");
    CHECK(s_fb[10 * 256 + 15] == g_nes_palette[0x16], "256-wide left seam edge rendered");
    CHECK(s_fb[10 * 256 + 16] == SENTINEL, "256-wide native interior untouched");
    CHECK(s_fb[10 * 256 + 239] == SENTINEL, "256-wide native right interior untouched");
    CHECK(s_fb[10 * 256 + 240] == g_nes_palette[0x16], "256-wide right seam start rendered");
    CHECK(s_fb[10 * 256 + 255] == g_nes_palette[0x16], "256-wide right seam end rendered");
    CHECK(s_ghost_render_calls == 0, "256-wide does not run WS ghost compositing");

    /* 16:9 (426, native_x0=85), 21:9 (560, native_x0=152), 32:9 (854, native_x0=299) */
    const int widths[3] = { 426, 560, 854 };
    for (int i = 0; i < 3; i++) {
        int w = widths[i];
        int x0 = (w - 256) / 2;
        g_frame_count++;
        g_ram[0xDD] = 0x00; g_ram[0xDE] = 0x02; /* world_x = 512 */
        g_sram[0x67EE - 0x6000] = 8;            /* 2048px wide so all 32:9 margins in-bounds */
        fill_fb(s_fb, w, 240, SENTINEL);
        s_ghost_render_calls = 0;
        CHECK(kirby_widescreen_render(s_fb, w, 240, x0, NULL, NULL) == 1, "wide aspect render ok");
        CHECK(s_fb[20 * w + 0] == g_nes_palette[0x16], "leftmost wide margin rendered");
        CHECK(s_fb[20 * w + (w - 1)] == g_nes_palette[0x16], "rightmost wide margin rendered");
        CHECK(s_fb[20 * w + x0 + 20] == SENTINEL, "native interior preserved");
        CHECK(s_ghost_render_calls == 1, "wide aspect invokes ghost compositing once");
        KirbyWsBgSnapshot snap;
        CHECK(kirby_widescreen_get_bg_snapshot(&snap) == 1, "snapshot populated");
        CHECK(snap.left_end == x0 + 16, "snapshot left_end == native_x0 + 16");
        CHECK(snap.right_start == x0 + 240, "snapshot right_start == native_x0 + 240");
    }

    /* Inactive room without special screen returns 0 */
    g_ram[0x055F] = 0xFF;
    CHECK(kirby_widescreen_render(s_fb, 426, 240, 85, NULL, NULL) == 0, "inactive non-special room returns 0");
}

/* 3. OOB margin fill styles (OFF, FADE, BORDER, DESAT_TINT, RAW) */
static void test_oob_margin_styles(void) {
    reset_env();
    /* 1-screen room (0..255), world_x = 0, 16:9 (426, native_x0 = 85):
     *   fb_x 0..84   -> wx_pixel -85..-1 (left OOB)
     *   fb_x 85..92  -> wx_pixel 0..7    (left 8px inset when use_inset=1)
     *   fb_x 333..340 -> wx_pixel 248..255 (right 8px inset when use_inset=1)
     *   fb_x 341..425 -> wx_pixel 256..340 (right OOB)
     */
    g_sram[0x67EE - 0x6000] = 1;
    g_ram[0xDD] = 0; g_ram[0xDE] = 0;
    s_oracle_tile = 3; /* bright white ci=3 (0xFFECEEEC) for clear darkening checks */
    s_oracle_pal = 0;
    s_reflections_on = 1; /* record color too */
    kirby_clean_scrolling_set_enabled(0); /* isolate inset/OOB behavior from 16px clean scroll */
    g_ppumask = 0x1E; /* no left-8px clip */

    const uint32_t white = g_nes_palette[0x30];
    const uint32_t sky = g_nes_palette[0x21];

    /* Style 0: OFF (black margins, transparent tag, no 8px inset) */
    g_frame_count++;
    kirby_widescreen_set_oob_style(KIRBY_OOB_STYLE_OFF);
    fill_fb(s_fb, 426, 240, SENTINEL);
    CHECK(kirby_widescreen_render(s_fb, 426, 240, 85, NULL, NULL) == 1, "OOB OFF render");
    CHECK(s_fb[10 * 426 + 0] == 0xFF000000u, "OOB OFF left margin black");
    CHECK(s_fb[10 * 426 + 84] == 0xFF000000u, "OOB OFF left margin edge black");
    CHECK(s_fb[10 * 426 + 85] == SENTINEL, "OOB OFF no left inset into native");
    CHECK(s_fb[10 * 426 + 340] == SENTINEL, "OOB OFF no right inset into native");
    CHECK(s_fb[10 * 426 + 341] == 0xFF000000u, "OOB OFF right margin black");
    uint32_t col = 0; int opq = -1;
    CHECK(kirby_widescreen_get_bg_pixel(0, 10, &col, &opq) == 1 && col == 0xFF000000u && opq == 0,
          "OOB OFF writes black transparent BG snapshot");

    /* Style 4: RAW (16px repeat, exact un-darkened color, no 8px inset) */
    g_frame_count++;
    kirby_widescreen_set_oob_style(KIRBY_OOB_STYLE_RAW);
    fill_fb(s_fb, 426, 240, SENTINEL);
    CHECK(kirby_widescreen_render(s_fb, 426, 240, 85, NULL, NULL) == 1, "OOB RAW render");
    CHECK(s_fb[10 * 426 + 0] == white, "OOB RAW left margin exact tile color");
    CHECK(s_fb[10 * 426 + 84] == white, "OOB RAW left edge exact tile color");
    CHECK(s_fb[10 * 426 + 85] == SENTINEL, "OOB RAW no left inset");
    CHECK(s_fb[10 * 426 + 340] == SENTINEL, "OOB RAW no right inset");
    CHECK(s_fb[10 * 426 + 425] == white, "OOB RAW right margin exact tile color");

    /* Style 1: FADE (8px inset + smoothstep fade down to ~10% brightness at dist >= 16) */
    g_frame_count++;
    kirby_widescreen_set_oob_style(KIRBY_OOB_STYLE_FADE);
    fill_fb(s_fb, 426, 240, SENTINEL);
    CHECK(kirby_widescreen_render(s_fb, 426, 240, 85, NULL, NULL) == 1, "OOB FADE render");
    /* Left inset: fb_x=92 is wx=7 (dist=1), fb_x=85 is wx=0 (dist=8), fb_x=77 is wx=-8 (dist=16), fb_x=0 (dist=93 -> clamped 16) */
    int l_dist1  = luma(s_fb[10 * 426 + 92]);
    int l_dist8  = luma(s_fb[10 * 426 + 85]);
    int l_dist16 = luma(s_fb[10 * 426 + 77]);
    int l_dist93 = luma(s_fb[10 * 426 + 0]);
    CHECK(s_fb[10 * 426 + 93] == SENTINEL, "OOB FADE inset stops cleanly at 8px");
    CHECK(l_dist1 <= luma(white) && l_dist1 > l_dist8, "OOB FADE darker at dist 8 than dist 1");
    CHECK(l_dist8 > l_dist16, "OOB FADE darker at dist 16 than dist 8");
    CHECK(l_dist16 == l_dist93, "OOB FADE clamps smoothly past dist 16");
    CHECK(l_dist16 > 0 && l_dist16 < luma(white) / 6, "OOB FADE reaches ~10% brightness");
    /* Right inset symmetry: fb_x=333 is wx=248 (dist=1), fb_x=340 is wx=255 (dist=8) */
    CHECK(s_fb[10 * 426 + 332] == SENTINEL, "OOB FADE right inset stops cleanly at 8px");
    CHECK(s_fb[10 * 426 + 333] == s_fb[10 * 426 + 92], "OOB FADE left/right dist=1 symmetric");
    CHECK(s_fb[10 * 426 + 340] == s_fb[10 * 426 + 85], "OOB FADE left/right dist=8 symmetric");

    /* Style 2: BORDER (dist=1 darkest divider scale=80, dist=2 scale=140, dist>=3 scale=192) */
    g_frame_count++;
    kirby_widescreen_set_oob_style(KIRBY_OOB_STYLE_BORDER);
    fill_fb(s_fb, 426, 240, SENTINEL);
    CHECK(kirby_widescreen_render(s_fb, 426, 240, 85, NULL, NULL) == 1, "OOB BORDER render");
    int b_d1 = luma(s_fb[10 * 426 + 92]); /* dist=1 */
    int b_d2 = luma(s_fb[10 * 426 + 91]); /* dist=2 */
    int b_d3 = luma(s_fb[10 * 426 + 90]); /* dist=3 */
    int b_d20 = luma(s_fb[10 * 426 + 0]); /* dist=93 */
    CHECK(b_d1 < b_d2 && b_d2 < b_d3, "OOB BORDER crisp dark line at dist=1, feather at dist=2, dim at dist>=3");
    CHECK(b_d3 == b_d20, "OOB BORDER uniform dim for dist >= 3");

    /* Style 3: DESAT_TINT (sky stays exact sky; saturated red moves toward gray + sky blue) */
    g_frame_count++;
    kirby_widescreen_set_oob_style(KIRBY_OOB_STYLE_DESAT_TINT);
    s_oracle_tile = 0; /* transparent sky (ci=0 -> bg_color) */
    fill_fb(s_fb, 426, 240, SENTINEL);
    CHECK(kirby_widescreen_render(s_fb, 426, 240, 85, NULL, NULL) == 1, "OOB DESAT sky render");
    CHECK(s_fb[10 * 426 + 0] == sky, "OOB DESAT keeps sky seamless (exact bg_color)");

    g_frame_count++;
    s_oracle_tile = 1; /* opaque red ci=1 (0xFF982220) */
    fill_fb(s_fb, 426, 240, SENTINEL);
    CHECK(kirby_widescreen_render(s_fb, 426, 240, 85, NULL, NULL) == 1, "OOB DESAT red render");
    uint32_t tinted = s_fb[10 * 426 + 0];
    uint32_t orig_red = g_nes_palette[0x16];
    CHECK(tinted != orig_red && tinted != sky, "OOB DESAT alters non-sky color");
    /* Blue channel must increase toward sky blue (0xEC), red channel must decrease from 0x98 */
    CHECK((tinted & 0xFFu) > (orig_red & 0xFFu), "OOB DESAT shifts blue toward sky");
    CHECK(((tinted >> 16) & 0xFFu) < ((orig_red >> 16) & 0xFFu), "OOB DESAT reduces pure red saturation");
}

/* 4. HUD expansion vs stock HUD region handling */
static void test_hud_expansion(void) {
    reset_env();
    const uint32_t HUD_LEFT  = 0xFFAA1122u;
    const uint32_t HUD_MID   = 0xFF334455u;
    const uint32_t HUD_RIGHT = 0xFF667788u;

    /* Put known HUD edge & interior pixels in native region [85..340], rows 184..239 */
    fill_fb(s_fb, 426, 240, SENTINEL);
    for (int sy = 184; sy < 240; sy++) {
        for (int sx = 0; sx < 256; sx++) {
            uint32_t c = (sx == 0) ? HUD_LEFT : (sx == 255) ? HUD_RIGHT : HUD_MID;
            s_fb[sy * 426 + 85 + sx] = c;
        }
    }

    /* expand_hud = 1, clip_over = 0 (g_ppumask & 0x02 != 0) */
    g_ppumask = 0x1E;
    kirby_widescreen_set_expand_hud(1);
    CHECK(kirby_widescreen_render(s_fb, 426, 240, 85, NULL, NULL) == 1, "HUD expand ON render");
    CHECK(s_fb[184 * 426 + 0] == HUD_LEFT && s_fb[239 * 426 + 84] == HUD_LEFT,
          "expand_hud=1 extends left HUD edge pixel into left margin");
    CHECK(s_fb[184 * 426 + 341] == HUD_RIGHT && s_fb[239 * 426 + 425] == HUD_RIGHT,
          "expand_hud=1 extends right HUD edge pixel into right margin");
    CHECK(s_fb[200 * 426 + 85 + 10] == HUD_MID, "expand_hud=1 preserves native HUD interior");

    /* expand_hud = 0 -> black HUD margins, native interior preserved */
    g_frame_count++;
    kirby_widescreen_set_expand_hud(0);
    CHECK(kirby_widescreen_render(s_fb, 426, 240, 85, NULL, NULL) == 1, "HUD expand OFF render");
    CHECK(s_fb[184 * 426 + 0] == 0xFF000000u && s_fb[239 * 426 + 84] == 0xFF000000u,
          "expand_hud=0 blacks out left HUD margin");
    CHECK(s_fb[184 * 426 + 341] == 0xFF000000u && s_fb[239 * 426 + 425] == 0xFF000000u,
          "expand_hud=0 blacks out right HUD margin");
    CHECK(s_fb[200 * 426 + 85] == HUD_LEFT && s_fb[200 * 426 + 85 + 10] == HUD_MID,
          "expand_hud=0 preserves native HUD pixels");

    /* clip_over = 8 when !(play_mask & 0x02): left_src becomes native_x0 + 8 */
    g_frame_count++;
    g_ppumask = 0x1C; /* bit 1 = 0 -> clip_over = 8 */
    g_render_irq_ppumask_before = 0x1C;
    for (int sy = 184; sy < 240; sy++) {
        s_fb[sy * 426 + 85 + 0] = 0xFF000000u; /* clipped column */
        s_fb[sy * 426 + 85 + 8] = HUD_LEFT;    /* first unclipped column */
    }
    kirby_widescreen_set_expand_hud(1);
    CHECK(kirby_widescreen_render(s_fb, 426, 240, 85, NULL, NULL) == 1, "HUD expand with left-8px clip");
    CHECK(s_fb[200 * 426 + 0] == HUD_LEFT && s_fb[200 * 426 + 92] == HUD_LEFT,
          "expand_hud with clip_over=8 samples native_x0+8 and fills through native_x0+7");

    /* Custom IRQ scanline split (e.g. scanline 175 -> hud_split_y = 176) vs no IRQ (default 184) */
    g_frame_count++;
    g_ppumask = 0x1E;
    g_render_irq_ppumask_before = 0x1E;
    g_render_irq_fired = 1;
    g_render_irq_scanline = 175;
    s_fb[176 * 426 + 85] = HUD_LEFT;
    kirby_widescreen_set_expand_hud(1);
    CHECK(kirby_widescreen_render(s_fb, 426, 240, 85, NULL, NULL) == 1, "custom IRQ hud_split_y render");
    CHECK(s_fb[176 * 426 + 0] == HUD_LEFT, "row 176 treated as HUD when IRQ scanline == 175");
    CHECK(s_fb[175 * 426 + 0] != HUD_LEFT, "row 175 treated as playfield when IRQ scanline == 175");

    /* No IRQ fired -> fallback hud_split_y == 184 */
    g_frame_count++;
    g_render_irq_fired = 0;
    s_fb[184 * 426 + 85] = HUD_LEFT;
    CHECK(kirby_widescreen_render(s_fb, 426, 240, 85, NULL, NULL) == 1, "no-IRQ fallback hud_split_y render");
    CHECK(s_fb[184 * 426 + 0] == HUD_LEFT, "row 184 is HUD when IRQ not fired");
    CHECK(s_fb[183 * 426 + 0] != HUD_LEFT, "row 183 is playfield when IRQ not fired");

    /* 256-wide never modifies HUD rows */
    g_frame_count++;
    fill_fb(s_fb, 256, 240, SENTINEL);
    kirby_widescreen_set_expand_hud(0);
    CHECK(kirby_widescreen_render(s_fb, 256, 240, 0, NULL, NULL) == 1, "256-wide HUD unchanged");
    CHECK(s_fb[200 * 256 + 0] == SENTINEL && s_fb[200 * 256 + 255] == SENTINEL,
          "256-wide does not touch HUD rows");
}

/* 5. BG written-flag epoch packing, snapshot API, set_bg_pixel, and 16-bit wraparound */
static void test_epoch_packing_and_wraparound(void) {
    reset_env();
    s_reflections_on = 1;
    g_ram[0xDD] = 0x00; g_ram[0xDE] = 0x01; /* world_x = 256 */

    /* Advance g_frame_count without rendering -> snapshot invalid */
    g_frame_count += 5;
    KirbyWsBgSnapshot snap;
    CHECK(kirby_widescreen_get_bg_snapshot(&snap) == 0, "snapshot returns 0 before render on current frame");
    CHECK(kirby_widescreen_get_bg_snapshot(NULL) == 0, "snapshot NULL returns 0");

    /* Render with opaque tile in left/right bands */
    s_oracle_tile = 1;
    CHECK(kirby_widescreen_render(s_fb, 426, 240, 85, NULL, NULL) == 1, "epoch render opaque");
    CHECK(kirby_widescreen_get_bg_snapshot(&snap) == 1, "snapshot valid after render");
    CHECK((snap.epoch & 1u) == 0 && snap.epoch >= 2, "epoch is even and >= 2");
    CHECK(snap.stride == NES_MAX_RENDER_WIDTH, "snapshot stride == NES_MAX_RENDER_WIDTH");
    CHECK(snap.bg_opaque[10 * snap.stride + 0] == (uint16_t)(snap.epoch + 1u),
          "opaque WS pixel tagged epoch+1 (odd)");
    CHECK((snap.bg_opaque[10 * snap.stride + 150] & ~1u) != snap.epoch,
          "native interior pixel NOT tagged with current epoch");

    uint32_t col = 0; int opq = -1;
    CHECK(kirby_widescreen_get_bg_pixel(0, 10, &col, &opq) == 1 && opq == 1 && col == g_nes_palette[0x16],
          "get_bg_pixel returns opaque color in WS band");
    CHECK(kirby_widescreen_get_bg_pixel(150, 10, &col, &opq) == 0,
          "get_bg_pixel returns 0 in native interior");
    CHECK(kirby_widescreen_get_bg_pixel(-1, 10, &col, &opq) == 0, "get_bg_pixel rejects fb_x < 0");
    CHECK(kirby_widescreen_get_bg_pixel(NES_MAX_RENDER_WIDTH, 10, &col, &opq) == 0, "get_bg_pixel rejects fb_x >= MAX");
    CHECK(kirby_widescreen_get_bg_pixel(0, -1, &col, &opq) == 0, "get_bg_pixel rejects sy < 0");
    CHECK(kirby_widescreen_get_bg_pixel(0, 240, &col, &opq) == 0, "get_bg_pixel rejects sy >= 240");

    /* set_bg_pixel updates written WS pixel, ignores unwritten native pixel */
    kirby_widescreen_set_bg_pixel(0, 10, 0xFFCAFE01u, 0);
    CHECK(kirby_widescreen_get_bg_pixel(0, 10, &col, &opq) == 1 && col == 0xFFCAFE01u && opq == 0,
          "set_bg_pixel updates color and clears opaque bit");
    kirby_widescreen_set_bg_pixel(150, 10, 0xFFDEAD00u, 1);
    CHECK(kirby_widescreen_get_bg_pixel(150, 10, &col, &opq) == 0,
          "set_bg_pixel ignores unwritten native pixel");

    /* Next frame with transparent tile (ci=0) -> epoch increments by 2, tag is even */
    uint16_t prev_epoch = snap.epoch;
    g_frame_count++;
    s_oracle_tile = 0;
    CHECK(kirby_widescreen_render(s_fb, 426, 240, 85, NULL, NULL) == 1, "epoch render transparent");
    CHECK(kirby_widescreen_get_bg_snapshot(&snap) == 1, "snapshot valid on next frame");
    CHECK(snap.epoch == (uint16_t)(prev_epoch + 2u), "epoch increments by 2 per frame");
    CHECK(snap.bg_opaque[10 * snap.stride + 0] == snap.epoch, "transparent WS pixel tagged even epoch");
    CHECK(kirby_widescreen_get_bg_pixel(0, 10, &col, &opq) == 1 && opq == 0 && col == g_nes_palette[0x21],
          "get_bg_pixel reports transparent sky");

    /* 16-bit epoch wraparound test: render with hud_split_y=1 until epoch wraps back to 2! */
    g_render_irq_fired = 1;
    g_render_irq_scanline = 0; /* hud_split_y = 1 -> 1 scanline per frame (ultra fast) */
    s_reflections_on = 0;
    s_oracle_tile = 1;
    int saw_wrap = 0;
    uint16_t max_seen = snap.epoch;
    for (int i = 0; i < 33000; i++) {
        g_frame_count++;
        kirby_widescreen_render(s_fb, 256, 240, 0, NULL, NULL);
        kirby_widescreen_get_bg_snapshot(&snap);
        if (snap.epoch > max_seen) max_seen = snap.epoch;
        if (snap.epoch == 2 && max_seen == 0xFFFEu) {
            saw_wrap = 1;
            break;
        }
    }
    CHECK(saw_wrap == 1, "uint16_t epoch wraps cleanly from 0xFFFE -> 2");
    /* After wraparound, stale pixel on row 10 (not rendered while hud_split_y=1) must be cleared */
    CHECK(kirby_widescreen_get_bg_pixel(0, 10, NULL, &opq) == 0,
          "wraparound memset clears stale tags on unrendered rows");
    CHECK(kirby_widescreen_get_bg_pixel(0, 0, NULL, &opq) == 1 && opq == 1,
          "row 0 written on wraparound frame has valid epoch=2+1");
}

/* 6. Color recording gating */
static void test_color_recording_gating(void) {
    reset_env();
    g_ram[0xDD] = 0x00; g_ram[0xDE] = 0x01;
    KirbyWsBgSnapshot snap;
    uint32_t col = 0; int opq = -1;

    /* All 3 off -> bg_color NULL */
    s_reflections_on = 0; s_underwater_on = 0; s_emissive_on = 0;
    g_frame_count++;
    kirby_widescreen_render(s_fb, 426, 240, 85, NULL, NULL);
    CHECK(kirby_widescreen_get_bg_snapshot(&snap) == 1 && snap.bg_color == NULL,
          "bg_color NULL when all 3 post-passes off");
    CHECK(kirby_widescreen_get_bg_pixel(0, 10, &col, &opq) == 0,
          "get_bg_pixel with out_color != NULL returns 0 when color recording skipped");
    CHECK(kirby_widescreen_get_bg_pixel(0, 10, NULL, &opq) == 1 && opq == 1,
          "get_bg_pixel with out_color == NULL still succeeds when color recording skipped");

    /* Reflections ON -> bg_color non-NULL */
    s_reflections_on = 1;
    g_frame_count++;
    kirby_widescreen_render(s_fb, 426, 240, 85, NULL, NULL);
    CHECK(kirby_widescreen_get_bg_snapshot(&snap) == 1 && snap.bg_color != NULL,
          "bg_color recorded when reflections enabled");

    /* Underwater translucency ON -> bg_color non-NULL */
    s_reflections_on = 0; s_underwater_on = 1;
    g_frame_count++;
    kirby_widescreen_render(s_fb, 426, 240, 85, NULL, NULL);
    CHECK(kirby_widescreen_get_bg_snapshot(&snap) == 1 && snap.bg_color != NULL,
          "bg_color recorded when underwater translucency enabled");

    /* Emissive lights ON with bright sky (pal[0]=0x21) -> bg_color NULL */
    s_underwater_on = 0; s_emissive_on = 1;
    g_ppu_pal[0] = 0x21;
    g_frame_count++;
    kirby_widescreen_render(s_fb, 426, 240, 85, NULL, NULL);
    CHECK(kirby_widescreen_get_bg_snapshot(&snap) == 1 && snap.bg_color == NULL,
          "emissive lights skips bg_color in non-dark room");

    /* Emissive lights ON with pure-black sky (pal[0]=0x0F -> 0xFF000000) -> bg_color non-NULL */
    g_ppu_pal[0] = 0x0F;
    g_frame_count++;
    kirby_widescreen_render(s_fb, 426, 240, 85, NULL, NULL);
    CHECK(kirby_widescreen_get_bg_snapshot(&snap) == 1 && snap.bg_color != NULL,
          "emissive lights records bg_color in dark room (black backdrop)");
}

/* 7. Scroll / seam edge cases */
static void test_scroll_and_seam_edge_cases(void) {
    reset_env();
    s_reflections_on = 1;

    /* bg_mode == 0 reads $DD/$DE + shake $01A3; bg_mode == 1 reads $EB/$EC + shake $01A3 */
    s_oracle_use_custom = 1;
    g_ram[0x051E] = 0x00;
    g_ram[0xDD] = 0x00; g_ram[0xDE] = 0x01; /* world_x = 256 -> tile_x = 32 (even -> tile 1, red) */
    g_ram[0xEB] = 0x08; g_ram[0xEC] = 0x01; /* different ($EB/$EC = 264 -> odd -> tile 2, green) */
    g_ram[0x01A3] = 0;
    g_frame_count++;
    kirby_widescreen_render(s_fb, 256, 240, 0, NULL, NULL);
    CHECK(s_fb[10 * 256 + 0] == g_nes_palette[0x16], "bg_mode 0 reads camera from $DD/$DE");

    /* Apply +8px shake via $01A3 -> shifts tile_x from 32 to 33 (odd -> tile 2, green) */
    g_ram[0x01A3] = 8;
    g_frame_count++;
    kirby_widescreen_render(s_fb, 256, 240, 0, NULL, NULL);
    CHECK(s_fb[10 * 256 + 0] == g_nes_palette[0x2A], "shake $01A3 offsets world_x");

    /* Switch to bg_mode == 1 -> uses $EB/$EC (264) + shake (0) = tile_x 33 (green) */
    g_ram[0x051E] = 0x01;
    g_ram[0x01A3] = 0;
    g_frame_count++;
    kirby_widescreen_render(s_fb, 256, 240, 0, NULL, NULL);
    CHECK(s_fb[10 * 256 + 0] == g_nes_palette[0x2A], "bg_mode 1..6 reads camera from $EB/$EC");

    /* Negative world_y (wy = -10) fills top 10 scanlines with bg_color and transparent tag */
    reset_env();
    s_reflections_on = 1;
    g_ram[0xDD] = 0x00; g_ram[0xDE] = 0x01;
    g_ram[0xE0] = (uint8_t)(-10 & 0xFF);
    g_ram[0xE1] = 0xFF; /* int16_t -10 */
    g_frame_count++;
    kirby_widescreen_render(s_fb, 426, 240, 85, NULL, NULL);
    uint32_t col = 0; int opq = -1;
    CHECK(s_fb[0 * 426 + 0] == g_nes_palette[0x21] && s_fb[9 * 426 + 0] == g_nes_palette[0x21],
          "wy < 0 fills top scanlines with bg_color");
    CHECK(kirby_widescreen_get_bg_pixel(0, 5, &col, &opq) == 1 && opq == 0,
          "wy < 0 scanlines marked transparent");
    CHECK(s_fb[10 * 426 + 0] == g_nes_palette[0x16],
          "sy=10 (wy=0) resumes decoded tile rendering");

    /* Vertical screen_row crossing: world_y = 180 -> sy 0..11 in row 0 (tile 1 red), sy 12..183 in row 1 (tile 2 green) */
    reset_env();
    g_ram[0xDD] = 0x00; g_ram[0xDE] = 0x01;
    g_ram[0xE0] = 180; g_ram[0xE1] = 0;
    s_oracle_tile = 1;
    s_oracle_row1_tile = 2;
    g_frame_count++;
    kirby_widescreen_render(s_fb, 426, 240, 85, NULL, NULL);
    CHECK(s_fb[11 * 426 + 0] == g_nes_palette[0x16], "before screen_row boundary uses row 0 tile");
    CHECK(s_fb[12 * 426 + 0] == g_nes_palette[0x2A], "after local_wy==192 boundary uses row 1 tile");

    /* Invalid column decode falls back cleanly to col_bg_color */
    reset_env();
    g_ram[0xDD] = 0x00; g_ram[0xDE] = 0x01;
    s_oracle_valid = 0;
    g_frame_count++;
    kirby_widescreen_render(s_fb, 426, 240, 85, NULL, NULL);
    CHECK(s_fb[10 * 426 + 0] == g_nes_palette[0x21], "invalid oracle column fills bg_color");

    /* Clean scrolling 0xFA nametable overlay:
     * world_x = 256 -> base_wt_col = 32; tile_x = 33 (fb_x = 85 + 8 = 93) has check_fa == 1.
     * Put 0xFA in NT0 row 1, col (33 & 31) = 1 -> tile overridden to 0xFA (white ci=3)! */
    reset_env();
    g_ram[0xDD] = 0x00; g_ram[0xDE] = 0x01;
    s_oracle_tile = 1; /* red */
    g_ppu_nt[0 * 0x400 + 1 * 32 + 1] = 0xFA;
    g_frame_count++;
    kirby_widescreen_render(s_fb, 426, 240, 85, NULL, NULL);
    CHECK(s_fb[8 * 426 + 93] == g_nes_palette[0x30], "clean_scrolling applies 0xFA nametable override inside seam");
    CHECK(s_fb[8 * 426 + 85] == g_nes_palette[0x16], "base_wt_col itself (tile_x == base_wt_col) does not apply 0xFA");

    /* clean_scrolling == 0 with !(g_ppumask & 0x02): skip_transparent_clip preserves native on ci==0 */
    reset_env();
    kirby_clean_scrolling_set_enabled(0);
    g_ppumask = 0x1C; /* bit 1 = 0 -> left 8px clip band [85..92] */
    g_ram[0xDD] = 0x00; g_ram[0xDE] = 0x01;
    s_oracle_tile = 0; /* transparent ci=0 */
    fill_fb(s_fb, 426, 240, SENTINEL);
    g_frame_count++;
    kirby_widescreen_render(s_fb, 426, 240, 85, NULL, NULL);
    CHECK(s_fb[10 * 426 + 85] == SENTINEL, "skip_transparent_clip preserves native pixel when ci==0");
    CHECK(kirby_widescreen_get_bg_pixel(85, 10, NULL, &opq) == 0,
          "skip_transparent_clip clears s_bg_opaque on transparent pixel");
}

/* 8. Margin sprites: sidecar X, priority, OAM slot order, pal override, alpha, 8x16, clipping */
static void test_margin_sprites(void) {
    reset_env();
    g_ram[0xDD] = 0x00; g_ram[0xDE] = 0x01; /* world_x = 256 */
    g_ws_oam_sidecar = 1;
    s_oracle_tile = 0; /* transparent sky so sprites clearly show */

    /* Sprite 0 in left margin: screen_x = -24 (fb_x = 85 - 24 = 61), spr_y = 19 (py = 20..27),
     * tile 2 (ci=2 -> spr pal 0 ci2 = pal[18] = 0x30 white), front priority */
    g_ppu_oam[0 * 4 + 0] = 19;
    g_ppu_oam[0 * 4 + 1] = 2;
    g_ppu_oam[0 * 4 + 2] = 0x00;
    g_oam_x16[0] = -24;

    /* Sprite 1 overlapping sprite 0 at same pixel with red ci=1: must be occluded by lower slot 0 */
    g_ppu_oam[1 * 4 + 0] = 19;
    g_ppu_oam[1 * 4 + 1] = 1;
    g_ppu_oam[1 * 4 + 2] = 0x00;
    g_oam_x16[1] = -24;

    /* Sprite 2 in right margin: screen_x = 264 (fb_x = 85 + 264 = 349), palette override */
    g_ppu_oam[2 * 4 + 0] = 19;
    g_ppu_oam[2 * 4 + 1] = 1;
    g_ppu_oam[2 * 4 + 2] = 0x00;
    g_oam_x16[2] = 264;
    s_stub_spr_pal_override[2] = 1;
    s_stub_spr_pal_argb[2][0] = 0xFF12AB34u;

    /* Sprite 3 in left margin with alpha = 0.5 blending against sky */
    g_ppu_oam[3 * 4 + 0] = 39;
    g_ppu_oam[3 * 4 + 1] = 2; /* white */
    g_ppu_oam[3 * 4 + 2] = 0x00;
    g_oam_x16[3] = -24;
    s_stub_spr_alpha[3] = 0.5f;

    /* Sprite 4 with alpha = 0.0 -> completely skipped */
    g_ppu_oam[4 * 4 + 0] = 59;
    g_ppu_oam[4 * 4 + 1] = 2;
    g_ppu_oam[4 * 4 + 2] = 0x00;
    g_oam_x16[4] = -24;
    s_stub_spr_alpha[4] = 0.0f;

    /* Sprite 5 below hud_split_y (py = 190) -> clipped by HUD split */
    g_ppu_oam[5 * 4 + 0] = 189;
    g_ppu_oam[5 * 4 + 1] = 2;
    g_ppu_oam[5 * 4 + 2] = 0x00;
    g_oam_x16[5] = -24;

    g_frame_count++;
    fill_fb(s_fb, 426, 240, SENTINEL);
    kirby_widescreen_render(s_fb, 426, 240, 85, NULL, NULL);
    CHECK(s_fb[20 * 426 + 61] == g_nes_palette[0x30], "slot 0 sidecar sprite renders in left margin and wins over slot 1");
    CHECK(s_fb[20 * 426 + 349] == 0xFF12AB34u, "slot 2 sprite palette override applied in right margin");
    CHECK(s_fb[40 * 426 + 61] != g_nes_palette[0x30] && s_fb[40 * 426 + 61] != g_nes_palette[0x21],
          "slot 3 alpha=0.5 blends sprite with BG");
    CHECK(s_fb[60 * 426 + 61] == g_nes_palette[0x21], "slot 4 alpha=0.0 skipped");
    CHECK(s_fb[190 * 426 + 61] != g_nes_palette[0x30], "slot 5 below hud_split_y clipped");

    /* Behind-BG priority test: opaque BG blocks prio=1 sprite, transparent BG lets it draw */
    reset_env();
    g_ram[0xDD] = 0x00; g_ram[0xDE] = 0x01;
    g_ws_oam_sidecar = 1;
    s_oracle_tile = 1; /* opaque red BG */
    g_ppu_oam[0 * 4 + 0] = 19;
    g_ppu_oam[0 * 4 + 1] = 2; /* white */
    g_ppu_oam[0 * 4 + 2] = 0x20; /* behind-BG priority */
    g_oam_x16[0] = -24;
    g_frame_count++;
    kirby_widescreen_render(s_fb, 426, 240, 85, NULL, NULL);
    CHECK(s_fb[20 * 426 + 61] == g_nes_palette[0x16], "behind-BG sprite occluded by opaque WS BG");

    s_oracle_tile = 0; /* transparent BG */
    g_frame_count++;
    kirby_widescreen_render(s_fb, 426, 240, 85, NULL, NULL);
    CHECK(s_fb[20 * 426 + 61] == g_nes_palette[0x30], "behind-BG sprite visible over transparent WS BG");

    /* 8x16 tall sprite + flip_v */
    reset_env();
    g_ram[0xDD] = 0x00; g_ram[0xDE] = 0x01;
    g_ws_oam_sidecar = 1;
    s_oracle_tile = 0;
    g_render_irq_ppuctrl_before = 0x20; /* 8x16 sprites */
    /* Tile 0x04 -> even tile 4 (ci=1 red) top, tile 5 (ci=2 white) bottom */
    make_solid_tile(0x0000, 4, 1);
    make_solid_tile(0x0000, 5, 2);
    g_ppu_oam[0 * 4 + 0] = 19;
    g_ppu_oam[0 * 4 + 1] = 4;
    g_ppu_oam[0 * 4 + 2] = 0x80; /* flip_v -> bottom (white) on top rows 20..27, top (red) on rows 28..35 */
    g_oam_x16[0] = -24;
    g_frame_count++;
    kirby_widescreen_render(s_fb, 426, 240, 85, NULL, NULL);
    CHECK(s_fb[20 * 426 + 61] == g_nes_palette[0x30], "8x16 flip_v draws bottom tile on top");
    CHECK(s_fb[28 * 426 + 61] == g_nes_palette[0x16], "8x16 flip_v draws top tile on bottom");
}

/* 9. Special screens (Pause, Intro, Title, Story, Subgames, Quick Draw) & Parallax IRQ */
static void test_special_screens_and_parallax_irq(void) {
    /* Pause screen */
    reset_env();
    g_ram[0x051E] = 0x07; /* paused */
    g_ram[0x055F] = 0x00;
    g_ppumask = 0x1C; /* left-8px clip active */
    make_solid_tile(0x0000, 0xBD, 2); /* pause star bg uses pal 2 ci=2 (pink) */
    make_solid_tile(0x0000, 0x8B, 3); /* star accent */
    fill_fb(s_fb, 426, 240, SENTINEL);
    CHECK(kirby_widescreen_render(s_fb, 426, 240, 85, NULL, NULL) == 1, "Pause screen WS renders");
    CHECK(s_fb[200 * 426 + 0] == g_nes_palette[0x35], "Pause bottom left margin is pink (pal2[2])");
    CHECK(s_fb[200 * 426 + 425] == g_nes_palette[0x35], "Pause bottom right margin is pink");
    CHECK(s_fb[200 * 426 + 150] == SENTINEL, "Pause native center untouched");

    /* Intro screen */
    reset_env();
    g_ram[0x0180] = 0x00; g_ram[0x051E] = 0x00; g_ram[0x055F] = 0xFF;
    g_ram[0x44] = 0x6E; g_ram[0x45] = 0x6F; g_ram[0x46] = 0x70; g_ram[0x47] = 0xDB;
    fill_fb(s_fb, 426, 240, SENTINEL);
    CHECK(kirby_widescreen_render(s_fb, 426, 240, 85, NULL, NULL) == 1, "Intro screen WS renders");
    CHECK(s_fb[50 * 426 + 0] == g_nes_palette[0x21] && s_fb[50 * 426 + 425] == g_nes_palette[0x21],
          "Intro fills both margins with backdrop");
    CHECK(s_fb[50 * 426 + 150] == SENTINEL, "Intro native center untouched");

    /* Title screen with IRQ split at scanline 120 */
    reset_env();
    g_ram[0x0180] = 0x06; g_ram[0x051E] = 0x00; g_ram[0x055F] = 0xFF;
    g_ram[0x44] = 0x68; g_ram[0x45] = 0x69; g_ram[0x46] = 0x6A; g_ram[0x47] = 0x6B;
    g_render_irq_fired = 1;
    g_render_irq_scanline = 119; /* split_y = 120 */
    g_render_irq_scrolly_before = 0;
    make_solid_tile(0x0000, 0xE5, 3); /* clipped star at tile_x=-1, ty=16 (sy=128 -> scroll_y=8 shifts it to sy=120; use scroll_y=16 -> sy=112) */
    g_render_irq_scrolly_before = 16; /* wy = sy + 16 -> sy=112 => wy=128 => ty=16 */
    fill_fb(s_fb, 426, 240, SENTINEL);
    CHECK(kirby_widescreen_render(s_fb, 426, 240, 85, NULL, NULL) == 1, "Title screen WS renders");
    /* tile_x == -1 is fb_x = 85 - 8 .. 85 - 1 (77..84) */
    CHECK(s_fb[112 * 426 + 80] == g_nes_palette[0x30], "Title completes clipped big star at tile_x=-1, ty=16");
    CHECK(s_fb[180 * 426 + 80] == g_nes_palette[0x21], "Title fills bg_color below IRQ split_y");

    /* Story screen with periodic falling star sprite */
    reset_env();
    g_ram[0x0180] = 0x00; g_ram[0x051E] = 0x00; g_ram[0x055F] = 0xFF;
    g_ram[0x44] = 0xFF; g_ram[0x45] = 0xDB; g_ram[0x46] = 0xF8; g_ram[0x47] = 0x4C;
    g_render_irq_fired = 0;
    g_ppuctrl = 0x00; /* 8x8 */
    make_solid_tile(0x0000, 0x1F, 2); /* white */
    g_ppu_oam[0 * 4 + 0] = 39;   /* py = 40 */
    g_ppu_oam[0 * 4 + 1] = 0x1F; /* falling star tile */
    g_ppu_oam[0 * 4 + 2] = 0x20; /* behind-BG prio */
    g_ppu_oam[0 * 4 + 3] = 20;   /* base_x = 20 -> right replica at 85 + 20 + 256 = 361 */
    fill_fb(s_fb, 426, 240, SENTINEL);
    CHECK(kirby_widescreen_render(s_fb, 426, 240, 85, NULL, NULL) == 1, "Story screen WS renders");
    CHECK(s_fb[40 * 426 + 361] == g_nes_palette[0x30], "Story replicates falling star periodically into right margin");
    CHECK(s_fb[40 * 426 + 85 + 20] == SENTINEL, "Story does not overwrite native center");

    /* Quick Draw negative vertical shake (scroll_y = 254 -> neg_top = 2) + NO BONUS 0xDA edge sliver repaint */
    reset_env();
    g_ram[0x0180] = 0x00; g_ram[0x051E] = 0x00; g_ram[0x055F] = 0xFF;
    g_ram[0x44] = 0x00; g_ram[0x45] = 0x5E; g_ram[0x46] = 0x5F; g_ram[0x47] = 0x60;
    g_ppu_nt[0] = 0x03; /* Quick Draw letterbox sentinel */
    g_render_irq_fired = 0;
    g_ppuscroll_y = 254; /* neg_top = 2 */
    g_ppu_nt[7 * 32 + 31] = 2; /* tile 2 (green) at nt_row=7, nt_col=31 (sx=248..255, sy~58) */
    g_ppu_oam[0 * 4 + 0] = 56;
    g_ppu_oam[0 * 4 + 1] = 0xDA;
    g_ppu_oam[0 * 4 + 3] = 254;
    fill_fb(s_fb, 426, 240, SENTINEL);
    CHECK(kirby_widescreen_render(s_fb, 426, 240, 85, NULL, NULL) == 1, "Quick Draw WS renders");
    CHECK(s_fb[0 * 426 + 0] == 0xFF000000u && s_fb[1 * 426 + 150] == 0xFF000000u,
          "Quick Draw negative scroll_y masks top neg_top rows black across margins and center");
    CHECK(s_fb[58 * 426 + 85 + 254] == g_nes_palette[0x2A],
          "Quick Draw NO BONUS repaints residual 0xDA sliver at x=254..255 from nametable");

    /* Quick Draw Bonus, Egg Catcher, Crane Fever, Subgame Explanation smoke checks */
    g_ppu_nt[0] = 0x01; /* Bonus screen */
    make_solid_tile(0x0000, 0x01, 1);
    CHECK(kirby_widescreen_render(s_fb, 426, 240, 85, NULL, NULL) == 1, "Quick Draw Bonus WS renders");

    g_ram[0x44] = 0x00; g_ram[0x45] = 0x61; g_ram[0x46] = 0x5B; g_ram[0x47] = 0x60;
    CHECK(kirby_widescreen_render(s_fb, 426, 240, 85, NULL, NULL) == 1, "Egg Catcher WS renders");

    g_ram[0x44] = 0x00; g_ram[0x45] = 0x66; g_ram[0x46] = 0x67; g_ram[0x47] = 0x60;
    CHECK(kirby_widescreen_render(s_fb, 426, 240, 85, NULL, NULL) == 1, "Crane Fever WS renders");

    g_ram[0x44] = 0xFF; g_ram[0x45] = 0xDB; g_ram[0x46] = 0x4D; g_ram[0x47] = 0x4E;
    CHECK(kirby_widescreen_render(s_fb, 426, 240, 85, NULL, NULL) == 1, "Subgame Explanation WS renders");

    /* Parallax IRQ widescreen: 1-screen Nightmare Orb (room $000F, $0180 == 2) in 21:9 (560, native_x0=152) */
    reset_env();
    g_sram[0x67EE - 0x6000] = 1;
    g_ram[0x0180] = 0x02; /* Nightmare Orb parallax IRQ */
    g_ram[0x055E] = 0x0F; g_ram[0x055F] = 0x00; /* room 0x000F */
    g_ram[0xE0] = 0; g_ram[0xE1] = 0; /* world_y = 0 */
    for (int sy = 0; sy < 184; sy++) {
        s_scanline_scroll_valid[sy] = 1;
        s_scanline_scroll[sy].origin_x = 0;
        s_scanline_scroll[sy].nt_row = 0;
        s_scanline_scroll[sy].local_ty = (uint8_t)(sy >> 3);
        s_scanline_scroll[sy].tile_row = (uint8_t)(sy & 7);
        s_scanline_scroll[sy].ppuctrl = 0;
        s_scanline_scroll[sy].valid = 1;
    }
    /* Row 10 (sy=80, inside Moon suppression wy in [72, 160)):
     * Put Moon tile 3 (white) in cols 12..19, starry sky tile 1 (red) in cols 24..31 */
    for (int c = 0; c < 32; c++) {
        g_ppu_nt[10 * 32 + c] = (c >= 12 && c <= 19) ? 3 : 1;
    }
    g_frame_count++;
    fill_fb(s_fb, 560, 240, SENTINEL);
    CHECK(kirby_widescreen_render(s_fb, 560, 240, 152, NULL, NULL) == 1, "Nightmare Orb parallax IRQ renders");
    /* In left margin at fb_x = 0: sx = -152 -> nt_x = (-152) & 255 = 104 -> nt_col = 13 (inside 12..19).
     * Moon suppression remaps col 13 -> (13 + 12) & 31 = 25 (red starry sky, NOT white Moon)! */
    CHECK(s_fb[80 * 560 + 0] == g_nes_palette[0x16],
          "Nightmare Orb ultrawide suppresses duplicate Moon cols 12..19 in outer margins");
}

/* 9b. Game Over and World 1-8 opening animations */
static void test_game_over_and_world_intros(void) {
    /* Game Over ($00/$C3/$BF/$C0, pal 0) across 16:9 / 21:9 / 32:9, ignoring OOB_STYLE_OFF */
    reset_env();
    g_ram[0x0180] = 0x00; g_ram[0x051E] = 0x00; g_ram[0x055F] = 0x00;
    g_ram[0x44] = 0x00; g_ram[0x45] = 0xC3; g_ram[0x46] = 0xBF; g_ram[0x47] = 0xC0;
    g_render_irq_fired = 0;
    kirby_widescreen_set_oob_style(KIRBY_OOB_STYLE_OFF);
    make_solid_tile(0x0000, 0x02, 2); /* fill -> pal 0 ci2 = 0x2A */
    make_solid_tile(0x0000, 0xA0, 1); /* big star -> pal 0 ci1 = 0x16 */
    make_solid_tile(0x0000, 0xB0, 1);
    make_solid_tile(0x0000, 0xA1, 1);
    make_solid_tile(0x0000, 0xB1, 1);
    make_solid_tile(0x0000, 0xB2, 3); /* small star -> pal 0 ci3 = 0x30 */

    const int widths[3] = { 426, 560, 854 };
    for (int i = 0; i < 3; i++) {
        int w = widths[i];
        int x0 = (w - 256) / 2;
        fill_fb(s_fb, w, 240, SENTINEL);
        CHECK(kirby_widescreen_render(s_fb, w, 240, x0, NULL, NULL) == 1, "Game Over WS renders across aspects");
        CHECK(s_fb[0 * w + 0] != SENTINEL && s_fb[0 * w + 0] != 0xFF000000u,
              "Game Over fills left margin even with OOB_STYLE_OFF");
        CHECK(s_fb[0 * w + (w - 1)] != SENTINEL && s_fb[0 * w + (w - 1)] != 0xFF000000u,
              "Game Over fills right margin even with OOB_STYLE_OFF");
        CHECK(s_fb[120 * w + x0 + 128] == SENTINEL, "Game Over preserves native 256x240 center");
    }
    /* tile_x = 32 (u = 0), ty = 0 has fill tile 0x02 -> pal 0 ci2 (0x2A) */
    fill_fb(s_fb, 426, 240, SENTINEL);
    CHECK(kirby_widescreen_render(s_fb, 426, 240, 85, NULL, NULL) == 1, "Game Over 16:9 pal check");
    CHECK(s_fb[0 * 426 + 85 + 256] == g_nes_palette[0x2A], "Game Over uses BG pal 0 for star wallpaper");

    /* False-positive guards for Game Over */
    g_ppumask = 0x00;
    CHECK(kirby_widescreen_render(s_fb, 426, 240, 85, NULL, NULL) == 0, "Game Over rejected when BG off");
    g_ppumask = 0x1E;
    g_ram[0x051E] = 0x01;
    CHECK(kirby_widescreen_render(s_fb, 426, 240, 85, NULL, NULL) == 0, "Game Over rejected when bg_mode != 0");

    /* World 1-7 opening animations ($00/<w>/$BC..$BE/$C0, pal 3) + World 5 clipped star completion */
    reset_env();
    g_ram[0x0180] = 0x00; g_ram[0x051E] = 0x00; g_ram[0x055F] = 0x00;
    g_ram[0x44] = 0x00; g_ram[0x45] = 0x12; g_ram[0x46] = 0xBD; g_ram[0x47] = 0xC0; /* World 5 Yogurt Yard */
    g_render_irq_fired = 0;
    make_solid_tile(0x0000, 0x02, 2); /* fill -> pal 3 ci2 = 0x28 */
    make_solid_tile(0x0000, 0xA0, 1); /* completed star -> pal 3 ci1 = 0x24 */
    make_solid_tile(0x0000, 0xA1, 1);
    make_solid_tile(0x0000, 0xB0, 3);
    make_solid_tile(0x0000, 0xB1, 3);
    make_solid_tile(0x0000, 0xB2, 3);
    /* Place World 5's clipped right-half big star at col 0, rows 16..17 */
    g_ppu_nt[16 * 32 + 0] = 0xB0;
    g_ppu_nt[17 * 32 + 0] = 0xB1;
    fill_fb(s_fb, 426, 240, SENTINEL);
    CHECK(kirby_widescreen_render(s_fb, 426, 240, 85, NULL, NULL) == 1, "World 5 intro WS renders");
    CHECK(s_fb[0 * 426 + 85 + 256] == g_nes_palette[0x28], "World 1-7 intro uses BG pal 3 for star wallpaper");
    /* tile_x == -1 is fb_x = 77..84; rows 16..17 (sy = 128..143) must emit 0xA0/0xA1 (pal 3 ci1 = 0x24) */
    CHECK(s_fb[128 * 426 + 80] == g_nes_palette[0x24] && s_fb[136 * 426 + 80] == g_nes_palette[0x24],
          "World 5 intro completes clipped left-edge big star at tile_x=-1, rows 16..17");
    CHECK(s_fb[120 * 426 + 85 + 128] == SENTINEL, "World 1-7 intro preserves native 256x240 center");
    /* Verify $46 = 0xBC (W1-2) and $46 = 0xBE (W6-7) both match, while $46 = 0xBB does not */
    g_ram[0x46] = 0xBC;
    CHECK(kirby_widescreen_render(s_fb, 426, 240, 85, NULL, NULL) == 1, "World 1-2 ($46=0xBC) matches");
    g_ram[0x46] = 0xBE;
    CHECK(kirby_widescreen_render(s_fb, 426, 240, 85, NULL, NULL) == 1, "World 6-7 ($46=0xBE) matches");
    g_ram[0x46] = 0xBB;
    CHECK(kirby_widescreen_render(s_fb, 426, 240, 85, NULL, NULL) == 0, "Invalid $46=0xBB rejected");

    /* World 8 ("The Fountain of Dreams") 3-screen panoramic widescreen ($C0/$E3/$BF/$7A..$7D) */
    reset_env();
    g_ram[0x0180] = 0x00; g_ram[0x051E] = 0x00; g_ram[0x055F] = 0x00;
    g_ram[0x44] = 0xC0; g_ram[0x45] = 0xE3; g_ram[0x46] = 0xBF; g_ram[0x47] = 0x7A;
    g_render_irq_fired = 0;
    g_ppuctrl = 0x00;
    g_ppuscroll_y = 0;
    make_solid_tile(0x0000, 0x02, 1); /* sky / bar fill -> pal 0 ci1=0x16, pal 1 ci1=0x27 */
    make_solid_tile(0x0000, 0xB3, 3); /* Screen 0 white bar divider -> pal 1 ci3=0x37 */
    make_solid_tile(0x0000, 0x68, 2); /* stone block -> pal 3 ci2=0x28 */
    make_solid_tile(0x0000, 0x78, 2);
    make_solid_tile(0x0000, 0x55, 2); /* distinct NT1 tile -> pal 0 ci2=0x2A */
    make_solid_tile(0x0000, 0x66, 3); /* distinct Screen 2 tile -> pal 0 ci3=0x30 */

    /* Populate NT0 as Screen 0 (row 5 col 0 == 0xB3, row 2 col 4 == 0xA0, attr pal 1) and NT1 with 0x55 */
    memset(g_ppu_nt, 0x02, 0x400);
    g_ppu_nt[2 * 32 + 4] = 0xA0;
    for (int c = 0; c < 32; c++) g_ppu_nt[5 * 32 + c] = 0xB3;
    memset(g_ppu_nt + 0x3C0, 0x55, 64); /* pal 1 everywhere in Screen 0 for clear check */
    memset(g_ppu_nt + 0x400, 0x55, 0x3C0);
    memset(g_ppu_nt + 0x7C0, 0x00, 64); /* pal 0 everywhere in Screen 1 */

    /* Phase 1: scroll_x = 0 -> left margin extends Screen 0 (row 5 = 0xB3 pal 1 = 0x37),
     * right margin reads NT1 (0x55 pal 0 = 0x2A), Screen 0 snapshot is captured. */
    g_ram[0xDD] = 0x00; g_ram[0xDE] = 0x00;
    fill_fb(s_fb, 426, 240, SENTINEL);
    CHECK(kirby_widescreen_render(s_fb, 426, 240, 85, NULL, NULL) == 1, "World 8 phase 1 ($47=0x7A) renders");
    CHECK(s_fb[40 * 426 + 10] == g_nes_palette[0x37], "World 8 left ext renders row 5 divider ($B3 pal 1)");
    CHECK(s_fb[40 * 426 + 85 + 256 + 10] == g_nes_palette[0x2A], "World 8 phase 1 right margin reads NT1");
    CHECK(s_fb[40 * 426 + 85 + 100] == SENTINEL, "World 8 preserves native 256x240 center");

    /* Verify animated $47 = 0x7B..0x7D match and $47 = 0x7E rejects */
    g_ram[0x47] = 0x7D;
    CHECK(kirby_widescreen_render(s_fb, 426, 240, 85, NULL, NULL) == 1, "World 8 animated $47=0x7D matches");
    g_ram[0x47] = 0x7E;
    CHECK(kirby_widescreen_render(s_fb, 426, 240, 85, NULL, NULL) == 0, "World 8 invalid $47=0x7E rejected");
    g_ram[0x47] = 0x7B;

    /* Phase 2 mid-stream (Bank 27 $A794 rows 24..30): row 24 has landed in NT0
     * (0x68/0x78), while rows 25..29 and the attribute table ($3C0..$3FF) still
     * hold Screen 0's pink star bar ($02 / pal 1 = 0x55/0x05) and $68C8 holds
     * the complete 1024-byte Screen 2. Right margin MUST keep reading complete
     * Screen 2 from $68C8 rather than switching early to half-streamed NT0! */
    g_ram[0x44] = 0x00;
    memset(g_sram + (0x68C8 - 0x6000), 0x66, 0x3C0);
    g_sram[(0x68C8 - 0x6000) + 24 * 32 + 0] = 0x68;
    g_sram[(0x68C8 - 0x6000) + 24 * 32 + 31] = 0x78;
    memset(g_sram + (0x68C8 - 0x6000) + 0x3C0, 0x00, 64);
    /* Simulate frame 24 of 32: rows 0..24 copied to NT0, rows 25..29 & attrs still Screen 0 */
    memcpy(g_ppu_nt, g_sram + (0x68C8 - 0x6000), 25 * 32);
    memset(g_ppu_nt + 25 * 32, 0x02, 5 * 32);
    memset(g_ppu_nt + 0x3C0, 0x55, 56);
    memset(g_ppu_nt + 0x3F8, 0x05, 8);
    g_ram[0xDD] = 0x00; g_ram[0xDE] = 0x01; /* scroll_x = 256 */
    fill_fb(s_fb, 426, 240, SENTINEL);
    CHECK(kirby_widescreen_render(s_fb, 426, 240, 85, NULL, NULL) == 1,
          "World 8 phase 2 mid-stream (row 24) renders");
    CHECK(s_fb[40 * 426 + 85 + 256 + 10] == g_nes_palette[0x30] &&
          s_fb[216 * 426 + 85 + 256 + 10] == g_nes_palette[0x30],
          "World 8 mid-stream (rows 24..30) reads complete Screen 2 from $68C8, not partial NT0");

    /* Simulate frame 30 of 32: all tiles + top attr half copied, bottom attrs ($3E0..$3FF) still Screen 0 */
    memcpy(g_ppu_nt, g_sram + (0x68C8 - 0x6000), 0x3E0);
    fill_fb(s_fb, 426, 240, SENTINEL);
    CHECK(kirby_widescreen_render(s_fb, 426, 240, 85, NULL, NULL) == 1,
          "World 8 phase 2 mid-stream (row 30) renders");
    CHECK(s_fb[216 * 426 + 85 + 256 + 10] == g_nes_palette[0x30],
          "World 8 mid-stream (row 30) still reads complete Screen 2 until $3E0..$3FF finish");

    /* Phase 2 complete (frame 31+): all 1024 bytes of Screen 2 are in NT0.
     * Left margin (wx = 171..255) must STILL read Screen 0 from snapshot (row 5 = 0xB3 pal 1 = 0x37),
     * while right margin (wx = 512..596) reads Screen 2 (0x66 pal 0 = 0x30)! */
    memcpy(g_ppu_nt, g_sram + (0x68C8 - 0x6000), 1024);
    fill_fb(s_fb, 426, 240, SENTINEL);
    CHECK(kirby_widescreen_render(s_fb, 426, 240, 85, NULL, NULL) == 1, "World 8 phase 2 (scroll_x=256) renders");
    CHECK(s_fb[40 * 426 + 40] == g_nes_palette[0x37],
          "World 8 phase 2 left margin preserves Screen 0 snapshot after NT0 overwrite");
    CHECK(s_fb[40 * 426 + 85 + 256 + 10] == g_nes_palette[0x30],
          "World 8 phase 2 right margin reads Screen 2");

    /* Phase 3: scroll_x = 512 -> left margin reads NT1 (0x55 pal 0 = 0x2A), right margin (wx >= 768)
     * uses right extension (NT1 cols 6..29 = 0x55 -> 0x2A on row 2), and margin sprite renders! */
    g_ram[0xDD] = 0x00; g_ram[0xDE] = 0x02; /* scroll_x = 512 */
    g_ws_oam_sidecar = 1;
    make_solid_tile(0x0000, 0x05, 1); /* sprite tile ci=1 -> spr pal 0 ci1 = pal[17] = 0x16 */
    g_ppu_oam[0 * 4 + 0] = 19;   /* py = 20..27 */
    g_ppu_oam[0 * 4 + 1] = 0x05;
    g_ppu_oam[0 * 4 + 2] = 0x00; /* front priority */
    g_oam_x16[0] = -24;          /* fb_x = 85 - 24 = 61 (inside left margin, wx = 488 in [0, 768)) */
    fill_fb(s_fb, 426, 240, SENTINEL);
    CHECK(kirby_widescreen_render(s_fb, 426, 240, 85, NULL, NULL) == 1, "World 8 phase 3 (scroll_x=512) renders");
    CHECK(s_fb[16 * 426 + 10] == g_nes_palette[0x2A], "World 8 phase 3 left margin reads NT1");
    CHECK(s_fb[16 * 426 + 85 + 256 + 10] == g_nes_palette[0x2A], "World 8 phase 3 right ext tiles NT1 cols 8..29");
    CHECK(s_fb[22 * 426 + 61] == g_nes_palette[0x16], "World 8 renders margin sprite via OAM sidecar");

    /* Phase 3 screenshake: negative vertical shake (scroll_y = 254 -> neg_top = 2) +
     * horizontal shake past 512 (scroll_x = 514 -> repaints native sx=254..255 from right ext). */
    g_ram[0xDD] = 0x02; g_ram[0xDE] = 0x02; /* scroll_x = 514 */
    g_ppuscroll_y = 254;                    /* neg_top = 2 */
    g_ppu_oam[0 * 4 + 0] = 0xFF;            /* hide sprite */
    fill_fb(s_fb, 426, 240, SENTINEL);
    CHECK(kirby_widescreen_render(s_fb, 426, 240, 85, NULL, NULL) == 1, "World 8 screenshake renders");
    /* sky_color = pal 0 ci2 = 0x2A; top 2 scanlines must be sky_color across margins AND center */
    CHECK(s_fb[0 * 426 + 10] == g_nes_palette[0x2A] && s_fb[1 * 426 + 85 + 100] == g_nes_palette[0x2A],
          "World 8 negative vertical shake masks top neg_top rows with sky_color across margins and center");
    /* sx = 254..255 (fb_x = 339..340) repainted from right ext (0x55 -> 0x2A), sx = 253 untouched */
    CHECK(s_fb[16 * 426 + 85 + 254] == g_nes_palette[0x2A] && s_fb[16 * 426 + 85 + 253] == SENTINEL,
          "World 8 +2px horizontal shake repaints wrapped wx>=768 columns inside native right edge");

    /* PRG bank 0x36 HAL LZ77 pre-decompression path (when NT0 still has Screen 0 and $68C8 is empty) */
    static uint8_t fake_prg[9 * 0x2000];
    memset(fake_prg, 0, sizeof(fake_prg));
    static const uint8_t k_sig[8] = { 0xA9, 0x5E, 0x85, 0x16, 0xA9, 0xA8, 0x85, 0x17 };
    memcpy(fake_prg + 0x0794, k_sig, 8);
    /* Encode a valid 1024-byte Screen 2 stream at +$085E:
     *  - 768 bytes of 0x66 (extended RLE cmd 1: (0xE0 | (1<<2) | 2)=0xE6, 0xFF -> len 768, byte 0x66)
     *  - 1 literal 0x68 (row 24 col 0)
     *  - 30 bytes of 0x66 (RLE cmd 1: 0x20 | 29 = 0x3D, byte 0x66)
     *  - 1 literal 0x78 (row 24 col 31)
     *  - 160 bytes of 0x66 (extended RLE cmd 1: 0xE4, 159 = 0x9F, byte 0x66)
     *  - 64 bytes of 0x00 (extended RLE cmd 1: 0xE4, 63 = 0x3F, byte 0x00 -> pal 0 attr)
     *  - 0xFF terminator (total = 768 + 1 + 30 + 1 + 160 + 64 = 1024) */
    static const uint8_t k_lz[] = {
        0xE6, 0xFF, 0x66,
        0x00, 0x68,
        0x3D, 0x66,
        0x00, 0x78,
        0xE4, 0x9F, 0x66,
        0xE4, 0x3F, 0x00,
        0xFF
    };
    memcpy(fake_prg + 0x085E, k_lz, sizeof(k_lz));
    s_fake_mapper_type = 4;
    s_fake_fixed_bank = fake_prg + 8 * 0x2000;
    /* Put Screen 0 back in NT0, clear $68C8, scroll_x = 200 -> right margin wx = 456..540 crosses 512! */
    memset(g_ppu_nt, 0x02, 0x400);
    g_ppu_nt[2 * 32 + 4] = 0xA0;
    for (int c = 0; c < 32; c++) g_ppu_nt[5 * 32 + c] = 0xB3;
    memset(g_sram + (0x68C8 - 0x6000), 0, 1024);
    g_ram[0x44] = 0xC0;
    g_ram[0xDD] = 200; g_ram[0xDE] = 0;
    g_ppuscroll_y = 0;
    fill_fb(s_fb, 426, 240, SENTINEL);
    CHECK(kirby_widescreen_render(s_fb, 426, 240, 85, NULL, NULL) == 1, "World 8 PRG pre-decompress renders");
    /* fb_x = 85 + 320 = 405 -> sx = 320 -> wx = 520 (Screen 2 col 1, tile 0x66 -> pal 0 ci3 = 0x30) */
    CHECK(s_fb[16 * 426 + 405] == g_nes_palette[0x30],
          "World 8 pre-decompresses Screen 2 from PRG bank 0x36 before $A794 runs");
    s_fake_fixed_bank = NULL;
}

/* 9c. Facility explanations (Arena, Warp Star Station, Museum) & Extra Game Congrats */
static void test_facility_explanations_and_extra_game_congrats(void) {
    /* Facility explanation ($FF/$DB/$62/$63): Arena / Warp Star Station / Museum */
    reset_env();
    g_ram[0x0180] = 0x00; g_ram[0x051E] = 0x00; g_ram[0x055F] = 0x00; /* stale hub room ID */
    g_ram[0x44] = 0xFF; g_ram[0x45] = 0xDB; g_ram[0x46] = 0x62; g_ram[0x47] = 0x63;
    g_render_irq_fired = 0;
    kirby_widescreen_set_oob_style(KIRBY_OOB_STYLE_OFF);

    /* Populate cols 0..3 with distinct tiles in NT0 (pal 0):
     * col 0 = 0xFC (ci=1 -> pal0[1]=0x16), col 1 = 0x8B (ci=2 -> pal0[2]=0x2A),
     * col 2 = 0x9B (ci=3 -> pal0[3]=0x30), col 3 = 0xAB (ci=2 -> pal0[2]=0x2A) */
    make_solid_tile(0x0000, 0xFC, 1);
    make_solid_tile(0x0000, 0x8B, 2);
    make_solid_tile(0x0000, 0x9B, 3);
    make_solid_tile(0x0000, 0xAB, 2);
    for (int r = 0; r < 30; r++) {
        g_ppu_nt[r * 32 + 0] = 0xFC;
        g_ppu_nt[r * 32 + 1] = 0x8B;
        g_ppu_nt[r * 32 + 2] = 0x9B;
        g_ppu_nt[r * 32 + 3] = 0xAB;
    }

    /* With g_ppumask = 0x18 (!(play_mask & 0x02), exact hardware state inherited from hub):
     * sx=0..7 must be unclipped with col 0 (tile 0xFC -> 0x16), while sx >= 8 stays untouched. */
    g_ppumask = 0x18;
    const int widths[3] = { 426, 560, 854 };
    for (int i = 0; i < 3; i++) {
        int w = widths[i];
        int x0 = (w - 256) / 2;
        fill_fb(s_fb, w, 240, SENTINEL);
        CHECK(kirby_widescreen_render(s_fb, w, 240, x0, NULL, NULL) == 1,
              "Facility explanation WS renders across aspects");
        /* tile_x = -1 (fb_x = x0 - 4) -> u = 3 -> tile 0xAB -> 0x2A */
        CHECK(s_fb[40 * w + (x0 - 4)] == g_nes_palette[0x2A],
              "Facility explanation left margin wraps periodic col 3 at tile_x=-1");
        /* tile_x = 32 (fb_x = x0 + 256) -> u = 0 -> tile 0xFC -> 0x16 */
        CHECK(s_fb[40 * w + (x0 + 256)] == g_nes_palette[0x16],
              "Facility explanation right margin wraps periodic col 0 at tile_x=32");
        /* Leftmost 8px unclip when !(g_ppumask & 0x02): sx=0..7 repainted with tile 0xFC (0x16) */
        CHECK(s_fb[40 * w + x0] == g_nes_palette[0x16] &&
              s_fb[40 * w + x0 + 7] == g_nes_palette[0x16],
              "Facility explanation unclips sx=0..7 when PPUMASK bit 1 is 0");
        CHECK(s_fb[40 * w + x0 + 8] == SENTINEL && s_fb[120 * w + x0 + 128] == SENTINEL,
              "Facility explanation preserves native center sx>=8");
    }

    /* When g_ppumask = 0x1E (bit 1 set, e.g. subgame explanations), sx=0..7 must stay untouched */
    g_ppumask = 0x1E;
    fill_fb(s_fb, 426, 240, SENTINEL);
    CHECK(kirby_widescreen_render(s_fb, 426, 240, 85, NULL, NULL) == 1,
          "Facility explanation renders with PPUMASK bit 1 set");
    CHECK(s_fb[40 * 426 + 85] == SENTINEL, "PPUMASK bit 1 set leaves native sx=0..7 untouched");

    /* False-positive guards for facility explanations */
    g_ppumask = 0x00;
    CHECK(kirby_widescreen_render(s_fb, 426, 240, 85, NULL, NULL) == 0,
          "Facility explanation rejected when BG off");
    g_ppumask = 0x18;
    g_ram[0x051E] = 0x01;
    CHECK(kirby_widescreen_render(s_fb, 426, 240, 85, NULL, NULL) == 0,
          "Facility explanation rejected when bg_mode != 0");
    g_ram[0x051E] = 0x00;
    g_ram[0x0180] = 0x01;
    g_ram[0x055F] = 0xFF;
    CHECK(kirby_widescreen_render(s_fb, 426, 240, 85, NULL, NULL) == 0,
          "Facility explanation rejected when irq_mode != 0");

    /* Extra Game Unlock ("CONGRATULATIONS", $05/$DB/$80/$81) */
    reset_env();
    g_ram[0x0180] = 0x00; g_ram[0x051E] = 0x00; g_ram[0x055F] = 0x00; /* stale hub room ID */
    g_ram[0x44] = 0x05; g_ram[0x45] = 0xDB; g_ram[0x46] = 0x80; g_ram[0x47] = 0x81;
    g_ppumask = 0x18;
    g_ppu_pal[0] = 0x20; /* pure white backdrop */
    g_render_irq_fired = 0;
    kirby_widescreen_set_oob_style(KIRBY_OOB_STYLE_OFF);

    for (int i = 0; i < 3; i++) {
        int w = widths[i];
        int x0 = (w - 256) / 2;
        fill_fb(s_fb, w, 240, SENTINEL);
        CHECK(kirby_widescreen_render(s_fb, w, 240, x0, NULL, NULL) == 1,
              "Extra Game Congrats WS renders across aspects");
        CHECK(s_fb[0 * w + 0] == g_nes_palette[0x20] &&
              s_fb[239 * w + (w - 1)] == g_nes_palette[0x20],
              "Extra Game Congrats fills both margins with live backdrop pal[0]");
        CHECK(s_fb[120 * w + x0 + 128] == SENTINEL,
              "Extra Game Congrats preserves native 256x240 center");
    }

    /* Live fade tracking: updating g_ppu_pal[0] immediately updates margins */
    g_ppu_pal[0] = 0x00;
    fill_fb(s_fb, 426, 240, SENTINEL);
    CHECK(kirby_widescreen_render(s_fb, 426, 240, 85, NULL, NULL) == 1,
          "Extra Game Congrats renders during fade");
    CHECK(s_fb[120 * 426 + 0] == g_nes_palette[0x00] &&
          s_fb[120 * 426 + 425] == g_nes_palette[0x00],
          "Extra Game Congrats follows live g_ppu_pal[0] during fade-in/out");

    /* False-positive guards for Extra Game Congrats */
    g_ppumask = 0x00;
    CHECK(kirby_widescreen_render(s_fb, 426, 240, 85, NULL, NULL) == 0,
          "Extra Game Congrats rejected when BG off");
    g_ppumask = 0x18;
    g_ram[0x051E] = 0x01;
    CHECK(kirby_widescreen_render(s_fb, 426, 240, 85, NULL, NULL) == 0,
          "Extra Game Congrats rejected when bg_mode != 0");
}

/* 10. Mode switching & state isolation across frames */
static void test_mode_switching_and_reset(void) {
    reset_env();
    s_reflections_on = 1;
    g_ram[0xDD] = 0x00; g_ram[0xDE] = 0x01;
    KirbyWsBgSnapshot snap;

    /* Frame 1: 16:9 with reflections ON */
    g_frame_count++;
    CHECK(kirby_widescreen_render(s_fb, 426, 240, 85, NULL, NULL) == 1, "switch frame 1 (16:9)");
    CHECK(kirby_widescreen_get_bg_snapshot(&snap) == 1 && snap.left_end == 101 && snap.bg_color != NULL,
          "frame 1 snapshot 16:9 + bg_color");

    /* Frame 2: drop to 256-wide with clean_scrolling OFF -> returns 0, snapshot stale for new frame */
    g_frame_count++;
    kirby_clean_scrolling_set_enabled(0);
    CHECK(kirby_widescreen_render(s_fb, 256, 240, 0, NULL, NULL) == 0, "switch frame 2 (stock 256)");
    CHECK(kirby_widescreen_get_bg_snapshot(&snap) == 0, "snapshot invalid on unrendered stock frame");

    /* Frame 3: back to 21:9 with reflections OFF -> bg_color NULL (must not read stale frame 1 colors!) */
    g_frame_count++;
    s_reflections_on = 0;
    kirby_clean_scrolling_set_enabled(1);
    CHECK(kirby_widescreen_render(s_fb, 560, 240, 152, NULL, NULL) == 1, "switch frame 3 (21:9)");
    CHECK(kirby_widescreen_get_bg_snapshot(&snap) == 1 && snap.left_end == 168 && snap.bg_color == NULL,
          "frame 3 snapshot 21:9 without stale bg_color");
}

int main(void) {
    test_accessors_and_parsers();
    test_viewport_and_gating();
    test_oob_margin_styles();
    test_hud_expansion();
    test_epoch_packing_and_wraparound();
    test_color_recording_gating();
    test_scroll_and_seam_edge_cases();
    test_margin_sprites();
    test_special_screens_and_parallax_irq();
    test_game_over_and_world_intros();
    test_facility_explanations_and_extra_game_congrats();
    test_mode_switching_and_reset();

    if (s_fails == 0) {
        printf("[test_widescreen_renderer] PASS (%d/%d checks)\n", s_checks, s_checks);
        return 0;
    }
    fprintf(stderr, "[test_widescreen_renderer] FAIL (%d failed of %d checks)\n", s_fails, s_checks);
    return 1;
}
