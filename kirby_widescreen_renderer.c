#include "kirby_widescreen_renderer.h"
#include "kirby_column_oracle.h"
#include "kirby_sprite_interpolator.h"
#include "nes_runtime.h"
#include "nes_video.h"
#include "mapper.h"
#include <string.h>
#include <stdio.h>

static int s_clean_scrolling_enabled = 1;

void kirby_clean_scrolling_set_enabled(int enabled) {
    s_clean_scrolling_enabled = enabled ? 1 : 0;
}

int kirby_clean_scrolling_is_enabled(void) {
    return s_clean_scrolling_enabled;
}

void kirby_widescreen_init(void) {
    if (!ppu_renderer_set_custom_render(kirby_widescreen_render, NULL)) {
        fprintf(stderr, "[KirbyWS] Custom renderer could not be installed (dot-PPU active)\n");
    }
}



static uint16_t s_bg_opaque[240][NES_MAX_RENDER_WIDTH];
static uint16_t s_spr_drawn[240][NES_MAX_RENDER_WIDTH];
static uint16_t s_ws_epoch = 0;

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
                int is_left_margin  = (fx >= 0 && fx < native_x0 + left_over);
                int is_right_margin = (fx >= native_x0 + right_start_sx && fx < out_w);
                if (!is_left_margin && !is_right_margin) continue;

                int wx_pixel = world_x + screen_x + col;
                if (wx_pixel < 0 || wx_pixel >= total_world_width) continue;

                if (fx >= NES_MAX_RENDER_WIDTH || s_spr_drawn[py][fx] == s_ws_epoch) continue;

                int bit = flip_h ? col : (7 - col);
                int ci = ((lo >> bit) & 1) | (((hi >> bit) & 1) << 1);
                if (ci == 0) continue;

                if (priority && s_bg_opaque[py][fx] == s_ws_epoch) continue;

                size_t off = (size_t)py * out_w + fx;
                uint8_t nes_color = g_ppu_pal[(spr_pal * 4 + ci) & 0x1F] & 0x3F;
                uint32_t spc = g_nes_palette[nes_color];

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

int kirby_widescreen_render(uint32_t *out, int out_w, int out_h,
                            int native_x0, const uint32_t *native,
                            void *user) {
    (void)user;
    if (out_h != 240) return 0;
    if (out_w <= 256 && !s_clean_scrolling_enabled) return 0;

    /* Gating conditions: strictly in-stage gameplay */
    if (mapper_get_mirroring() != 3) return 0;
    if (!(g_ppumask & 0x08)) return 0; /* Background rendering must be on */
    uint8_t num_screens = g_sram[0x67EE - 0x6000];
    if (num_screens == 0 || num_screens > 32) return 0;
    uint8_t room_id = g_ram[0x055E];
    if (room_id == 0) return 0; /* Title, intro, menus are room 0 */

    /* 1. Stock 256x240 frame is already rendered directly into out at native_x0 */
    (void)native;

    /* 2. World camera position and room bounds */
    int world_x = (int)(int16_t)(g_ram[0xDD] | (g_ram[0xDE] << 8)) + (int8_t)g_ram[0x01A3];
    int world_y = (int)(int16_t)(g_ram[0xE0] | (g_ram[0xE1] << 8)) + (int8_t)g_ram[0x01A4];
    int total_world_width = (int)num_screens * 256;

    extern int g_render_irq_scanline;
    extern int g_render_irq_fired;
    extern uint8_t g_render_irq_ppuctrl_before;
    int hud_split_y = (g_render_irq_fired && g_render_irq_scanline >= 0) ? (g_render_irq_scanline + 1) : 184;
    if (hud_split_y > out_h) hud_split_y = out_h;
    uint8_t ppuctrl = g_render_irq_fired ? g_render_irq_ppuctrl_before : g_ppuctrl;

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

    s_ws_epoch++;
    if (s_ws_epoch == 0) {
        memset(s_bg_opaque, 0, sizeof(s_bg_opaque));
        memset(s_spr_drawn, 0, sizeof(s_spr_drawn));
        s_ws_epoch = 1;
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
    int clip_over = (!(g_ppumask & 0x02)) ? 8 : 0;
    int left_over = s_clean_scrolling_enabled ? 16 : clip_over;
    int right_start_sx = s_clean_scrolling_enabled ? 240 : 256;
    int spr_clip_over = (!(g_ppumask & 0x04)) ? 8 : 0;
    int spr_left_over = s_clean_scrolling_enabled ? 16 : spr_clip_over;
    int base_wt_col = world_x >> 3;

    for (int margin = 0; margin < 2; margin++) {
        int x_start = (margin == 0) ? 0 : (native_x0 + right_start_sx);
        int x_end   = (margin == 0) ? (native_x0 + left_over) : out_w;

        for (int fb_x = x_start; fb_x < x_end; fb_x++) {
            int sx = fb_x - native_x0;
            int wx_pixel = (int)world_x + sx;
            int is_oob = 0;

            /* Repeat the 16px edge block when outside world bounds in widescreen margins */
            if (wx_pixel < 0 || wx_pixel >= total_world_width) {
                if (fb_x < native_x0 || fb_x >= native_x0 + 256) {
                    is_oob = 1;
                    if (wx_pixel < 0) {
                        int rem = wx_pixel % 16;
                        if (rem < 0) rem += 16;
                        wx_pixel = rem;
                    } else {
                        wx_pixel = total_world_width - 16 + ((wx_pixel - total_world_width) % 16);
                    }
                } else {
                    goto fill_hud_margin;
                }
            }

            int tile_x = wx_pixel >> 3;
            int pixel_in_tile = wx_pixel & 7;
            int bit = 7 - pixel_in_tile;

            int sy = 0;
            int wy = world_y;
            while (sy < hud_split_y && wy < 0) {
                if (s_clean_scrolling_enabled || fb_x < native_x0 || fb_x >= native_x0 + 256) {
                    out[sy * out_w + fb_x] = bg_color;
                }
                sy++;
                wy++;
            }

            int screen_row = wy / 192;
            int local_wy = wy % 192;

            for (; sy < hud_split_y; sy++) {
                int tr = local_wy >> 3;
                int py = local_wy & 7;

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
                if (!col_valid) {
                    if (s_clean_scrolling_enabled || fb_x < native_x0 || fb_x >= native_x0 + 256) {
                        out[sy * out_w + fb_x] = bg_color;
                    }
                } else {
                    uint8_t tile_id = tiles[tr];
                    if (!is_oob && s_clean_scrolling_enabled && tile_x > base_wt_col && tile_x < base_wt_col + 32) {
                        int wy_abs = screen_row * 192 + local_wy;
                        int tr_global = wy_abs >> 3;
                        if (tr_global >= 0) {
                            int nt_row = tr_global % 30;
                            int phys_nt = (tr_global / 30) & 1;
                            int nt_col = tile_x & 31;
                            if (g_ppu_nt[phys_nt * 0x400 + nt_row * 32 + nt_col] == 0xFA) {
                                tile_id = 0xFA;
                            }
                        }
                    }
                    uint8_t pal_base = palettes[tr] & 3;
                    const uint32_t *colors = cached_pal_colors[pal_base];

                    int chr_off = chr_base + (int)tile_id * 16 + py;
                    uint8_t lo = chr[chr_off];
                    uint8_t hi = chr[chr_off + 8];
                    int ci = ((lo >> bit) & 1) | (((hi >> bit) & 1) << 1);

                    if (sy < 240 && fb_x < NES_MAX_RENDER_WIDTH && ci != 0) {
                        s_bg_opaque[sy][fb_x] = s_ws_epoch;
                    }

                    if (s_clean_scrolling_enabled || !(fb_x >= native_x0 && fb_x < native_x0 + 8 && ci == 0)) {
                        out[sy * out_w + fb_x] = colors[ci];
                    }
                }

                local_wy++;
                if (local_wy == 192) {
                    local_wy = 0;
                    screen_row++;
                }
            }

        fill_hud_margin:
            /* Extend HUD border horizontally into outer widescreen margins and blanked leftmost 8px */
            if (out_w > 256 && (fb_x < native_x0 + clip_over || fb_x >= native_x0 + 256)) {
                int src_x = (fb_x < native_x0 + clip_over) ? (native_x0 + clip_over) : (native_x0 + 255);
                if (src_x >= 0 && src_x < out_w) {
                    for (int sy = hud_split_y; sy < out_h; sy++) {
                        out[sy * out_w + fb_x] = out[sy * out_w + src_x];
                    }
                }
            }
        }
    }

    /* Render sprites falling into the lateral margins and reconstructed seam bands */
    render_widescreen_margin_sprites(out, out_w, out_h, native_x0, hud_split_y, ppuctrl, chr, bg_color,
                                     world_x, total_world_width, spr_left_over, right_start_sx);

    /* Lingering screen-edge despawn ghost compositing pass (4:3 runs this in game_post_render) */
    if (out_w > 256) {
        kirby_sprite_interpolator_render_ghosts(out, out_w, out_h, native_x0);
    }

    return 1; /* Frame rendered successfully */
}
