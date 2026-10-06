#include "kirby_widescreen_renderer.h"
#include "kirby_column_oracle.h"
#include "kirby_sprite_interpolator.h"
#include "nes_runtime.h"
#include "nes_video.h"
#include "mapper.h"
#include <string.h>
#include <stdio.h>

void kirby_widescreen_init(void) {
    if (!ppu_renderer_set_custom_render(kirby_widescreen_render, NULL)) {
        fprintf(stderr, "[KirbyWS] Custom renderer could not be installed (dot-PPU active)\n");
    }
}

int kirby_widescreen_render(uint32_t *out, int out_w, int out_h,
                            int native_x0, const uint32_t *native,
                            void *user) {
    (void)user;
    if (out_w <= 256 || out_h != 240) return 0;

    /* Gating conditions: strictly in-stage gameplay */
    if (mapper_get_mirroring() != 3) return 0;
    if (!(g_ppumask & 0x08)) return 0; /* Background rendering must be on */
    uint8_t num_screens = g_sram[0x67EE - 0x6000];
    if (num_screens == 0 || num_screens > 32) return 0;
    uint8_t room_id = g_ram[0x055E];
    if (room_id == 0) return 0; /* Title, intro, menus are room 0 */

    /* 1. Copy stock 256x240 frame centered at native_x0 */
    for (int y = 0; y < 240; y++) {
        memcpy(&out[y * out_w + native_x0], &native[y * 256], 256 * sizeof(uint32_t));
    }

    /* 2. World camera position and room bounds */
    int world_x = (int)(g_ram[0xDD] | (g_ram[0xDE] << 8)) + (int8_t)g_ram[0x01A3];
    int world_y = (int)(g_ram[0xE0] | (g_ram[0xE1] << 8)) + (int8_t)g_ram[0x01A4];
    int total_world_width = (int)num_screens * 256;

    extern int g_render_irq_scanline;
    extern int g_render_irq_fired;
    int hud_split_y = (g_render_irq_fired && g_render_irq_scanline >= 0) ? (g_render_irq_scanline + 1) : 184;

    /* Universal background color */
    uint32_t bg_color = g_nes_palette[g_ppu_pal[0] & 0x3F];

    /* BG pattern table selection via PPUCTRL bit 4 */
    int chr_base = (g_ppuctrl & 0x10) ? 0x1000 : 0x0000;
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

    /* Tile and palette caches for column decoding */
    uint8_t tiles[24];
    uint8_t palettes[24];
    int cached_tile_col = -1;

    /* Render margins:
     * Left margin:  [0 .. native_x0 - 1], plus up to native_x0 + 7 if leftmost 8px clipped by PPUMASK.
     * Right margin: [native_x0 + 256 .. out_w - 1]
     */
    int clip_over = (!(g_ppumask & 0x02)) ? 8 : 0;
    for (int margin = 0; margin < 2; margin++) {
        int x_start = (margin == 0) ? 0 : (native_x0 + 256);
        int x_end   = (margin == 0) ? (native_x0 + clip_over) : out_w;

        for (int fb_x = x_start; fb_x < x_end; fb_x++) {
            int sx = fb_x - native_x0;
            int wx_pixel = (int)world_x + sx;

            /* Out-of-bounds pixels in margins are black (0xFF000000) */
            if (wx_pixel < 0 || wx_pixel >= total_world_width) {
                if (fb_x < native_x0 || fb_x >= native_x0 + 256) {
                    for (int sy = 0; sy < out_h; sy++) {
                        out[sy * out_w + fb_x] = 0xFF000000;
                    }
                }
                continue;
            }

            int tile_x = wx_pixel >> 3;
            int pixel_in_tile = wx_pixel & 7;
            int bit = 7 - pixel_in_tile;

            int col_valid = 1;
            if (tile_x != cached_tile_col) {
                if (kirby_decode_world_column(tile_x, tiles, palettes)) {
                    cached_tile_col = tile_x;
                    col_valid = 1;
                } else {
                    cached_tile_col = -1;
                    col_valid = 0;
                }
            }
            if (!col_valid) {
                if (fb_x < native_x0 || fb_x >= native_x0 + 256) {
                    for (int sy = 0; sy < out_h; sy++) {
                        out[sy * out_w + fb_x] = 0xFF000000;
                    }
                }
                continue;
            }

            for (int sy = 0; sy < hud_split_y; sy++) {
                int wy = sy + world_y;
                if (wy < 0) {
                    out[sy * out_w + fb_x] = bg_color;
                    continue;
                }
                if (wy >= 192) {
                    out[sy * out_w + fb_x] = 0xFF000000;
                    continue;
                }

                int tr = wy >> 3;
                int py = wy & 7;
                uint8_t tile_id = tiles[tr];
                uint8_t pal_base = palettes[tr] & 3;
                const uint32_t *colors = cached_pal_colors[pal_base];

                int chr_off = chr_base + (int)tile_id * 16 + py;
                uint8_t lo = chr[chr_off];
                uint8_t hi = chr[chr_off + 8];
                int ci = ((lo >> bit) & 1) | (((hi >> bit) & 1) << 1);
                out[sy * out_w + fb_x] = colors[ci];
            }

            /* Black out HUD region in outer margins and in the blanked leftmost 8px of HUD */
            for (int sy = hud_split_y; sy < out_h; sy++) {
                out[sy * out_w + fb_x] = 0xFF000000;
            }
        }
    }

    /* Lingering screen-edge despawn ghost compositing pass */
    kirby_sprite_interpolator_render_ghosts(out, out_w, out_h, native_x0);

    return 1; /* Frame rendered successfully */
}
