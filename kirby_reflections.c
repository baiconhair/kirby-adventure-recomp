#include "kirby_reflections.h"
#include "kirby_widescreen_renderer.h"
#include "kirby_sprite_interpolator.h"
#include "kirby_room_state.h"
#include "nes_runtime.h"
#include "nes_video.h"
#include "mapper.h"
#include <math.h>
#include <stdint.h>
#include <string.h>

#define REFL_MAX_DEPTH       56
#define REFL_BG_ALPHA_MAX    112  /* ~44% at surface */
#define REFL_SPR_ALPHA_MAX   160  /* ~63% at surface */
#define REFL_TINT_SRC_W      220  /* ~86% reflected color */
#define REFL_TINT_BG_W       36   /* ~14% local water tint */
#define REFL_WAVE_CREST_SCAN 6
#define REFL_SIN_LUT_SIZE    256
#define REFL_MAX_GRID_COLS   64
#define REFL_MAX_GRID_ROWS   24

/* Submerged sprite opacity (~75% sprite / 25% local water pixel, /256 scale). */
#define WATER_TRANS_SPR_ALPHA 192

static int      s_enabled = 0;
static int      s_underwater_translucency_enabled = 0;
static int      s_refl_pixels_drawn_this_frame = 0;
static int      s_trans_pixels_drawn_this_frame = 0;
static float    s_sin_lut[REFL_SIN_LUT_SIZE];
static int      s_sin_lut_init = 0;

/* Epoch-tagged sprite raster layer (avoids per-frame memset). */
static uint32_t s_spr_color[240][NES_MAX_RENDER_WIDTH];
static uint8_t  s_spr_alpha[240][NES_MAX_RENDER_WIDTH];
static uint16_t s_spr_epoch_buf[240][NES_MAX_RENDER_WIDTH];
static uint16_t s_refl_epoch = 0;

/* Per-room water presence cache. */
static uint32_t s_cached_room_sig = 0;
static int      s_cached_room_valid = 0;
static int      s_cached_has_water = 0;

/* Authentic Kirby's Adventure Terrain Collision Table ($83D3 in 8KB PRG Bank 0x12).
 * Loaded by func_EF90 (LDA #$12 / JSR func_F025 -> MMC3 R6 = $8000..$9FFF).
 *   prop >= 0x7F -> open air (decoded as index 0x00 -> 0x20)
 *   bit 7 (0x80) -> submerged / water flag
 *   bits 0..4    -> surface/solid type (0x00 = open air / open water, 0x01 = thin platform, >= 0x02 = solid/slope)
 */
static const uint8_t s_kirby_terrain_table_b12[128] = {
    0x20, 0x20, 0x20, 0x20, 0x20, 0x20, 0x20, 0x20,
    0x20, 0x20, 0x20, 0x20, 0x20, 0x02, 0x22, 0x02,
    0x05, 0x06, 0x03, 0x03, 0x04, 0x04, 0x02, 0x02,
    0x02, 0x02, 0x02, 0x02, 0x09, 0x09, 0x0A, 0x0A,
    0x0B, 0x0C, 0x01, 0x21, 0x2E, 0x0F, 0x20, 0x2D,
    0x20, 0x20, 0x02, 0x02, 0x02, 0x02, 0x02, 0x02,
    0xA0, 0xA0, 0xA0, 0xA0, 0xA0, 0xA0, 0xA0, 0xA0,
    0xA0, 0xA0, 0xA0, 0xA0, 0xA0, 0x82, 0xA2, 0x82,
    0x85, 0x86, 0x83, 0x83, 0x84, 0x84, 0x82, 0x82,
    0x82, 0x82, 0x82, 0x82, 0x89, 0x89, 0x8A, 0x8A,
    0x8B, 0x8C, 0x81, 0xA1, 0xAE, 0x8F, 0xA0, 0xAD,
    0xA0, 0xA0, 0x82, 0x82, 0x82, 0x82, 0x82, 0x82,
    0x42, 0x62, 0x42, 0x45, 0x46, 0x43, 0x43, 0x44,
    0x44, 0x42, 0x42, 0x42, 0x42, 0x42, 0x42, 0x49,
    0x49, 0x4A, 0x4A, 0x4B, 0x4C, 0x41, 0x29, 0x30,
    0xA9, 0x0D, 0x0D, 0x0D, 0x0D, 0x0D, 0x0D, 0x80,
};

static inline uint8_t decode_terrain_col(uint8_t prop) {
    return s_kirby_terrain_table_b12[(prop >= 0x7F) ? 0x00 : prop];
}

/* Open water for reflections: submerged open-collision tiles, excluding
 * submerged doors (props 0x58/0x59) so reflections do not bleed over door art. */
static inline int is_open_water_prop(uint8_t prop, uint8_t col) {
    if (prop == 0x58 || prop == 0x59) return 0;
    return ((col & 0x80) != 0) && ((col & 0x1F) == 0);
}

/* Any submerged metatile (bit 7 set): open water, submerged thin platforms, slopes, etc. */
static inline int is_submerged_col(uint8_t col) {
    return (col & 0x80) != 0;
}

/* Water surfaces are valid beneath dry open air, passable special tiles
 * (e.g. prop 0x77 -> col 0x30), ladders, and dry/ice one-way thin platforms
 * (props 0x0E/0x0F and ice equivalents 0x61/0x62), but never beneath
 * submerged tiles or solid rock/ice ceilings (0x0D/0x60). */
static inline int is_surface_above_prop(uint8_t prop, uint8_t col) {
    if (col & 0x80) return 0;
    uint8_t t = col & 0x0F;
    if (t == 0x00 || t == 0x01) return 1;
    return (prop == 0x0E || prop == 0x0F || prop == 0x61 || prop == 0x62);
}

static inline int floor_div16(int v) {
    return (v >= 0) ? (v >> 4) : -(((-v) + 15) >> 4);
}

static int8_t  s_disp_lut[11][REFL_SIN_LUT_SIZE];
static uint16_t s_fade_lut[REFL_MAX_DEPTH];

static void ensure_sin_lut(void) {
    if (s_sin_lut_init) return;
    for (int i = 0; i < REFL_SIN_LUT_SIZE; i++) {
        s_sin_lut[i] = sinf((2.0f * 3.14159265358979323846f * (float)i) / (float)REFL_SIN_LUT_SIZE);
    }
    for (int d = 0; d <= 10; d++) {
        float ramp = (d < 10) ? ((float)d * 0.1f) : 1.0f;
        for (int i = 0; i < REFL_SIN_LUT_SIZE; i++) {
            s_disp_lut[d][i] = (d < 2) ? 0 : (int8_t)lroundf(s_sin_lut[i] * 1.35f * ramp);
        }
    }
    for (int d = 0; d < REFL_MAX_DEPTH; d++) {
        int inv = REFL_MAX_DEPTH - d;
        int lin_256 = (inv * 256) / REFL_MAX_DEPTH;
        int quad_256 = (lin_256 * lin_256) >> 8;
        s_fade_lut[d] = (uint16_t)((lin_256 + quad_256) >> 1);
    }
    s_sin_lut_init = 1;
}

void kirby_reflections_init(void) {
    ensure_sin_lut();
    s_refl_pixels_drawn_this_frame = 0;
    s_trans_pixels_drawn_this_frame = 0;
    s_cached_room_valid = 0;
    s_cached_room_sig = 0;
    s_cached_has_water = 0;
    s_refl_epoch = 0;
    memset(s_spr_epoch_buf, 0, sizeof(s_spr_epoch_buf));
}

void kirby_reflections_set_enabled(int enabled) {
    s_enabled = enabled ? 1 : 0;
}

int kirby_reflections_is_enabled(void) {
    return s_enabled;
}

void kirby_underwater_translucency_set_enabled(int enabled) {
    s_underwater_translucency_enabled = enabled ? 1 : 0;
}

int kirby_underwater_translucency_is_enabled(void) {
    return s_underwater_translucency_enabled;
}

int kirby_reflections_rendered_pixels(void) {
    return s_refl_pixels_drawn_this_frame;
}

int kirby_underwater_translucency_rendered_pixels(void) {
    return s_trans_pixels_drawn_this_frame;
}

static int is_in_stage(void) {
    if (!s_enabled && !s_underwater_translucency_enabled) return 0;
    return kirby_is_in_active_room();
}

/* Returns raw metatile terrain property ($7F00 + meta_id) at world pixel (wx, wy),
 * matching func_EF90/func_ECF1 (0xFF = dry open air, 0x30 = below-room submerged repeat). */
static uint8_t get_terrain_prop_at_world(int wx, int wy, uint8_t num_screens,
                                         uint8_t total_screens, uint8_t bg_mode) {
    if (wx < 0 || wy < 0) return 0xFF;

    int wm_col = wx >> 4;
    int screen_col = wm_col >> 4;
    if (screen_col < 0 || screen_col >= (int)num_screens) return 0xFF;
    int sc = wm_col & 15;

    int screen_row = wy / 192;
    int local_wy = wy % 192;
    int mr = local_wy >> 4;

    int base_idx = screen_row * (int)num_screens + screen_col;
    if (total_screens > 0 && screen_row * (int)num_screens >= (int)total_screens) {
        /* Below last screen row ($EFEC..$F021): repeat bottom metatile water flag if bit 7 is set. */
        uint8_t last_row = g_sram[0x67EF - 0x6000];
        int idx_bot = (int)g_sram[(0x676C - 0x6000) + last_row] + screen_col;
        if (idx_bot < 0 || idx_bot >= (0x68C8 - 0x67F6)) return 0xFF;
        uint8_t sid_bot = g_sram[(0x67F6 - 0x6000) + idx_bot];
        if (sid_bot >= 23) return 0xFF;
        int off_bot = (0x68C8 - 0x6000) + (int)sid_bot * 192 + 11 * 16 + sc;
        if (off_bot < 0 || off_bot >= (0x7A00 - 0x6000)) return 0xFF;
        uint8_t meta_bot = g_sram[off_bot];
        uint8_t prop_bot = g_sram[(0x7F00 - 0x6000) + meta_bot];
        uint8_t col_bot = decode_terrain_col(prop_bot);
        return (col_bot & 0x80) ? 0x30 : 0xFF;
    }

    int map_index = base_idx + ((bg_mode >= 2) ? (int)num_screens : 0);
    if (map_index < 0 || map_index >= (0x68C8 - 0x67F6)) return 0xFF;

    uint8_t sid = g_sram[(0x67F6 - 0x6000) + map_index];
    if (sid >= 23) return 0xFF;

    int sram_off = (0x68C8 - 0x6000) + (int)sid * 192 + mr * 16 + sc;
    if (sram_off < 0 || sram_off >= (0x7A00 - 0x6000)) return 0xFF;

    uint8_t meta_id = g_sram[sram_off];
    return g_sram[(0x7F00 - 0x6000) + meta_id];
}

static uint32_t fnv1a_bytes(uint32_t h, const uint8_t *p, int n) {
    for (int i = 0; i < n; i++) {
        h ^= p[i];
        h *= 16777619u;
    }
    return h;
}

static int room_has_water_cached(uint16_t room_id, uint8_t num_screens,
                                 uint8_t total_screens, uint8_t bg_mode) {
    uint32_t sig = 2166136261u;
    uint8_t hdr[5] = {
        (uint8_t)(room_id & 0xFF),
        (uint8_t)(room_id >> 8),
        num_screens,
        total_screens,
        bg_mode
    };
    sig = fnv1a_bytes(sig, hdr, 5);
    sig = fnv1a_bytes(sig, &g_sram[0x67F6 - 0x6000], 0x68C8 - 0x67F6);
    sig = fnv1a_bytes(sig, &g_sram[0x7F00 - 0x6000], 256);

    if (s_cached_room_valid && sig == s_cached_room_sig) {
        return s_cached_has_water;
    }

    int map_len = (int)total_screens;
    if (map_len <= 0 || map_len > (0x68C8 - 0x67F6)) {
        map_len = (int)num_screens * 4;
        if (map_len > (0x68C8 - 0x67F6)) map_len = (0x68C8 - 0x67F6);
    }

    int start_idx = (bg_mode >= 2) ? (int)num_screens : 0;
    int end_idx = start_idx + map_len;
    if (end_idx > (0x68C8 - 0x67F6)) end_idx = (0x68C8 - 0x67F6);

    uint32_t seen_sid = 0;
    int has_water = 0;
    for (int idx = start_idx; idx < end_idx && !has_water; idx++) {
        uint8_t sid = g_sram[(0x67F6 - 0x6000) + idx];
        if (sid >= 23) continue;
        uint32_t bit = 1u << sid;
        if (seen_sid & bit) continue;
        seen_sid |= bit;

        int base_off = (0x68C8 - 0x6000) + (int)sid * 192;
        for (int i = 0; i < 192; i++) {
            if (base_off + i >= (0x7A00 - 0x6000)) break;
            uint8_t meta_id = g_sram[base_off + i];
            uint8_t prop = g_sram[(0x7F00 - 0x6000) + meta_id];
            if (is_submerged_col(decode_terrain_col(prop))) {
                has_water = 1;
                break;
            }
        }
    }

    s_cached_room_sig = sig;
    s_cached_room_valid = 1;
    s_cached_has_water = has_water;
    return has_water;
}

static inline void sample_bg_pixel(int fb_x, int y, int native_x0,
                                   const uint32_t *bg_col_snap,
                                   const uint8_t *bg_opq_snap, int bg_snap_w,
                                   const uint32_t *framebuf, int out_w,
                                   uint32_t bg_universal,
                                   uint32_t *out_color, int *out_opaque) {
    uint32_t c;
    int opq;
    if (kirby_widescreen_get_bg_pixel(fb_x, y, &c, &opq)) {
        *out_color = c;
        *out_opaque = opq;
        return;
    }
    int bg_x0 = (bg_snap_w == out_w) ? 0 : native_x0;
    int sx = fb_x - bg_x0;
    if (bg_col_snap && bg_opq_snap && sx >= 0 && sx < bg_snap_w) {
        size_t off = (size_t)y * (size_t)bg_snap_w + (size_t)sx;
        *out_color = bg_col_snap[off];
        *out_opaque = (bg_opq_snap[off] != 0) ? 1 : 0;
        return;
    }
    c = framebuf[(size_t)y * (size_t)out_w + (size_t)fb_x];
    *out_color = c;
    *out_opaque = (c != bg_universal) ? 1 : 0;
}

static inline uint32_t blend_rgb_256(uint32_t fg, uint32_t bg, int alpha_256) {
    int inv = 256 - alpha_256;
    uint32_t r = ((((fg >> 16) & 0xFFu) * (uint32_t)alpha_256 + ((bg >> 16) & 0xFFu) * (uint32_t)inv + 128u) >> 8);
    uint32_t g = ((((fg >> 8)  & 0xFFu) * (uint32_t)alpha_256 + ((bg >> 8)  & 0xFFu) * (uint32_t)inv + 128u) >> 8);
    uint32_t b = (((fg         & 0xFFu) * (uint32_t)alpha_256 + (bg         & 0xFFu) * (uint32_t)inv + 128u) >> 8);
    if (r > 255u) r = 255u;
    if (g > 255u) g = 255u;
    if (b > 255u) b = 255u;
    return 0xFF000000u | (r << 16) | (g << 8) | b;
}

static void rasterize_sprite_layer(int out_w, int hud_split_y, int native_x0,
                                   int world_x, int total_world_width,
                                   uint8_t ppuctrl, uint8_t ppumask, const uint8_t *chr,
                                   const uint32_t *bg_col_snap,
                                   const uint8_t *bg_opq_snap, int bg_snap_w,
                                   const uint32_t *framebuf, uint32_t bg_universal) {
    s_refl_epoch++;
    if (s_refl_epoch == 0) {
        memset(s_spr_epoch_buf, 0, sizeof(s_spr_epoch_buf));
        s_refl_epoch = 1;
    }

    if (!(ppumask & 0x10)) return;

    int spr_tall = (ppuctrl & 0x20) != 0;
    int spr_height = spr_tall ? 16 : 8;
    int spr_chr_base = (ppuctrl & 0x08) ? 0x1000 : 0x0000;
    int spr_clip_left = (!(ppumask & 0x04)) ? 8 : 0;

    for (int s = 0; s < 64; s++) {
        uint8_t spr_y = g_ppu_oam[s * 4 + 0];
        if (spr_y >= 0xEF) continue;

        int screen_x = g_ws_oam_sidecar ? (int)g_oam_x16[s] : (int)g_ppu_oam[s * 4 + 3];
        int base_sy = (int)spr_y + 1;
        if (base_sy >= hud_split_y || base_sy + spr_height <= 0) continue;

        float alpha_f = kirby_sprite_interpolator_get_alpha(s, screen_x, base_sy, NULL);
        int alpha_u8;
        if (alpha_f < 0.0f) {
            alpha_u8 = 255;
        } else if (alpha_f >= 1.0f) {
            alpha_u8 = 255;
        } else {
            alpha_u8 = (int)(alpha_f * 255.0f + 0.5f);
            if (alpha_u8 <= 0) continue;
        }

        uint8_t spr_tile = g_ppu_oam[s * 4 + 1];
        uint8_t spr_attr = g_ppu_oam[s * 4 + 2];
        int flip_h = (spr_attr >> 6) & 1;
        int flip_v = (spr_attr >> 7) & 1;
        int priority = (spr_attr >> 5) & 1;
        int spr_pal = (spr_attr & 0x03) + 4;
        uint32_t pal_override_argb[3];
        int has_pal_override = ppu_renderer_get_sprite_palette_override(s, spr_pal, pal_override_argb);

        int tile_base, tile_chr_base;
        if (spr_tall) {
            tile_chr_base = (spr_tile & 1) ? 0x1000 : 0x0000;
            tile_base = spr_tile & 0xFE;
        } else {
            tile_chr_base = spr_chr_base;
            tile_base = spr_tile;
        }

        for (int row = 0; row < spr_height; row++) {
            int py = base_sy + row;
            if (py < 0 || py >= hud_split_y || py >= 240) continue;

            int draw_row = flip_v ? (spr_height - 1 - row) : row;
            int tile_row = draw_row;
            int tile_num = tile_base;
            if (spr_tall && tile_row >= 8) {
                tile_num = tile_base + 1;
                tile_row -= 8;
            }

            int chr_off = tile_chr_base + tile_num * 16 + tile_row;
            uint8_t lo = chr[chr_off];
            uint8_t hi = chr[chr_off + 8];

            for (int col = 0; col < 8; col++) {
                int sx = screen_x + col;
                int fb_x = native_x0 + sx;
                if (fb_x < 0 || fb_x >= out_w || fb_x >= NES_MAX_RENDER_WIDTH) continue;

                /* Respect leftmost-8 sprite clipping inside native viewport when widescreen is off. */
                if (out_w <= 256 && sx < spr_clip_left) continue;

                int wx = world_x + sx;
                if (wx < 0 || wx >= total_world_width) continue;

                if (s_spr_epoch_buf[py][fb_x] == s_refl_epoch) continue;

                int bit = flip_h ? col : (7 - col);
                int ci = ((lo >> bit) & 1) | (((hi >> bit) & 1) << 1);
                if (ci == 0) continue;

                if (priority) {
                    uint32_t dummy_c;
                    int bg_opq = 0;
                    sample_bg_pixel(fb_x, py, native_x0, bg_col_snap, bg_opq_snap, bg_snap_w,
                                    framebuf, out_w, bg_universal, &dummy_c, &bg_opq);
                    if (bg_opq) {
                        /* On NES hardware, a lower-index OAM sprite behind opaque BG still
                         * claims OAM priority over higher-index sprites at this pixel. */
                        s_spr_alpha[py][fb_x] = 0;
                        s_spr_epoch_buf[py][fb_x] = s_refl_epoch;
                        continue;
                    }
                }

                if (has_pal_override) {
                    s_spr_color[py][fb_x] = pal_override_argb[ci - 1];
                } else {
                    uint8_t nes_col = g_ppu_pal[(spr_pal * 4 + ci) & 0x1F] & 0x3F;
                    s_spr_color[py][fb_x] = g_nes_palette[nes_col];
                }
                s_spr_alpha[py][fb_x] = (uint8_t)alpha_u8;
                s_spr_epoch_buf[py][fb_x] = s_refl_epoch;
            }
        }
    }
}

void kirby_reflections_render(uint32_t *framebuf, int out_w, int out_h, int native_x0) {
    s_refl_pixels_drawn_this_frame = 0;
    s_trans_pixels_drawn_this_frame = 0;
    if (!framebuf || out_w <= 0 || out_h != 240) return;
    if (out_w > NES_MAX_RENDER_WIDTH) return;
    if (!is_in_stage()) return;

    const int do_refl = s_enabled;
    const int do_trans = s_underwater_translucency_enabled;

    ensure_sin_lut();

    uint16_t room_id = kirby_current_room_id();
    uint8_t num_screens = g_sram[0x67EE - 0x6000];
    uint8_t total_screens = g_sram[0x67ED - 0x6000];
    uint8_t bg_mode = g_ram[0x051E];

    if (!room_has_water_cached(room_id, num_screens, total_screens, bg_mode)) {
        return;
    }

    uint16_t raw_bg_x = (bg_mode >= 1 && bg_mode <= 6)
        ? (uint16_t)(g_ram[0xEB] | (g_ram[0xEC] << 8))
        : (uint16_t)(g_ram[0xDD] | (g_ram[0xDE] << 8));
    int world_x = (int)(int16_t)raw_bg_x + (int8_t)g_ram[0x01A3];
    int world_y = (int)(int16_t)(g_ram[0xE0] | (g_ram[0xE1] << 8)) + (int8_t)g_ram[0x01A4];
    int total_world_width = (int)num_screens * 256;

    extern int g_render_irq_scanline;
    extern int g_render_irq_fired;
    extern uint8_t g_render_irq_ppuctrl_before;
    extern uint8_t g_render_irq_ppumask_before;
    int hud_split_y = (g_render_irq_fired && g_render_irq_scanline >= 0)
        ? (g_render_irq_scanline + 1) : 184;
    if (hud_split_y > out_h) hud_split_y = out_h;
    if (hud_split_y <= 1) return;

    int wx_min = world_x - native_x0;
    if (wx_min < 0) wx_min = 0;
    int wx_max = world_x - native_x0 + out_w - 1;
    if (wx_max >= total_world_width) wx_max = total_world_width - 1;
    if (wx_min > wx_max) return;

    int first_mc = wx_min >> 4;
    int last_mc = wx_max >> 4;
    int mc_count = last_mc - first_mc + 1;
    if (mc_count <= 0) return;
    if (mc_count > REFL_MAX_GRID_COLS) mc_count = REFL_MAX_GRID_COLS;

    /* Start REFL_MAX_DEPTH above top of screen so water surfaces slightly above
     * the viewport still know their waterline Y, while keeping reflection depth accurate. */
    int first_mr_world = floor_div16(world_y - REFL_MAX_DEPTH) - 1;
    int last_mr_world = floor_div16(world_y + hud_split_y - 1);
    int mr_count = last_mr_world - first_mr_world + 1;
    if (mr_count <= 0 || mr_count > REFL_MAX_GRID_ROWS) return;

    uint8_t cell_is_water[REFL_MAX_GRID_COLS][REFL_MAX_GRID_ROWS];
    uint8_t cell_is_submerged[REFL_MAX_GRID_COLS][REFL_MAX_GRID_ROWS];
    int     cell_surface_wy[REFL_MAX_GRID_COLS][REFL_MAX_GRID_ROWS];
    uint8_t col_has_active[REFL_MAX_GRID_COLS];
    int any_visible_reflection = 0;
    int any_visible_submerged = 0;

    for (int lmc = 0; lmc < mc_count; lmc++) {
        int wx_cell = (first_mc + lmc) * 16;
        int prev_wy = (first_mr_world - 1) * 16;
        uint8_t prev_prop = (prev_wy >= 0)
            ? get_terrain_prop_at_world(wx_cell, prev_wy, num_screens, total_screens, bg_mode)
            : 0xFF;
        uint8_t prev_col = decode_terrain_col(prev_prop);
        int cur_surface_wy = -1;
        uint8_t col_active = 0;

        for (int lmr = 0; lmr < mr_count; lmr++) {
            int mr = first_mr_world + lmr;
            int wy_cell = mr * 16;
            uint8_t prop = (wy_cell >= 0)
                ? get_terrain_prop_at_world(wx_cell, wy_cell, num_screens, total_screens, bg_mode)
                : 0xFF;
            uint8_t col = decode_terrain_col(prop);

            int cell_sy0 = wy_cell - world_y;
            int cell_sy1 = cell_sy0 + 15;
            int in_viewport_y = (cell_sy1 >= 0 && cell_sy0 < hud_split_y);

            if (is_submerged_col(col)) {
                cell_is_submerged[lmc][lmr] = 1;
                if (in_viewport_y) {
                    any_visible_submerged = 1;
                    if (do_trans) col_active = 1;
                }
            } else {
                cell_is_submerged[lmc][lmr] = 0;
            }

            if (is_open_water_prop(prop, col)) {
                if (!is_open_water_prop(prev_prop, prev_col)) {
                    cur_surface_wy = is_surface_above_prop(prev_prop, prev_col) ? wy_cell : -1;
                }
                cell_is_water[lmc][lmr] = 1;
                cell_surface_wy[lmc][lmr] = cur_surface_wy;

                if (cur_surface_wy >= 0) {
                    int surf_sy = cur_surface_wy - world_y;
                    int refl_sy0 = surf_sy;
                    int refl_sy1 = surf_sy + REFL_MAX_DEPTH - 1;
                    /* Visible reflection requires destination overlap with [0, hud_split_y)
                     * and at least 1 pixel of reflected source above surf_sy with src_y >= 0. */
                    if (surf_sy >= 1 && in_viewport_y &&
                        cell_sy1 >= refl_sy0 && cell_sy0 <= refl_sy1) {
                        any_visible_reflection = 1;
                        if (do_refl) col_active = 1;
                    }
                }
            } else {
                if (!is_submerged_col(prev_col) && is_submerged_col(col) &&
                    is_surface_above_prop(prev_prop, prev_col)) {
                    cur_surface_wy = wy_cell;
                } else if (!is_submerged_col(col)) {
                    cur_surface_wy = -1;
                }
                cell_is_water[lmc][lmr] = 0;
                cell_surface_wy[lmc][lmr] = is_submerged_col(col) ? cur_surface_wy : -1;
            }
            prev_prop = prop;
            prev_col = col;
        }
        col_has_active[lmc] = col_active;
    }

    if (!((do_refl && any_visible_reflection) || (do_trans && any_visible_submerged))) return;

    int bg_col_w = 0, bg_opq_w = 0;
    const uint32_t *bg_col_snap = ppu_renderer_get_bg_color_snapshot(&bg_col_w);
    const uint8_t  *bg_opq_snap = ppu_renderer_get_bg_opaque_snapshot(&bg_opq_w);
    if (bg_opq_w != bg_col_w) {
        bg_col_snap = NULL;
        bg_opq_snap = NULL;
        bg_col_w = 0;
    }

    uint32_t bg_universal = g_nes_palette[g_ppu_pal[0] & 0x3F];
    uint8_t ppuctrl = g_render_irq_fired ? g_render_irq_ppuctrl_before : g_ppuctrl;
    uint8_t ppumask = g_render_irq_fired ? g_render_irq_ppumask_before : g_ppumask;
    const uint8_t *chr = ppu_renderer_get_pre_irq_chr();
    if (!chr) chr = g_chr_ram;

    rasterize_sprite_layer(out_w, hud_split_y, native_x0, world_x, total_world_width,
                           ppuctrl, ppumask, chr, bg_col_snap, bg_opq_snap, bg_col_w,
                           framebuf, bg_universal);

    uint32_t frame_ctr = (uint32_t)g_frame_count;
    int frame_phase_off = (int)(frame_ctr * 3u);
    int vis_lmr_min = floor_div16(world_y) - first_mr_world;
    if (vis_lmr_min < 0) vis_lmr_min = 0;
    int vis_lmr_max = floor_div16(world_y + hud_split_y - 1) - first_mr_world;
    if (vis_lmr_max >= mr_count) vis_lmr_max = mr_count - 1;

    for (int fb_x = 0; fb_x < out_w; fb_x++) {
        int sx = fb_x - native_x0;
        int wx = world_x + sx;
        if (wx < 0 || wx >= total_world_width) continue;

        int lmc = (wx >> 4) - first_mc;
        if (lmc < 0 || lmc >= mc_count || !col_has_active[lmc]) continue;

        int cached_surf_wy = -99999;
        int cached_y_water = -1;

        for (int lmr = vis_lmr_min; lmr <= vis_lmr_max; lmr++) {
            if (!cell_is_submerged[lmc][lmr]) continue;

            int is_open = cell_is_water[lmc][lmr];
            int surf_wy = cell_surface_wy[lmc][lmr];
            if (!do_trans && (!is_open || surf_wy < 0)) continue;

            int y0 = (first_mr_world + lmr) * 16 - world_y;
            int y1 = y0 + 16;
            if (y0 < 0) y0 = 0;
            if (y1 > hud_split_y) y1 = hud_split_y;

            int y_water = -1;
            if (surf_wy >= 0) {
                if (surf_wy != cached_surf_wy) {
                    cached_surf_wy = surf_wy;
                    int yw = surf_wy - world_y;
                    if (yw >= 0 && yw < hud_split_y) {
                        int lim = yw + REFL_WAVE_CREST_SCAN;
                        if (lim > hud_split_y) lim = hud_split_y;
                        while (yw < lim) {
                            uint32_t dummy_c;
                            int opq = 0;
                            sample_bg_pixel(fb_x, yw, native_x0, bg_col_snap, bg_opq_snap, bg_col_w,
                                            framebuf, out_w, bg_universal, &dummy_c, &opq);
                            if (opq) break;
                            yw++;
                        }
                    }
                    cached_y_water = yw;
                }
                y_water = cached_y_water;
                if (y0 < y_water) y0 = y_water;
                if (!do_trans && y_water + REFL_MAX_DEPTH < y1) {
                    y1 = y_water + REFL_MAX_DEPTH;
                }
            }
            if (y0 >= y1) continue;

            int can_refl = (do_refl && is_open && surf_wy >= 0);

            for (int dest_y = y0; dest_y < y1; dest_y++) {
                int dst_has_spr = (s_spr_epoch_buf[dest_y][fb_x] == s_refl_epoch);
                uint8_t dst_spr_a = dst_has_spr ? s_spr_alpha[dest_y][fb_x] : 0;

                /* Fast path: reflections-only skips pixels occluded by opaque sprites. */
                if (!do_trans && dst_spr_a == 255) continue;

                int has_refl = 0;
                uint32_t refl_out_px = 0;
                if (can_refl) {
                    int depth = dest_y - y_water;
                    if (depth >= 0 && depth < REFL_MAX_DEPTH) {
                        int src_y = y_water - 1 - depth;
                        if (src_y >= 0 && src_y < hud_split_y) {
                            int x_disp = 0;
                            if (depth >= 2) {
                                int phase = (((world_y + dest_y) * 9) + frame_phase_off) & (REFL_SIN_LUT_SIZE - 1);
                                x_disp = (int)s_disp_lut[(depth < 10) ? depth : 10][phase];
                            }

                            int src_x = fb_x + x_disp;
                            if (src_x >= 0 && src_x < out_w) {
                                int src_wx = world_x + (src_x - native_x0);
                                if (src_wx >= 0 && src_wx < total_world_width) {
                                    int src_has_spr = (s_spr_epoch_buf[src_y][src_x] == s_refl_epoch);
                                    uint8_t src_spr_a = src_has_spr ? s_spr_alpha[src_y][src_x] : 0;
                                    uint32_t src_spr_c = src_has_spr ? s_spr_color[src_y][src_x] : 0;

                                    uint32_t src_bg_c = 0;
                                    int src_bg_opq = 0;
                                    sample_bg_pixel(src_x, src_y, native_x0, bg_col_snap, bg_opq_snap, bg_col_w,
                                                    framebuf, out_w, bg_universal, &src_bg_c, &src_bg_opq);

                                    /* Avoid reflecting open-water tiles into open water (keep background waterfalls/solids). */
                                    if (src_bg_opq && !src_has_spr) {
                                        int src_lmc = (src_wx >> 4) - first_mc;
                                        int src_lmr = floor_div16(world_y + src_y) - first_mr_world;
                                        if (src_lmc >= 0 && src_lmc < mc_count &&
                                            src_lmr >= 0 && src_lmr < mr_count &&
                                            cell_is_water[src_lmc][src_lmr]) {
                                            src_bg_opq = 0;
                                        }
                                    }

                                    if (src_spr_a > 0 || src_bg_opq) {
                                        uint32_t refl_c;
                                        int base_a;
                                        if (src_spr_a == 255) {
                                            refl_c = src_spr_c;
                                            base_a = REFL_SPR_ALPHA_MAX;
                                        } else if (src_spr_a > 0) {
                                            if (src_bg_opq) {
                                                int sa256 = (int)src_spr_a + (src_spr_a >> 7);
                                                refl_c = blend_rgb_256(src_spr_c, src_bg_c, sa256);
                                                base_a = REFL_BG_ALPHA_MAX + (((REFL_SPR_ALPHA_MAX - REFL_BG_ALPHA_MAX) * sa256) >> 8);
                                            } else {
                                                refl_c = src_spr_c;
                                                base_a = (REFL_SPR_ALPHA_MAX * (int)src_spr_a) >> 8;
                                            }
                                        } else {
                                            refl_c = src_bg_c;
                                            base_a = REFL_BG_ALPHA_MAX;
                                        }

                                        int fade_256 = (int)s_fade_lut[depth];
                                        int eff_a = (base_a * fade_256) >> 8;
                                        if (eff_a > 1) {
                                            uint32_t water_bg = 0;
                                            int dummy_opq = 0;
                                            sample_bg_pixel(fb_x, dest_y, native_x0, bg_col_snap, bg_opq_snap, bg_col_w,
                                                            framebuf, out_w, bg_universal, &water_bg, &dummy_opq);

                                            uint32_t tinted = blend_rgb_256(refl_c, water_bg, REFL_TINT_SRC_W);
                                            refl_out_px = blend_rgb_256(tinted, water_bg, eff_a);
                                            has_refl = 1;
                                        }
                                    }
                                }
                            }
                        }
                    }
                }

                if (do_trans && dst_spr_a > 0) {
                    uint32_t under_bg = refl_out_px;
                    if (!has_refl) {
                        int dummy_opq = 0;
                        sample_bg_pixel(fb_x, dest_y, native_x0, bg_col_snap, bg_opq_snap, bg_col_w,
                                        framebuf, out_w, bg_universal, &under_bg, &dummy_opq);
                    }
                    int eff_spr_a;
                    if (dst_spr_a == 255) {
                        eff_spr_a = WATER_TRANS_SPR_ALPHA;
                    } else {
                        int da256 = (int)dst_spr_a + (dst_spr_a >> 7);
                        eff_spr_a = (da256 * WATER_TRANS_SPR_ALPHA) >> 8;
                    }
                    framebuf[(size_t)dest_y * (size_t)out_w + (size_t)fb_x] =
                        blend_rgb_256(s_spr_color[dest_y][fb_x], under_bg, eff_spr_a);
                    s_trans_pixels_drawn_this_frame++;
                    if (has_refl) s_refl_pixels_drawn_this_frame++;
                } else if (has_refl) {
                    uint32_t out_px = refl_out_px;
                    if (dst_spr_a > 0) {
                        int da256 = (int)dst_spr_a + (dst_spr_a >> 7);
                        out_px = blend_rgb_256(s_spr_color[dest_y][fb_x], out_px, da256);
                    }
                    framebuf[(size_t)dest_y * (size_t)out_w + (size_t)fb_x] = out_px;
                    s_refl_pixels_drawn_this_frame++;
                }
            }
        }
    }
}
