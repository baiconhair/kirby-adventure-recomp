#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "kirby_env_effects.h"
#include "kirby_widescreen_renderer.h"
#include "nes_video.h"

/* Minimal runtime stubs for standalone unit testing of kirby_env_effects.c */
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

static uint8_t  s_bg_opq[240 * 426];
static uint32_t s_bg_col[240 * 426];
static int      s_bg_snap_w = 256;
static int      s_use_bg_snap = 1;

static uint16_t s_ws_opq[240][NES_MAX_RENDER_WIDTH];
static uint32_t s_ws_col[240][NES_MAX_RENDER_WIDTH];
static int      s_ws_active = 0;
static int      s_ws_left_end = 0;
static int      s_ws_right_start = 426;

int mapper_get_mirroring(void) { return 3; }

const uint8_t *ppu_renderer_get_bg_opaque_snapshot(int *out_width) {
    if (!s_use_bg_snap) {
        if (out_width) *out_width = 0;
        return NULL;
    }
    if (out_width) *out_width = s_bg_snap_w;
    return s_bg_opq;
}

const uint32_t *ppu_renderer_get_bg_color_snapshot(int *out_width) {
    if (!s_use_bg_snap) {
        if (out_width) *out_width = 0;
        return NULL;
    }
    if (out_width) *out_width = s_bg_snap_w;
    return s_bg_col;
}

int kirby_widescreen_get_bg_snapshot(KirbyWsBgSnapshot *out) {
    if (!s_ws_active || !out) return 0;
    out->bg_opaque   = &s_ws_opq[0][0];
    out->bg_color    = &s_ws_col[0][0];
    out->stride      = NES_MAX_RENDER_WIDTH;
    out->epoch       = 2;
    out->left_end    = s_ws_left_end;
    out->right_start = s_ws_right_start;
    return 1;
}

#define COLOR_SKY_DAY   0xFF4C9AECu  /* pal 0x21 */
#define COLOR_SKY_BLK   0xFF000000u  /* pal 0x0F */
#define COLOR_SKY_TWIL  0xFFB062ECu  /* pal 0x23 */
#define COLOR_TERRAIN   0xFF084CC4u  /* opaque non-black BG */
#define COLOR_OUTLINE   0xFF000000u  /* crisp black pixel-art outline */
#define COLOR_SPRITE    0xFFEC58B4u  /* pink Kirby sprite sentinel */
#define COLOR_HUD       0xFF123456u  /* HUD sentinel */

static void setup_base_room(uint16_t room_id, uint8_t cset, uint8_t pal_id,
                            uint8_t bg0_nes_idx, uint8_t num_screens) {
    memset(g_ram, 0, sizeof(g_ram));
    memset(g_sram, 0, sizeof(g_sram));
    memset(g_chr_ram, 0, sizeof(g_chr_ram));
    memset(g_ppu_oam, 0xFF, sizeof(g_ppu_oam));
    memset(g_ppu_pal, 0x0F, sizeof(g_ppu_pal));
    memset(s_bg_opq, 0, sizeof(s_bg_opq));
    memset(s_bg_col, 0, sizeof(s_bg_col));
    memset(s_ws_opq, 0, sizeof(s_ws_opq));
    memset(s_ws_col, 0, sizeof(s_ws_col));
    s_bg_snap_w = 256;
    s_use_bg_snap = 1;
    s_ws_active = 0;

    g_ram[0x055E] = (uint8_t)(room_id & 0xFFu);
    g_ram[0x055F] = (uint8_t)(room_id >> 8);
    g_ram[0x051E] = 0x00; /* normal stage bg_mode */
    g_ram[0x0180] = 0x01; /* stage IRQ active */
    g_ram[0x05FB] = 0x00; /* active gameplay */

    g_ppuctrl = 0x00;
    g_ppumask = 0x1E;
    g_render_irq_fired = 1;
    g_render_irq_scanline = 175; /* hud_split_y = 176 */
    g_render_irq_ppuctrl_before = 0x00;
    g_render_irq_ppumask_before = 0x1E;
    g_frame_count = 1;

    /* Bright HUD (row 3) and Kirby sprite palette (row 3). */
    g_ppu_pal[0]  = bg0_nes_idx;
    g_ppu_pal[13] = 0x37;
    g_ppu_pal[14] = 0x27;
    g_ppu_pal[15] = 0x07;
    g_ppu_pal[17] = 0x35;
    g_ppu_pal[18] = 0x25;
    g_ppu_pal[19] = 0x0F;

    g_sram[0x67EE - 0x6000] = num_screens;
    g_sram[0x67ED - 0x6000] = num_screens;
    g_sram[0x67EF - 0x6000] = 0;
    g_sram[0x67F0 - 0x6000] = cset;
    g_sram[0x67F1 - 0x6000] = pal_id;

    for (uint8_t s = 0; s < num_screens; s++) {
        g_sram[0x67F6 - 0x6000 + s] = s;
    }

    /* Default metatile 0 = dry open air (prop 0xFF). */
    g_sram[0x7F00 - 0x6000 + 0] = 0xFF;

    kirby_env_effects_init();
    kirby_env_effects_set_enabled(1);
}

static void fill_scene(uint32_t *fb, int w, int h, uint32_t sky_col, int hud_y) {
    for (int y = 0; y < h; y++) {
        uint32_t c = (y < hud_y) ? sky_col : COLOR_HUD;
        for (int x = 0; x < w; x++) {
            fb[(size_t)y * (size_t)w + (size_t)x] = c;
            if (x < s_bg_snap_w && y < hud_y) {
                s_bg_opq[(size_t)y * (size_t)s_bg_snap_w + (size_t)x] = 0;
                s_bg_col[(size_t)y * (size_t)s_bg_snap_w + (size_t)x] = sky_col;
            }
        }
    }
}

static int assert_true(int cond, const char *msg) {
    if (!cond) {
        fprintf(stderr, "FAIL: %s\n", msg);
        return 0;
    }
    return 1;
}

static int check_hud_untouched(const uint32_t *fb, int w, int hud_y) {
    for (int y = hud_y; y < 240; y++) {
        for (int x = 0; x < w; x++) {
            if (fb[(size_t)y * (size_t)w + (size_t)x] != COLOR_HUD) return 0;
        }
    }
    return 1;
}

int main(void) {
    static uint32_t fb[240 * 426];
    static uint32_t fb_copy[240 * 426];
    int ok = 1;

    /* 1. Default disabled state & zero-cost fast-path */
    kirby_env_effects_init();
    ok &= assert_true(kirby_env_effects_is_enabled() == 0, "disabled by default");
    setup_base_room(0x0048, 0x0C, 0x00, 0x21, 1);
    kirby_env_effects_set_enabled(0);
    fill_scene(fb, 256, 240, COLOR_SKY_DAY, 176);
    memcpy(fb_copy, fb, 256 * 240 * sizeof(uint32_t));
    kirby_env_effects_render(fb, 256, 240, 0);
    ok &= assert_true(kirby_env_effects_rendered_pixels() == 0, "disabled renders 0 pixels");
    ok &= assert_true(kirby_env_effects_active_mask() == KIRBY_ENV_FX_NONE, "disabled mask is NONE");
    ok &= assert_true(memcmp(fb, fb_copy, 256 * 240 * sizeof(uint32_t)) == 0, "disabled writes zero pixels");

    /* 2. Effect 1: Air wind currents (props 0x01..0x0C) */
    setup_base_room(0x00FC, 0x11, 0x00, 0x21, 1);
    g_sram[0x7F00 - 0x6000 + 1] = 0x05; /* RIGHT medium air wind */
    g_sram[0x7F00 - 0x6000 + 2] = 0x03; /* UP fast air wind */
    g_sram[0x7F00 - 0x6000 + 3] = 0x09; /* DOWN fast air wind */
    g_sram[0x7F00 - 0x6000 + 4] = 0x0B; /* LEFT medium air wind */
    for (int mr = 1; mr < 10; mr++) {
        for (int mc = 2; mc < 14; mc++) {
            uint8_t mid = (uint8_t)(1 + ((mc + mr) & 3));
            g_sram[0x68C8 - 0x6000 + mr * 16 + mc] = mid;
        }
    }
    fill_scene(fb, 256, 240, COLOR_SKY_DAY, 176);
    /* Place an opaque terrain block and a sprite inside the wind zone to verify protection. */
    for (int y = 32; y < 48; y++) {
        for (int x = 48; x < 64; x++) {
            fb[y * 256 + x] = COLOR_TERRAIN;
            s_bg_opq[y * 256 + x] = 1;
            s_bg_col[y * 256 + x] = COLOR_TERRAIN;
        }
    }
    for (int y = 64; y < 80; y++) {
        for (int x = 80; x < 96; x++) {
            fb[y * 256 + x] = COLOR_SPRITE; /* sprite over transparent sky */
        }
    }
    kirby_env_effects_render(fb, 256, 240, 0);
    ok &= assert_true(kirby_env_effects_active_mask() == KIRBY_ENV_FX_WIND_CURRENT,
                      "air wind room activates ONLY WIND_CURRENT");
    ok &= assert_true(kirby_env_effects_rendered_pixels() > 0, "air wind renders streaks");
    ok &= assert_true(check_hud_untouched(fb, 256, 176), "air wind preserves HUD");
    {
        int intact = 1;
        for (int y = 32; y < 48; y++)
            for (int x = 48; x < 64; x++)
                if (fb[y * 256 + x] != COLOR_TERRAIN) intact = 0;
        for (int y = 64; y < 80; y++)
            for (int x = 80; x < 96; x++)
                if (fb[y * 256 + x] != COLOR_SPRITE) intact = 0;
        ok &= assert_true(intact, "air wind preserves opaque BG terrain and sprites");
    }

    /* 3. Effect 1 + 2: Underwater currents (0x31..0x3C) + bubbles & caustics (col & 0x80) */
    setup_base_room(0x0125, 0x0E, 0x00, 0x01, 1);
    g_sram[0x7F00 - 0x6000 + 1] = 0x30; /* open water (col=0xA0) */
    g_sram[0x7F00 - 0x6000 + 2] = 0x35; /* underwater RIGHT current (col=0xA0) */
    g_sram[0x7F00 - 0x6000 + 3] = 0x3D; /* submerged solid block (col=0x82) */
    g_sram[0x7F00 - 0x6000 + 4] = 0x58; /* submerged door (excluded!) */
    /* Rows 0..2 = dry air (y=0..47); Rows 3..10 = water (surface at y=48); Row 4 mc=14..15 = submerged door */
    for (int mr = 3; mr < 11; mr++) {
        for (int mc = 0; mc < 16; mc++) {
            uint8_t mid = (mc < 8) ? 2 : 1;
            if (mr == 4 && mc >= 10 && mc <= 13) mid = 3; /* opaque submerged terrain for caustics */
            if (mr == 4 && mc >= 14) mid = 4;             /* submerged door excluded */
            g_sram[0x68C8 - 0x6000 + mr * 16 + mc] = mid;
        }
    }
    /* Kirby swimming underwater at (120, 100) */
    g_ram[0x05F7] = 1;
    g_sram[0x6128 - 0x6000 + 1] = 0x01;
    g_sram[0x6074 - 0x6000 + 1] = 120;
    g_sram[0x6098 - 0x6000 + 1] = 100;

    fill_scene(fb, 256, 240, g_nes_palette[0x01], 176);
    /* Mark opaque underwater terrain at mr=4, mc=10..13 (y=64..79, x=160..223) with a #000000 outline row */
    for (int y = 64; y < 80; y++) {
        for (int x = 160; x < 224; x++) {
            uint32_t c = (y == 64) ? COLOR_OUTLINE : COLOR_TERRAIN;
            fb[y * 256 + x] = c;
            s_bg_opq[y * 256 + x] = 1;
            s_bg_col[y * 256 + x] = c;
        }
    }
    /* Mark submerged door at y=64..79, x=224..255 */
    for (int y = 64; y < 80; y++) {
        for (int x = 224; x < 256; x++) {
            fb[y * 256 + x] = COLOR_TERRAIN;
            s_bg_opq[y * 256 + x] = 1;
            s_bg_col[y * 256 + x] = COLOR_TERRAIN;
        }
    }
    kirby_env_effects_render(fb, 256, 240, 0);
    ok &= assert_true(kirby_env_effects_active_mask() == (KIRBY_ENV_FX_WIND_CURRENT | KIRBY_ENV_FX_WATER_CAUSTIC),
                      "underwater current room activates WIND_CURRENT | WATER_CAUSTIC");
    ok &= assert_true(kirby_env_effects_rendered_pixels() > 0, "underwater room renders currents/caustics/bubbles");
    ok &= assert_true(check_hud_untouched(fb, 256, 176), "underwater effects preserve HUD");
    {
        int dry_clean = 1, outline_clean = 1, door_clean = 1, caustic_hit = 0;
        for (int y = 0; y < 48; y++)
            for (int x = 0; x < 256; x++)
                if (fb[y * 256 + x] != g_nes_palette[0x01]) dry_clean = 0;
        for (int x = 160; x < 224; x++)
            if (fb[64 * 256 + x] != COLOR_OUTLINE) outline_clean = 0;
        for (int y = 65; y < 80; y++)
            for (int x = 160; x < 224; x++)
                if (fb[y * 256 + x] != COLOR_TERRAIN) caustic_hit = 1;
        for (int y = 64; y < 80; y++)
            for (int x = 224; x < 256; x++)
                if (fb[y * 256 + x] != COLOR_TERRAIN) door_clean = 0;
        ok &= assert_true(dry_clean, "dry air above water surface is untouched");
        ok &= assert_true(outline_clean, "underwater caustics preserve #000000 outlines");
        ok &= assert_true(caustic_hit, "underwater caustics subtly illuminate opaque submerged terrain");
        ok &= assert_true(door_clean, "submerged door (prop 0x58) is excluded from caustics/bubbles");
    }

    /* 4. Effect 3A: Outdoor snowfall (cset == 0x0C, pal != 0x0D, even with real ROM $058F == 0xFC) */
    setup_base_room(0x0048, 0x0C, 0x00, 0x21, 1);
    g_ram[0x058F] = 0xFC; /* bank09 $A040 initializes $058F = 0xFC on every room load */
    fill_scene(fb, 256, 240, COLOR_SKY_DAY, 176);
    /* Ground platform at y=128..175 */
    for (int y = 128; y < 176; y++) {
        for (int x = 0; x < 256; x++) {
            fb[y * 256 + x] = COLOR_TERRAIN;
            s_bg_opq[y * 256 + x] = 1;
            s_bg_col[y * 256 + x] = COLOR_TERRAIN;
        }
    }
    kirby_env_effects_render(fb, 256, 240, 0);
    ok &= assert_true(kirby_env_effects_active_mask() == KIRBY_ENV_FX_SNOWFALL,
                      "cset=0x0C outdoor snow activates ONLY SNOWFALL");
    ok &= assert_true(kirby_env_effects_rendered_pixels() > 0, "snowfall renders flakes");
    ok &= assert_true(check_hud_untouched(fb, 256, 176), "snowfall preserves HUD");
    {
        int ground_clean = 1;
        for (int y = 128; y < 176; y++)
            for (int x = 0; x < 256; x++)
                if (fb[y * 256 + x] != COLOR_TERRAIN) ground_clean = 0;
        ok &= assert_true(ground_clean, "snowfall never overwrites opaque terrain");
    }

    /* 5. Effect 3A + 3B: Outdoor snow + aurora room (cset == 0x0C, pal == 0x0D, $058F == 1) */
    setup_base_room(0x005C, 0x0C, 0x0D, 0x01, 1);
    g_ram[0x058F] = 1;
    fill_scene(fb, 256, 240, g_nes_palette[0x01], 176);
    kirby_env_effects_render(fb, 256, 240, 0);
    ok &= assert_true(kirby_env_effects_active_mask() == (KIRBY_ENV_FX_SNOWFALL | KIRBY_ENV_FX_ICE_AURORA),
                      "cset=0x0C pal=0x0D activates SNOWFALL | ICE_AURORA");
    ok &= assert_true(kirby_env_effects_rendered_pixels() > 0, "snow+aurora renders pixels");

    /* 6. Effect 3B: Ice crystal cavern (cset == 0x0D + col & 0x40 ice tiles) */
    setup_base_room(0x0061, 0x0D, 0x0D, 0x0F, 1);
    g_ram[0x058F] = 1;
    g_sram[0x7F00 - 0x6000 + 1] = 0x60; /* solid ice (col=0x42, bit 6 set) */
    for (int mr = 6; mr < 11; mr++)
        for (int mc = 0; mc < 16; mc++)
            g_sram[0x68C8 - 0x6000 + mr * 16 + mc] = 1;
    fill_scene(fb, 256, 240, COLOR_SKY_BLK, 176);
    for (int y = 96; y < 176; y++) {
        for (int x = 0; x < 256; x++) {
            fb[y * 256 + x] = COLOR_TERRAIN;
            s_bg_opq[y * 256 + x] = 1;
            s_bg_col[y * 256 + x] = COLOR_TERRAIN;
        }
    }
    int ice_sparkle_seen = 0;
    for (uint64_t f = 1; f <= 112; f++) {
        g_frame_count = f;
        fill_scene(fb, 256, 240, COLOR_SKY_BLK, 176);
        for (int y = 96; y < 176; y++) {
            for (int x = 0; x < 256; x++) {
                fb[y * 256 + x] = COLOR_TERRAIN;
                s_bg_opq[y * 256 + x] = 1;
                s_bg_col[y * 256 + x] = COLOR_TERRAIN;
            }
        }
        kirby_env_effects_render(fb, 256, 240, 0);
        for (int y = 96; y < 176 && !ice_sparkle_seen; y++)
            for (int x = 0; x < 256; x++)
                if (fb[y * 256 + x] != COLOR_TERRAIN) { ice_sparkle_seen = 1; break; }
    }
    ok &= assert_true(kirby_env_effects_active_mask() == KIRBY_ENV_FX_ICE_AURORA,
                      "cset=0x0D crystal cavern activates ONLY ICE_AURORA");
    ok &= assert_true(ice_sparkle_seen, "ice crystal cavern emits sparkles on opaque ice tiles");

    /* 7. Effect 4: Night/Space Starfield Twinkle (cset 0x19, 0x1A, 0x36 + Fountain 0x000E/12/13) */
    const uint8_t star_csets[3] = { 0x19, 0x1A, 0x36 };
    const uint16_t star_rooms[3] = { 0x0007, 0x0090, 0x001E };
    for (int i = 0; i < 3; i++) {
        setup_base_room(star_rooms[i], star_csets[i], 0x00, 0x0F, 1);
        fill_scene(fb, 256, 240, COLOR_SKY_BLK, 176);
        kirby_env_effects_render(fb, 256, 240, 0);
        ok &= assert_true(kirby_env_effects_active_mask() == KIRBY_ENV_FX_STARFIELD,
                          "starry night cset activates STARFIELD");
        ok &= assert_true(kirby_env_effects_rendered_pixels() > 0, "starry night renders stars");
        ok &= assert_true(check_hud_untouched(fb, 256, 176), "starry night preserves HUD");
    }

    /* Fountain of Dreams rooms (0x000E, 0x0012, 0x0013) with twilight sky (bg0=0x23) */
    const uint16_t fountain_rooms[3] = { 0x000E, 0x0012, 0x0013 };
    for (int i = 0; i < 3; i++) {
        setup_base_room(fountain_rooms[i], 0x05, 0x00, 0x23, 1);
        fill_scene(fb, 256, 240, COLOR_SKY_TWIL, 176);
        kirby_env_effects_render(fb, 256, 240, 0);
        ok &= assert_true(kirby_env_effects_active_mask() == KIRBY_ENV_FX_STARFIELD,
                          "Fountain room activates STARFIELD over twilight sky");
        ok &= assert_true(kirby_env_effects_rendered_pixels() > 0, "Fountain room renders stars");
    }

    /* Non-black sky in cset 0x19 does NOT activate starfield */
    setup_base_room(0x0007, 0x19, 0x00, 0x21, 1);
    fill_scene(fb, 256, 240, COLOR_SKY_DAY, 176);
    kirby_env_effects_render(fb, 256, 240, 0);
    ok &= assert_true(kirby_env_effects_active_mask() == KIRBY_ENV_FX_NONE &&
                      kirby_env_effects_rendered_pixels() == 0,
                      "non-black sky in cset=0x19 does not draw stars");

    /* 8. EXPLICIT NEGATIVE TESTS: Caves, Dark rooms, Monochrome, Credits, Pause, Title, Cutscene, Fade */
    /* 8a. Indoor caves with black backdrop (bg0 = 0x0F): 0 false positives! */
    const uint8_t cave_csets[5] = { 0x01, 0x02, 0x03, 0x0E, 0x0F };
    for (int i = 0; i < 5; i++) {
        setup_base_room(0x0030, cave_csets[i], 0x00, 0x0F, 1);
        fill_scene(fb, 256, 240, COLOR_SKY_BLK, 176);
        kirby_env_effects_render(fb, 256, 240, 0);
        ok &= assert_true(kirby_env_effects_active_mask() == KIRBY_ENV_FX_NONE &&
                          kirby_env_effects_rendered_pixels() == 0,
                          "dry cave with black backdrop has ZERO false positives");
    }

    /* 8b. Dark rooms 0x00EA & 0x010D (cset 0x21, pal 0x84): 0 false positives! */
    const uint16_t dark_rooms[2] = { 0x00EA, 0x010D };
    for (int i = 0; i < 2; i++) {
        setup_base_room(dark_rooms[i], 0x21, 0x84, 0x0F, 3);
        fill_scene(fb, 256, 240, COLOR_SKY_BLK, 176);
        kirby_env_effects_render(fb, 256, 240, 0);
        ok &= assert_true(kirby_env_effects_active_mask() == KIRBY_ENV_FX_NONE &&
                          kirby_env_effects_rendered_pixels() == 0,
                          "dark room 0x00EA/0x010D has ZERO false positives");
    }

    /* 8c. Monochrome rooms 0x009A..0x00A2: suppressed even if water tiles exist */
    for (uint16_t r = 0x009A; r <= 0x00A2; r++) {
        setup_base_room(r, 0x0C, 0x00, 0x0F, 1);
        g_sram[0x7F00 - 0x6000 + 1] = 0x30;
        g_sram[0x68C8 - 0x6000 + 3 * 16 + 2] = 1;
        fill_scene(fb, 256, 240, COLOR_SKY_BLK, 176);
        kirby_env_effects_render(fb, 256, 240, 0);
        ok &= assert_true(kirby_env_effects_rendered_pixels() == 0,
                          "monochrome room 0x009A..0x00A2 suppressed");
    }

    /* 8d. Pause ($051E == 0x07), Title ($0180 == 0 / $055F == 0xFF), Cutscene ($05FB & 0x80), Fade-out */
    setup_base_room(0x0048, 0x0C, 0x00, 0x21, 1);
    g_ram[0x051E] = 0x07;
    fill_scene(fb, 256, 240, COLOR_SKY_DAY, 176);
    kirby_env_effects_render(fb, 256, 240, 0);
    ok &= assert_true(kirby_env_effects_rendered_pixels() == 0, "paused draws 0 pixels");

    setup_base_room(0x0048, 0x0C, 0x00, 0x21, 1);
    g_ram[0x0180] = 0x00;
    fill_scene(fb, 256, 240, COLOR_SKY_DAY, 176);
    kirby_env_effects_render(fb, 256, 240, 0);
    ok &= assert_true(kirby_env_effects_rendered_pixels() == 0, "title/subgame ($0180==0) draws 0 pixels");

    setup_base_room(0x0048, 0x0C, 0x00, 0x21, 1);
    g_ram[0x055F] = 0xFF;
    fill_scene(fb, 256, 240, COLOR_SKY_DAY, 176);
    kirby_env_effects_render(fb, 256, 240, 0);
    ok &= assert_true(kirby_env_effects_rendered_pixels() == 0, "unloaded room ($055F==0xFF) draws 0 pixels");

    setup_base_room(0x0048, 0x0C, 0x00, 0x21, 1);
    g_ram[0x05FB] = 0x80;
    fill_scene(fb, 256, 240, COLOR_SKY_DAY, 176);
    kirby_env_effects_render(fb, 256, 240, 0);
    ok &= assert_true(kirby_env_effects_rendered_pixels() == 0, "door transition/cutscene ($05FB&0x80) draws 0 pixels");

    setup_base_room(0x0048, 0x0C, 0x00, 0x21, 1);
    g_ppu_pal[13] = 0x17; g_ppu_pal[14] = 0x07; g_ppu_pal[15] = 0x0F;
    g_ppu_pal[17] = 0x15; g_ppu_pal[18] = 0x05; g_ppu_pal[19] = 0x0F;
    fill_scene(fb, 256, 240, COLOR_SKY_DAY, 176);
    kirby_env_effects_render(fb, 256, 240, 0);
    ok &= assert_true(kirby_env_effects_rendered_pixels() == 0, "fade-out draws 0 pixels");

    /* Credits (0x0011) & 1-screen IRQ parallax (irq_mode == 2, 3, 5) */
    setup_base_room(0x0011, 0x19, 0x00, 0x0F, 1);
    fill_scene(fb, 256, 240, COLOR_SKY_BLK, 176);
    kirby_env_effects_render(fb, 256, 240, 0);
    ok &= assert_true(kirby_env_effects_rendered_pixels() == 0, "Credits 0x0011 draws 0 pixels");

    setup_base_room(0x000F, 0x19, 0x00, 0x0F, 1);
    g_ram[0x0180] = 0x02;
    fill_scene(fb, 256, 240, COLOR_SKY_BLK, 176);
    kirby_env_effects_render(fb, 256, 240, 0);
    ok &= assert_true(kirby_env_effects_rendered_pixels() == 0, "1-screen IRQ parallax mode 2 draws 0 pixels");

    /* 9. 4:3 Left-8px BG Clipping */
    setup_base_room(0x0048, 0x0C, 0x00, 0x21, 1);
    g_render_irq_ppumask_before = 0x1C; /* bit 1 clear -> clip leftmost 8 BG cols in 4:3 */
    fill_scene(fb, 256, 240, COLOR_SKY_DAY, 176);
    kirby_env_effects_render(fb, 256, 240, 0);
    {
        int left8_clean = 1;
        for (int y = 0; y < 176; y++)
            for (int x = 0; x < 8; x++)
                if (fb[y * 256 + x] != COLOR_SKY_DAY) left8_clean = 0;
        ok &= assert_true(left8_clean, "4:3 leftmost-8px BG clip respected");
    }

    /* 10. 16:9 Widescreen Margin Rendering + World-Bounds Clipping */
    setup_base_room(0x0048, 0x0C, 0x00, 0x21, 2); /* 512px wide room */
    /* Camera at world_x = 40: room_left_fb = 85 - 40 = 45, room_right_fb = 85 + (512 - 40) = 557 (>426) */
    g_ram[0xDD] = 40;
    g_ram[0xDE] = 0;
    s_bg_snap_w = 256;
    s_ws_active = 1;
    s_ws_left_end = 85;
    s_ws_right_start = 341;
    fill_scene(fb, 426, 240, COLOR_SKY_DAY, 176);
    for (int y = 0; y < 176; y++) {
        for (int x = 0; x < 426; x++) {
            s_ws_opq[y][x] = 2; /* epoch 2, bit 0 = 0 (transparent sky) */
            s_ws_col[y][x] = COLOR_SKY_DAY;
        }
    }
    kirby_env_effects_render(fb, 426, 240, 85);
    {
        int oob_clean = 1;
        int left_margin_hit = 0;
        int right_margin_hit = 0;
        for (int y = 0; y < 176; y++) {
            for (int x = 0; x < 45; x++) {
                if (fb[y * 426 + x] != COLOR_SKY_DAY) oob_clean = 0;
            }
            for (int x = 45; x < 85; x++) {
                if (fb[y * 426 + x] != COLOR_SKY_DAY) left_margin_hit = 1;
            }
            for (int x = 341; x < 426; x++) {
                if (fb[y * 426 + x] != COLOR_SKY_DAY) right_margin_hit = 1;
            }
        }
        ok &= assert_true(oob_clean, "16:9 OOB left margin (wx < 0) untouched");
        ok &= assert_true(left_margin_hit, "16:9 valid left margin receives world-anchored snow");
        ok &= assert_true(right_margin_hit, "16:9 valid right margin receives world-anchored snow");
        ok &= assert_true(check_hud_untouched(fb, 426, 176), "16:9 HUD untouched");
    }

    /* 11. Same-Frame Idempotence, Determinism & Session Reset */
    setup_base_room(0x0007, 0x19, 0x00, 0x0F, 1);
    g_frame_count = 10;
    fill_scene(fb, 256, 240, COLOR_SKY_BLK, 176);
    kirby_env_effects_render(fb, 256, 240, 0);
    memcpy(fb_copy, fb, 256 * 240 * sizeof(uint32_t));
    /* Re-render same frame_count -> byte-identical */
    fill_scene(fb, 256, 240, COLOR_SKY_BLK, 176);
    kirby_env_effects_render(fb, 256, 240, 0);
    ok &= assert_true(memcmp(fb, fb_copy, 256 * 240 * sizeof(uint32_t)) == 0,
                      "same-frame render is byte-identical (idempotent)");

    /* Advance 5 frames, then call kirby_env_effects_init() (session reset):
     * must preserve s_enabled == 1 and replay frame 10 identically! */
    for (uint64_t f = 11; f <= 15; f++) {
        g_frame_count = f;
        fill_scene(fb, 256, 240, COLOR_SKY_BLK, 176);
        kirby_env_effects_render(fb, 256, 240, 0);
    }
    kirby_env_effects_init();
    ok &= assert_true(kirby_env_effects_is_enabled() == 1, "session reset preserves enabled state");
    g_frame_count = 10;
    fill_scene(fb, 256, 240, COLOR_SKY_BLK, 176);
    kirby_env_effects_render(fb, 256, 240, 0);
    ok &= assert_true(memcmp(fb, fb_copy, 256 * 240 * sizeof(uint32_t)) == 0,
                      "post-session-reset render is deterministic and byte-identical");

    /* 12. SRAM $7A00 upper-bound guard (sid == 22, mr == 11, mc >= 8) */
    setup_base_room(0x0030, 0x00, 0x00, 0x21, 1);
    g_sram[0x67F6 - 0x6000] = 22;
    g_sram[0x7F00 - 0x6000 + 4] = 0x30; /* water prop on metatile 4 */
    /* Place metatile 4 at $7A00..$7A07 (just past $68C8 + 22*192 + 184) */
    for (int i = 0; i < 8; i++) g_sram[0x7A00 - 0x6000 + i] = 4;
    fill_scene(fb, 256, 240, COLOR_SKY_DAY, 176);
    kirby_env_effects_render(fb, 256, 240, 0);
    ok &= assert_true(kirby_env_effects_active_mask() == KIRBY_ENV_FX_NONE &&
                      kirby_env_effects_rendered_pixels() == 0,
                      "sid=22 mr=11 mc>=8 guarded against $7A00 overrun");

    /* 13. Individual 5 sub-option toggles + master toggle preservation */
    kirby_env_effects_set_enabled(1);
    kirby_env_effects_set_sub_mask(KIRBY_ENV_FX_ALL);
    setup_base_room(0x005C, 0x0C, 0x0D, 0x01, 1);
    g_ram[0x058F] = 0xFC;
    kirby_env_effects_set_ice_aurora(0);
    fill_scene(fb, 256, 240, g_nes_palette[0x01], 176);
    kirby_env_effects_render(fb, 256, 240, 0);
    ok &= assert_true(kirby_env_effects_active_mask() == KIRBY_ENV_FX_SNOWFALL,
                      "disabling ice_aurora keeps snowfall active in 0x005C");
    kirby_env_effects_set_snowfall(0);
    fill_scene(fb, 256, 240, g_nes_palette[0x01], 176);
    kirby_env_effects_render(fb, 256, 240, 0);
    ok &= assert_true(kirby_env_effects_active_mask() == KIRBY_ENV_FX_NONE &&
                      kirby_env_effects_rendered_pixels() == 0,
                      "disabling both snowfall and ice_aurora draws 0 pixels");
    /* Turning all 5 sub-options off makes is_enabled() == 0 (fast-path) */
    kirby_env_effects_set_wind_currents(0);
    kirby_env_effects_set_water_caustics(0);
    kirby_env_effects_set_starfield(0);
    ok &= assert_true(kirby_env_effects_is_enabled() == 0,
                      "is_enabled() returns 0 when all 5 sub-options are off");
    /* Re-enable starfield only, toggle master off/on -> sub-mask preserved */
    kirby_env_effects_set_starfield(1);
    kirby_env_effects_set_enabled(0);
    ok &= assert_true(kirby_env_effects_is_enabled() == 0, "master off disables all");
    kirby_env_effects_set_enabled(1);
    ok &= assert_true(kirby_env_effects_is_enabled() == 1 &&
                      kirby_env_effects_get_starfield() == 1 &&
                      kirby_env_effects_get_snowfall() == 0 &&
                      kirby_env_effects_get_ice_aurora() == 0 &&
                      kirby_env_effects_get_wind_currents() == 0 &&
                      kirby_env_effects_get_water_caustics() == 0,
                      "master off/on preserves individual sub-option states");
    kirby_env_effects_set_sub_mask(KIRBY_ENV_FX_ALL);

    if (!ok) return 1;
    printf("PASS: test_env_effects (all checks passed)\n");
    return 0;
}
