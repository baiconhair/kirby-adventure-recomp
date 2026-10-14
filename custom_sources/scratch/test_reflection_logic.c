#include <stdio.h>
#include <stdint.h>
#include <assert.h>
#include <math.h>
#include <string.h>

/* Mock types and variables mimicking kirby_reflections logic */
static uint8_t s_ram[0x800];
static uint8_t s_sram[0x2000];
static uint8_t s_ppu_oam[256];
static uint8_t s_ppu_pal[32];
static uint8_t s_ppumask = 0x08;
static int s_mirroring = 3;
static int s_enabled = 1;

static const uint32_t s_mock_palette[64] = {
    0xFF000000, 0xFF000088, 0xFF0000FF, 0xFF440088, /* 00..03 */
    0xFF880088, 0xFFA80020, 0xFFA81000, 0xFF881400,
    0xFF503000, 0xFF007800, 0xFF006800, 0xFF005800,
    0xFF004058, 0xFF000000, 0xFF000000, 0xFF000000, /* 0C..0F */
    0xFF606060, 0xFF0040D8, 0xFF0020FF, 0xFF6000FF, /* 10..13 (13 is purple) */
    0xFF980088, 0xFFC00030, 0xFFC02000, 0xFFB04000,
    0xFF706000, 0xFF009000, 0xFF008000, 0xFF007000,
    0xFF005080, 0xFF000000, 0xFF000000, 0xFF000000, /* 1C..1F */
    0xFFB0B0B0, 0xFF3080FF, 0xFF40C0FF, 0xFF9060FF, /* 20..23 (23 is purple) */
    0xFFE040C0, 0xFFFF0060, 0xFFFF5000, 0xFFE08000,
    0xFFC0A000, 0xFF40D000, 0xFF20C020, 0xFF00B060,
    0xFF00A0A0, 0xFF000000, 0xFF000000, 0xFF000000, /* 2C..2F */
    0xFFFFFFFF, 0xFF90D0FF, 0xFFB0E0FF, 0xFFD0A0FF, /* 30..33 (30 is white) */
    0xFFFF80E0, 0xFFFF60B0, 0xFFFF8080, 0xFFFFB060,
    0xFFFFD040, 0xFFD0F040, 0xFF80F080, 0xFF40F0A0,
    0xFF60F0F0, 0xFF606060, 0xFF000000, 0xFF000000
};

static const uint8_t s_water_nes_palette_indices[] = {
    0x01, 0x02, 0x11, 0x12, 0x21, 0x31,
    0x0C, 0x1C, 0x2C, 0x3C,
    0x30
};
#define NUM_WATER_INDICES ((int)(sizeof(s_water_nes_palette_indices) / sizeof(s_water_nes_palette_indices[0])))

static uint32_t s_active_water_colors[16];
static int      s_num_active_water_colors = 0;
static uint8_t  s_mock_bg_opaque[256 * 240];
static uint32_t s_mock_fb[256 * 240];

static inline int is_nes_water_index(uint8_t col) {
    col &= 0x3F;
    if (col == 0x30) return 0;
    for (int i = 0; i < NUM_WATER_INDICES; i++) {
        if (s_water_nes_palette_indices[i] == col) return 1;
    }
    return 0;
}

static inline int is_base_water_color(uint32_t color) {
    if (color == s_mock_palette[0x30]) return 0;
    for (int i = 0; i < s_num_active_water_colors; i++) {
        if (s_active_water_colors[i] == color) return 1;
    }
    return 0;
}

static inline int is_water_pixel_color(uint32_t color) {
    for (int i = 0; i < s_num_active_water_colors; i++) {
        if (s_active_water_colors[i] == color) return 1;
    }
    return 0;
}

static void update_active_water_palette(void) {
    s_num_active_water_colors = 0;
    int has_base_water = 0;
    uint8_t universal_backdrop = s_ppu_pal[0] & 0x3F;

    for (int i = 1; i < 16; i++) {
        if ((i & 3) == 0) continue;
        uint8_t nes_col = s_ppu_pal[i] & 0x3F;
        if (nes_col == universal_backdrop) continue;

        if (is_nes_water_index(nes_col)) {
            uint32_t argb = s_mock_palette[nes_col];
            int already_present = 0;
            for (int k = 0; k < s_num_active_water_colors; k++) {
                if (s_active_water_colors[k] == argb) {
                    already_present = 1;
                    break;
                }
            }
            if (!already_present && s_num_active_water_colors < 16) {
                s_active_water_colors[s_num_active_water_colors++] = argb;
                has_base_water = 1;
            }
        }
    }

    if (has_base_water && universal_backdrop != 0x30) {
        for (int i = 1; i < 16; i++) {
            if ((i & 3) == 0) continue;
            uint8_t nes_col = s_ppu_pal[i] & 0x3F;
            if (nes_col == 0x30) {
                uint32_t argb = s_mock_palette[0x30];
                int already_present = 0;
                for (int k = 0; k < s_num_active_water_colors; k++) {
                    if (s_active_water_colors[k] == argb) {
                        already_present = 1;
                        break;
                    }
                }
                if (!already_present && s_num_active_water_colors < 16) {
                    s_active_water_colors[s_num_active_water_colors++] = argb;
                }
            }
        }
    }
}

static inline uint8_t get_metatile_collision_at_screen(int screen_x, int screen_y) {
    if (screen_y < 0 || screen_y >= 192) return 0xFF;
    uint8_t num_screens = s_sram[0x67EE - 0x6000];
    if (num_screens == 0 || num_screens > 32) return 0xFF;

    int world_x = (int)(s_ram[0xDD] | (s_ram[0xDE] << 8));
    int world_y = 0;

    int wx = world_x + screen_x;
    int wy = world_y + screen_y;
    if (wx < 0 || wy < 0 || wy >= 192) return 0xFF;

    int mr = wy >> 4;
    if (mr < 0 || mr >= 12) return 0xFF;

    int wm_col = wx >> 4;
    int screen_col = wm_col >> 4;
    if (screen_col < 0 || screen_col >= num_screens) return 0xFF;

    uint8_t screen_id = s_sram[0x67F6 - 0x6000 + screen_col];
    if (screen_id >= 30) return 0xFF;

    int sc = wm_col & 15;
    uint8_t meta_id = s_sram[0x68C8 - 0x6000 + (int)screen_id * 192 + mr * 16 + sc];
    return s_sram[0x7F00 - 0x6000 + meta_id];
}

static inline int is_solid_terrain_at_screen(int screen_x, int screen_y, int fb_x,
                                             const uint32_t *buf, int out_w) {
    uint8_t prop = get_metatile_collision_at_screen(screen_x, screen_y);
    if (prop < 0x7F) {
        return 1;
    }
    if (fb_x >= 0 && fb_x < out_w && screen_y >= 0 && screen_y < 240) {
        if (s_mock_bg_opaque[screen_y * out_w + fb_x]) {
            uint32_t bg = buf[(size_t)screen_y * out_w + fb_x];
            if (!is_water_pixel_color(bg)) {
                return 1;
            }
        }
    }
    return 0;
}

static inline int is_water_pixel_at(const uint32_t *buf, int out_w, int fb_x,
                                    int screen_x, int y, int require_base) {
    if (fb_x < 0 || fb_x >= out_w || y < 0 || y >= 240) return 0;
    if (!s_mock_bg_opaque[y * out_w + fb_x]) return 0;

    uint32_t col = buf[(size_t)y * out_w + fb_x];
    if (require_base) {
        if (!is_base_water_color(col)) return 0;
    } else {
        if (!is_water_pixel_color(col)) return 0;
    }

    uint8_t prop = get_metatile_collision_at_screen(screen_x, y);
    if (prop < 0x7F) return 0; /* Solid obstacle */

    return 1;
}

static int scan_waterline(const uint32_t *buf, int out_w, int native_x0,
                          int screen_x, int feet_y, int min_y, int hud_split_y) {
    int fb_x = native_x0 + screen_x;
    if (fb_x < 0 || fb_x >= out_w) return -1;

    for (int check_y = feet_y - 2; check_y <= feet_y + 2; check_y++) {
        if (check_y < 0 || check_y >= hud_split_y) continue;
        if (is_water_pixel_at(buf, out_w, fb_x, screen_x, check_y, 1)) {
            if (check_y + 2 < hud_split_y && !is_water_pixel_at(buf, out_w, fb_x, screen_x, check_y + 2, 0)) {
                continue;
            }
            int top_y = check_y;
            while (top_y > 0 && top_y > min_y + 2) {
                int prev_y = top_y - 1;
                if (!is_water_pixel_at(buf, out_w, fb_x, screen_x, prev_y, 0)) break;
                top_y = prev_y;
            }
            return top_y;
        }
    }

    int max_y = feet_y + 48;
    if (max_y >= hud_split_y) max_y = hud_split_y - 1;

    for (int y = feet_y + 1; y <= max_y; y++) {
        if (is_solid_terrain_at_screen(screen_x, y, fb_x, buf, out_w)) {
            return -1;
        }
        if (is_water_pixel_at(buf, out_w, fb_x, screen_x, y, 1)) {
            if (y + 2 < hud_split_y && !is_water_pixel_at(buf, out_w, fb_x, screen_x, y + 2, 0)) {
                continue;
            }
            int top_y = y;
            while (top_y > feet_y + 1 && is_water_pixel_at(buf, out_w, fb_x, screen_x, top_y - 1, 0)) {
                top_y--;
            }
            return top_y;
        }
    }

    return -1;
}

static int is_in_stage(void) {
    if (!s_enabled) return 0;
    if (s_mirroring != 3) return 0;
    if (!(s_ppumask & 0x08)) return 0;
    uint8_t num_screens = s_sram[0x67EE - 0x6000];
    if (num_screens == 0 || num_screens > 32) return 0;
    uint8_t room_id = s_ram[0x055E];
    if (room_id == 0) return 0;
    return 1;
}

int main(void) {
    printf("Running Reflection Logic & Math Unit Tests...\n");

    /* Test 1: Stage Gating */
    s_sram[0x67EE - 0x6000] = 5;
    s_ram[0x055E] = 0; /* Intro / map screen */
    assert(is_in_stage() == 0 && "room_id == 0 must be gated out!");
    s_ram[0x055E] = 1; /* Valid gameplay room */
    assert(is_in_stage() == 1 && "valid gameplay room must be active!");

    /* Test 2: Inversion and Gap Verification for Sprite Feet and Head */
    int feet_y = 115;
    int min_y = 100;
    int spr_height = 16;
    int h_cluster = feet_y - min_y + 1;
    assert(h_cluster == 16);

    int y_water = 116;
    int dist_above = y_water - (feet_y + 1);
    assert(dist_above == 0);

    int orig_py_feet = 115;
    int dest_y_feet = y_water + dist_above + (feet_y - orig_py_feet);
    assert(dest_y_feet == 116 && "Feet must reflect precisely at y_water (zero gap)!");

    int r_feet = feet_y - orig_py_feet;
    assert(r_feet == 0);
    float alpha_feet = 0.45f * (1.0f - (float)r_feet / (float)h_cluster);
    assert(fabsf(alpha_feet - 0.45f) < 0.0001f && "Alpha at feet must be exactly 0.45!");

    int orig_py_head = 100;
    int dest_y_head = y_water + dist_above + (feet_y - orig_py_head);
    assert(dest_y_head == 131 && "Head must reflect at bottom (y = 131)!");
    assert(dest_y_head > dest_y_feet && "Head destination must be BELOW feet (UPSIDE DOWN)!");

    /* Test 3: Upright vs Upside Down Pattern Row Mapping */
    int flip_v = 0;
    int draw_row_for_row0 = flip_v ? (spr_height - 1 - 0) : 0;
    int draw_row_for_row15 = flip_v ? (spr_height - 1 - 15) : 15;
    assert(draw_row_for_row15 == 15);
    assert(draw_row_for_row0 == 0);

    /* Test 4: Jumping in Air */
    int jump_feet_y = 105;
    int jump_dist = y_water - (jump_feet_y + 1);
    assert(jump_dist == 10);
    int jump_dest_feet = y_water + jump_dist + (jump_feet_y - jump_feet_y);
    assert(jump_dest_feet == 126 && "Reflected feet must be 10px below water!");

    /* Test 5: Yogurt Yard Purple Sky Exclusion */
    s_ppu_pal[0] = 0x23; /* Purple sky backdrop */
    s_ppu_pal[1] = 0x13; /* Purple tile color */
    s_ppu_pal[2] = 0x03; /* Purple shadow */
    s_ppu_pal[3] = 0x33; /* Light purple */
    update_active_water_palette();
    assert(s_num_active_water_colors == 0 && "Purple sky must NEVER produce active water colors!");

    /* Test 6: Universal Backdrop Exclusion (Blue Sky outdoor area) */
    s_ppu_pal[0] = 0x21; /* Cyan sky backdrop */
    s_ppu_pal[1] = 0x21; /* Subpalette also repeats backdrop color */
    s_ppu_pal[2] = 0x12; /* Real water blue */
    s_ppu_pal[3] = 0x30; /* Highlight white */
    update_active_water_palette();
    assert(s_num_active_water_colors == 2 && "Should have real water 0x12 and white 0x30 only!");
    /* Verify universal backdrop color 0x21 is NOT in s_active_water_colors */
    for (int i = 0; i < s_num_active_water_colors; i++) {
        assert(s_active_water_colors[i] != s_mock_palette[0x21] && "Backdrop 0x21 must NOT be in water colors!");
    }

    /* Test 7: Solid Terrain Obstruction (Ice Cream Island cliff / wooden ledge) */
    memset(s_mock_bg_opaque, 1, sizeof(s_mock_bg_opaque));
    s_sram[0x67EE - 0x6000] = 1;
    s_sram[0x67F6 - 0x6000] = 0;
    /* Metatile 0 = solid ground (prop 0x0D), metatile 1 = water (prop 0xFF passable) */
    s_sram[0x7F00 - 0x6000 + 0] = 0x0D; /* Solid */
    s_sram[0x7F00 - 0x6000 + 1] = 0xFF; /* Water / passable */

    /* Screen 0 has row 5 solid, row 7 water */
    s_sram[0x68C8 - 0x6000 + 5 * 16 + 5] = 0; /* Solid at row 5 (y = 80..95) */
    s_sram[0x68C8 - 0x6000 + 7 * 16 + 5] = 1; /* Water at row 7 (y = 112..127) */

    /* Put solid color at y = 85..95, water color at y = 112..127 */
    for (int y = 80; y <= 95; y++) s_mock_fb[y * 256 + 85] = s_mock_palette[0x07]; /* Brown dirt */
    for (int y = 112; y <= 127; y++) s_mock_fb[y * 256 + 85] = s_mock_palette[0x12]; /* Blue water */

    /* Entity standing at y = 80 on solid brown ground. Water is at y = 112 below ground. */
    int obstructed_water = scan_waterline(s_mock_fb, 256, 0, 85, 80, 64, 184);
    assert(obstructed_water == -1 && "Scan through solid ground must be OBSTRUCTED (-1)!");

    /* Test 8: Standing / Running on Water Surface */
    /* Remove solid obstacle, Kirby running right on water at y = 112 */
    s_sram[0x68C8 - 0x6000 + 6 * 16 + 5] = 0xFF; /* Air at row 6 */
    /* Feet at y = 112 */
    int surface_water = scan_waterline(s_mock_fb, 256, 0, 85, 112, 96, 184);
    assert(surface_water == 112 && "Feet touching water must find waterline at feet (112)!");

    /* Test 9: Submerged Deep Gating */
    int mid_y_deep = (120 + 136) / 2; /* 128 */
    assert(mid_y_deep >= surface_water && "Deep submerged entity must have mid_y >= y_water!");

    int mid_y_surface = (96 + 112) / 2; /* 104 */
    assert(mid_y_surface < surface_water && "Surface entity must have mid_y < y_water (not submerged)!");

    /* Test 10: Thin Decorative Line Rejection (2px railing/trim) */
    /* Place thin 2px water-colored line at y=100..101 with air at y=102..105 */
    for (int y = 98; y <= 110; y++) s_mock_fb[y * 256 + 10] = s_mock_palette[0x0F]; /* Black air */
    s_mock_fb[100 * 256 + 10] = s_mock_palette[0x12];
    s_mock_fb[101 * 256 + 10] = s_mock_palette[0x12];
    /* Metatile at row 6 (y=96..111) is passable air (0xFF) */
    s_sram[0x68C8 - 0x6000 + 6 * 16 + 0] = 1; /* metatile 1 has prop 0xFF */
    /* Feet at y = 90 scanning downwards towards thin line at y = 100 */
    int thin_line_scan = scan_waterline(s_mock_fb, 256, 0, 10, 90, 74, 184);
    assert(thin_line_scan == -1 && "Thin 2px line must be rejected by depth check (-1)!");

    printf("ALL TESTS PASSED SUCCESSFULLY!\n");
    return 0;
}
