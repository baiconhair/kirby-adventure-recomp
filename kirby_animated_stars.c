#include "kirby_animated_stars.h"
#include "kirby_room_state.h"
#include "kirby_sprite_interpolator.h"
#include "kirby_widescreen_renderer.h"
#include "nes_runtime.h"
#include "nes_video.h"
#include <stdint.h>
#include <string.h>

/* Rainbow Resort (World 7, Stage 5) gravity-current star room. */
#define STARS_ROOM_ID       0x00A5u
#define STARS_PROP_UP       0x03u  /* Bank $12 aux=$08 -> dvy = -768 (up) */
#define STARS_PROP_DOWN     0x09u  /* Bank $12 aux=$0A -> dvy = +256 (down) */
#define STARS_ROOM_HEIGHT   192    /* 12 metatiles * 16 px */

static int      s_enabled = 0;
static int      s_pixels_drawn_this_frame = 0;
static int      s_scroll_px = 0;
static int      s_was_in_room = 0;
static uint64_t s_last_frame_count = UINT64_MAX;

/* Epoch-tagged sprite occlusion mask (avoids per-frame memset):
 *   s_spr_epoch + 0 : opaque/translucent pixel of a behind-BG sprite (priority == 1)
 *   s_spr_epoch + 1 : opaque/translucent pixel of a front sprite     (priority == 0) */
static uint16_t s_spr_epoch_buf[240][NES_MAX_RENDER_WIDTH];
static uint8_t  s_spr_alpha[240][NES_MAX_RENDER_WIDTH];
static uint32_t s_spr_color[240][NES_MAX_RENDER_WIDTH];
static uint16_t s_spr_epoch = 0;

void kirby_animated_stars_init(void) {
    s_pixels_drawn_this_frame = 0;
    s_scroll_px = 0;
    s_was_in_room = 0;
    s_last_frame_count = UINT64_MAX;
    s_spr_epoch = 0;
    memset(s_spr_epoch_buf, 0, sizeof(s_spr_epoch_buf));
}

void kirby_animated_stars_set_enabled(int enabled) {
    s_enabled = enabled ? 1 : 0;
}

int kirby_animated_stars_is_enabled(void) {
    return s_enabled;
}

int kirby_animated_stars_rendered_pixels(void) {
    return s_pixels_drawn_this_frame;
}

static int max_nes_row(int pal_base) {
    int best = 0;
    for (int i = 1; i <= 3; i++) {
        uint8_t c = g_ppu_pal[(pal_base + i) & 0x1F] & 0x3F;
        if ((c & 0x0F) >= 0x0E || c == 0x0D) continue; /* Black/unused NES entries ($0D, $xE, $xF); keep grays $2D/$3D */
        int row = (c >> 4) & 0x03;
        if (row > best) best = row;
    }
    return best;
}

/* Distinguishes actually being inside Rainbow Resort 7-5 (even while paused)
 * from having left the room or entered title/menus/another stage. */
static int is_room_7_5_identity(void) {
    if (mapper_get_mirroring() != 3) return 0;
    if (g_ram[0x055F] == 0xFF) return 0;
    if (kirby_current_room_id() != STARS_ROOM_ID) return 0;
    return g_ram[0x44] == 0x00 &&
           g_ram[0x45] == 0x35 &&
           g_ram[0x46] == 0x36 &&
           g_ram[0x47] == 0x1C;
}

static inline uint32_t blend_sprite_over_bg(uint32_t bgc, uint32_t spc, uint8_t alpha_u8) {
    uint32_t a = (uint32_t)alpha_u8;
    uint32_t inv = 255u - a;
    uint32_t r = (((spc >> 16) & 0xFFu) * a + ((bgc >> 16) & 0xFFu) * inv + 127u) / 255u;
    uint32_t g = (((spc >> 8)  & 0xFFu) * a + ((bgc >> 8)  & 0xFFu) * inv + 127u) / 255u;
    uint32_t b = ((spc & 0xFFu)         * a + (bgc & 0xFFu)         * inv + 127u) / 255u;
    return 0xFF000000u | (r << 16) | (g << 8) | b;
}

static void rasterize_sprite_mask(int out_w, int hud_split_y, int native_x0,
                                  int world_x, int total_world_width,
                                  uint8_t ppuctrl, uint8_t ppumask,
                                  const uint8_t *chr) {
    if (!(ppumask & 0x10)) return;

    int spr_tall = (ppuctrl & 0x20) != 0;
    int spr_height = spr_tall ? 16 : 8;
    int spr_chr_base = (ppuctrl & 0x08) ? 0x1000 : 0x0000;
    int spr_clip_left = (!(ppumask & 0x04)) ? 8 : 0;

    const uint16_t epoch_behind = s_spr_epoch;
    const uint16_t epoch_front  = (uint16_t)(s_spr_epoch + 1u);

    for (int s = 0; s < 64; s++) {
        uint8_t spr_y = g_ppu_oam[s * 4 + 0];
        if (spr_y >= 0xEF) continue;

        int screen_x = g_ws_oam_sidecar ? (int)g_oam_x16[s] : (int)g_ppu_oam[s * 4 + 3];
        int base_sy = (int)spr_y + 1;
        if (base_sy >= hud_split_y || base_sy + spr_height <= 0) continue;

        float alpha_f = kirby_sprite_interpolator_get_alpha(s, screen_x, base_sy, NULL);
        uint8_t alpha_u8 = 255;
        if (alpha_f >= 0.0f && alpha_f < 1.0f) {
            if (alpha_f <= 0.001f) continue; /* Match kirby_widescreen_renderer.c cutoff */
            int a = (int)(alpha_f * 255.0f + 0.5f);
            if (a <= 0) continue;
            if (a > 255) a = 255;
            alpha_u8 = (uint8_t)a;
        }

        uint8_t spr_tile = g_ppu_oam[s * 4 + 1];
        uint8_t spr_attr = g_ppu_oam[s * 4 + 2];
        int flip_h = (spr_attr >> 6) & 1;
        int flip_v = (spr_attr >> 7) & 1;
        int priority = (spr_attr >> 5) & 1;
        int spr_pal = (spr_attr & 0x03) + 4;
        uint16_t tag = priority ? epoch_behind : epoch_front;

        uint32_t pal_override_argb[3];
        int has_pal_override = 0;
        if (alpha_u8 < 255 && !priority) {
            has_pal_override = ppu_renderer_get_sprite_palette_override(s, spr_pal, pal_override_argb);
        }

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
                if (out_w <= 256 && sx < spr_clip_left) continue;

                int wx = world_x + sx;
                if (wx < 0 || wx >= total_world_width) continue;

                /* Lower-index OAM sprite already claimed this pixel. */
                if (s_spr_epoch_buf[py][fb_x] >= epoch_behind) continue;

                int bit = flip_h ? col : (7 - col);
                int ci = ((lo >> bit) & 1) | (((hi >> bit) & 1) << 1);
                if (ci == 0) continue;

                s_spr_epoch_buf[py][fb_x] = tag;
                s_spr_alpha[py][fb_x] = alpha_u8;
                if (alpha_u8 < 255 && !priority) {
                    if (has_pal_override) {
                        s_spr_color[py][fb_x] = pal_override_argb[ci - 1];
                    } else {
                        uint8_t nes_col = g_ppu_pal[(spr_pal * 4 + ci) & 0x1F] & 0x3F;
                        s_spr_color[py][fb_x] = g_nes_palette[nes_col];
                    }
                }
            }
        }
    }
}

void kirby_animated_stars_render(uint32_t *framebuf, int out_w, int out_h, int native_x0) {
    s_pixels_drawn_this_frame = 0;
    if (!s_enabled || !framebuf || out_w <= 0 || out_h <= 0) return;
    if (out_h > 240) out_h = 240;

    /* Reset phase only when genuinely leaving Rainbow Resort 7-5. */
    if (!is_room_7_5_identity()) {
        s_was_in_room = 0;
        return;
    }

    /* Temporarily suppress and freeze phase (without resetting s_scroll_px)
     * during pause, transitions/cutscenes ($05FB bit 7), or fade/Crash flashes. */
    if (!kirby_is_in_active_room() ||
        (g_ram[0x05FB] & 0x80) != 0 ||
        (max_nes_row(12) < 3 && max_nes_row(16) < 3)) {
        return;
    }

    if (!s_was_in_room) {
        s_was_in_room = 1;
        s_scroll_px = 0;
        s_last_frame_count = g_frame_count;
    } else if (g_frame_count != s_last_frame_count) {
        s_last_frame_count = g_frame_count;
        /* Uniform 1 px/frame scroll across each current column segment. */
        s_scroll_px = (s_scroll_px + 1) % STARS_ROOM_HEIGHT;
    }

    uint8_t num_screens = g_sram[0x67EE - 0x6000];
    if (num_screens == 0 || num_screens > 32) return;
    int total_world_width = (int)num_screens * 256;

    uint8_t bg_mode = g_ram[0x051E];
    int world_x = (int)(int16_t)(
        (bg_mode >= 1 && bg_mode <= 6)
            ? (uint16_t)(g_ram[0xEB] | (g_ram[0xEC] << 8))
            : (uint16_t)(g_ram[0xDD] | (g_ram[0xDE] << 8)))
        + (int)(int8_t)g_ram[0x01A3];
    int world_y = (int)(int16_t)(
        (bg_mode >= 1 && bg_mode <= 6)
            ? (uint16_t)g_ram[0xEA]
            : (uint16_t)(g_ram[0xE0] | (g_ram[0xE1] << 8)))
        + (int)(int8_t)g_ram[0x01A4];

    extern int g_render_irq_scanline;
    extern int g_render_irq_fired;
    extern uint8_t g_render_irq_ppuctrl_before;
    extern uint8_t g_render_irq_ppumask_before;

    int hud_split_y = (g_render_irq_fired && g_render_irq_scanline >= 0)
        ? (g_render_irq_scanline + 1) : 184;
    if (hud_split_y > out_h) hud_split_y = out_h;
    if (hud_split_y <= 0) return;

    int sy_start = (world_y < 0) ? -world_y : 0;
    int sy_end = STARS_ROOM_HEIGHT - world_y;
    if (sy_end > hud_split_y) sy_end = hud_split_y;
    if (sy_start >= sy_end) return;

    uint8_t ppuctrl = g_render_irq_fired ? g_render_irq_ppuctrl_before : g_ppuctrl;
    uint8_t ppumask = g_render_irq_fired ? g_render_irq_ppumask_before : g_ppumask;
    const uint8_t *chr = ppu_renderer_get_pre_irq_chr();
    if (!chr) chr = g_chr_ram;
    int bg_chr_base = (ppuctrl & 0x10) ? 0x1000 : 0x0000;

    uint32_t bg_universal = g_nes_palette[g_ppu_pal[0] & 0x3F];
    uint32_t colors[4][4];
    for (int p = 0; p < 4; p++) {
        colors[p][0] = bg_universal;
        colors[p][1] = g_nes_palette[g_ppu_pal[(p * 4 + 1) & 0x1F] & 0x3F];
        colors[p][2] = g_nes_palette[g_ppu_pal[(p * 4 + 2) & 0x1F] & 0x3F];
        colors[p][3] = g_nes_palette[g_ppu_pal[(p * 4 + 3) & 0x1F] & 0x3F];
    }

    int map_row_off = (bg_mode >= 2) ? (int)num_screens : 0;
    int x_start = (out_w <= 256 && !(ppumask & 0x02)) ? 8 : 0;
    int x_end = (out_w < NES_MAX_RENDER_WIDTH) ? out_w : NES_MAX_RENDER_WIDTH;

    int bg_snap_w = 0;
    ppu_renderer_get_bg_opaque_snapshot(&bg_snap_w);
    const int bg_snap_x0 = (bg_snap_w == out_w) ? 0 : native_x0;

    /* Quick viewport pre-check so we skip sprite rasterization if no current column is visible. */
    int any_col_visible = 0;
    int last_checked_mc = -1;
    for (int fb_x = x_start; fb_x < x_end; fb_x++) {
        int wx = world_x + (fb_x - native_x0);
        if (wx < 0 || wx >= total_world_width) continue;
        int wmc = wx >> 4;
        if (wmc == last_checked_mc) continue;
        last_checked_mc = wmc;

        int map_idx = (wmc >> 4) + map_row_off;
        if (map_idx < 0 || map_idx >= (0x68C8 - 0x67F6)) continue;
        uint8_t sid = g_sram[(0x67F6 - 0x6000) + map_idx];
        if (sid >= 23) continue;
        int mc = wmc & 15;
        for (int mr = 0; mr < 12; mr++) {
            int sram_off = (0x68C8 - 0x6000) + (int)sid * 192 + mr * 16 + mc;
            if (sram_off >= (0x7A00 - 0x6000)) break;
            uint8_t prop = g_sram[(0x7F00 - 0x6000) + g_sram[sram_off]];
            if (prop == STARS_PROP_UP || prop == STARS_PROP_DOWN) {
                any_col_visible = 1;
                break;
            }
        }
        if (any_col_visible) break;
    }
    if (!any_col_visible) return;

    s_spr_epoch = (uint16_t)(s_spr_epoch + 2u);
    if (s_spr_epoch == 0) {
        memset(s_spr_epoch_buf, 0, sizeof(s_spr_epoch_buf));
        s_spr_epoch = 2;
    }
    const uint16_t epoch_behind = s_spr_epoch;
    const uint16_t epoch_front  = (uint16_t)(s_spr_epoch + 1u);

    rasterize_sprite_mask(out_w, hud_split_y, native_x0, world_x, total_world_width,
                          ppuctrl, ppumask, chr);

    int drawn = 0;
    int cached_wmc = -1;
    int has_star_meta = 0;
    uint8_t col_meta[12];
    uint8_t col_prop[12];
    int     seg_y0[12];
    int     seg_len[12];

    for (int fb_x = x_start; fb_x < x_end; fb_x++) {
        int wx = world_x + (fb_x - native_x0);
        if (wx < 0 || wx >= total_world_width) continue;

        int wmc = wx >> 4;
        if (wmc != cached_wmc) {
            cached_wmc = wmc;
            has_star_meta = 0;

            int map_idx = (wmc >> 4) + map_row_off;
            if (map_idx >= 0 && map_idx < (0x68C8 - 0x67F6)) {
                uint8_t sid = g_sram[(0x67F6 - 0x6000) + map_idx];
                if (sid < 23) {
                    int mc = wmc & 15;
                    int scr_base = (0x68C8 - 0x6000) + (int)sid * 192 + mc;
                    for (int mr = 0; mr < 12; mr++) {
                        int sram_off = scr_base + mr * 16;
                        if (sram_off >= (0x7A00 - 0x6000)) {
                            col_meta[mr] = 0;
                            col_prop[mr] = 0xFF;
                            continue;
                        }
                        uint8_t mid = g_sram[sram_off];
                        uint8_t prop = g_sram[(0x7F00 - 0x6000) + mid];
                        col_meta[mr] = mid;
                        col_prop[mr] = prop;
                        if (prop == STARS_PROP_UP || prop == STARS_PROP_DOWN) {
                            has_star_meta = 1;
                        }
                    }

                    /* Precompute contiguous vertical segments for wrap-around. */
                    if (has_star_meta) {
                        int mr = 0;
                        while (mr < 12) {
                            uint8_t p = col_prop[mr];
                            if (p != STARS_PROP_UP && p != STARS_PROP_DOWN) {
                                seg_y0[mr] = 0;
                                seg_len[mr] = 0;
                                mr++;
                                continue;
                            }
                            int end = mr + 1;
                            while (end < 12 && col_prop[end] == p) end++;
                            int y0 = mr * 16;
                            int len = (end - mr) * 16;
                            for (int k = mr; k < end; k++) {
                                seg_y0[k] = y0;
                                seg_len[k] = len;
                            }
                            mr = end;
                        }
                    }
                }
            }
        }
        if (!has_star_meta) continue;

        int sub_col = (wx >> 3) & 1;
        int bit = 7 - (wx & 7);

        for (int sy = sy_start; sy < sy_end; sy++) {
            int wy = world_y + sy;
            int dst_mr = wy >> 4;
            uint8_t dir_prop = col_prop[dst_mr];
            if (dir_prop != STARS_PROP_UP && dir_prop != STARS_PROP_DOWN) continue;

            uint16_t spr_tag = s_spr_epoch_buf[sy][fb_x];
            uint8_t spr_alpha = (spr_tag >= epoch_behind) ? s_spr_alpha[sy][fb_x] : 0;
            if (spr_tag == epoch_front && spr_alpha == 255) continue;

            /* Upward current (prop 0x03) shifts stars upward: sample from wy + scroll.
             * Downward current (prop 0x09) shifts stars downward: sample from wy - scroll.
             * Wrap within the contiguous vertical run of matching dir_prop. */
            int y0 = seg_y0[dst_mr];
            int len = seg_len[dst_mr];
            int local = wy - y0;
            int shift = s_scroll_px % len;
            int src_local = (dir_prop == STARS_PROP_UP)
                ? (local + shift)
                : (local - shift);
            if (src_local >= len) src_local -= len;
            else if (src_local < 0) src_local += len;
            int wy_src = y0 + src_local;

            uint8_t src_meta = col_meta[wy_src >> 4];
            int sub_row = (wy_src >> 3) & 1;
            int tile_off = sub_row
                ? (sub_col ? (0x7D00 - 0x6000) : (0x7C00 - 0x6000))
                : (sub_col ? (0x7B00 - 0x6000) : (0x7A00 - 0x6000));
            uint8_t tile_id = g_sram[tile_off + src_meta];
            int pal = g_sram[(0x7E00 - 0x6000) + src_meta] & 0x03;

            int chr_off = bg_chr_base + (int)tile_id * 16 + (wy_src & 7);
            uint8_t lo = chr[chr_off];
            uint8_t hi = chr[chr_off + 8];
            int ci = ((lo >> bit) & 1) | (((hi >> bit) & 1) << 1);

            /* Behind-BG sprite shows through transparent sky (ci == 0),
             * while opaque star pixels (ci != 0) draw over it. */
            if (spr_tag == epoch_behind && ci == 0) continue;

            uint32_t star_c = colors[pal][ci];
            /* Keep BG snapshots coherent for EmissiveLights (runs after us).
             * In custom-render widescreen, ppu_renderer's BG snapshot is 256-wide
             * (indexed by fb_x - native_x0); in 4:3 or ppu_dot it has width out_w. */
            ppu_renderer_set_bg_pixel_snapshot(fb_x - bg_snap_x0, sy, star_c, ci != 0);
            kirby_widescreen_set_bg_pixel(fb_x, sy, star_c, ci != 0);

            if (spr_tag == epoch_front && spr_alpha < 255) {
                framebuf[(size_t)sy * out_w + fb_x] =
                    blend_sprite_over_bg(star_c, s_spr_color[sy][fb_x], spr_alpha);
            } else {
                framebuf[(size_t)sy * out_w + fb_x] = star_c;
            }
            drawn++;
        }
    }

    s_pixels_drawn_this_frame = drawn;
}
