#include "kirby_widescreen_renderer.h"
#include "kirby_column_oracle.h"
#include "kirby_reflections.h"
#include "kirby_emissive_lights.h"
#include "kirby_env_effects.h"
#include "kirby_sprite_interpolator.h"
#include "kirby_room_state.h"
#include "nes_runtime.h"
#include "nes_video.h"
#include "mapper.h"
#include <string.h>
#ifdef _WIN32
#  define strcasecmp _stricmp
#else
#  include <strings.h>
#endif
#include <stdlib.h>
#include <stdio.h>

static int s_clean_scrolling_enabled = 1;
static int s_expand_hud_enabled = 1;
static int s_oob_style = KIRBY_OOB_STYLE_FADE;

void kirby_clean_scrolling_set_enabled(int enabled) {
    s_clean_scrolling_enabled = enabled ? 1 : 0;
}

int kirby_clean_scrolling_is_enabled(void) {
    return s_clean_scrolling_enabled;
}

void kirby_widescreen_set_expand_hud(int enabled) {
    s_expand_hud_enabled = enabled ? 1 : 0;
}

int kirby_widescreen_is_expand_hud(void) {
    return s_expand_hud_enabled;
}

void kirby_widescreen_set_oob_style(int style) {
    if (style < 0 || style >= KIRBY_OOB_STYLE_COUNT) {
        style = KIRBY_OOB_STYLE_OFF;
    }
    s_oob_style = style;
}

int kirby_widescreen_get_oob_style(void) {
    return s_oob_style;
}

const char *kirby_widescreen_oob_style_name(int style) {
    switch (style) {
    case KIRBY_OOB_STYLE_OFF:        return "Off (black margins)";
    case KIRBY_OOB_STYLE_FADE:       return "Gradual shadow fade";
    case KIRBY_OOB_STYLE_BORDER:     return "Boundary divider + dim";
    case KIRBY_OOB_STYLE_DESAT_TINT: return "Desaturate + sky tint";
    case KIRBY_OOB_STYLE_RAW:        return "Raw repeat (no effect)";
    default:                         return "Unknown";
    }
}

int kirby_widescreen_parse_oob_style(const char *val, int *out_style) {
    if (!val || !*val || !out_style) return 0;
    if (strcasecmp(val, "off") == 0 || strcasecmp(val, "black") == 0 || strcasecmp(val, "none") == 0) {
        *out_style = KIRBY_OOB_STYLE_OFF;
        return 1;
    }
    if (strcasecmp(val, "fade") == 0) {
        *out_style = KIRBY_OOB_STYLE_FADE;
        return 1;
    }
    if (strcasecmp(val, "border") == 0 || strcasecmp(val, "divider") == 0) {
        *out_style = KIRBY_OOB_STYLE_BORDER;
        return 1;
    }
    if (strcasecmp(val, "mist") == 0 || strcasecmp(val, "tint") == 0 || strcasecmp(val, "desat") == 0) {
        *out_style = KIRBY_OOB_STYLE_DESAT_TINT;
        return 1;
    }
    if (strcasecmp(val, "raw") == 0 || strcasecmp(val, "repeat") == 0) {
        *out_style = KIRBY_OOB_STYLE_RAW;
        return 1;
    }
    char *end = NULL;
    long v = strtol(val, &end, 10);
    if (end != val && *end == '\0' && v >= 0 && v < KIRBY_OOB_STYLE_COUNT) {
        *out_style = (int)v;
        return 1;
    }
    return 0;
}

static inline uint32_t apply_oob_style(uint32_t c, uint32_t bg_color, int oob_dist, int style) {
    if (style == KIRBY_OOB_STYLE_OFF || style == KIRBY_OOB_STYLE_RAW || oob_dist <= 0) {
        return c;
    }

    uint32_t r = (c >> 16) & 0xFFu;
    uint32_t g = (c >> 8) & 0xFFu;
    uint32_t b = c & 0xFFu;

    if (style == KIRBY_OOB_STYLE_FADE) {
        /* Smoothstep (3u^2 - 2u^3) over 16px down to ~90% dark opacity (~10% brightness) */
        int t = (oob_dist > 16) ? 16 : oob_dist;
        int fade = (t * t * (24 - t) * 230) / (8 * 256);
        int scale = 256 - fade;
        r = (r * (uint32_t)scale) >> 8;
        g = (g * (uint32_t)scale) >> 8;
        b = (b * (uint32_t)scale) >> 8;
    } else if (style == KIRBY_OOB_STYLE_BORDER) {
        int scale;
        if (oob_dist == 1)      scale = 80;   /* Crisp boundary edge */
        else if (oob_dist == 2) scale = 140;  /* 1px feather */
        else                    scale = 192;  /* Subtle 75% dim outside */
        r = (r * (uint32_t)scale) >> 8;
        g = (g * (uint32_t)scale) >> 8;
        b = (b * (uint32_t)scale) >> 8;
    } else if (style == KIRBY_OOB_STYLE_DESAT_TINT) {
        if (c == bg_color) {
            return c; /* Keep sky seamless */
        }
        /* Desaturate 60% toward luminance, then blend 45% toward sky color */
        uint32_t lum = (r * 77u + g * 150u + b * 29u) >> 8;
        r = (r * 102u + lum * 154u) >> 8;
        g = (g * 102u + lum * 154u) >> 8;
        b = (b * 102u + lum * 154u) >> 8;

        uint32_t br = (bg_color >> 16) & 0xFFu;
        uint32_t bg = (bg_color >> 8) & 0xFFu;
        uint32_t bb = bg_color & 0xFFu;
        r = (r * 140u + br * 116u) >> 8;
        g = (g * 140u + bg * 116u) >> 8;
        b = (b * 140u + bb * 116u) >> 8;
    }

    return 0xFF000000u | (r << 16) | (g << 8) | b;
}

void kirby_widescreen_init(void) {
    if (!ppu_renderer_set_custom_render(kirby_widescreen_render, NULL)) {
        fprintf(stderr, "[KirbyWS] Custom renderer could not be installed (dot-PPU active)\n");
    }
}



/* s_bg_opaque encodes both "written by WS this frame" and "opaque" using an even
 * per-frame epoch (2, 4, 6, ...):
 *   tag == ws_epoch + 1 (odd)  => WS-written & opaque (ci != 0)
 *   tag == ws_epoch     (even) => WS-written & transparent (ci == 0 / OOB fill)
 *   (tag & ~1u) != ws_epoch    => not written by WS this frame */
static uint16_t s_bg_opaque[240][NES_MAX_RENDER_WIDTH];
static uint16_t s_spr_drawn[240][NES_MAX_RENDER_WIDTH];
static uint32_t s_ws_bg_color[240][NES_MAX_RENDER_WIDTH];
static uint64_t s_ws_bg_opq_frame = (uint64_t)-1;
static uint64_t s_ws_bg_col_frame = (uint64_t)-1;
static uint16_t s_ws_epoch = 0;
static int      s_ws_left_end = 0;
static int      s_ws_right_start = 0;

int kirby_widescreen_get_bg_pixel(int fb_x, int sy, uint32_t *out_color, int *out_opaque) {
    if (s_ws_bg_opq_frame != g_frame_count) return 0;
    if (fb_x < 0 || fb_x >= NES_MAX_RENDER_WIDTH || sy < 0 || sy >= 240) return 0;
    uint16_t tag = s_bg_opaque[sy][fb_x];
    if ((uint16_t)(tag & ~1u) != s_ws_epoch) return 0;
    if (out_color) {
        if (s_ws_bg_col_frame != g_frame_count) return 0;
        *out_color = s_ws_bg_color[sy][fb_x];
    }
    if (out_opaque) *out_opaque = (tag & 1u) ? 1 : 0;
    return 1;
}

int kirby_widescreen_get_bg_snapshot(KirbyWsBgSnapshot *out) {
    if (!out || s_ws_bg_opq_frame != g_frame_count) return 0;
    out->bg_opaque   = &s_bg_opaque[0][0];
    out->bg_color    = (s_ws_bg_col_frame == g_frame_count) ? &s_ws_bg_color[0][0] : NULL;
    out->stride      = NES_MAX_RENDER_WIDTH;
    out->epoch       = s_ws_epoch;
    out->left_end    = s_ws_left_end;
    out->right_start = s_ws_right_start;
    return 1;
}

void kirby_widescreen_set_bg_pixel(int fb_x, int sy, uint32_t color, int opaque) {
    if (s_ws_bg_opq_frame != g_frame_count) return;
    if (fb_x < 0 || fb_x >= NES_MAX_RENDER_WIDTH || sy < 0 || sy >= 240) return;
    if ((uint16_t)(s_bg_opaque[sy][fb_x] & ~1u) != s_ws_epoch) return;
    s_bg_opaque[sy][fb_x] = (uint16_t)(s_ws_epoch + (uint16_t)(opaque != 0));
    if (s_ws_bg_col_frame == g_frame_count) {
        s_ws_bg_color[sy][fb_x] = color;
    }
}

static void render_widescreen_margin_sprites(uint32_t *out, int out_w, int out_h,
                                            int native_x0, int hud_split_y,
                                            uint8_t ppuctrl, const uint8_t *chr,
                                            uint32_t bg_color,
                                            int world_x, int total_world_width,
                                            int left_over, int right_start_sx) {
    (void)out_h;
    (void)bg_color;
    int spr_tall = (ppuctrl & 0x20) != 0;
    int spr_height = spr_tall ? 16 : 8;
    int spr_chr_base = (ppuctrl & 0x08) ? 0x1000 : 0x0000;

    for (int s = 0; s < 64; s++) {
        uint8_t spr_y = g_ppu_oam[s * 4 + 0];
        if (spr_y >= 0xEF) continue;
        int screen_x = g_ws_oam_sidecar ? (int)g_oam_x16[s] : (int)g_ppu_oam[s * 4 + 3];

        /* If entirely within native playfield interior, native pass already contains it */
        if (screen_x >= left_over && screen_x + 7 < right_start_sx) continue;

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

        float alpha = kirby_sprite_interpolator_get_alpha(s, screen_x, spr_y + 1, NULL);

        for (int row = 0; row < spr_height; row++) {
            int py = spr_y + 1 + row;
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
                int fx = native_x0 + screen_x + col;

                /* Render pixels in widescreen margins and reconstructed seam bands:
                 * Left band:  0 <= fx < native_x0 + left_over
                 * Right band: native_x0 + right_start_sx <= fx < out_w
                 */
                if (fx < 0 || fx >= out_w) continue;
                int is_left_margin  = (fx < native_x0 + left_over);
                int is_right_margin = (fx >= native_x0 + right_start_sx);
                if (!is_left_margin && !is_right_margin) continue;

                int wx_pixel = world_x + screen_x + col;
                if (wx_pixel < 0 || wx_pixel >= total_world_width) continue;

                if (fx >= NES_MAX_RENDER_WIDTH || s_spr_drawn[py][fx] == s_ws_epoch) continue;

                int bit = flip_h ? col : (7 - col);
                int ci = ((lo >> bit) & 1) | (((hi >> bit) & 1) << 1);
                if (ci == 0) continue;

                if (priority && s_bg_opaque[py][fx] == (uint16_t)(s_ws_epoch + 1u)) continue;

                size_t off = (size_t)py * out_w + fx;
                uint32_t spc;
                if (has_pal_override) {
                    spc = pal_override_argb[ci - 1];
                } else {
                    uint8_t nes_color = g_ppu_pal[(spr_pal * 4 + ci) & 0x1F] & 0x3F;
                    spc = g_nes_palette[nes_color];
                }

                if (alpha >= 0.0f && alpha < 1.0f) {
                    if (alpha <= 0.001f) continue;
                    uint32_t bgc = out[off];
                    uint32_t r_sp = (spc >> 16) & 0xFF;
                    uint32_t g_sp = (spc >> 8) & 0xFF;
                    uint32_t b_sp = spc & 0xFF;
                    uint32_t r_bg = (bgc >> 16) & 0xFF;
                    uint32_t g_bg = (bgc >> 8) & 0xFF;
                    uint32_t b_bg = bgc & 0xFF;

                    uint32_t r = (uint32_t)(alpha * r_sp + (1.0f - alpha) * r_bg + 0.5f);
                    uint32_t g = (uint32_t)(alpha * g_sp + (1.0f - alpha) * g_bg + 0.5f);
                    uint32_t b = (uint32_t)(alpha * b_sp + (1.0f - alpha) * b_bg + 0.5f);
                    if (r > 255) r = 255;
                    if (g > 255) g = 255;
                    if (b > 255) b = 255;
                    out[off] = 0xFF000000u | (r << 16) | (g << 8) | b;
                } else {
                    out[off] = spc;
                }
                s_spr_drawn[py][fx] = s_ws_epoch;
            }
        }
    }
}

/* Exact 7x20 periodic star wallpaper for the Pause screen top region
 * (tile_y 0..19, derived from decompressed Bank 28 $B30A). All tiles use
 * BG palette 2 where index 2 ($35) is the pause pink backdrop — NOT
 * g_ppu_pal[0], which is black ($0F). */
static const uint8_t s_pause_star_tiles[20][7] = {
    /* r00 */ { 0xBD, 0xBD, 0xBD, 0xBD, 0x8B, 0x9B, 0xAB },
    /* r01 */ { 0xBD, 0xBD, 0xBD, 0xBD, 0x8C, 0x9C, 0xAC },
    /* r02 */ { 0x8A, 0x9A, 0xAA, 0xBD, 0xBD, 0xBD, 0xBD },
    /* r03 */ { 0x8B, 0x9B, 0xAB, 0xBD, 0xBD, 0xBD, 0xBD },
    /* r04 */ { 0x8C, 0x9C, 0xAC, 0x8A, 0x9A, 0xAA, 0xBD },
    /* r05 */ { 0xBD, 0xBD, 0xBD, 0x8B, 0x9B, 0xAB, 0xBD },
    /* r06 */ { 0xBD, 0xBD, 0xBD, 0x8C, 0x9C, 0xAC, 0xBD },
    /* r07 */ { 0xBD, 0xBD, 0xBD, 0xBD, 0xBD, 0xBD, 0xBD },
    /* r08 */ { 0xBD, 0x8A, 0x9A, 0xAA, 0xBD, 0xBD, 0xBD },
    /* r09 */ { 0xBD, 0x8B, 0x9B, 0xAB, 0xBD, 0xBD, 0xBD },
    /* r10 */ { 0xAA, 0x8C, 0x9C, 0xAC, 0xBD, 0x8A, 0x9A },
    /* r11 */ { 0xAB, 0xBD, 0xBD, 0xBD, 0xBD, 0x8B, 0x9B },
    /* r12 */ { 0xAC, 0xBD, 0xBD, 0xBD, 0xBD, 0x8C, 0x9C },
    /* r13 */ { 0xBD, 0xBD, 0x8A, 0x9A, 0xAA, 0xBD, 0xBD },
    /* r14 */ { 0xBD, 0xBD, 0x8B, 0x9B, 0xAB, 0xBD, 0xBD },
    /* r15 */ { 0xBD, 0xBD, 0x8C, 0x9C, 0xAC, 0xBD, 0xBD },
    /* r16 */ { 0xBD, 0xBD, 0xBD, 0xBD, 0xBD, 0xBD, 0xBD },
    /* r17 */ { 0x8A, 0x9A, 0xAA, 0xBD, 0xBD, 0xBD, 0xBD },
    /* r18 */ { 0x8B, 0x9B, 0xAB, 0xBD, 0xBD, 0xBD, 0xBD },
    /* r19 */ { 0x8C, 0x9C, 0xAC, 0xBD, 0xBD, 0xBD, 0xBD },
};

static int render_pause_widescreen_margins(uint32_t *out, int out_w, int out_h, int native_x0) {
    extern int g_render_irq_fired;
    extern uint8_t g_render_irq_ppuctrl_before;
    extern uint8_t g_render_irq_ppumask_before;
    uint8_t ppuctrl = g_render_irq_fired ? g_render_irq_ppuctrl_before : g_ppuctrl;
    uint8_t play_mask = g_render_irq_fired ? g_render_irq_ppumask_before : g_ppumask;
    int chr_base = (ppuctrl & 0x10) ? 0x1000 : 0x0000;
    const uint8_t *chr = ppu_renderer_get_pre_irq_chr();
    if (!chr) chr = g_chr_ram;

    uint32_t bg_color = g_nes_palette[g_ppu_pal[0] & 0x3F];
    uint32_t colors[4][4];
    for (int p = 0; p < 4; p++) {
        colors[p][0] = bg_color;
        colors[p][1] = g_nes_palette[g_ppu_pal[(p * 4 + 1) & 0x1F] & 0x3F];
        colors[p][2] = g_nes_palette[g_ppu_pal[(p * 4 + 2) & 0x1F] & 0x3F];
        colors[p][3] = g_nes_palette[g_ppu_pal[(p * 4 + 3) & 0x1F] & 0x3F];
    }
    uint32_t pink_color = colors[2][2];

    int clip_over = (!(play_mask & 0x02)) ? 8 : 0;
    int top_h = (out_h < 160) ? out_h : 160;

    /* Top region (sy = 0..159): continuous 7x20 star wallpaper + left-8px unclip */
    for (int sy = 0; sy < top_h; sy++) {
        int ty = sy >> 3;
        int py = sy & 7;
        uint32_t *row_out = out + (size_t)sy * out_w;

        for (int fb_x = 0; fb_x < out_w; fb_x++) {
            int in_left_margin  = (fb_x < native_x0);
            int in_right_margin = (fb_x >= native_x0 + 256);
            int in_clip_band    = (clip_over > 0 && fb_x >= native_x0 && fb_x < native_x0 + clip_over);
            if (!in_left_margin && !in_right_margin && !in_clip_band) continue;

            int sx = fb_x - native_x0;
            int tile_x = (sx >= 0) ? (sx >> 3) : -(((-sx) + 7) >> 3);
            int pixel_in_tile = sx - tile_x * 8;
            int bit = 7 - pixel_in_tile;

            uint8_t tile_id;
            int pal_base;
            if (in_clip_band) {
                tile_id = g_ppu_nt[ty * 32 + 0];
                uint8_t attr = g_ppu_nt[0x3C0 + (ty >> 2) * 8 + 0];
                int sub_y = (ty >> 1) & 1;
                pal_base = (attr >> (sub_y * 4)) & 0x03;
            } else {
                int u = ((tile_x % 7) + 7) % 7;
                tile_id = s_pause_star_tiles[ty][u];
                pal_base = 2;
            }

            int chr_off = chr_base + (int)tile_id * 16 + py;
            uint8_t lo = chr[chr_off];
            uint8_t hi = chr[chr_off + 8];
            int ci = ((lo >> bit) & 1) | (((hi >> bit) & 1) << 1);
            row_out[fb_x] = colors[pal_base][ci];
        }
    }

    /* Bottom region (sy = 160..239): solid pink margins (both pause variants) */
    for (int sy = top_h; sy < out_h; sy++) {
        uint32_t *row_out = out + (size_t)sy * out_w;
        for (int fb_x = 0; fb_x < native_x0; fb_x++) {
            row_out[fb_x] = pink_color;
        }
        for (int fb_x = native_x0 + 256; fb_x < out_w; fb_x++) {
            row_out[fb_x] = pink_color;
        }
        for (int fb_x = native_x0; fb_x < native_x0 + clip_over; fb_x++) {
            if (fb_x >= 0 && fb_x < out_w && row_out[fb_x] == bg_color) {
                row_out[fb_x] = pink_color;
            }
        }
    }

    return 1;
}

static int render_intro_widescreen_margins(uint32_t *out, int out_w, int out_h, int native_x0) {
    uint32_t bg_color = g_nes_palette[g_ppu_pal[0] & 0x3F];
    for (int sy = 0; sy < out_h; sy++) {
        uint32_t *row_out = out + (size_t)sy * out_w;
        for (int fb_x = 0; fb_x < native_x0; fb_x++) {
            row_out[fb_x] = bg_color;
        }
        for (int fb_x = native_x0 + 256; fb_x < out_w; fb_x++) {
            row_out[fb_x] = bg_color;
        }
    }
    return 1;
}

static int render_story_widescreen_margins(uint32_t *out, int out_w, int out_h, int native_x0) {
    /* Fill margins with universal backdrop color first */
    render_intro_widescreen_margins(out, out_w, out_h, native_x0);

    /* Replicate the Story screen's falling background stars (8x16 OAM sprites
     * with prio == 1 and tile in {0x1F, 0x2D, 0x2F}, pal 0/2) periodically
     * every 256px across the widescreen margins. Including offset 0 (clipped
     * to outside [native_x0, native_x0 + 256)) finishes stars at x = 249..255. */
    extern int g_render_irq_fired;
    extern uint8_t g_render_irq_ppuctrl_before;
    uint8_t ppuctrl = g_render_irq_fired ? g_render_irq_ppuctrl_before : g_ppuctrl;
    int spr_tall = (ppuctrl & 0x20) != 0;
    int spr_height = spr_tall ? 16 : 8;
    int spr_chr_base = (ppuctrl & 0x08) ? 0x1000 : 0x0000;
    const uint8_t *chr = ppu_renderer_get_pre_irq_chr();
    if (!chr) chr = g_chr_ram;

    int max_tile_off = (out_w > 768) ? 512 : 256;

    for (int s = 0; s < 64; s++) {
        uint8_t spr_y = g_ppu_oam[s * 4 + 0];
        if (spr_y >= 0xEF) continue;
        uint8_t spr_tile = g_ppu_oam[s * 4 + 1];
        uint8_t spr_attr = g_ppu_oam[s * 4 + 2];
        if (!(spr_attr & 0x20)) continue; /* Only behind-BG falling stars */
        if (spr_tile != 0x1F && spr_tile != 0x2D && spr_tile != 0x2F) continue;

        int base_x = (int)g_ppu_oam[s * 4 + 3];
        int flip_h = (spr_attr >> 6) & 1;
        int flip_v = (spr_attr >> 7) & 1;
        int spr_pal = (spr_attr & 0x03) + 4;

        int tile_base, tile_chr_base;
        if (spr_tall) {
            tile_chr_base = (spr_tile & 1) ? 0x1000 : 0x0000;
            tile_base = spr_tile & 0xFE;
        } else {
            tile_chr_base = spr_chr_base;
            tile_base = spr_tile;
        }

        for (int row = 0; row < spr_height; row++) {
            int py = spr_y + 1 + row;
            if (py < 0 || py >= out_h) continue;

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
            uint32_t *row_out = out + (size_t)py * out_w;

            for (int col = 0; col < 8; col++) {
                int bit = flip_h ? col : (7 - col);
                int ci = ((lo >> bit) & 1) | (((hi >> bit) & 1) << 1);
                if (ci == 0) continue;
                uint32_t spc = g_nes_palette[g_ppu_pal[(spr_pal * 4 + ci) & 0x1F] & 0x3F];

                for (int off_x = -max_tile_off; off_x <= max_tile_off; off_x += 256) {
                    int fx = native_x0 + base_x + off_x + col;
                    if (fx < 0 || fx >= out_w) continue;
                    if (fx >= native_x0 && fx < native_x0 + 256) continue;
                    row_out[fx] = spc;
                }
            }
        }
    }
    return 1;
}

static uint8_t s_title_tiles[30][12];
static uint8_t s_title_pals[30][12];
static int s_title_tables_init = 0;

static void init_title_star_tables(void) {
    if (s_title_tables_init) return;
    s_title_tables_init = 1;

    static const uint8_t k_big_star[5][5] = {
        { 0xFF, 0xE6, 0xF6, 0xE0, 0xF0 },
        { 0xFF, 0xE7, 0xF7, 0xE1, 0xF1 },
        { 0xE5, 0xE8, 0xF8, 0xE2, 0xF2 },
        { 0xF5, 0xE9, 0xF9, 0xE3, 0xF3 },
        { 0xFF, 0xEA, 0xFA, 0xE4, 0xF4 },
    };
    static const uint8_t k_small_star[2][2] = {
        { 0xEC, 0xEE },
        { 0xED, 0xEF },
    };
    static const int k_big_pos[][2] = {
        { 2, 0 }, { 7, 5 }, { 2, 11 }, { 6, 18 }, { 2, 24 },
    };
    static const int k_small_pos[][2] = {
        { 9, 1 }, { 0, 6 }, { 4, 7 }, { 8, 12 }, { 0, 18 }, { 9, 25 }, { 8, 28 },
    };

    memset(s_title_tiles, 0xFF, sizeof(s_title_tiles));
    memset(s_title_pals, 0, sizeof(s_title_pals));

    for (size_t i = 0; i < sizeof(k_big_pos) / sizeof(k_big_pos[0]); i++) {
        int cx = k_big_pos[i][0];
        int cy = k_big_pos[i][1];
        for (int dy = 0; dy < 5; dy++) {
            for (int dx = 0; dx < 5; dx++) {
                uint8_t tid = k_big_star[dy][dx];
                if (tid == 0xFF) continue;
                int ry = cy + dy;
                int rx = cx + dx;
                if (ry >= 0 && ry < 30 && rx >= 0 && rx < 12) {
                    s_title_tiles[ry][rx] = tid;
                    s_title_pals[ry][rx] = 0;
                }
            }
        }
    }

    for (size_t i = 0; i < sizeof(k_small_pos) / sizeof(k_small_pos[0]); i++) {
        int cx = k_small_pos[i][0];
        int cy = k_small_pos[i][1];
        for (int dy = 0; dy < 2; dy++) {
            for (int dx = 0; dx < 2; dx++) {
                int ry = cy + dy;
                int rx = cx + dx;
                if (ry >= 0 && ry < 30 && rx >= 0 && rx < 12) {
                    s_title_tiles[ry][rx] = k_small_star[dy][dx];
                    s_title_pals[ry][rx] = 2;
                }
            }
        }
    }
}

static int render_title_widescreen_margins(uint32_t *out, int out_w, int out_h, int native_x0) {
    init_title_star_tables();

    extern int g_render_irq_fired;
    extern int g_render_irq_scanline;
    extern uint8_t g_render_irq_ppuctrl_before;
    extern uint8_t g_render_irq_scrolly_before;
    uint8_t ppuctrl = g_render_irq_fired ? g_render_irq_ppuctrl_before : g_ppuctrl;
    int chr_base = (ppuctrl & 0x10) ? 0x1000 : 0x0000;
    const uint8_t *chr = ppu_renderer_get_pre_irq_chr();
    if (!chr) chr = g_chr_ram;

    uint32_t bg_color = g_nes_palette[g_ppu_pal[0] & 0x3F];
    uint32_t cached_pal_colors[4][4];
    for (int p = 0; p < 4; p++) {
        cached_pal_colors[p][0] = bg_color;
        cached_pal_colors[p][1] = g_nes_palette[g_ppu_pal[(p * 4 + 1) & 0x1F] & 0x3F];
        cached_pal_colors[p][2] = g_nes_palette[g_ppu_pal[(p * 4 + 2) & 0x1F] & 0x3F];
        cached_pal_colors[p][3] = g_nes_palette[g_ppu_pal[(p * 4 + 3) & 0x1F] & 0x3F];
    }

    int split_y = (g_render_irq_fired && g_render_irq_scanline >= 0)
        ? (g_render_irq_scanline + 1)
        : out_h;
    if (split_y > out_h) split_y = out_h;
    int scroll_y = g_render_irq_fired ? (int)g_render_irq_scrolly_before : (int)g_ppuscroll_y;
    for (int margin = 0; margin < 2; margin++) {
        int x_start = (margin == 0) ? 0 : (native_x0 + 256);
        int x_end   = (margin == 0) ? native_x0 : out_w;

        for (int fb_x = x_start; fb_x < x_end; fb_x++) {
            int sx = fb_x - native_x0;
            int tile_x = (sx >= 0) ? (sx >> 3) : -(((-sx) + 7) >> 3);
            int pixel_in_tile = sx - tile_x * 8;
            int bit = 7 - pixel_in_tile;
            int u = (tile_x < 0)
                ? (((tile_x % 12) + 12) % 12)
                : ((tile_x - 32) % 12);

            for (int sy = 0; sy < split_y; sy++) {
                int wy = (sy + scroll_y) % 240;
                int ty = wy >> 3;
                int py = wy & 7;

                uint8_t tile_id;
                int pal_base;
                if (tile_x == -1 && ty == 16) {
                    /* Complete the clipped native big star at col 0..3, rows 14..18 */
                    tile_id = 0xE5;
                    pal_base = 0;
                } else if (tile_x == -1 && ty == 17) {
                    tile_id = 0xF5;
                    pal_base = 0;
                } else {
                    tile_id = s_title_tiles[ty][u];
                    pal_base = s_title_pals[ty][u];
                }

                int chr_off = chr_base + (int)tile_id * 16 + py;
                uint8_t lo = chr[chr_off];
                uint8_t hi = chr[chr_off + 8];
                int ci = ((lo >> bit) & 1) | (((hi >> bit) & 1) << 1);
                out[(size_t)sy * out_w + fb_x] = cached_pal_colors[pal_base][ci];
            }
            for (int sy = split_y; sy < out_h; sy++) {
                out[(size_t)sy * out_w + fb_x] = bg_color;
            }
        }
    }

    return 1;
}

static int render_subgame_explanation_widescreen_margins(uint32_t *out, int out_w, int out_h, int native_x0) {
    extern int g_render_irq_fired;
    extern uint8_t g_render_irq_ppuctrl_before;
    extern uint8_t g_render_irq_ppumask_before;
    uint8_t ppuctrl = g_render_irq_fired ? g_render_irq_ppuctrl_before : g_ppuctrl;
    uint8_t play_mask = g_render_irq_fired ? g_render_irq_ppumask_before : g_ppumask;
    int chr_base = (ppuctrl & 0x10) ? 0x1000 : 0x0000;
    const uint8_t *chr = ppu_renderer_get_pre_irq_chr();
    if (!chr) chr = g_chr_ram;

    /* Facility explanations (Arena, Warp Star Station, Museum — Bank 23 $8996)
     * inherit $36 = 0x18 (leftmost 8px BG clipped to backdrop pal[0]) while
     * col 0 uses tile $FC (pal0[1]). Unclip sx=0..7 when !(play_mask & 0x02). */
    int clip_over = (!(play_mask & 0x02)) ? 8 : 0;
    int left_end = native_x0 + clip_over;
    if (left_end > out_w) left_end = out_w;

    uint32_t bg_color = g_nes_palette[g_ppu_pal[0] & 0x3F];
    uint32_t pal0[4] = {
        bg_color,
        g_nes_palette[g_ppu_pal[1] & 0x3F],
        g_nes_palette[g_ppu_pal[2] & 0x3F],
        g_nes_palette[g_ppu_pal[3] & 0x3F],
    };

    for (int margin = 0; margin < 2; margin++) {
        int x_start = (margin == 0) ? 0 : (native_x0 + 256);
        int x_end   = (margin == 0) ? left_end : out_w;

        for (int fb_x = x_start; fb_x < x_end; fb_x++) {
            int sx = fb_x - native_x0;
            int tile_x = (sx >= 0) ? (sx >> 3) : -(((-sx) + 7) >> 3);
            int pixel_in_tile = sx - tile_x * 8;
            int bit = 7 - pixel_in_tile;
            int u = ((tile_x % 4) + 4) % 4;

            for (int sy = 0; sy < out_h; sy++) {
                int ty = sy >> 3;
                int py = sy & 7;
                uint8_t tile_id = g_ppu_nt[ty * 32 + u];
                int chr_off = chr_base + (int)tile_id * 16 + py;
                uint8_t lo = chr[chr_off];
                uint8_t hi = chr[chr_off + 8];
                int ci = ((lo >> bit) & 1) | (((hi >> bit) & 1) << 1);
                out[(size_t)sy * out_w + fb_x] = pal0[ci];
            }
        }
    }
    return 1;
}

static int render_egg_catcher_widescreen_margins(uint32_t *out, int out_w, int out_h, int native_x0) {
    /* Exact 6x6 periodic egg wallpaper on orange backdrop (pal 0). */
    static const uint8_t s_egg_bg_tiles[6][6] = {
        { 0x75, 0x02, 0x02, 0x02, 0x55, 0x65 },
        { 0x76, 0x02, 0x02, 0x02, 0x56, 0x01 },
        { 0x77, 0x02, 0x02, 0x02, 0x57, 0x67 },
        { 0x02, 0x02, 0x55, 0x65, 0x75, 0x02 },
        { 0x02, 0x02, 0x56, 0x01, 0x76, 0x02 },
        { 0x02, 0x02, 0x57, 0x67, 0x77, 0x02 },
    };

    extern int g_render_irq_fired;
    extern uint8_t g_render_irq_ppuctrl_before;
    uint8_t ppuctrl = g_render_irq_fired ? g_render_irq_ppuctrl_before : g_ppuctrl;
    int chr_base = (ppuctrl & 0x10) ? 0x1000 : 0x0000;
    const uint8_t *chr = ppu_renderer_get_pre_irq_chr();
    if (!chr) chr = g_chr_ram;

    uint32_t pal0[4] = {
        g_nes_palette[g_ppu_pal[0] & 0x3F],
        g_nes_palette[g_ppu_pal[1] & 0x3F],
        g_nes_palette[g_ppu_pal[2] & 0x3F],
        g_nes_palette[g_ppu_pal[3] & 0x3F],
    };

    for (int margin = 0; margin < 2; margin++) {
        int x_start = (margin == 0) ? 0 : (native_x0 + 256);
        int x_end   = (margin == 0) ? native_x0 : out_w;

        for (int fb_x = x_start; fb_x < x_end; fb_x++) {
            int sx = fb_x - native_x0;
            int tile_x = (sx >= 0) ? (sx >> 3) : -(((-sx) + 7) >> 3);
            int pixel_in_tile = sx - tile_x * 8;
            int bit = 7 - pixel_in_tile;
            int u = ((tile_x % 6) + 6) % 6;

            for (int sy = 0; sy < out_h; sy++) {
                int v = (sy >> 3) % 6;
                int py = sy & 7;
                uint8_t tile_id = s_egg_bg_tiles[v][u];
                int chr_off = chr_base + (int)tile_id * 16 + py;
                uint8_t lo = chr[chr_off];
                uint8_t hi = chr[chr_off + 8];
                int ci = ((lo >> bit) & 1) | (((hi >> bit) & 1) << 1);
                out[(size_t)sy * out_w + fb_x] = pal0[ci];
            }
        }
    }
    return 1;
}

static int render_crane_fever_widescreen_margins(uint32_t *out, int out_w, int out_h, int native_x0) {
    /* 8x30 periodic neon bubble/zigzag wallpaper (pal 3). Row 0 matches
     * cols 0..1 and 30..31 (0xA8, 0xB8); 2x2 bubbles (0xA4/0xB4/0x03/0xB5)
     * stay strictly inside u=1..2 and u=4..5 so edges never clip. */
    static const uint8_t s_crane_bg_tiles[30][8] = {
        { 0xA8, 0xB8, 0xA8, 0xB8, 0xA8, 0xB8, 0xA8, 0xB8 }, /* r00 */
        { 0x03, 0x03, 0x45, 0x03, 0x03, 0xA8, 0xB9, 0x03 }, /* r01 */
        { 0x03, 0xA4, 0xB4, 0x03, 0x03, 0x45, 0x03, 0x03 }, /* r02 */
        { 0x03, 0x03, 0xB5, 0x03, 0x03, 0x03, 0xA9, 0x03 }, /* r03 */
        { 0x03, 0x03, 0x03, 0x03, 0xA4, 0xB4, 0x03, 0x03 }, /* r04 */
        { 0x45, 0x03, 0x03, 0x03, 0x03, 0xB5, 0x03, 0x03 }, /* r05 */
        { 0x03, 0x03, 0xB9, 0x03, 0x03, 0x03, 0x03, 0x45 }, /* r06 */
        { 0x03, 0xA8, 0xB8, 0x03, 0x03, 0x45, 0x03, 0x03 }, /* r07 */
        { 0x03, 0x03, 0x03, 0x03, 0x03, 0x03, 0x03, 0x03 }, /* r08 */
        { 0x03, 0x03, 0x03, 0x45, 0xA4, 0xB4, 0x03, 0x03 }, /* r09 */
        { 0x03, 0xA4, 0xB4, 0x03, 0x03, 0xB5, 0x03, 0x03 }, /* r10 */
        { 0x03, 0x03, 0xB5, 0x03, 0xA9, 0x03, 0x03, 0x03 }, /* r11 */
        { 0x03, 0x45, 0x03, 0x03, 0x03, 0x03, 0xB8, 0x03 }, /* r12 */
        { 0x03, 0x03, 0x03, 0xA9, 0x03, 0x03, 0x03, 0x03 }, /* r13 */
        { 0x03, 0x03, 0x03, 0x03, 0x03, 0x45, 0x03, 0x03 }, /* r14 */
        { 0x03, 0xA4, 0xB4, 0x03, 0x03, 0x03, 0x03, 0x03 }, /* r15 */
        { 0x03, 0x03, 0xB5, 0x03, 0x03, 0x03, 0x45, 0x03 }, /* r16 */
        { 0x03, 0x03, 0x03, 0x03, 0xA9, 0xB9, 0x03, 0x03 }, /* r17 */
        { 0x45, 0x03, 0x03, 0x03, 0x03, 0x03, 0x03, 0x03 }, /* r18 */
        { 0x03, 0x03, 0xB9, 0x03, 0xA4, 0xB4, 0x03, 0x03 }, /* r19 */
        { 0x03, 0x03, 0x03, 0x03, 0x03, 0xB5, 0x03, 0x45 }, /* r20 */
        { 0x03, 0x03, 0x45, 0x03, 0x03, 0x03, 0x03, 0x03 }, /* r21 */
        { 0x03, 0x03, 0x03, 0x03, 0x03, 0x03, 0x03, 0x03 }, /* r22 */
        { 0x03, 0xB8, 0xB9, 0x03, 0x03, 0xA8, 0xB8, 0x03 }, /* r23 */
        { 0x03, 0x03, 0x03, 0x03, 0x03, 0x03, 0x03, 0x03 }, /* r24 */
        { 0x03, 0x03, 0x45, 0x03, 0xA4, 0xB4, 0x03, 0x03 }, /* r25 */
        { 0x03, 0x03, 0x03, 0x03, 0x03, 0xB5, 0x03, 0x45 }, /* r26 */
        { 0x03, 0xA9, 0x03, 0x03, 0x03, 0x03, 0xB9, 0x03 }, /* r27 */
        { 0x03, 0xA4, 0xB4, 0x03, 0x03, 0x03, 0x03, 0x03 }, /* r28 */
        { 0x03, 0x03, 0xB5, 0x03, 0x45, 0x03, 0x03, 0x03 }, /* r29 */
    };

    extern int g_render_irq_fired;
    extern uint8_t g_render_irq_ppuctrl_before;
    uint8_t ppuctrl = g_render_irq_fired ? g_render_irq_ppuctrl_before : g_ppuctrl;
    int chr_base = (ppuctrl & 0x10) ? 0x1000 : 0x0000;
    const uint8_t *chr = ppu_renderer_get_pre_irq_chr();
    if (!chr) chr = g_chr_ram;

    uint32_t pal3[4] = {
        g_nes_palette[g_ppu_pal[0] & 0x3F],
        g_nes_palette[g_ppu_pal[3 * 4 + 1] & 0x3F],
        g_nes_palette[g_ppu_pal[3 * 4 + 2] & 0x3F],
        g_nes_palette[g_ppu_pal[3 * 4 + 3] & 0x3F],
    };

    for (int margin = 0; margin < 2; margin++) {
        int x_start = (margin == 0) ? 0 : (native_x0 + 256);
        int x_end   = (margin == 0) ? native_x0 : out_w;

        for (int fb_x = x_start; fb_x < x_end; fb_x++) {
            int sx = fb_x - native_x0;
            int tile_x = (sx >= 0) ? (sx >> 3) : -(((-sx) + 7) >> 3);
            int pixel_in_tile = sx - tile_x * 8;
            int bit = 7 - pixel_in_tile;
            int u = ((tile_x % 8) + 8) % 8;

            for (int sy = 0; sy < out_h; sy++) {
                int ty = sy >> 3;
                int py = sy & 7;
                uint8_t tile_id = s_crane_bg_tiles[ty][u];
                int chr_off = chr_base + (int)tile_id * 16 + py;
                uint8_t lo = chr[chr_off];
                uint8_t hi = chr[chr_off + 8];
                int ci = ((lo >> bit) & 1) | (((hi >> bit) & 1) << 1);
                out[(size_t)sy * out_w + fb_x] = pal3[ci];
            }
        }
    }
    return 1;
}

static int render_quick_draw_widescreen_margins(uint32_t *out, int out_w, int out_h, int native_x0) {
    /* Quick Draw populates both physical nametables (NT0 + NT1 = 512px wide)
     * with clean desert/clouds/cacti scenery and black letterbox bars (r00..r05
     * and r22..r29). Read directly with live scroll_x/scroll_y. */
    extern int g_render_irq_fired;
    extern uint8_t g_render_irq_ppuctrl_before;
    uint8_t ppuctrl = g_render_irq_fired ? g_render_irq_ppuctrl_before : g_ppuctrl;
    int chr_base = (ppuctrl & 0x10) ? 0x1000 : 0x0000;
    const uint8_t *chr = ppu_renderer_get_pre_irq_chr();
    if (!chr) chr = g_chr_ram;

    uint32_t bg_color = g_nes_palette[g_ppu_pal[0] & 0x3F];
    uint32_t cached_pal_colors[4][4];
    for (int p = 0; p < 4; p++) {
        cached_pal_colors[p][0] = bg_color;
        cached_pal_colors[p][1] = g_nes_palette[g_ppu_pal[(p * 4 + 1) & 0x1F] & 0x3F];
        cached_pal_colors[p][2] = g_nes_palette[g_ppu_pal[(p * 4 + 2) & 0x1F] & 0x3F];
        cached_pal_colors[p][3] = g_nes_palette[g_ppu_pal[(p * 4 + 3) & 0x1F] & 0x3F];
    }

    int scroll_x = ((ppuctrl & 1) << 8) | (int)g_ppuscroll_x;
    int scroll_y = (int)g_ppuscroll_y;
    int neg_top = (scroll_y >= 240) ? (256 - scroll_y) : 0;

    for (int margin = 0; margin < 2; margin++) {
        int x_start = (margin == 0) ? 0 : (native_x0 + 256);
        int x_end   = (margin == 0) ? native_x0 : out_w;

        for (int fb_x = x_start; fb_x < x_end; fb_x++) {
            int sx = fb_x - native_x0;
            int wx = (scroll_x + sx) & 511;
            int phys_nt = (wx >> 8) & 1;
            int nt_col = (wx >> 3) & 31;
            int pixel_in_tile = wx & 7;
            int bit = 7 - pixel_in_tile;
            const uint8_t *nt = g_ppu_nt + phys_nt * 0x400;

            for (int sy = 0; sy < out_h; sy++) {
                if (sy < neg_top) {
                    out[(size_t)sy * out_w + fb_x] = 0xFF000000u;
                    continue;
                }
                int wy = (scroll_y >= 240) ? (sy - neg_top) : ((sy + scroll_y) % 240);
                int nt_row = wy >> 3;
                int py = wy & 7;
                uint8_t tile_id = nt[nt_row * 32 + nt_col];
                uint8_t attr = nt[0x3C0 + (nt_row >> 2) * 8 + (nt_col >> 2)];
                int shift = ((nt_row >> 1) & 1) * 4 + ((nt_col >> 1) & 1) * 2;
                int pal_base = (attr >> shift) & 3;
                int chr_off = chr_base + (int)tile_id * 16 + py;
                uint8_t lo = chr[chr_off];
                uint8_t hi = chr[chr_off + 8];
                int ci = ((lo >> bit) & 1) | (((hi >> bit) & 1) << 1);
                out[(size_t)sy * out_w + fb_x] = cached_pal_colors[pal_base][ci];
            }
        }
    }

    /* During negative vertical screen shake (scroll_y >= 240, e.g. 254 = -2px),
     * the native PPU reads coarse_y = 31 (attribute table bytes) for the top
     * neg_top scanlines. Mask them black across the center viewport so the
     * letterbox bar stays clean and matches both margins. */
    if (neg_top > 0) {
        int c_end = native_x0 + 256;
        if (c_end > out_w) c_end = out_w;
        int c_start = (native_x0 < 0) ? 0 : native_x0;
        for (int sy = 0; sy < neg_top && sy < out_h; sy++) {
            uint32_t *row_out = out + (size_t)sy * out_w;
            for (int fb_x = c_start; fb_x < c_end; fb_x++) {
                row_out[fb_x] = 0xFF000000u;
            }
        }
    }

    /* Original NES edge bug on "NO BONUS" ($47 == 0x60): residual OAM sprite
     * tile 0xDA sits at x = 254..255, y = 56, leaking a 2px ')' sliver on the
     * right edge of the native 4:3 sky. Repaint that tiny rectangle from the
     * live nametable without modifying OAM or RAM. */
    if (g_ram[0x47] == 0x60) {
        for (int s = 0; s < 64; s++) {
            uint8_t oy = g_ppu_oam[s * 4 + 0];
            uint8_t otile = g_ppu_oam[s * 4 + 1];
            uint8_t ox = g_ppu_oam[s * 4 + 3];
            if (otile == 0xDA && ox >= 252 && oy >= 48 && oy <= 64) {
                for (int sx = (int)ox; sx < 256; sx++) {
                    int fb_x = native_x0 + sx;
                    if (fb_x < 0 || fb_x >= out_w) continue;
                    int wx = (scroll_x + sx) & 511;
                    int phys_nt = (wx >> 8) & 1;
                    int nt_col = (wx >> 3) & 31;
                    int bit = 7 - (wx & 7);
                    const uint8_t *nt = g_ppu_nt + phys_nt * 0x400;
                    for (int sy = (int)oy + 1; sy <= (int)oy + 16 && sy < out_h; sy++) {
                        if (sy < neg_top) {
                            out[(size_t)sy * out_w + fb_x] = 0xFF000000u;
                            continue;
                        }
                        int wy = (scroll_y >= 240) ? (sy - neg_top) : ((sy + scroll_y) % 240);
                        int nt_row = wy >> 3;
                        int py = wy & 7;
                        uint8_t tile_id = nt[nt_row * 32 + nt_col];
                        uint8_t attr = nt[0x3C0 + (nt_row >> 2) * 8 + (nt_col >> 2)];
                        int shift = ((nt_row >> 1) & 1) * 4 + ((nt_col >> 1) & 1) * 2;
                        int pal_base = (attr >> shift) & 3;
                        int chr_off = chr_base + (int)tile_id * 16 + py;
                        uint8_t lo = chr[chr_off];
                        uint8_t hi = chr[chr_off + 8];
                        int ci = ((lo >> bit) & 1) | (((hi >> bit) & 1) << 1);
                        out[(size_t)sy * out_w + fb_x] = cached_pal_colors[pal_base][ci];
                    }
                }
            }
        }
    }
    return 1;
}

static int render_quick_draw_bonus_widescreen_margins(uint32_t *out, int out_w, int out_h, int native_x0) {
    /* Quick Draw Bonus summary screen: full-height sky (tile 0x01, pal 2)
     * in r00..r22, low cloud wisps (r23, pal 2), and periodic 10-column
     * desert mesas/horizon/sand (r24..r29, pal 3). Column u=9 (tile_x=-1)
     * places mesa left half 0x40/0x41 to complete the clipped mesa at col 0. */
    static const uint8_t s_qd_bonus_horizon[7][10] = {
        /* r23 (pal 2) */ { 0x01, 0x01, 0x01, 0x59, 0x01, 0x5A, 0x01, 0x01, 0x01, 0x01 },
        /* r24 (pal 3) */ { 0x50, 0x01, 0x46, 0x48, 0x4A, 0x50, 0x01, 0x01, 0x01, 0x40 },
        /* r25 (pal 3) */ { 0x51, 0x52, 0x47, 0x49, 0x4B, 0x51, 0x52, 0x53, 0x53, 0x41 },
        /* r26 (pal 3) */ { 0x57, 0x57, 0x57, 0x54, 0x54, 0x54, 0x56, 0x56, 0x54, 0x57 },
        /* r27 (pal 3) */ { 0x55, 0x55, 0x55, 0x55, 0x55, 0x55, 0x55, 0x55, 0x55, 0x55 },
        /* r28 (pal 3) */ { 0x00, 0x00, 0x58, 0x58, 0x58, 0x00, 0x00, 0x00, 0x00, 0x00 },
        /* r29 (pal 3) */ { 0x00, 0x58, 0x58, 0x58, 0x58, 0x58, 0x00, 0x00, 0x00, 0x00 },
    };

    extern int g_render_irq_fired;
    extern uint8_t g_render_irq_ppuctrl_before;
    uint8_t ppuctrl = g_render_irq_fired ? g_render_irq_ppuctrl_before : g_ppuctrl;
    int chr_base = (ppuctrl & 0x10) ? 0x1000 : 0x0000;
    const uint8_t *chr = ppu_renderer_get_pre_irq_chr();
    if (!chr) chr = g_chr_ram;

    uint32_t bg_color = g_nes_palette[g_ppu_pal[0] & 0x3F];
    uint32_t cached_pal_colors[4][4];
    for (int p = 0; p < 4; p++) {
        cached_pal_colors[p][0] = bg_color;
        cached_pal_colors[p][1] = g_nes_palette[g_ppu_pal[(p * 4 + 1) & 0x1F] & 0x3F];
        cached_pal_colors[p][2] = g_nes_palette[g_ppu_pal[(p * 4 + 2) & 0x1F] & 0x3F];
        cached_pal_colors[p][3] = g_nes_palette[g_ppu_pal[(p * 4 + 3) & 0x1F] & 0x3F];
    }

    for (int margin = 0; margin < 2; margin++) {
        int x_start = (margin == 0) ? 0 : (native_x0 + 256);
        int x_end   = (margin == 0) ? native_x0 : out_w;

        for (int fb_x = x_start; fb_x < x_end; fb_x++) {
            int sx = fb_x - native_x0;
            int tile_x = (sx >= 0) ? (sx >> 3) : -(((-sx) + 7) >> 3);
            int pixel_in_tile = sx - tile_x * 8;
            int bit = 7 - pixel_in_tile;
            int u = ((tile_x % 10) + 10) % 10;

            for (int sy = 0; sy < out_h; sy++) {
                int ty = sy >> 3;
                int py = sy & 7;
                uint8_t tile_id;
                int pal_base;
                if (ty < 23) {
                    tile_id = 0x01;
                    pal_base = 2;
                } else {
                    tile_id = s_qd_bonus_horizon[ty - 23][u];
                    pal_base = (ty == 23) ? 2 : 3;
                }
                int chr_off = chr_base + (int)tile_id * 16 + py;
                uint8_t lo = chr[chr_off];
                uint8_t hi = chr[chr_off + 8];
                int ci = ((lo >> bit) & 1) | (((hi >> bit) & 1) << 1);
                out[(size_t)sy * out_w + fb_x] = cached_pal_colors[pal_base][ci];
            }
        }
    }
    return 1;
}

static uint8_t s_star_frame_tiles[30][12];
static int s_star_frame_init = 0;

static void init_star_frame_tables(void) {
    if (s_star_frame_init) return;
    s_star_frame_init = 1;

    /* Scattered 12x30 periodic star wallpaper shared by Game Over (pal 0) and
     * World 1-7 opening animations (pal 3). Uses native fill tile $02, 2x2 big
     * star ($A0/$B0/$A1/$B1), and 1x1 small star ($B2). Kept light on cols 0
     * and 11 so seams against native col 0 and col 31 stay balanced. */
    static const int k_big_pos[][2] = {
        { 2,  0 }, { 8,  1 },
        { 5,  4 }, { 1,  7 },
        { 8,  9 }, { 3, 12 },
        { 7, 15 }, { 1, 18 },
        { 8, 21 }, { 4, 24 },
        { 1, 27 }, { 7, 28 },
    };
    static const int k_small_pos[][2] = {
        {  6,  0 }, {  0,  3 }, { 10,  4 },
        {  3,  6 }, { 10,  7 }, {  5, 10 },
        {  0, 11 }, {  6, 13 }, { 10, 14 },
        {  4, 17 }, { 10, 19 }, {  5, 20 },
        {  0, 22 }, {  7, 25 }, { 10, 26 },
        {  4, 28 },
    };

    memset(s_star_frame_tiles, 0x02, sizeof(s_star_frame_tiles));

    for (size_t i = 0; i < sizeof(k_big_pos) / sizeof(k_big_pos[0]); i++) {
        int cx = k_big_pos[i][0];
        int cy = k_big_pos[i][1];
        if (cx >= 0 && cx + 1 < 12 && cy >= 0 && cy + 1 < 30) {
            s_star_frame_tiles[cy][cx]         = 0xA0;
            s_star_frame_tiles[cy][cx + 1]     = 0xB0;
            s_star_frame_tiles[cy + 1][cx]     = 0xA1;
            s_star_frame_tiles[cy + 1][cx + 1] = 0xB1;
        }
    }
    for (size_t i = 0; i < sizeof(k_small_pos) / sizeof(k_small_pos[0]); i++) {
        int cx = k_small_pos[i][0];
        int cy = k_small_pos[i][1];
        if (cx >= 0 && cx < 12 && cy >= 0 && cy < 30) {
            if (s_star_frame_tiles[cy][cx] == 0x02) {
                s_star_frame_tiles[cy][cx] = 0xB2;
            }
        }
    }
}

static int render_star_frame_widescreen_margins(uint32_t *out, int out_w, int out_h,
                                                int native_x0, int pal_idx) {
    init_star_frame_tables();

    extern int g_render_irq_fired;
    extern uint8_t g_render_irq_ppuctrl_before;
    uint8_t ppuctrl = g_render_irq_fired ? g_render_irq_ppuctrl_before : g_ppuctrl;
    int chr_base = (ppuctrl & 0x10) ? 0x1000 : 0x0000;
    const uint8_t *chr = ppu_renderer_get_pre_irq_chr();
    if (!chr) chr = g_chr_ram;

    uint32_t pal[4] = {
        g_nes_palette[g_ppu_pal[0] & 0x3F],
        g_nes_palette[g_ppu_pal[(pal_idx * 4 + 1) & 0x1F] & 0x3F],
        g_nes_palette[g_ppu_pal[(pal_idx * 4 + 2) & 0x1F] & 0x3F],
        g_nes_palette[g_ppu_pal[(pal_idx * 4 + 3) & 0x1F] & 0x3F],
    };

    for (int margin = 0; margin < 2; margin++) {
        int x_start = (margin == 0) ? 0 : (native_x0 + 256);
        int x_end   = (margin == 0) ? native_x0 : out_w;

        for (int fb_x = x_start; fb_x < x_end; fb_x++) {
            int sx = fb_x - native_x0;
            int tile_x = (sx >= 0) ? (sx >> 3) : -(((-sx) + 7) >> 3);
            int pixel_in_tile = sx - tile_x * 8;
            int bit = 7 - pixel_in_tile;
            int u = (tile_x < 0)
                ? (((tile_x % 12) + 12) % 12)
                : ((tile_x - 32) % 12);

            for (int sy = 0; sy < out_h; sy++) {
                int ty = sy >> 3;
                int py = sy & 7;
                uint8_t tile_id = s_star_frame_tiles[ty][u];

                /* Complete any clipped big star on native col 0 (e.g. World 5
                 * Yogurt Yard has right-half 0xB0/0xB1 at col 0, rows 16..17). */
                if (tile_x == -1) {
                    uint8_t edge = g_ppu_nt[ty * 32 + 0];
                    if (edge == 0xB0) {
                        tile_id = 0xA0;
                    } else if (edge == 0xB1) {
                        tile_id = 0xA1;
                    }
                } else if (tile_x == 32) {
                    uint8_t edge = g_ppu_nt[ty * 32 + 31];
                    if (edge == 0xA0) {
                        tile_id = 0xB0;
                    } else if (edge == 0xA1) {
                        tile_id = 0xB1;
                    }
                }

                int chr_off = chr_base + (int)tile_id * 16 + py;
                uint8_t lo = chr[chr_off];
                uint8_t hi = chr[chr_off + 8];
                int ci = ((lo >> bit) & 1) | (((hi >> bit) & 1) << 1);
                out[(size_t)sy * out_w + fb_x] = pal[ci];
            }
        }
    }
    return 1;
}

/* Snapshot of World 8 Screen 0 ("LEVEL 8 / THE FOUNTAIN OF DREAMS") captured
 * while NT0 still holds it (row 5 col 0 == $B3 white bar divider), so that
 * when Bank 27 $A794 streams Screen 2 ($A85E, Fountain pedestal) over NT0,
 * the left widescreen margin never glitches. */
static uint8_t s_w8_screen0[1024];
static int s_w8_screen0_valid = 0;
static uint8_t s_w8_chr_c0[1024];
static int s_w8_chr_c0_valid = 0;
static uint8_t s_w8_screen2_cache[1024];
static int s_w8_screen2_cache_valid = 0;

/* Pre-decompress World 8 Screen 2 (8KB PRG bank 0x36 +$085E, identical in PRG0
 * and Rev 1) directly from the loaded PRG ROM image so wx = 512..767 renders
 * the true Fountain scenery from frame 0 without any pop-in at scroll_x = 256.
 * (At frame end the audio driver has swapped $A000 away from bank 0x36, so we
 * locate bank 0x36 relative to MMC3's fixed bank 0x3E returned by
 * mapper_get_fixed_bank(), after verifying the $A85E loader signature.) */
static int try_decompress_world8_screen2(uint8_t out[1024]) {
    if (mapper_get_type() != 4) return 0;
    const uint8_t *fixed_3e = mapper_get_fixed_bank();
    if (!fixed_3e) return 0;
    const uint8_t *b36 = fixed_3e - 8 * 0x2000;
    /* Verify PRG0 (+$0794) or Rev 1 (+$079C) signature: LDA #$5E; STA $16; LDA #$A8; STA $17 */
    static const uint8_t k_sig[8] = { 0xA9, 0x5E, 0x85, 0x16, 0xA9, 0xA8, 0x85, 0x17 };
    if (memcmp(b36 + 0x0794, k_sig, 8) != 0 &&
        memcmp(b36 + 0x079C, k_sig, 8) != 0) {
        return 0;
    }
    int pos = 0x085E;
    int o = 0;
    while (pos < 0x2000 && o <= 1024) {
        uint8_t cmd = b36[pos++];
        if (cmd == 0xFF) break;
        int real_cmd, length;
        if ((cmd & 0xE0) == 0xE0) {
            if (pos >= 0x2000) return 0;
            real_cmd = (cmd >> 2) & 7;
            length = (((cmd & 3) << 8) | b36[pos++]) + 1;
        } else {
            real_cmd = (cmd >> 5) & 7;
            length = (cmd & 0x1F) + 1;
        }
        if (real_cmd == 0) {
            if (o + length > 1024 || pos + length > 0x2000) return 0;
            for (int i = 0; i < length; i++) out[o++] = b36[pos++];
        } else if (real_cmd == 1) {
            if (o + length > 1024 || pos >= 0x2000) return 0;
            uint8_t b = b36[pos++];
            for (int i = 0; i < length; i++) out[o++] = b;
        } else if (real_cmd == 2) {
            if (o + length * 2 > 1024 || pos + 2 > 0x2000) return 0;
            uint8_t b1 = b36[pos++];
            uint8_t b2 = b36[pos++];
            for (int i = 0; i < length; i++) { out[o++] = b1; out[o++] = b2; }
        } else if (real_cmd == 3) {
            if (o + length > 1024 || pos >= 0x2000) return 0;
            uint8_t b = b36[pos++];
            for (int i = 0; i < length; i++) out[o++] = (uint8_t)(b + i);
        } else if (real_cmd == 4 || real_cmd == 5 || real_cmd == 6) {
            if (pos + 2 > 0x2000) return 0;
            int off = ((int)b36[pos] << 8) | b36[pos + 1];
            pos += 2;
            if (o + length > 1024) return 0;
            for (int i = 0; i < length; i++) {
                int src = (real_cmd == 6) ? (off - i) : (off + i);
                if (src < 0 || src >= o) return 0;
                uint8_t v = out[src];
                if (real_cmd == 5) {
                    v = (uint8_t)(((v & 0xF0u) >> 4) | ((v & 0x0Fu) << 4));
                    v = (uint8_t)(((v & 0xCCu) >> 2) | ((v & 0x33u) << 2));
                    v = (uint8_t)(((v & 0xAAu) >> 1) | ((v & 0x55u) << 1));
                }
                out[o++] = v;
            }
        } else {
            return 0;
        }
    }
    return (o == 1024 &&
            out[5 * 32 + 0] != 0xB3 &&
            out[24 * 32 + 0] == 0x68 &&
            out[24 * 32 + 31] == 0x78);
}

static void sample_world8_nt(const uint8_t *nt, int nt_row, int nt_col,
                             uint8_t *out_tile, int *out_pal) {
    *out_tile = nt[nt_row * 32 + nt_col];
    uint8_t attr = nt[0x3C0 + (nt_row >> 2) * 8 + (nt_col >> 2)];
    int shift = ((nt_row >> 1) & 1) * 4 + ((nt_col >> 1) & 1) * 2;
    *out_pal = (attr >> shift) & 3;
}

/* Left extension of World 8 Screen 0 (wx < 0, tile_x < 0):
 *  - r00..r04 & r23..r29: magenta star bars (pal 1, matching Screen 0)
 *  - r05 / r22: white divider ($B3) / purple shadow ($03) (pal 1)
 *  - r06..r11: night sky ($02, pal 0) + cloud completion at tile_x=-2..-1 + periodic clouds
 *  - r12..r17: horizon ($9E, pal 3) / cloud reflections (pal 2) + purple lake ($00)
 *  - r18..r21: high dotted stone walkway (pal 3, aligned with Screen 0 col 0 = 68/01/77/01)
 */
static void sample_world8_left_ext(int tile_x, int nt_row,
                                   uint8_t *out_tile, int *out_pal) {
    static const uint8_t k_top_bar[5][12] = {
        { 0x02, 0x02, 0x02, 0x02, 0x02, 0x02, 0x02, 0x02, 0x02, 0x02, 0x02, 0x02 },
        { 0x02, 0x02, 0xB2, 0x02, 0x02, 0x02, 0x02, 0x02, 0x02, 0xB2, 0x02, 0x02 },
        { 0x02, 0x02, 0x02, 0x02, 0xA0, 0xB0, 0x02, 0x02, 0x02, 0x02, 0x02, 0x02 },
        { 0x02, 0x02, 0x02, 0x02, 0xA1, 0xB1, 0x02, 0x02, 0x02, 0x02, 0x02, 0x02 },
        { 0x02, 0x02, 0x02, 0x02, 0x02, 0x02, 0x02, 0xB2, 0x02, 0x02, 0x02, 0x02 },
    };
    static const uint8_t k_bot_bar[7][12] = {
        { 0x02, 0x02, 0x02, 0x02, 0x02, 0x02, 0x02, 0x02, 0x02, 0x02, 0x02, 0x02 },
        { 0x02, 0x02, 0x02, 0x02, 0x02, 0xB2, 0x02, 0x02, 0x02, 0x02, 0x02, 0x02 },
        { 0x02, 0x02, 0x02, 0x02, 0x02, 0x02, 0x02, 0x02, 0x02, 0x02, 0x02, 0x02 },
        { 0x02, 0xA0, 0xB0, 0x02, 0x02, 0x02, 0x02, 0x02, 0xA0, 0xB0, 0x02, 0x02 },
        { 0x02, 0xA1, 0xB1, 0x02, 0x02, 0x02, 0x02, 0x02, 0xA1, 0xB1, 0x02, 0x02 },
        { 0x02, 0x02, 0x02, 0x02, 0xB2, 0x02, 0x02, 0x02, 0x02, 0x02, 0x02, 0x02 },
        { 0x02, 0x02, 0x02, 0x02, 0x02, 0x02, 0x02, 0x02, 0x02, 0x02, 0x02, 0x02 },
    };
    int u = ((tile_x % 12) + 12) % 12;

    if (nt_row <= 4) {
        *out_tile = k_top_bar[nt_row][u];
        *out_pal = 1;
        return;
    }
    if (nt_row == 5) {
        *out_tile = 0xB3;
        *out_pal = 1;
        return;
    }
    if (nt_row == 22) {
        *out_tile = 0x03;
        *out_pal = 1;
        return;
    }
    if (nt_row >= 23) {
        *out_tile = k_bot_bar[nt_row - 23][u];
        *out_pal = 1;
        return;
    }
    if (nt_row >= 18) {
        /* Dotted stone walkway aligned with Screen 0 col 0 (even = 68/01/77/01,
         * odd = 76/77/01/77, periodic vertical seam at tile_x % 6 == -1? Keep
         * smooth 2-col pattern with occasional block border at u == 5). */
        static const uint8_t k_walk_even[4] = { 0x68, 0x01, 0x77, 0x01 };
        static const uint8_t k_walk_odd[4]  = { 0x76, 0x77, 0x01, 0x77 };
        static const uint8_t k_walk_seam[4] = { 0x66, 0x67, 0x77, 0x01 };
        int r = nt_row - 18;
        if (u == 4) {
            *out_tile = k_walk_seam[r];
        } else if ((tile_x & 1) == 0) {
            *out_tile = k_walk_even[r];
        } else {
            *out_tile = k_walk_odd[r];
        }
        *out_pal = 3;
        return;
    }

    /* Complete clipped left slope of Screen 0 col 0 cloud (rows 9..13) */
    if (tile_x == -2) {
        if (nt_row == 11) { *out_tile = 0x88; *out_pal = 0; return; }
        if (nt_row == 12) { *out_tile = 0x8C; *out_pal = 2; return; }
        if (nt_row == 13) { *out_tile = 0x00; *out_pal = 2; return; }
    } else if (tile_x == -1) {
        if (nt_row == 10) { *out_tile = 0x88; *out_pal = 0; return; }
        if (nt_row == 11) { *out_tile = 0x89; *out_pal = 0; return; }
        if (nt_row == 12) { *out_tile = 0x8D; *out_pal = 2; return; }
        if (nt_row == 13) { *out_tile = 0x9D; *out_pal = 2; return; }
    } else if (u >= 2 && u <= 7 && nt_row >= 9 && nt_row <= 13) {
        /* Periodic pink cloud + reflection matching Screen 0/1 geometry */
        static const uint8_t k_cloud[5][6] = {
            /* r09 */ { 0x02, 0x02, 0x88, 0x98, 0x02, 0x02 },
            /* r10 */ { 0x02, 0x88, 0x89, 0x99, 0x98, 0x02 },
            /* r11 */ { 0x88, 0x89, 0x8A, 0x9A, 0x99, 0x98 },
            /* r12 */ { 0x8C, 0x8D, 0x02, 0x02, 0x02, 0x9C },
            /* r13 */ { 0x00, 0x9D, 0x8C, 0x9C, 0x9D, 0x00 },
        };
        *out_tile = k_cloud[nt_row - 9][u - 2];
        *out_pal = (nt_row <= 11) ? 0 : 2;
        return;
    }

    if (nt_row <= 11) {
        *out_tile = 0x02;
        *out_pal = 0;
    } else if (nt_row == 12) {
        *out_tile = 0x9E;
        *out_pal = 3;
    } else {
        *out_tile = 0x00;
        *out_pal = 0;
    }
}

/* Right extension of World 8 Screen 2 (wx >= 768, tile_x >= 96):
 * Completes Screen 2 col 31's clipped tall cloud at tile_x = 96..98 (r08..r14)
 * and otherwise tiles NT1 cols 8..29 (22-column seamless panoramic Fountain
 * scenery: col 8..10 have open water at r14 so k_rcloud never clips any pillar
 * cap, col 8 starts a fresh dotted stone block, and col 29 ends on open sky).
 */
static void sample_world8_right_ext(const uint8_t *nt1, int tile_x, int nt_row,
                                    uint8_t *out_tile, int *out_pal) {
    if (tile_x >= 96 && tile_x <= 98 && nt_row >= 8 && nt_row <= 14) {
        static const uint8_t k_rcloud[7][3] = {
            /* r08 */ { 0x98, 0x02, 0x02 },
            /* r09 */ { 0x99, 0x98, 0x02 },
            /* r10 */ { 0x9A, 0x99, 0x98 },
            /* r11 */ { 0x99, 0x9A, 0x99 },
            /* r12 */ { 0x02, 0x02, 0x9C },
            /* r13 */ { 0x9C, 0x9D, 0x00 },
            /* r14 */ { 0x9D, 0x00, 0x00 },
        };
        *out_tile = k_rcloud[nt_row - 8][tile_x - 96];
        *out_pal = (nt_row <= 11) ? 0 : 2;
        return;
    }
    int nt_col = 8 + ((tile_x - 96) % 22);
    sample_world8_nt(nt1, nt_row, nt_col, out_tile, out_pal);
}

static int render_world8_intro_widescreen_margins(uint32_t *out, int out_w, int out_h, int native_x0) {
    extern int g_render_irq_fired;
    extern uint8_t g_render_irq_ppuctrl_before;
    uint8_t ppuctrl = g_render_irq_fired ? g_render_irq_ppuctrl_before : g_ppuctrl;
    int chr_base = (ppuctrl & 0x10) ? 0x1000 : 0x0000;
    const uint8_t *chr = ppu_renderer_get_pre_irq_chr();
    if (!chr) chr = g_chr_ram;

    /* Preserve Screen 0 and its $C0 CHR bank (tiles $00..$3F: title font + bar
     * fill) while NT0 is completely intact (before Bank 27 $A794 streams Screen 2
     * from row 0 downwards and Bank 23 $8A1D switches $44 from $C0 to $00). */
    const int nt0_is_screen0 = (g_ppu_nt[5 * 32 + 0] == 0xB3 &&
                                g_ppu_nt[2 * 32 + 4] == 0xA0);
    if (nt0_is_screen0 && g_ram[0x44] == 0xC0) {
        memcpy(s_w8_screen0, g_ppu_nt, 1024);
        s_w8_screen0_valid = 1;
        memcpy(s_w8_chr_c0, chr + chr_base, 1024);
        s_w8_chr_c0_valid = 1;
    }

    const uint8_t *screen0 = s_w8_screen0_valid ? s_w8_screen0 : g_ppu_nt;
    const uint8_t *screen1 = g_ppu_nt + 0x400;
    const uint8_t *screen2 = NULL;
    /* Bank 27 $A794 decompresses all 1024 bytes of Screen 2 into $68C8 before
     * streaming it row-by-row (rows 0..29 + attr rows 30..31) into NT0 over 32
     * frames. Never switch screen2 to g_ppu_nt on row 24 alone: rows 25..29
     * and the attribute table ($3C0..$3FF, written last on frames 30..31)
     * still hold Screen 0's pink star bars for 7 more frames! */
    const uint8_t *sram_nt = g_sram + (0x68C8 - 0x6000);
    const int sram_is_screen2 = (sram_nt[5 * 32 + 0] != 0xB3 &&
                                 sram_nt[24 * 32 + 0] == 0x68 &&
                                 sram_nt[24 * 32 + 31] == 0x78);
    const int nt0_is_screen2_complete = (!nt0_is_screen0 &&
                                         g_ppu_nt[24 * 32 + 0] == 0x68 &&
                                         g_ppu_nt[24 * 32 + 31] == 0x78 &&
                                         g_ppu_nt[0x3C0] != 0x55 &&
                                         g_ppu_nt[0x3FF] != 0x55 &&
                                         g_ppu_nt[0x3FF] != 0x05);
    if (nt0_is_screen2_complete) {
        screen2 = g_ppu_nt;
    } else if (sram_is_screen2) {
        screen2 = sram_nt;
    } else {
        if (!s_w8_screen2_cache_valid) {
            s_w8_screen2_cache_valid = try_decompress_world8_screen2(s_w8_screen2_cache);
        }
        if (s_w8_screen2_cache_valid) {
            screen2 = s_w8_screen2_cache;
        }
    }

    uint32_t bg_color = g_nes_palette[g_ppu_pal[0] & 0x3F];
    uint32_t cached_pal_colors[4][4];
    for (int p = 0; p < 4; p++) {
        cached_pal_colors[p][0] = bg_color;
        cached_pal_colors[p][1] = g_nes_palette[g_ppu_pal[(p * 4 + 1) & 0x1F] & 0x3F];
        cached_pal_colors[p][2] = g_nes_palette[g_ppu_pal[(p * 4 + 2) & 0x1F] & 0x3F];
        cached_pal_colors[p][3] = g_nes_palette[g_ppu_pal[(p * 4 + 3) & 0x1F] & 0x3F];
    }

    int scroll_x = (int)(int16_t)(g_ram[0xDD] | (g_ram[0xDE] << 8)) + (int8_t)g_ram[0x01A3];
    int scroll_y = (int)g_ppuscroll_y;
    int neg_top = (scroll_y >= 240) ? (256 - scroll_y) : 0;
    /* Night sky fill color (tile $02 in pal 0 = all ci 2) for negative vertical shake */
    uint32_t sky_color = cached_pal_colors[0][2];

    /* During horizontal screenshake past world bounds (e.g. scroll_x = 514),
     * the native PPU wraps wx >= 768 back to NT1 col 0 (stone ramp) inside the
     * rightmost (scroll_x - 512) pixels of the 256px center. Similarly, while
     * NT0 is mid-stream from Screen 0 to Screen 2 (screen2 != g_ppu_nt) and
     * scroll_x > 256, the rightmost (scroll_x - 256) pixels of the center read
     * half-overwritten NT0 col 0. Extend the margin pass inward over those
     * wrapped/streaming columns so they render cleanly. */
    int left_end = native_x0 + ((scroll_x < 0) ? (-scroll_x) : 0);
    if (left_end > native_x0 + 256) left_end = native_x0 + 256;
    if (left_end > out_w) left_end = out_w;
    int right_overlap = 0;
    if (scroll_x > 512) {
        right_overlap = scroll_x - 512;
    } else if (screen2 != NULL && screen2 != g_ppu_nt && scroll_x > 256) {
        right_overlap = scroll_x - 256;
    }
    int right_start = native_x0 + 256 - right_overlap;
    if (right_start < native_x0) right_start = native_x0;
    if (right_start < 0) right_start = 0;

    s_ws_epoch = (uint16_t)(s_ws_epoch + 2u);
    if (s_ws_epoch == 0) {
        memset(s_bg_opaque, 0, sizeof(s_bg_opaque));
        memset(s_spr_drawn, 0, sizeof(s_spr_drawn));
        s_ws_epoch = 2;
    }
    const uint16_t ws_epoch = s_ws_epoch;

    for (int margin = 0; margin < 2; margin++) {
        int x_start = (margin == 0) ? 0 : right_start;
        int x_end   = (margin == 0) ? left_end : out_w;

        for (int fb_x = x_start; fb_x < x_end; fb_x++) {
            int sx = fb_x - native_x0;
            int wx = scroll_x + sx;
            int tile_x = (wx >= 0) ? (wx >> 3) : -(((-wx) + 7) >> 3);
            int pixel_in_tile = wx - tile_x * 8;
            int bit = 7 - pixel_in_tile;
            const int fb_x_valid = (fb_x >= 0 && fb_x < NES_MAX_RENDER_WIDTH);

            for (int sy = 0; sy < out_h; sy++) {
                if (sy < neg_top) {
                    out[(size_t)sy * out_w + fb_x] = sky_color;
                    if (fb_x_valid) s_bg_opaque[sy][fb_x] = ws_epoch;
                    continue;
                }
                int wy = (scroll_y >= 240) ? (sy - neg_top) : ((sy + scroll_y) % 240);
                int nt_row = wy >> 3;
                int py = wy & 7;
                uint8_t tile_id;
                int pal_base;

                if (tile_x < 0) {
                    sample_world8_left_ext(tile_x, nt_row, &tile_id, &pal_base);
                } else if (tile_x < 32) {
                    sample_world8_nt(screen0, nt_row, tile_x, &tile_id, &pal_base);
                } else if (tile_x < 64) {
                    sample_world8_nt(screen1, nt_row, tile_x - 32, &tile_id, &pal_base);
                } else if (tile_x < 96 && screen2 != NULL) {
                    sample_world8_nt(screen2, nt_row, tile_x - 64, &tile_id, &pal_base);
                } else if (tile_x < 96) {
                    /* Screen 2 not yet decompressed: complete NT1 col 31's clipped
                     * cloud at tile_x=64..65 and extend NT1 cols 6..29 seamlessly */
                    if (tile_x == 64 && nt_row >= 10 && nt_row <= 13) {
                        static const uint8_t k_s1_rcloud0[4] = { 0x98, 0x99, 0x8D, 0x9D };
                        tile_id = k_s1_rcloud0[nt_row - 10];
                        pal_base = (nt_row <= 11) ? 0 : 2;
                    } else if (tile_x == 65 && nt_row >= 11 && nt_row <= 13) {
                        static const uint8_t k_s1_rcloud1[3] = { 0x98, 0x9C, 0x00 };
                        tile_id = k_s1_rcloud1[nt_row - 11];
                        pal_base = (nt_row <= 11) ? 0 : 2;
                    } else {
                        int nt_col = 8 + ((tile_x - 64) % 22);
                        sample_world8_nt(screen1, nt_row, nt_col, &tile_id, &pal_base);
                    }
                } else {
                    sample_world8_right_ext(screen1, tile_x, nt_row, &tile_id, &pal_base);
                }

                const uint8_t *tile_chr = chr + chr_base;
                if (tile_x < 32 && tile_id < 0x40 && g_ram[0x44] != 0xC0 && s_w8_chr_c0_valid) {
                    tile_chr = s_w8_chr_c0;
                }
                int chr_off = (int)tile_id * 16 + py;
                uint8_t lo = tile_chr[chr_off];
                uint8_t hi = tile_chr[chr_off + 8];
                int ci = ((lo >> bit) & 1) | (((hi >> bit) & 1) << 1);
                out[(size_t)sy * out_w + fb_x] = cached_pal_colors[pal_base][ci];
                if (fb_x_valid) {
                    s_bg_opaque[sy][fb_x] = (uint16_t)(ws_epoch + (ci != 0 ? 1u : 0u));
                }
            }
        }
    }

    /* During negative vertical screenshake (scroll_y >= 240), mask the top
     * neg_top scanlines of the center viewport with sky_color so native NES
     * coarse_y=31 attribute-table garbage matches both margins cleanly. */
    if (neg_top > 0) {
        int c_start = (native_x0 < 0) ? 0 : native_x0;
        int c_end = native_x0 + 256;
        if (c_end > out_w) c_end = out_w;
        for (int sy = 0; sy < neg_top && sy < out_h; sy++) {
            uint32_t *row_out = out + (size_t)sy * out_w;
            for (int fb_x = c_start; fb_x < c_end; fb_x++) {
                row_out[fb_x] = sky_color;
            }
        }
    }

    /* While $44 == $C0 (Screen 0/1 before Bank 23 $8A1D switches $44 -> $00),
     * Screen 2 sprites at wx >= 512 (such as the Fountain water jet) do not
     * yet have their CHR bank $00 loaded, so clamp margin sprites to wx < 512. */
    int spr_world_width = (g_ram[0x44] == 0xC0) ? 512 : 768;
    render_widescreen_margin_sprites(out, out_w, out_h, native_x0, out_h,
                                     ppuctrl, chr, bg_color,
                                     scroll_x, spr_world_width,
                                     left_end - native_x0, right_start - native_x0);
    return 1;
}

static void extend_hud_widescreen_margins(uint32_t *out, int out_w, int out_h,
                                          int native_x0, int hud_split_y,
                                          int clip_over) {
    if (out_w <= 256 || hud_split_y >= out_h) return;
    int left_end = native_x0 + clip_over;
    if (left_end < 0) left_end = 0;
    if (left_end > out_w) left_end = out_w;
    int right_start = native_x0 + 256;
    if (right_start < 0) right_start = 0;
    if (right_start > out_w) right_start = out_w;
    if (s_expand_hud_enabled) {
        int left_src = native_x0 + clip_over;
        int right_src = native_x0 + 255;
        int have_left = (left_end > 0 && left_src >= 0 && left_src < out_w);
        int have_right = (right_start < out_w && right_src >= 0 && right_src < out_w);
        for (int sy = hud_split_y; sy < out_h; sy++) {
            uint32_t *row_out = out + (size_t)sy * out_w;
            if (have_left) {
                uint32_t lc = row_out[left_src];
                for (int fb_x = 0; fb_x < left_end; fb_x++) row_out[fb_x] = lc;
            }
            if (have_right) {
                uint32_t rc = row_out[right_src];
                for (int fb_x = right_start; fb_x < out_w; fb_x++) row_out[fb_x] = rc;
            }
        }
    } else {
        for (int sy = hud_split_y; sy < out_h; sy++) {
            uint32_t *row_out = out + (size_t)sy * out_w;
            for (int fb_x = 0; fb_x < left_end; fb_x++) row_out[fb_x] = 0xFF000000u;
            for (int fb_x = right_start; fb_x < out_w; fb_x++) row_out[fb_x] = 0xFF000000u;
        }
    }
}

/* Continuous per-scanline parallax / horizontal-loop widescreen renderer for
 * 1-screen-wide IRQ-driven scenes:
 *   - $0180 == 2 (Room $000F): Nightmare Orb flight (multi-band parallax $FB86)
 *   - $0180 == 3 (Room $0011): Ending Credits (multi-band parallax $FB86)
 *   - $0180 == 5 (Room $0010): Nightmare Wizard / Moon (fast scroll $CB0B)
 * Reads each scanline's exact PPU scroll recorded by render_frame_native() and
 * wraps the 256px horizontal nametable seamlessly into both widescreen margins
 * (plus leftmost 8px unclip), avoiding OOB fade seams and clean-scrolling tear. */
static int render_parallax_irq_widescreen(uint32_t *out, int out_w, int out_h,
                                          int native_x0, int hud_split_y,
                                          uint8_t ppuctrl, uint8_t play_mask,
                                          const uint8_t *chr, uint32_t bg_color,
                                          const uint32_t cached_pal_colors[4][4],
                                          int world_y, int record_ws_bg,
                                          uint16_t ws_epoch) {
    int clip_over = (!(play_mask & 0x02)) ? 8 : 0;
    int spr_clip_over = (!(play_mask & 0x04)) ? 8 : 0;
    int is_nightmare_orb = (kirby_current_room_id() == 0x000F);

    int left_end = native_x0 + clip_over;
    if (left_end < 0) left_end = 0;
    if (left_end > out_w) left_end = out_w;
    int right_start = native_x0 + 256;
    if (right_start < 0) right_start = 0;
    if (right_start > out_w) right_start = out_w;
    s_ws_left_end = left_end;
    s_ws_right_start = right_start;

    for (int sy = 0; sy < hud_split_y; sy++) {
        PpuScanlineScroll sc;
        if (!ppu_renderer_get_scanline_scroll(sy, &sc)) continue;

        int chr_base = (sc.ppuctrl & 0x10) ? 0x1000 : 0x0000;
        int phys_nt = sc.nt_row & 1; /* mirroring == 3 (horizontal) */
        const uint8_t *nt_tiles = g_ppu_nt + ((phys_nt * 0x400 + sc.local_ty * 32) & 0x0FFF);
        const uint8_t *nt_attrs = g_ppu_nt + ((phys_nt * 0x400 + 0x3C0 + (sc.local_ty >> 2) * 8) & 0x0FFF);
        int attr_shift_y = ((sc.local_ty >> 1) & 1) << 2;
        int wy = world_y + sy;
        int suppress_moon = is_nightmare_orb && (wy >= 72) && (wy < 160);
        uint32_t *row_out = out + (size_t)sy * out_w;

        for (int band = 0; band < 2; band++) {
            int x_start = (band == 0) ? 0 : right_start;
            int x_end   = (band == 0) ? left_end : out_w;
            for (int fb_x = x_start; fb_x < x_end; fb_x++) {
                int sx = fb_x - native_x0;
                int nt_x = (sc.origin_x + sx) & 0xFF;
                int nt_col = nt_x >> 3;
                int bit = 7 - (nt_x & 7);

                /* In ultrawide (>16:9, e.g. 21:9), avoid repeating the single
                 * centered Moon landmark (cols 12..19) in the outer margins by
                 * sampling adjacent starry sky on the same scanline. */
                if (suppress_moon && (fb_x < native_x0 || fb_x >= native_x0 + 256) &&
                    nt_col >= 12 && nt_col <= 19) {
                    nt_col = (nt_col + 12) & 31;
                }

                uint8_t tile_id = nt_tiles[nt_col];
                uint8_t attr = nt_attrs[nt_col >> 2];
                int pal_base = (attr >> (attr_shift_y | (nt_col & 2))) & 0x03;
                int chr_off = chr_base + (int)tile_id * 16 + sc.tile_row;
                uint8_t lo = chr[chr_off];
                uint8_t hi = chr[chr_off + 8];
                int ci = ((lo >> bit) & 1) | (((hi >> bit) & 1) << 1);
                uint32_t px = cached_pal_colors[pal_base][ci];
                row_out[fb_x] = px;

                if (fb_x >= 0 && fb_x < NES_MAX_RENDER_WIDTH) {
                    s_bg_opaque[sy][fb_x] = (uint16_t)(ws_epoch + (uint16_t)(ci != 0));
                    if (record_ws_bg) {
                        s_ws_bg_color[sy][fb_x] = px;
                    }
                }
            }
        }
    }

    extend_hud_widescreen_margins(out, out_w, out_h, native_x0, hud_split_y, clip_over);

    render_widescreen_margin_sprites(out, out_w, out_h, native_x0, hud_split_y,
                                     ppuctrl, chr, bg_color,
                                     0, 256, spr_clip_over, 256);

    if (out_w > 256) {
        kirby_sprite_interpolator_render_ghosts(out, out_w, out_h, native_x0);
    }

    return 1;
}

int kirby_widescreen_render(uint32_t *out, int out_w, int out_h,
                            int native_x0, const uint32_t *native,
                            void *user) {
    (void)user;
    s_ws_bg_opq_frame = (uint64_t)-1;
    s_ws_bg_col_frame = (uint64_t)-1;
    if (!out || out_w <= 0 || out_h != 240 || native_x0 < 0 || native_x0 > out_w) return 0;
    if (out_w <= 256 && !s_clean_scrolling_enabled) return 0;

    /* Gating conditions: strictly in-stage / hub gameplay (World 1 hub is room 0x0000) */
    if (!kirby_is_in_active_room()) {
        if (out_w > 256) {
            if (kirby_is_paused()) {
                return render_pause_widescreen_margins(out, out_w, out_h, native_x0);
            }
            if (kirby_is_title_screen()) {
                return render_title_widescreen_margins(out, out_w, out_h, native_x0);
            }
            if (kirby_is_intro_screen()) {
                return render_intro_widescreen_margins(out, out_w, out_h, native_x0);
            }
            if (kirby_is_story_screen()) {
                return render_story_widescreen_margins(out, out_w, out_h, native_x0);
            }
            if (kirby_is_subgame_explanation() || kirby_is_facility_explanation()) {
                return render_subgame_explanation_widescreen_margins(out, out_w, out_h, native_x0);
            }
            if (kirby_is_extra_game_congrats()) {
                return render_intro_widescreen_margins(out, out_w, out_h, native_x0);
            }
            if (kirby_is_crane_fever()) {
                return render_crane_fever_widescreen_margins(out, out_w, out_h, native_x0);
            }
            if (kirby_is_egg_catcher()) {
                return render_egg_catcher_widescreen_margins(out, out_w, out_h, native_x0);
            }
            if (kirby_is_quick_draw()) {
                return render_quick_draw_widescreen_margins(out, out_w, out_h, native_x0);
            }
            if (kirby_is_quick_draw_bonus()) {
                return render_quick_draw_bonus_widescreen_margins(out, out_w, out_h, native_x0);
            }
            if (kirby_is_game_over_screen()) {
                return render_star_frame_widescreen_margins(out, out_w, out_h, native_x0, 0);
            }
            if (kirby_is_world_intro_screen()) {
                return render_star_frame_widescreen_margins(out, out_w, out_h, native_x0, 3);
            }
            if (kirby_is_world8_intro_screen()) {
                return render_world8_intro_widescreen_margins(out, out_w, out_h, native_x0);
            }
        }
        return 0;
    }
    uint8_t num_screens = g_sram[0x67EE - 0x6000];

    /* 1. Stock 256x240 frame is already rendered directly into out at native_x0 */
    (void)native;

    /* 2. World camera position and room bounds */
    uint8_t bg_mode = g_ram[0x051E];
    uint16_t raw_bg_x = (bg_mode >= 1 && bg_mode <= 6)
        ? (uint16_t)(g_ram[0xEB] | (g_ram[0xEC] << 8))
        : (uint16_t)(g_ram[0xDD] | (g_ram[0xDE] << 8));
    int world_x = (int)(int16_t)raw_bg_x + (int8_t)g_ram[0x01A3];
    int raw_world_y = (int)(int16_t)(g_ram[0xE0] | (g_ram[0xE1] << 8));
    int world_y = raw_world_y + (int8_t)g_ram[0x01A4];
    int raw_base_tr = (raw_world_y >= 0) ? (raw_world_y / 8) : ((raw_world_y - 7) / 8);
    int total_world_width = (int)num_screens * 256;

    extern int g_render_irq_scanline;
    extern int g_render_irq_fired;
    extern uint8_t g_render_irq_ppuctrl_before;
    extern uint8_t g_render_irq_ppumask_before;
    int hud_split_y = (g_render_irq_fired && g_render_irq_scanline >= 0) ? (g_render_irq_scanline + 1) : 184;
    if (hud_split_y > out_h) hud_split_y = out_h;
    uint8_t ppuctrl = g_render_irq_fired ? g_render_irq_ppuctrl_before : g_ppuctrl;
    uint8_t play_mask = g_render_irq_fired ? g_render_irq_ppumask_before : g_ppumask;

    /* Universal background color */
    uint32_t bg_color = g_nes_palette[g_ppu_pal[0] & 0x3F];

    /* BG pattern table selection via pre-IRQ PPUCTRL bit 4 */
    int chr_base = (ppuctrl & 0x10) ? 0x1000 : 0x0000;
    const uint8_t *chr = ppu_renderer_get_pre_irq_chr();
    if (!chr) chr = g_chr_ram;

    /* Precompute sub-palette colors */
    uint32_t cached_pal_colors[4][4];
    for (int p = 0; p < 4; p++) {
        cached_pal_colors[p][0] = bg_color;
        cached_pal_colors[p][1] = g_nes_palette[g_ppu_pal[(p * 4 + 1) & 0x1F] & 0x3F];
        cached_pal_colors[p][2] = g_nes_palette[g_ppu_pal[(p * 4 + 2) & 0x1F] & 0x3F];
        cached_pal_colors[p][3] = g_nes_palette[g_ppu_pal[(p * 4 + 3) & 0x1F] & 0x3F];
    }

    /* Emissive lighting only reads s_ws_bg_color in dark rooms (Torch mode),
     * which strictly requires a pure-black universal backdrop ((bg_color & 0x00F0F0F0u) == 0). */
    const int record_ws_bg_color = kirby_reflections_is_enabled() ||
                                   kirby_underwater_translucency_is_enabled() ||
                                   kirby_env_effects_is_enabled() ||
                                   (kirby_emissive_lights_is_enabled() && ((bg_color & 0x00F0F0F0u) == 0u));
    const int clean_scroll = s_clean_scrolling_enabled;

    s_ws_epoch = (uint16_t)(s_ws_epoch + 2u);
    if (s_ws_epoch == 0) {
        memset(s_bg_opaque, 0, sizeof(s_bg_opaque));
        memset(s_spr_drawn, 0, sizeof(s_spr_drawn));
        s_ws_epoch = 2;
    }
    const uint16_t ws_epoch = s_ws_epoch;
    s_ws_bg_opq_frame = g_frame_count;
    s_ws_bg_col_frame = record_ws_bg_color ? g_frame_count : (uint64_t)-1;

    /* 1-screen IRQ parallax/scroll scenes (Nightmare Orb, Credits, Nightmare Wizard) */
    uint8_t irq_mode = g_ram[0x0180];
    if (num_screens == 1 && (irq_mode == 2 || irq_mode == 3 || irq_mode == 5)) {
        return render_parallax_irq_widescreen(out, out_w, out_h, native_x0,
                                              hud_split_y, ppuctrl, play_mask,
                                              chr, bg_color, cached_pal_colors,
                                              world_y, record_ws_bg_color, ws_epoch);
    }

    /* Tile and palette caches for column decoding */
    uint8_t tiles[24];
    uint8_t palettes[24];
    int cached_tile_col = -1;
    int cached_screen_row = -1;

    /* Render margins (and 16px horizontal seam bands when clean_scrolling is active):
     * Left band:  [0 .. native_x0 + left_over - 1]
     * Right band: [native_x0 + right_start_sx .. out_w - 1]
     */
    int clip_over = (!(play_mask & 0x02)) ? 8 : 0;
    int active_oob_style = (out_w > 256) ? s_oob_style : KIRBY_OOB_STYLE_OFF;
    int use_inset = (out_w > 256 &&
                     active_oob_style != KIRBY_OOB_STYLE_OFF &&
                     active_oob_style != KIRBY_OOB_STYLE_RAW);
    int left_inset = use_inset ? 8 : 0;
    int right_inset = use_inset ? 8 : 0;
    int left_over = clean_scroll ? 16 : clip_over;
    int right_start_sx = clean_scroll ? 240 : 256;
    if (left_inset > 0 && world_x < left_inset && left_over < left_inset - world_x) {
        left_over = left_inset - world_x;
    }
    if (right_inset > 0 && world_x + 256 > total_world_width - right_inset) {
        int need_sx = (total_world_width - right_inset) - world_x;
        if (need_sx < 256 && right_start_sx > need_sx) {
            right_start_sx = need_sx;
        }
    }
    int spr_clip_over = (!(play_mask & 0x04)) ? 8 : 0;
    int spr_left_over = clean_scroll ? 16 : spr_clip_over;
    int base_wt_col = world_x >> 3;
    s_ws_left_end    = native_x0 + left_over;
    if (s_ws_left_end < 0) s_ws_left_end = 0;
    if (s_ws_left_end > out_w) s_ws_left_end = out_w;
    s_ws_right_start = native_x0 + right_start_sx;
    if (s_ws_right_start < 0) s_ws_right_start = 0;
    if (s_ws_right_start > out_w) s_ws_right_start = out_w;

    for (int margin = 0; margin < 2; margin++) {
        int x_start = (margin == 0) ? 0 : s_ws_right_start;
        int x_end   = (margin == 0) ? s_ws_left_end : out_w;

        for (int fb_x = x_start; fb_x < x_end; fb_x++) {
            int sx = fb_x - native_x0;
            int wx_pixel = (int)world_x + sx;
            int is_oob_repeat = 0;
            int oob_dist = 0;
            const int fb_x_valid = (fb_x >= 0 && fb_x < NES_MAX_RENDER_WIDTH);
            const int rec_bg_col = record_ws_bg_color && fb_x_valid;

            /* Handle out-of-bounds world pixels in widescreen margins */
            if (wx_pixel < 0 || wx_pixel >= total_world_width) {
                if (fb_x < native_x0 || fb_x >= native_x0 + 256) {
                    if (active_oob_style == KIRBY_OOB_STYLE_OFF) {
                        uint32_t *out_p = out + fb_x;
                        for (int sy = 0; sy < hud_split_y; sy++) {
                            *out_p = 0xFF000000u;
                            out_p += out_w;
                            if (fb_x_valid) {
                                s_bg_opaque[sy][fb_x] = ws_epoch;
                                if (rec_bg_col) {
                                    s_ws_bg_color[sy][fb_x] = 0xFF000000u;
                                }
                            }
                        }
                        continue;
                    }
                    is_oob_repeat = 1;
                    if (wx_pixel < 0) {
                        oob_dist = left_inset - wx_pixel;
                        int rem = wx_pixel % 16;
                        if (rem < 0) rem += 16;
                        wx_pixel = rem;
                    } else {
                        oob_dist = wx_pixel - (total_world_width - right_inset) + 1;
                        wx_pixel = total_world_width - 16 + ((wx_pixel - total_world_width) % 16);
                    }
                } else {
                    continue;
                }
            } else if (left_inset > 0 && wx_pixel < left_inset) {
                oob_dist = left_inset - wx_pixel;
            } else if (right_inset > 0 && wx_pixel >= total_world_width - right_inset) {
                oob_dist = wx_pixel - (total_world_width - right_inset) + 1;
            }

            /* Pre-apply OOB margin style once across the 16 BG palette entries
             * instead of recomputing per pixel inside the vertical loop. */
            uint32_t styled_pal_colors[4][4];
            const uint32_t (*col_pal_colors)[4] = cached_pal_colors;
            uint32_t col_bg_color = bg_color;
            if (oob_dist > 0) {
                int oob_style = active_oob_style;
                col_bg_color = apply_oob_style(bg_color, bg_color, oob_dist, oob_style);
                for (int p = 0; p < 4; p++) {
                    styled_pal_colors[p][0] = col_bg_color;
                    styled_pal_colors[p][1] = apply_oob_style(cached_pal_colors[p][1], bg_color, oob_dist, oob_style);
                    styled_pal_colors[p][2] = apply_oob_style(cached_pal_colors[p][2], bg_color, oob_dist, oob_style);
                    styled_pal_colors[p][3] = apply_oob_style(cached_pal_colors[p][3], bg_color, oob_dist, oob_style);
                }
                col_pal_colors = styled_pal_colors;
            }

            const int allow_bg_fill = clean_scroll || fb_x < native_x0 || fb_x >= native_x0 + 256;
            const int skip_transparent_clip = (!clean_scroll && fb_x >= native_x0 && fb_x < native_x0 + 8);
            int tile_x = wx_pixel >> 3;
            int pixel_in_tile = wx_pixel & 7;
            int bit = 7 - pixel_in_tile;
            const int check_fa = (!is_oob_repeat && clean_scroll &&
                                  tile_x > base_wt_col && tile_x < base_wt_col + 32);
            const int nt_col = tile_x & 31;

            int sy = 0;
            int wy = world_y;
            while (sy < hud_split_y && wy < 0) {
                if (allow_bg_fill) {
                    out[(size_t)sy * out_w + fb_x] = col_bg_color;
                    if (fb_x_valid) {
                        s_bg_opaque[sy][fb_x] = ws_epoch;
                        if (rec_bg_col) {
                            s_ws_bg_color[sy][fb_x] = col_bg_color;
                        }
                    }
                }
                sy++;
                wy++;
            }

            if (sy < hud_split_y) {
                int screen_row = wy / 192;
                int local_wy = wy % 192;
                int col_valid = 1;
                if (tile_x != cached_tile_col || screen_row != cached_screen_row) {
                    if (kirby_decode_world_column_row(tile_x, screen_row, tiles, palettes)) {
                        cached_tile_col = tile_x;
                        cached_screen_row = screen_row;
                        col_valid = 1;
                    } else {
                        cached_tile_col = -1;
                        cached_screen_row = -1;
                        col_valid = 0;
                    }
                }

                while (sy < hud_split_y) {
                    int tr = local_wy >> 3;
                    int py = local_wy & 7;
                    int run = 8 - py;
                    if (sy + run > hud_split_y) run = hud_split_y - sy;

                    if (!col_valid) {
                        if (allow_bg_fill) {
                            uint32_t *out_p = out + (size_t)sy * out_w + fb_x;
                            for (int k = 0; k < run; k++) {
                                int cur_sy = sy + k;
                                *out_p = col_bg_color;
                                out_p += out_w;
                                if (fb_x_valid) {
                                    s_bg_opaque[cur_sy][fb_x] = ws_epoch;
                                    if (rec_bg_col) {
                                        s_ws_bg_color[cur_sy][fb_x] = col_bg_color;
                                    }
                                }
                            }
                        }
                    } else {
                        uint8_t tile_id = tiles[tr];
                        if (check_fa) {
                            int tr_global = screen_row * 24 + tr;
                            if (tr_global >= 0) {
                                /* Match func_C391_body ($C3DD..$C3F3): bg_mode 1..6 indexes
                                 * nametable rows from $EA with base NT 0 instead of tr % 30. */
                                int nr0 = (bg_mode >= 1 && bg_mode <= 6)
                                    ? (((int)g_ram[0xEA] >> 3) + (tr_global - raw_base_tr))
                                    : tr_global;
                                if (nr0 >= 0) {
                                    int nt_row = nr0 % 30;
                                    int phys_nt = (nr0 / 30) & 1;
                                    uint8_t nt_tile = g_ppu_nt[phys_nt * 0x400 + nt_row * 32 + nt_col];
                                    if (nt_tile == 0xFA || nt_tile == 0xFE) {
                                        tile_id = nt_tile;
                                    }
                                }
                            }
                        }
                        const uint32_t *colors = col_pal_colors[palettes[tr] & 3];
                        const uint8_t *tile_chr = chr + chr_base + (int)tile_id * 16 + py;
                        uint32_t *out_p = out + (size_t)sy * out_w + fb_x;

                        if (fb_x_valid && !rec_bg_col && !skip_transparent_clip) {
                            uint16_t *opq_p = &s_bg_opaque[sy][fb_x];
                            for (int k = 0; k < run; k++) {
                                uint8_t lo = tile_chr[k];
                                uint8_t hi = tile_chr[k + 8];
                                int ci = ((lo >> bit) & 1) | (((hi >> bit) & 1) << 1);
                                *opq_p = (uint16_t)(ws_epoch + (uint16_t)(ci != 0));
                                *out_p = colors[ci];
                                out_p += out_w;
                                opq_p += NES_MAX_RENDER_WIDTH;
                            }
                        } else if (fb_x_valid && rec_bg_col && !skip_transparent_clip) {
                            uint16_t *opq_p = &s_bg_opaque[sy][fb_x];
                            uint32_t *col_p = &s_ws_bg_color[sy][fb_x];
                            for (int k = 0; k < run; k++) {
                                uint8_t lo = tile_chr[k];
                                uint8_t hi = tile_chr[k + 8];
                                int ci = ((lo >> bit) & 1) | (((hi >> bit) & 1) << 1);
                                uint32_t px = colors[ci];
                                *opq_p = (uint16_t)(ws_epoch + (uint16_t)(ci != 0));
                                *out_p = px;
                                *col_p = px;
                                out_p += out_w;
                                opq_p += NES_MAX_RENDER_WIDTH;
                                col_p += NES_MAX_RENDER_WIDTH;
                            }
                        } else {
                            for (int k = 0; k < run; k++) {
                                int cur_sy = sy + k;
                                uint8_t lo = tile_chr[k];
                                uint8_t hi = tile_chr[k + 8];
                                int ci = ((lo >> bit) & 1) | (((hi >> bit) & 1) << 1);
                                if (!skip_transparent_clip || ci != 0) {
                                    uint32_t px = colors[ci];
                                    *out_p = px;
                                    if (fb_x_valid) {
                                        s_bg_opaque[cur_sy][fb_x] = (uint16_t)(ws_epoch + (uint16_t)(ci != 0));
                                        if (rec_bg_col) {
                                            s_ws_bg_color[cur_sy][fb_x] = px;
                                        }
                                    }
                                } else if (fb_x_valid) {
                                    s_bg_opaque[cur_sy][fb_x] = 0;
                                }
                                out_p += out_w;
                            }
                        }
                    }

                    sy += run;
                    local_wy += run;
                    if (local_wy == 192 && sy < hud_split_y) {
                        local_wy = 0;
                        screen_row++;
                        if (tile_x != cached_tile_col || screen_row != cached_screen_row) {
                            if (kirby_decode_world_column_row(tile_x, screen_row, tiles, palettes)) {
                                cached_tile_col = tile_x;
                                cached_screen_row = screen_row;
                                col_valid = 1;
                            } else {
                                cached_tile_col = -1;
                                cached_screen_row = -1;
                                col_valid = 0;
                            }
                        }
                    }
                }
            }
        }
    }

    /* Extend HUD border horizontally (or black out) in outer widescreen margins
     * and blanked leftmost 8px — done row-major for sequential memory writes. */
    extend_hud_widescreen_margins(out, out_w, out_h, native_x0, hud_split_y, clip_over);

    /* Render sprites falling into the lateral margins and reconstructed seam bands */
    render_widescreen_margin_sprites(out, out_w, out_h, native_x0, hud_split_y, ppuctrl, chr, bg_color,
                                     world_x, total_world_width, spr_left_over, right_start_sx);

    /* Lingering screen-edge despawn ghost compositing pass (4:3 runs this in game_post_render) */
    if (out_w > 256) {
        kirby_sprite_interpolator_render_ghosts(out, out_w, out_h, native_x0);
    }

    return 1; /* Frame rendered successfully */
}
