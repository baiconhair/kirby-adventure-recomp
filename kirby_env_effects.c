#include "kirby_env_effects.h"
#include "kirby_room_state.h"
#include "kirby_widescreen_renderer.h"
#include "nes_runtime.h"
#include "nes_video.h"
#include <stdint.h>
#include <string.h>

#define ENV_MAX_GRID_COLS   64
#define ENV_MAX_GRID_ROWS   24
#define ENV_CAUSTIC_DEPTH   48
#define ENV_AURORA_MAX_Y    44

/* Special room IDs verified by 327-room ROM census. */
#define ENV_ROOM_FOUNTAIN_0  0x000Eu
#define ENV_ROOM_CREDITS     0x0011u
#define ENV_ROOM_FOUNTAIN_1  0x0012u
#define ENV_ROOM_FOUNTAIN_2  0x0013u
#define ENV_ROOM_MONO_FIRST  0x009Au
#define ENV_ROOM_MONO_LAST   0x00A2u
#define ENV_ROOM_DARK_1      0x00EAu
#define ENV_ROOM_DARK_2      0x010Du

/* Authentic Kirby's Adventure Terrain Collision Table ($83D3 in 8KB PRG Bank 0x12).
 *   prop >= 0x7F -> open air (decoded as index 0x00 -> 0x20)
 *   bit 7 (0x80) -> submerged / water flag
 *   bit 6 (0x40) -> ice terrain flag
 *   bits 0..4    -> surface/solid type (0x00 = open air/water, 0x01 = thin platform, >= 0x02 = solid/slope)
 */
static const uint8_t s_terrain_col_b12[128] = {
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

/* Deterministic 64-entry integer sine table in [-127 .. +127]. */
static const int8_t s_sin64[64] = {
       0,   12,   25,   37,   49,   60,   71,   81,
      90,   98,  106,  112,  117,  122,  125,  126,
     127,  126,  125,  122,  117,  112,  106,   98,
      90,   81,   71,   60,   49,   37,   25,   12,
       0,  -12,  -25,  -37,  -49,  -60,  -71,  -81,
     -90,  -98, -106, -112, -117, -122, -125, -126,
    -127, -126, -125, -122, -117, -112, -106,  -98,
     -90,  -81,  -71,  -60,  -49,  -37,  -25,  -12
};

/* 4x4 Bayer ordered dither matrix (0..15) for crisp 8-bit aurora gradients. */
static const uint8_t s_bayer4[4][4] = {
    {  0,  8,  2, 10 },
    { 12,  4, 14,  6 },
    {  3, 11,  1,  9 },
    { 15,  7, 13,  5 }
};

/* Persistent enable flags (master Off by default, all 5 sub-options On by default;
 * preserved across session resets). */
static int      s_enabled  = 0;
static unsigned s_sub_mask = KIRBY_ENV_FX_ALL;

/* Session / frame state reset by kirby_env_effects_init(). */
static int      s_pixels_drawn_this_frame = 0;
static unsigned s_active_mask_this_frame  = KIRBY_ENV_FX_NONE;
static uint32_t s_anim_tick               = 0;
static uint64_t s_last_frame_count        = UINT64_MAX;
static uint16_t s_last_room_id            = 0xFFFFu;

/* Per-room terrain capability cache (avoids scanning SRAM every frame). */
static uint32_t s_cache_sig         = 0;
static int      s_cache_valid       = 0;
static int      s_cache_has_current = 0;
static int      s_cache_has_water   = 0;
static int      s_cache_has_ice     = 0;

typedef struct {
    uint32_t       *framebuf;
    int             out_w;
    int             out_h;
    int             native_x0;
    int             hud_split_y;
    int             x_min;
    int             x_max;
    int             world_x;
    int             world_y;
    int             total_world_width;
    uint8_t         num_screens;
    uint8_t         total_screens;
    uint8_t         bg_mode;
    uint32_t        bg_universal;
    const uint8_t  *bg_opq_snap;
    const uint32_t *bg_col_snap;
    int             bg_opq_w;
    int             bg_opq_x0;
    KirbyWsBgSnapshot ws;
    int             ws_active;
} EnvCtx;

void kirby_env_effects_init(void) {
    s_pixels_drawn_this_frame = 0;
    s_active_mask_this_frame  = KIRBY_ENV_FX_NONE;
    s_anim_tick               = 0;
    s_last_frame_count        = UINT64_MAX;
    s_last_room_id            = 0xFFFFu;
    s_cache_sig               = 0;
    s_cache_valid             = 0;
    s_cache_has_current       = 0;
    s_cache_has_water         = 0;
    s_cache_has_ice           = 0;
}

void kirby_env_effects_set_enabled(int enabled) {
    s_enabled = enabled ? 1 : 0;
}

int kirby_env_effects_is_enabled(void) {
    return (s_enabled && (s_sub_mask != 0u)) ? 1 : 0;
}

static void set_sub_flag(unsigned bit, int enabled) {
    if (enabled) s_sub_mask |= bit;
    else         s_sub_mask &= ~bit;
}

void kirby_env_effects_set_wind_currents(int enabled)  { set_sub_flag(KIRBY_ENV_FX_WIND_CURRENT,  enabled); }
int  kirby_env_effects_get_wind_currents(void)         { return (s_sub_mask & KIRBY_ENV_FX_WIND_CURRENT)  ? 1 : 0; }
void kirby_env_effects_set_water_caustics(int enabled) { set_sub_flag(KIRBY_ENV_FX_WATER_CAUSTIC, enabled); }
int  kirby_env_effects_get_water_caustics(void)        { return (s_sub_mask & KIRBY_ENV_FX_WATER_CAUSTIC) ? 1 : 0; }
void kirby_env_effects_set_snowfall(int enabled)       { set_sub_flag(KIRBY_ENV_FX_SNOWFALL,      enabled); }
int  kirby_env_effects_get_snowfall(void)              { return (s_sub_mask & KIRBY_ENV_FX_SNOWFALL)      ? 1 : 0; }
void kirby_env_effects_set_ice_aurora(int enabled)     { set_sub_flag(KIRBY_ENV_FX_ICE_AURORA,    enabled); }
int  kirby_env_effects_get_ice_aurora(void)            { return (s_sub_mask & KIRBY_ENV_FX_ICE_AURORA)    ? 1 : 0; }
void kirby_env_effects_set_starfield(int enabled)      { set_sub_flag(KIRBY_ENV_FX_STARFIELD,     enabled); }
int  kirby_env_effects_get_starfield(void)             { return (s_sub_mask & KIRBY_ENV_FX_STARFIELD)     ? 1 : 0; }

void kirby_env_effects_set_sub_mask(unsigned mask) {
    s_sub_mask = mask & KIRBY_ENV_FX_ALL;
}

unsigned kirby_env_effects_get_sub_mask(void) {
    return s_sub_mask;
}

int kirby_env_effects_rendered_pixels(void) {
    return s_pixels_drawn_this_frame;
}

unsigned kirby_env_effects_active_mask(void) {
    return s_active_mask_this_frame;
}

static inline uint8_t decode_terrain_col(uint8_t prop) {
    return s_terrain_col_b12[(prop >= 0x7Fu) ? 0x00u : prop];
}

static inline int is_air_current_prop(uint8_t prop) {
    return prop >= 0x01u && prop <= 0x0Cu;
}

static inline int is_water_current_prop(uint8_t prop) {
    return prop >= 0x31u && prop <= 0x3Cu;
}

static inline int is_any_current_prop(uint8_t prop) {
    return is_air_current_prop(prop) || is_water_current_prop(prop);
}

static inline int is_open_water_prop(uint8_t prop, uint8_t col) {
    if (prop == 0x58u || prop == 0x59u) return 0; /* Exclude submerged doors */
    return ((col & 0x80u) != 0u) && ((col & 0x1Fu) == 0u);
}

static inline int is_submerged_water_prop(uint8_t prop, uint8_t col) {
    if (prop == 0x58u || prop == 0x59u) return 0;
    return (col & 0x80u) != 0u;
}

static inline int is_surface_above_prop(uint8_t prop, uint8_t col) {
    if (col & 0x80u) return 0;
    uint8_t t = col & 0x0Fu;
    if (t == 0x00u || t == 0x01u) return 1;
    return (prop == 0x0Eu || prop == 0x0Fu || prop == 0x61u || prop == 0x62u);
}

static inline int floor_div16(int v) {
    return (v >= 0) ? (v >> 4) : -(((-v) + 15) >> 4);
}

static inline int floor_div_pow2(int v, int shift) {
    int mask = (1 << shift) - 1;
    return (v >= 0) ? (v >> shift) : -(((-v) + mask) >> shift);
}

static inline uint32_t hash_u32(uint32_t x) {
    x ^= x >> 16;
    x *= 0x7FEB352Du;
    x ^= x >> 15;
    x *= 0x846CA68Bu;
    x ^= x >> 16;
    return x;
}

static inline uint32_t hash_2i(int a, int b, uint32_t salt) {
    uint32_t ua = (uint32_t)a;
    uint32_t ub = (uint32_t)b;
    return hash_u32((ua * 0x9E3779B1u) ^ (ub * 0x85EBCA77u) ^ salt);
}

static inline uint32_t blend_rgb_256(uint32_t fg, uint32_t bg, int alpha_256) {
    if (alpha_256 <= 0) return bg;
    if (alpha_256 >= 256) return fg;
    uint32_t a = (uint32_t)alpha_256;
    uint32_t inv = 256u - a;
    uint32_t r = (((fg >> 16) & 0xFFu) * a + ((bg >> 16) & 0xFFu) * inv + 128u) >> 8;
    uint32_t g = (((fg >> 8)  & 0xFFu) * a + ((bg >> 8)  & 0xFFu) * inv + 128u) >> 8;
    uint32_t b = ((fg         & 0xFFu) * a + (bg         & 0xFFu) * inv + 128u) >> 8;
    if (r > 255u) r = 255u;
    if (g > 255u) g = 255u;
    if (b > 255u) b = 255u;
    return 0xFF000000u | (r << 16) | (g << 8) | b;
}

static inline uint32_t screen_blend_rgb(uint32_t dst, uint32_t lr, uint32_t lg, uint32_t lb) {
    uint32_t dr = (dst >> 16) & 0xFFu;
    uint32_t dg = (dst >> 8)  & 0xFFu;
    uint32_t db =  dst        & 0xFFu;
    uint32_t or_ = dr + (((255u - dr) * lr) >> 8);
    uint32_t og  = dg + (((255u - dg) * lg) >> 8);
    uint32_t ob  = db + (((255u - db) * lb) >> 8);
    return 0xFF000000u | (or_ << 16) | (og << 8) | ob;
}

static int pal_max_nes_row(int start, int count) {
    int max_row = -1;
    for (int i = 0; i < count; i++) {
        uint8_t idx = g_ppu_pal[(start + i) & 0x1F] & 0x3Fu;
        if ((idx & 0x0Fu) >= 0x0Eu || idx == 0x0Du) continue; /* NES black entries ($0D, $xE, $xF); keep grays $2D/$3D */
        int row = (idx >> 4) & 3;
        if (row > max_row) max_row = row;
    }
    return max_row;
}

static inline int is_nes_black_entry(uint8_t idx) {
    idx &= 0x3Fu;
    return ((idx & 0x0Fu) >= 0x0Eu) || (idx == 0x0Du);
}

/* Returns raw metatile terrain property ($7F00 + meta_id) at world pixel (wx, wy),
 * matching func_EF90/func_ECF1 and guarding the $7A00 upper boundary. */
static uint8_t get_terrain_prop_at_world(int wx, int wy, uint8_t num_screens,
                                         uint8_t total_screens, uint8_t bg_mode) {
    if (wx < 0 || wy < 0) return 0xFFu;

    int wm_col = wx >> 4;
    int screen_col = wm_col >> 4;
    if (screen_col < 0 || screen_col >= (int)num_screens) return 0xFFu;
    int sc = wm_col & 15;

    int screen_row = wy / 192;
    int local_wy = wy % 192;
    int mr = local_wy >> 4;

    int base_idx = screen_row * (int)num_screens + screen_col;
    if (total_screens > 0 && screen_row * (int)num_screens >= (int)total_screens) {
        /* Below last screen row: repeat bottom metatile water flag if bit 7 is set. */
        uint8_t last_row = g_sram[0x67EF - 0x6000];
        if (last_row >= (0x67ED - 0x676C)) return 0xFFu;
        int idx_bot = (int)g_sram[(0x676C - 0x6000) + last_row] + screen_col;
        if (idx_bot < 0 || idx_bot >= (0x68C8 - 0x67F6)) return 0xFFu;
        uint8_t sid_bot = g_sram[(0x67F6 - 0x6000) + idx_bot];
        if (sid_bot >= 23u) return 0xFFu;
        int off_bot = (0x68C8 - 0x6000) + (int)sid_bot * 192 + 11 * 16 + sc;
        if (off_bot < 0 || off_bot >= (0x7A00 - 0x6000)) return 0xFFu;
        uint8_t meta_bot = g_sram[off_bot];
        uint8_t prop_bot = g_sram[(0x7F00 - 0x6000) + meta_bot];
        uint8_t col_bot = decode_terrain_col(prop_bot);
        return (col_bot & 0x80u) ? 0x30u : 0xFFu;
    }

    int map_index = base_idx + ((bg_mode >= 2u) ? (int)num_screens : 0);
    if (map_index < 0 || map_index >= (0x68C8 - 0x67F6)) return 0xFFu;

    uint8_t sid = g_sram[(0x67F6 - 0x6000) + map_index];
    if (sid >= 23u) return 0xFFu;

    int sram_off = (0x68C8 - 0x6000) + (int)sid * 192 + mr * 16 + sc;
    if (sram_off < 0 || sram_off >= (0x7A00 - 0x6000)) return 0xFFu;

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

static void scan_room_terrain_cached(uint16_t room_id, uint8_t num_screens,
                                     uint8_t total_screens, uint8_t bg_mode,
                                     uint8_t cset, uint8_t pal) {
    uint32_t sig = 2166136261u;
    uint8_t hdr[7] = {
        (uint8_t)(room_id & 0xFFu),
        (uint8_t)(room_id >> 8),
        num_screens,
        total_screens,
        bg_mode,
        cset,
        pal
    };
    sig = fnv1a_bytes(sig, hdr, 7);
    sig = fnv1a_bytes(sig, &g_sram[0x67F6 - 0x6000], (0x68C8 - 0x67F6));
    sig = fnv1a_bytes(sig, &g_sram[0x7F00 - 0x6000], 256);

    if (s_cache_valid && sig == s_cache_sig) {
        return;
    }

    int map_len = (int)total_screens;
    if (map_len <= 0 || map_len > (0x68C8 - 0x67F6)) {
        map_len = (int)num_screens * 4;
        if (map_len > (0x68C8 - 0x67F6)) map_len = (0x68C8 - 0x67F6);
    }

    int start_idx = (bg_mode >= 2u) ? (int)num_screens : 0;
    int end_idx = start_idx + map_len;
    if (end_idx > (0x68C8 - 0x67F6)) end_idx = (0x68C8 - 0x67F6);

    uint32_t seen_sid = 0;
    int has_current = 0;
    int has_water   = 0;
    int has_ice     = 0;

    for (int idx = start_idx; idx < end_idx; idx++) {
        uint8_t sid = g_sram[(0x67F6 - 0x6000) + idx];
        if (sid >= 23u) continue;
        uint32_t bit = 1u << sid;
        if (seen_sid & bit) continue;
        seen_sid |= bit;

        int base_off = (0x68C8 - 0x6000) + (int)sid * 192;
        int limit = (0x7A00 - 0x6000) - base_off;
        if (limit > 192) limit = 192;
        for (int i = 0; i < limit; i++) {
            uint8_t meta_id = g_sram[base_off + i];
            uint8_t prop = g_sram[(0x7F00 - 0x6000) + meta_id];
            uint8_t col = decode_terrain_col(prop);
            if (is_any_current_prop(prop)) has_current = 1;
            if (is_submerged_water_prop(prop, col)) has_water = 1;
            if ((col & 0x40u) != 0u) has_ice = 1;
            if (has_current && has_water && has_ice) break;
        }
        if (has_current && has_water && has_ice) break;
    }

    s_cache_sig         = sig;
    s_cache_valid       = 1;
    s_cache_has_current = has_current;
    s_cache_has_water   = has_water;
    s_cache_has_ice     = has_ice;
}

/* Queries BG opacity and (when available) uncomposited BG color at (fb_x, py),
 * unifying 4:3, ppu_dot, and 16:9/21:9 widescreen snapshots. */
static inline void query_bg_pixel(const EnvCtx *ctx, int fb_x, int py,
                                  int *out_opaque, uint32_t *out_bg_color, int *out_has_bg_col) {
    if (ctx->ws_active && (fb_x < ctx->ws.left_end || fb_x >= ctx->ws.right_start)) {
        uint16_t tag = ctx->ws.bg_opaque[(size_t)py * (size_t)ctx->ws.stride + (size_t)fb_x];
        if ((uint16_t)(tag & ~1u) == ctx->ws.epoch) {
            *out_opaque = (int)(tag & 1u);
            if (ctx->ws.bg_color) {
                *out_bg_color = ctx->ws.bg_color[(size_t)py * (size_t)ctx->ws.stride + (size_t)fb_x];
                *out_has_bg_col = 1;
            } else {
                *out_bg_color = ctx->bg_universal;
                *out_has_bg_col = 0;
            }
            return;
        }
    }

    int sx = fb_x - ctx->bg_opq_x0;
    if (ctx->bg_opq_snap && sx >= 0 && sx < ctx->bg_opq_w) {
        size_t off = (size_t)py * (size_t)ctx->bg_opq_w + (size_t)sx;
        *out_opaque = (ctx->bg_opq_snap[off] != 0) ? 1 : 0;
        if (ctx->bg_col_snap) {
            *out_bg_color = ctx->bg_col_snap[off];
            *out_has_bg_col = 1;
        } else {
            *out_bg_color = ctx->bg_universal;
            *out_has_bg_col = 0;
        }
        return;
    }

    uint32_t cur = ctx->framebuf[(size_t)py * (size_t)ctx->out_w + (size_t)fb_x];
    *out_opaque = (cur != ctx->bg_universal) ? 1 : 0;
    *out_bg_color = cur;
    *out_has_bg_col = 0;
}

/* Draws onto a transparent sky/backdrop pixel only (never over opaque BG or sprites). */
static inline int plot_sky_pixel(const EnvCtx *ctx, int fb_x, int py,
                                 uint32_t fg_color, int alpha_256) {
    if (fb_x < ctx->x_min || fb_x >= ctx->x_max || py < 0 || py >= ctx->hud_split_y) return 0;

    int bg_opq = 0;
    uint32_t bg_c = ctx->bg_universal;
    int has_bg_col = 0;
    query_bg_pixel(ctx, fb_x, py, &bg_opq, &bg_c, &has_bg_col);
    if (bg_opq) return 0;

    uint32_t *dst_p = &ctx->framebuf[(size_t)py * (size_t)ctx->out_w + (size_t)fb_x];
    uint32_t dst = *dst_p;
    if (dst != ctx->bg_universal) return 0; /* Sprite present over sky -> leave untouched */

    uint32_t out_c = blend_rgb_256(fg_color, dst, alpha_256);
    if (out_c == dst) return 0;
    *dst_p = out_c;
    return 1;
}

/* Draws onto an unoccluded underwater pixel (either transparent water backdrop or
 * opaque non-black water tile), preserving foreground sprites and #000000 outlines. */
static inline int plot_water_pixel(const EnvCtx *ctx, int fb_x, int py,
                                   uint32_t fg_color, int alpha_256) {
    if (fb_x < ctx->x_min || fb_x >= ctx->x_max || py < 0 || py >= ctx->hud_split_y) return 0;

    int bg_opq = 0;
    uint32_t bg_c = ctx->bg_universal;
    int has_bg_col = 0;
    query_bg_pixel(ctx, fb_x, py, &bg_opq, &bg_c, &has_bg_col);

    uint32_t *dst_p = &ctx->framebuf[(size_t)py * (size_t)ctx->out_w + (size_t)fb_x];
    uint32_t dst = *dst_p;

    if (!bg_opq) {
        if (dst != ctx->bg_universal) return 0; /* Sprite present */
    } else {
        if (has_bg_col && dst != bg_c) return 0; /* Sprite present over water tile */
        if ((dst & 0x00F0F0F0u) == 0u) return 0; /* Preserve crisp #000000 pixel-art outlines */
    }

    uint32_t out_c = blend_rgb_256(fg_color, dst, alpha_256);
    if (out_c == dst) return 0;
    *dst_p = out_c;
    return 1;
}

/* Draws onto an unoccluded opaque BG surface pixel (preserving sprites & #000000 outlines). */
static inline int plot_opaque_bg_screen(const EnvCtx *ctx, int fb_x, int py,
                                        uint32_t lr, uint32_t lg, uint32_t lb) {
    if (fb_x < ctx->x_min || fb_x >= ctx->x_max || py < 0 || py >= ctx->hud_split_y) return 0;

    int bg_opq = 0;
    uint32_t bg_c = ctx->bg_universal;
    int has_bg_col = 0;
    query_bg_pixel(ctx, fb_x, py, &bg_opq, &bg_c, &has_bg_col);
    if (!bg_opq) return 0;

    uint32_t *dst_p = &ctx->framebuf[(size_t)py * (size_t)ctx->out_w + (size_t)fb_x];
    uint32_t dst = *dst_p;
    if (has_bg_col && dst != bg_c) return 0; /* Sprite occluding BG surface */
    if ((dst & 0x00F0F0F0u) == 0u) return 0; /* Preserve #000000 outlines */

    uint32_t out_c = screen_blend_rgb(dst, lr, lg, lb);
    if (out_c == dst) return 0;
    *dst_p = out_c;
    return 1;
}

/* ============================================================================
 * Effect 1: Physics-driven Wind & Underwater Currents
 * Driven directly by $7F00 terrain properties 0x01..0x0C (air wind) and
 * 0x31..0x3C (underwater current) decoded via 8K bank 0x12 $8452.
 * ============================================================================ */
static int render_wind_and_currents(const EnvCtx *ctx) {
    int wx_min = ctx->world_x + (ctx->x_min - ctx->native_x0);
    int wx_max = ctx->world_x + (ctx->x_max - 1 - ctx->native_x0);
    if (wx_min < 0) wx_min = 0;
    if (wx_max >= ctx->total_world_width) wx_max = ctx->total_world_width - 1;
    if (wx_min > wx_max) return 0;

    int first_mc = wx_min >> 4;
    int last_mc  = wx_max >> 4;
    int first_mr = floor_div16(ctx->world_y);
    int last_mr  = floor_div16(ctx->world_y + ctx->hud_split_y - 1);
    if (first_mr < 0) first_mr = 0;

    int drawn = 0;

    for (int mr = first_mr; mr <= last_mr; mr++) {
        int cell_wy = mr * 16;
        for (int mc = first_mc; mc <= last_mc; mc++) {
            int cell_wx = mc * 16;
            uint8_t prop = get_terrain_prop_at_world(cell_wx, cell_wy,
                                                     ctx->num_screens, ctx->total_screens, ctx->bg_mode);
            int is_water = 0;
            int dir = 0;
            int spd = 0;
            if (is_air_current_prop(prop)) {
                int rel = (int)(prop - 0x01u);
                dir = rel / 3; /* 0:UP, 1:RIGHT, 2:DOWN, 3:LEFT */
                spd = rel % 3; /* 0:slow, 1:med, 2:fast */
            } else if (is_water_current_prop(prop)) {
                is_water = 1;
                int rel = (int)(prop - 0x31u);
                dir = rel / 3;
                spd = rel % 3;
            } else {
                continue;
            }

            /* Deterministic sparse placement (~65% of current tiles emit a streak)
             * so gusts look airy and crisp rather than a uniform grid. */
            uint32_t h = hash_2i(mc, mr, 0x57494E44u);
            if ((h & 7u) >= 5u) continue;

            int vel = (spd == 0) ? 1 : ((spd == 1) ? 2 : 3);
            int len = 4 + spd * 3; /* 4, 7, or 10 px */
            int lane = 2 + (int)((h >> 3) % 12u); /* perpendicular coordinate in 2..13 */
            int phase0 = (int)((h >> 8) & 15u);
            int travel = (int)((s_anim_tick * (uint32_t)vel + (uint32_t)phase0) & 15u);

            uint32_t streak_col = is_water ? 0xFFA8F0FFu : 0xFFE0F4FFu;
            int base_alpha = is_water ? (96 + spd * 14) : (90 + spd * 16);

            for (int k = 0; k < len; k++) {
                int local_x = 0;
                int local_y = 0;
                if (dir == 0) { /* UP */
                    local_x = lane;
                    local_y = (15 - travel + k) & 15;
                } else if (dir == 2) { /* DOWN */
                    local_x = lane;
                    local_y = (travel - k) & 15;
                } else if (dir == 1) { /* RIGHT */
                    local_x = (travel - k) & 15;
                    local_y = lane;
                } else { /* LEFT (dir == 3) */
                    local_x = (15 - travel + k) & 15;
                    local_y = lane;
                }

                int wx = cell_wx + local_x;
                int wy = cell_wy + local_y;
                int fb_x = ctx->native_x0 + (wx - ctx->world_x);
                int py   = wy - ctx->world_y;

                /* Taper head and tail alpha for crisp pixel-art motion feel. */
                int alpha = (k == 0 || k == len - 1) ? ((base_alpha * 3) >> 2) : base_alpha;
                if (is_water) {
                    drawn += plot_water_pixel(ctx, fb_x, py, streak_col, alpha);
                } else {
                    drawn += plot_sky_pixel(ctx, fb_x, py, streak_col, alpha);
                }
            }
        }
    }

    return drawn;
}

/* ============================================================================
 * Effect 2: Underwater Rising Bubbles & Subtle Surface Caustics
 * Strictly inside submerged tiles (col & 0x80, excluding submerged doors 0x58/0x59).
 * ============================================================================ */
static int render_underwater_caustics_and_bubbles(const EnvCtx *ctx) {
    int wx_min = ctx->world_x + (ctx->x_min - ctx->native_x0);
    int wx_max = ctx->world_x + (ctx->x_max - 1 - ctx->native_x0);
    if (wx_min < 0) wx_min = 0;
    if (wx_max >= ctx->total_world_width) wx_max = ctx->total_world_width - 1;
    if (wx_min > wx_max) return 0;

    int first_mc = wx_min >> 4;
    int last_mc  = wx_max >> 4;
    int mc_count = last_mc - first_mc + 1;
    if (mc_count <= 0) return 0;
    if (mc_count > ENV_MAX_GRID_COLS) mc_count = ENV_MAX_GRID_COLS;

    int first_mr = floor_div16(ctx->world_y - ENV_CAUSTIC_DEPTH) - 1;
    int last_mr  = floor_div16(ctx->world_y + ctx->hud_split_y - 1);
    int mr_count = last_mr - first_mr + 1;
    if (mr_count <= 0 || mr_count > ENV_MAX_GRID_ROWS) return 0;

    uint8_t cell_submerged[ENV_MAX_GRID_COLS][ENV_MAX_GRID_ROWS];
    uint8_t cell_open_water[ENV_MAX_GRID_COLS][ENV_MAX_GRID_ROWS];
    uint8_t cell_prop[ENV_MAX_GRID_COLS][ENV_MAX_GRID_ROWS];
    int     cell_surface_wy[ENV_MAX_GRID_COLS][ENV_MAX_GRID_ROWS];
    int any_caustic_cell = 0;
    int any_open_water   = 0;

    for (int lmc = 0; lmc < mc_count; lmc++) {
        int wx_cell = (first_mc + lmc) * 16;
        int prev_wy = (first_mr - 1) * 16;
        uint8_t prev_prop = (prev_wy >= 0)
            ? get_terrain_prop_at_world(wx_cell, prev_wy, ctx->num_screens, ctx->total_screens, ctx->bg_mode)
            : 0xFFu;
        uint8_t prev_col = decode_terrain_col(prev_prop);
        int cur_surface_wy = -1;

        for (int lmr = 0; lmr < mr_count; lmr++) {
            int mr = first_mr + lmr;
            int wy_cell = mr * 16;
            uint8_t prop = (wy_cell >= 0)
                ? get_terrain_prop_at_world(wx_cell, wy_cell, ctx->num_screens, ctx->total_screens, ctx->bg_mode)
                : 0xFFu;
            uint8_t col = decode_terrain_col(prop);
            int sub = is_submerged_water_prop(prop, col);
            int opn = is_open_water_prop(prop, col);

            if (sub && is_surface_above_prop(prev_prop, prev_col)) {
                cur_surface_wy = wy_cell;
            } else if (!sub) {
                cur_surface_wy = -1;
            }

            cell_submerged[lmc][lmr]  = (uint8_t)sub;
            cell_open_water[lmc][lmr] = (uint8_t)opn;
            cell_prop[lmc][lmr]       = prop;
            cell_surface_wy[lmc][lmr] = cur_surface_wy;

            if (sub && cur_surface_wy >= 0 && (wy_cell - cur_surface_wy) < ENV_CAUSTIC_DEPTH) {
                any_caustic_cell = 1;
            }
            if (opn) {
                any_open_water = 1;
            }

            prev_prop = prop;
            prev_col  = col;
        }
    }

    int drawn = 0;

    /* 2A. Surface-anchored underwater caustics on opaque underwater terrain only. */
    if (any_caustic_cell) {
        int t1 = (int)((s_anim_tick >> 1) & 63u);
        int t2 = (int)((s_anim_tick / 3u) & 63u);

        for (int py = 0; py < ctx->hud_split_y; py++) {
            int wy = ctx->world_y + py;
            int mr = floor_div16(wy);
            int lmr = mr - first_mr;
            if (lmr < 0 || lmr >= mr_count) continue;

            for (int fb_x = ctx->x_min; fb_x < ctx->x_max; fb_x++) {
                int wx = ctx->world_x + (fb_x - ctx->native_x0);
                int mc = wx >> 4;
                int lmc = mc - first_mc;
                if (lmc < 0 || lmc >= mc_count) continue;
                if (!cell_submerged[lmc][lmr]) continue;

                int surf_wy = cell_surface_wy[lmc][lmr];
                if (surf_wy < 0) continue;
                int depth = wy - surf_wy;
                if (depth < 2 || depth >= ENV_CAUSTIC_DEPTH) continue;

                int p1 = (wx * 3 + depth * 2 + t1) & 63;
                int p2 = (wx * 5 - depth * 3 - t2) & 63;
                int wave = (int)s_sin64[p1] + (int)s_sin64[p2];
                if (wave <= 144) continue;

                int strength = ((ENV_CAUSTIC_DEPTH - depth) * (wave - 144)) / (ENV_CAUSTIC_DEPTH * 2);
                if (strength <= 0) continue;
                if (strength > 56) strength = 56;

                uint32_t lr = (uint32_t)((170 * strength) >> 8);
                uint32_t lg = (uint32_t)((238 * strength) >> 8);
                uint32_t lb = (uint32_t)((255 * strength) >> 8);
                drawn += plot_opaque_bg_screen(ctx, fb_x, py, lr, lg, lb);
            }
        }
    }

    /* 2B. Sparse deterministic rising micro-bubbles inside open submerged water tiles. */
    if (any_open_water) {
        int b_c0 = floor_div_pow2(wx_min, 5);
        int b_c1 = floor_div_pow2(wx_max, 5);
        int b_r0 = floor_div_pow2(ctx->world_y, 5);
        int b_r1 = floor_div_pow2(ctx->world_y + ctx->hud_split_y - 1, 5);

        for (int br = b_r0; br <= b_r1; br++) {
            for (int bc = b_c0; bc <= b_c1; bc++) {
                uint32_t h = hash_2i(bc, br, 0x4255424Cu);
                if ((h & 7u) >= 5u) continue; /* ~62.5% of 32x32 water cells */

                int speed_div = ((h & 8u) != 0u) ? 2 : 3;
                int rise = (int)((s_anim_tick / (uint32_t)speed_div + ((h >> 4) & 31u)) & 31u);
                int sway_phase = (int)(((s_anim_tick / 3u) + ((h >> 10) & 63u)) & 63u);
                int sway = (int)s_sin64[sway_phase] / 64; /* -1 .. +1 px */

                int base_x = bc * 32 + 4 + (int)((h >> 16) % 24u) + sway;
                int base_y = br * 32 + (31 - rise);

                /* Deflect gently if inside a water current metatile (0x31..0x3C). */
                int mc = floor_div16(base_x);
                int mr = floor_div16(base_y);
                int lmc = mc - first_mc;
                int lmr = mr - first_mr;
                if (lmc < 0 || lmc >= mc_count || lmr < 0 || lmr >= mr_count) continue;
                if (!cell_open_water[lmc][lmr]) continue;

                uint8_t p = cell_prop[lmc][lmr];
                if (is_water_current_prop(p)) {
                    int rel = (int)(p - 0x31u);
                    int dir = rel / 3;
                    int defl = (int)((s_anim_tick >> 1) & 3u);
                    if (dir == 1) base_x += defl;
                    else if (dir == 3) base_x -= defl;
                    mc = floor_div16(base_x);
                    lmc = mc - first_mc;
                    if (lmc < 0 || lmc >= mc_count || !cell_open_water[lmc][lmr]) continue;
                }

                int fb_x = ctx->native_x0 + (base_x - ctx->world_x);
                int py   = base_y - ctx->world_y;

                /* 1x1 tiny bubble (75%) or 2x2 glint bubble (25%). */
                if ((h & 0x300000u) == 0u) {
                    drawn += plot_water_pixel(ctx, fb_x,     py,     0xFFE8FAFFu, 156);
                    drawn += plot_water_pixel(ctx, fb_x + 1, py,     0xFFA8E4FFu, 108);
                    drawn += plot_water_pixel(ctx, fb_x,     py + 1, 0xFFA8E4FFu, 108);
                    drawn += plot_water_pixel(ctx, fb_x + 1, py + 1, 0xFF78C8F0u,  84);
                } else {
                    drawn += plot_water_pixel(ctx, fb_x, py, 0xFFD8F6FFu, 148);
                }
            }
        }

        /* Tiny swim trail bubbles behind Kirby when underwater ($05F7 != 0). */
        if (g_ram[0x05F7] != 0u &&
            (g_sram[0x6128 - 0x6000 + 1] & 0x80u) == 0u &&
            (g_sram[0x62FC - 0x6000 + 1] & 0x80u) == 0u) {
            int kx = (int)(int16_t)(g_sram[0x6074 - 0x6000 + 1] | (g_sram[0x6086 - 0x6000 + 1] << 8));
            int ky = (int)(int16_t)(g_sram[0x6098 - 0x6000 + 1] | (g_sram[0x60AA - 0x6000 + 1] << 8));
            for (int i = 0; i < 2; i++) {
                int age = (int)((s_anim_tick + (uint32_t)(i * 12)) % 24u);
                int bx = kx + ((i == 0) ? -4 : 4) + ((int)s_sin64[(age * 3 + i * 17) & 63] / 64);
                int by = ky - 4 - (age / 2);
                int lmc = floor_div16(bx) - first_mc;
                int lmr = floor_div16(by) - first_mr;
                if (lmc >= 0 && lmc < mc_count && lmr >= 0 && lmr < mr_count &&
                    cell_open_water[lmc][lmr]) {
                    int fb_x = ctx->native_x0 + (bx - ctx->world_x);
                    int py   = by - ctx->world_y;
                    drawn += plot_water_pixel(ctx, fb_x, py, 0xFFE8FAFFu, 152 - age * 4);
                }
            }
        }
    }

    return drawn;
}

/* ============================================================================
 * Effect 3A: Outdoor Snowfall (cset == 0x0C, 7 outdoor snow rooms)
 * Drawn strictly over transparent sky (bg_opq == 0 && dst == bg_universal).
 * ============================================================================ */
static int render_snowfall(const EnvCtx *ctx) {
    int drawn = 0;

    /* Two subtle depth layers:
     *   layer 0: distant slower 1x1 flakes (0.75x parallax, cell 24px)
     *   layer 1: nearer 1x1 / occasional 2x2 flakes (1.0x world-anchored, cell 32px) */
    for (int layer = 0; layer < 2; layer++) {
        int cell = (layer == 0) ? 24 : 32;
        int cam_px = (layer == 0) ? ((ctx->world_x * 3) / 4) : ctx->world_x;
        int cam_py = (layer == 0) ? ((ctx->world_y * 3) / 4) : ctx->world_y;

        int vis_x0 = cam_px + (ctx->x_min - ctx->native_x0);
        int vis_x1 = cam_px + (ctx->x_max - 1 - ctx->native_x0);
        int vis_y0 = cam_py;
        int vis_y1 = cam_py + ctx->hud_split_y - 1;

        int c0 = (vis_x0 >= 0) ? (vis_x0 / cell) : -(((-vis_x0) + cell - 1) / cell);
        int c1 = (vis_x1 >= 0) ? (vis_x1 / cell) : -(((-vis_x1) + cell - 1) / cell);
        int r0 = (vis_y0 >= 0) ? (vis_y0 / cell) : -(((-vis_y0) + cell - 1) / cell);
        int r1 = (vis_y1 >= 0) ? (vis_y1 / cell) : -(((-vis_y1) + cell - 1) / cell);

        uint32_t salt = (layer == 0) ? 0x534E4F30u : 0x534E4F31u;
        int fall_div = (layer == 0) ? 2 : 1;

        for (int gr = r0 - 1; gr <= r1 + 1; gr++) {
            for (int gc = c0 - 1; gc <= c1 + 1; gc++) {
                uint32_t h = hash_2i(gc, gr, salt);
                if ((h & 3u) == 0u) continue; /* ~75% density, still sparse per 24/32px cell */

                int fall = (int)((s_anim_tick / (uint32_t)fall_div + ((h >> 4) % (uint32_t)cell)) % (uint32_t)cell);
                int sway_idx = (int)(((s_anim_tick >> 2) + ((h >> 12) & 63u)) & 63u);
                int sway = ((int)s_sin64[sway_idx] * (layer == 0 ? 2 : 3)) / 128;

                int sx_world = gc * cell + (int)((h >> 18) % (uint32_t)cell) + sway;
                int sy_world = gr * cell + fall;

                int fb_x = ctx->native_x0 + (sx_world - cam_px);
                int py   = sy_world - cam_py;

                if (layer == 0) {
                    drawn += plot_sky_pixel(ctx, fb_x, py, 0xFFD4ECFFu, 152);
                } else {
                    if ((h & 0x7000000u) == 0u) {
                        /* Occasional soft 2x2 flake */
                        drawn += plot_sky_pixel(ctx, fb_x,     py,     0xFFF4FAFFu, 200);
                        drawn += plot_sky_pixel(ctx, fb_x + 1, py,     0xFFD0EAFFu, 140);
                        drawn += plot_sky_pixel(ctx, fb_x,     py + 1, 0xFFD0EAFFu, 140);
                        drawn += plot_sky_pixel(ctx, fb_x + 1, py + 1, 0xFFB8DCFFu, 100);
                    } else {
                        drawn += plot_sky_pixel(ctx, fb_x, py, 0xFFECF6FFu, 188);
                    }
                }
            }
        }
    }

    return drawn;
}

/* ============================================================================
 * Effect 3B: Ice Crystal Sparkle & Upper-Sky Aurora Shimmer
 * Active in crystal caverns (cset == 0x0D) and aurora palette-cycling rooms
 * ($058F != 0 && pal == 0x0D; note bank09 $A040 initializes $058F = 0xFC in
 * every room, and func_A8E6_b9 requires BOTH $058F != 0 AND $67F1 == 0x0D).
 * ============================================================================ */
static int render_ice_aurora_and_sparkles(const EnvCtx *ctx, int is_aurora_cycle, int has_ice) {
    int drawn = 0;

    /* 1. Subtle 8-bit Bayer-dithered upper-sky aurora ribbon over transparent sky. */
    static const uint32_t k_aurora_rgb[4] = {
        0xFF60DCF0u, /* pale ice cyan */
        0xFF70F0C4u, /* aurora seafoam */
        0xFFB094FAu, /* soft ice lavender */
        0xFF8CEBE0u  /* pale mint */
    };

    int cycle_idx = (g_ram[0x058F] != 0u)
        ? (int)((g_sram[0x603D - 0x6000] >> 3) & 3u)
        : (int)((s_anim_tick >> 4) & 3u);
    uint32_t aurora_c0 = k_aurora_rgb[cycle_idx & 3];
    uint32_t aurora_c1 = k_aurora_rgb[(cycle_idx + 1) & 3];
    int max_ay = (ctx->hud_split_y < ENV_AURORA_MAX_Y) ? ctx->hud_split_y : ENV_AURORA_MAX_Y;
    int t_shift = (int)((s_anim_tick >> 2) & 63u);

    for (int py = 0; py < max_ay; py++) {
        int wy = ctx->world_y + py;
        const uint8_t *bayer_row = s_bayer4[wy & 3];

        for (int fb_x = ctx->x_min; fb_x < ctx->x_max; fb_x++) {
            int wx = ctx->world_x + (fb_x - ctx->native_x0);
            int wave_idx = (floor_div_pow2(wx, 2) + t_shift) & 63;
            int curtain_h = 16 + (((int)s_sin64[wave_idx] + 128) >> 4);
            if (is_aurora_cycle) curtain_h += 8;
            if (py >= curtain_h) continue;

            int fade_16 = ((curtain_h - py) * 12) / curtain_h; /* 0..12 */
            if (fade_16 <= (int)bayer_row[wx & 3]) continue;

            int band_sel = (floor_div16(wx) + (py >> 3) + (int)(s_anim_tick >> 4)) & 1;
            uint32_t col = band_sel ? aurora_c1 : aurora_c0;
            int alpha = is_aurora_cycle ? 58 : 42;
            drawn += plot_sky_pixel(ctx, fb_x, py, col, alpha);
        }
    }

    /* 2. Periodic ice crystal glints strictly on opaque ice surfaces (col & 0x40). */
    if (has_ice) {
        int wx_min = ctx->world_x + (ctx->x_min - ctx->native_x0);
        int wx_max = ctx->world_x + (ctx->x_max - 1 - ctx->native_x0);
        if (wx_min < 0) wx_min = 0;
        if (wx_max >= ctx->total_world_width) wx_max = ctx->total_world_width - 1;

        if (wx_min <= wx_max) {
            int first_mc = wx_min >> 4;
            int last_mc  = wx_max >> 4;
            int first_mr = floor_div16(ctx->world_y);
            int last_mr  = floor_div16(ctx->world_y + ctx->hud_split_y - 1);
            if (first_mr < 0) first_mr = 0;

            for (int mr = first_mr; mr <= last_mr; mr++) {
                int cell_wy = mr * 16;
                for (int mc = first_mc; mc <= last_mc; mc++) {
                    int cell_wx = mc * 16;
                    uint8_t prop = get_terrain_prop_at_world(cell_wx, cell_wy,
                                                             ctx->num_screens, ctx->total_screens, ctx->bg_mode);
                    uint8_t col = decode_terrain_col(prop);
                    if ((col & 0x40u) == 0u) continue;

                    uint32_t h = hash_2i(mc, mr, 0x49434553u);
                    if ((h % 40u) >= 9u) continue; /* ~22.5% of ice metatiles sparkle */

                    int phase = (int)((s_anim_tick + (h >> 4)) % 112u);
                    if (phase >= 20) continue; /* Gentle glint window (20/112 frames) */

                    int peak = (phase < 10) ? (phase + 1) : (20 - phase); /* 1..10 */
                    int gx = cell_wx + 2 + (int)((h >> 12) % 12u);
                    int gy = cell_wy + 2 + (int)((h >> 16) % 12u);
                    int fb_x = ctx->native_x0 + (gx - ctx->world_x);
                    int py   = gy - ctx->world_y;

                    uint32_t center_s = (uint32_t)(peak * 14);
                    drawn += plot_opaque_bg_screen(ctx, fb_x, py,
                                                   (210u * center_s) >> 8,
                                                   (248u * center_s) >> 8,
                                                   (255u * center_s) >> 8);
                    if (peak >= 8) {
                        uint32_t arm_s = (uint32_t)(peak * 6);
                        uint32_t ar = (180u * arm_s) >> 8;
                        uint32_t ag = (238u * arm_s) >> 8;
                        uint32_t ab = (255u * arm_s) >> 8;
                        drawn += plot_opaque_bg_screen(ctx, fb_x - 1, py,     ar, ag, ab);
                        drawn += plot_opaque_bg_screen(ctx, fb_x + 1, py,     ar, ag, ab);
                        drawn += plot_opaque_bg_screen(ctx, fb_x,     py - 1, ar, ag, ab);
                        drawn += plot_opaque_bg_screen(ctx, fb_x,     py + 1, ar, ag, ab);
                    }
                }
            }
        }
    }

    return drawn;
}

/* ============================================================================
 * Effect 4: Night / Space / Fountain of Dreams Starfield Twinkle
 * Strictly gated to cset in {0x19, 0x1A, 0x36} (black night sky) or Fountain
 * rooms {0x000E, 0x0012, 0x0013}, drawn ONLY on transparent backdrop pixels.
 * Zero false positives in caves (cset 0x01/0x02/0x03/0x0E/0x0F) or dark rooms!
 * ============================================================================ */
static int render_starfield_twinkle(const EnvCtx *ctx, int is_fountain) {
    static const uint32_t k_star_colors[4] = {
        0xFFECEEECu, /* crisp NES white ($30) */
        0xFFA8CCECu, /* pale sky blue ($31) */
        0xFFE4C490u, /* warm star gold ($37) */
        0xFFD4B2ECu  /* soft twilight lilac ($33) */
    };

    int drawn = 0;

    /* Two depth parallax layers:
     *   layer 0: far stars (0.15x scroll = 3/20, 24px cell)
     *   layer 1: near twinkling stars (0.30x scroll = 3/10, 32px cell) */
    for (int layer = 0; layer < 2; layer++) {
        int cell = (layer == 0) ? 24 : 32;
        int cam_px = (layer == 0) ? ((ctx->world_x * 3) / 20) : ((ctx->world_x * 3) / 10);
        int cam_py = (layer == 0) ? ((ctx->world_y * 3) / 20) : ((ctx->world_y * 3) / 10);

        int vis_x0 = cam_px + (ctx->x_min - ctx->native_x0);
        int vis_x1 = cam_px + (ctx->x_max - 1 - ctx->native_x0);
        int vis_y0 = cam_py;
        int vis_y1 = cam_py + ctx->hud_split_y - 1;

        int c0 = (vis_x0 >= 0) ? (vis_x0 / cell) : -(((-vis_x0) + cell - 1) / cell);
        int c1 = (vis_x1 >= 0) ? (vis_x1 / cell) : -(((-vis_x1) + cell - 1) / cell);
        int r0 = (vis_y0 >= 0) ? (vis_y0 / cell) : -(((-vis_y0) + cell - 1) / cell);
        int r1 = (vis_y1 >= 0) ? (vis_y1 / cell) : -(((-vis_y1) + cell - 1) / cell);

        uint32_t salt = (layer == 0) ? 0x53544130u : 0x53544131u;

        for (int gr = r0; gr <= r1; gr++) {
            for (int gc = c0; gc <= c1; gc++) {
                uint32_t h = hash_2i(gc, gr, salt);
                if ((h & 3u) >= 2u) continue; /* ~50% of parallax cells hold a star */

                int sx_p = gc * cell + 2 + (int)((h >> 4) % (uint32_t)(cell - 4));
                int sy_p = gr * cell + 2 + (int)((h >> 12) % (uint32_t)(cell - 4));
                int fb_x = ctx->native_x0 + (sx_p - cam_px);
                int py   = sy_p - cam_py;

                int period = (layer == 0) ? 64 : 48;
                int phase = (int)((s_anim_tick + (h >> 18)) % (uint32_t)period);
                int tri = (phase < (period / 2)) ? phase : (period - 1 - phase); /* 0 .. period/2 - 1 */
                int alpha = is_fountain
                    ? (56 + (tri * 120) / (period / 2))
                    : (48 + (tri * 168) / (period / 2));
                if (layer == 0) alpha = (alpha * 3) >> 2;

                uint32_t star_col = k_star_colors[(h >> 2) & 3u];
                drawn += plot_sky_pixel(ctx, fb_x, py, star_col, alpha);

                /* Near-layer bright twinkle peak gets a crisp 1px '+' halo. */
                if (layer == 1 && tri >= (period / 2 - 4)) {
                    int arm_a = alpha >> 1;
                    drawn += plot_sky_pixel(ctx, fb_x - 1, py,     star_col, arm_a);
                    drawn += plot_sky_pixel(ctx, fb_x + 1, py,     star_col, arm_a);
                    drawn += plot_sky_pixel(ctx, fb_x,     py - 1, star_col, arm_a);
                    drawn += plot_sky_pixel(ctx, fb_x,     py + 1, star_col, arm_a);
                }
            }
        }
    }

    return drawn;
}

void kirby_env_effects_render(uint32_t *framebuf, int out_w, int out_h, int native_x0) {
    s_pixels_drawn_this_frame = 0;
    s_active_mask_this_frame  = KIRBY_ENV_FX_NONE;

    /* Zero-cost fast-path when disabled (or all 5 sub-options off). */
    if (!s_enabled || s_sub_mask == 0u || !framebuf || out_w <= 0 || out_h <= 0) return;
    if (out_h > 240) out_h = 240;
    if (out_w > NES_MAX_RENDER_WIDTH) return;

    /* Must be inside an active stage/hub room (excludes title, file select,
     * intro, story, subgames, pause $051E==0x07, and unloaded rooms $055F==0xFF). */
    if (!kirby_is_in_active_room()) return;

    /* Suppress during door transitions / cutscenes ($05FB bit 7) and fades/blackouts. */
    if ((g_ram[0x05FB] & 0x80u) != 0u) return;
    if (pal_max_nes_row(13, 3) < 2 && pal_max_nes_row(17, 3) < 2) return;

    uint16_t room_id = kirby_current_room_id();
    uint8_t num_screens   = g_sram[0x67EE - 0x6000];
    uint8_t total_screens = g_sram[0x67ED - 0x6000];
    uint8_t cset          = g_sram[0x67F0 - 0x6000];
    uint8_t pal           = g_sram[0x67F1 - 0x6000];
    uint8_t bg_mode       = g_ram[0x051E];
    uint8_t irq_mode      = g_ram[0x0180];

    /* Skip 1-screen IRQ parallax/scroll rooms (Nightmare Orb/Wizard, Final Credits),
     * monochrome Game Boy tribute rooms (0x009A..0x00A2), and dark rooms (0x00EA, 0x010D, cset 0x21). */
    if (room_id == ENV_ROOM_CREDITS) return;
    if (num_screens == 1u && (irq_mode == 2u || irq_mode == 3u || irq_mode == 5u)) return;
    if (room_id >= ENV_ROOM_MONO_FIRST && room_id <= ENV_ROOM_MONO_LAST) return;
    if (room_id == ENV_ROOM_DARK_1 || room_id == ENV_ROOM_DARK_2 || cset == 0x21u) return;

    /* Cached per-room terrain scan for physics currents, water, and ice tiles. */
    scan_room_terrain_cached(room_id, num_screens, total_screens, bg_mode, cset, pal);

    /* Evaluate exact zero-false-positive activation predicates gated by sub-options. */
    int want_wind_current = ((s_sub_mask & KIRBY_ENV_FX_WIND_CURRENT)  != 0u) && s_cache_has_current;
    int want_water_fx     = ((s_sub_mask & KIRBY_ENV_FX_WATER_CAUSTIC) != 0u) && s_cache_has_water;
    int want_snowfall     = ((s_sub_mask & KIRBY_ENV_FX_SNOWFALL)      != 0u) && (cset == 0x0Cu);
    int is_aurora_cycle   = (g_ram[0x058F] != 0u) && (pal == 0x0Du);
    int want_ice_aurora   = ((s_sub_mask & KIRBY_ENV_FX_ICE_AURORA)    != 0u) && ((cset == 0x0Du) || is_aurora_cycle);

    int is_fountain = (room_id == ENV_ROOM_FOUNTAIN_0 ||
                       room_id == ENV_ROOM_FOUNTAIN_1 ||
                       room_id == ENV_ROOM_FOUNTAIN_2);
    int is_star_cset = (cset == 0x19u || cset == 0x1Au || cset == 0x36u);
    int want_starfield = ((s_sub_mask & KIRBY_ENV_FX_STARFIELD) != 0u) &&
                         (is_fountain || (is_star_cset && is_nes_black_entry(g_ppu_pal[0])));

    unsigned mask = KIRBY_ENV_FX_NONE;
    if (want_wind_current) mask |= KIRBY_ENV_FX_WIND_CURRENT;
    if (want_water_fx)     mask |= KIRBY_ENV_FX_WATER_CAUSTIC;
    if (want_snowfall)     mask |= KIRBY_ENV_FX_SNOWFALL;
    if (want_ice_aurora)   mask |= KIRBY_ENV_FX_ICE_AURORA;
    if (want_starfield)    mask |= KIRBY_ENV_FX_STARFIELD;

    if (mask == KIRBY_ENV_FX_NONE) return;

    /* Advance deterministic animation tick once per unique gameplay frame. */
    if (room_id != s_last_room_id) {
        s_last_room_id = room_id;
        s_anim_tick = 0;
        s_last_frame_count = g_frame_count;
    } else if (g_frame_count != s_last_frame_count) {
        s_last_frame_count = g_frame_count;
        s_anim_tick++;
    }

    extern int     g_render_irq_scanline;
    extern int     g_render_irq_fired;
    extern uint8_t g_render_irq_ppumask_before;

    int hud_split_y = (g_render_irq_fired && g_render_irq_scanline >= 0)
        ? (g_render_irq_scanline + 1) : 184;
    if (hud_split_y > out_h) hud_split_y = out_h;
    if (hud_split_y <= 0) return;

    uint8_t play_mask = g_render_irq_fired ? g_render_irq_ppumask_before : g_ppumask;

    uint16_t raw_bg_x = (bg_mode >= 1u && bg_mode <= 6u)
        ? (uint16_t)(g_ram[0xEB] | (g_ram[0xEC] << 8))
        : (uint16_t)(g_ram[0xDD] | (g_ram[0xDE] << 8));
    int world_x = (int)(int16_t)raw_bg_x + (int)(int8_t)g_ram[0x01A3];
    int world_y = (int)(int16_t)(g_ram[0xE0] | (g_ram[0xE1] << 8)) + (int)(int8_t)g_ram[0x01A4];
    int total_world_width = (int)num_screens * 256;

    /* Clip strictly to viewport, 4:3 left-8px BG clip, and valid room world bounds. */
    int x_min = (out_w <= 256 && !(play_mask & 0x02u)) ? 8 : 0;
    int x_max = out_w;
    int room_left_fb  = native_x0 - world_x;
    int room_right_fb = native_x0 + (total_world_width - world_x);
    if (room_left_fb > x_min) x_min = room_left_fb;
    if (room_right_fb < x_max) x_max = room_right_fb;
    if (x_min >= x_max) return;

    int bg_opq_w = 0;
    int bg_col_w = 0;
    const uint8_t  *bg_opq_snap = ppu_renderer_get_bg_opaque_snapshot(&bg_opq_w);
    const uint32_t *bg_col_snap = ppu_renderer_get_bg_color_snapshot(&bg_col_w);
    if (bg_opq_w <= 0) bg_opq_snap = NULL;
    if (!bg_opq_snap || bg_col_w != bg_opq_w) bg_col_snap = NULL;

    EnvCtx ctx;
    ctx.framebuf          = framebuf;
    ctx.out_w             = out_w;
    ctx.out_h             = out_h;
    ctx.native_x0         = native_x0;
    ctx.hud_split_y       = hud_split_y;
    ctx.x_min             = x_min;
    ctx.x_max             = x_max;
    ctx.world_x           = world_x;
    ctx.world_y           = world_y;
    ctx.total_world_width = total_world_width;
    ctx.num_screens       = num_screens;
    ctx.total_screens     = total_screens;
    ctx.bg_mode           = bg_mode;
    ctx.bg_universal      = g_nes_palette[g_ppu_pal[0] & 0x3Fu];
    ctx.bg_opq_snap       = bg_opq_snap;
    ctx.bg_col_snap       = bg_col_snap;
    ctx.bg_opq_w          = bg_opq_w;
    ctx.bg_opq_x0         = (bg_opq_w == out_w) ? 0 : native_x0;
    ctx.ws_active         = kirby_widescreen_get_bg_snapshot(&ctx.ws);

    s_active_mask_this_frame = mask;

    int drawn = 0;
    if (want_starfield) {
        drawn += render_starfield_twinkle(&ctx, is_fountain);
    }
    if (want_snowfall) {
        drawn += render_snowfall(&ctx);
    }
    if (want_ice_aurora) {
        drawn += render_ice_aurora_and_sparkles(&ctx, is_aurora_cycle, s_cache_has_ice);
    }
    if (want_wind_current) {
        drawn += render_wind_and_currents(&ctx);
    }
    if (want_water_fx) {
        drawn += render_underwater_caustics_and_bubbles(&ctx);
    }

    s_pixels_drawn_this_frame = drawn;
}
