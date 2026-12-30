#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "kirby_sprite_interpolator.h"
#include "kirby_wide_actors.h"
#include "kirby_ability_colors.h"
#include "nes_runtime.h"
#include "nes_video.h"

/* Minimal runtime stubs for standalone unit testing of kirby_sprite_interpolator.c */
uint8_t  g_ram[0x0800];
uint8_t  g_sram[0x2000];
uint8_t  g_chr_ram[0x2000];
uint8_t  g_ppu_oam[0x100];
uint8_t  g_ppu_pal[0x20];
uint8_t  g_ppu_nt[0x1000];
uint8_t  g_ppuctrl = 0;
uint8_t  g_ppumask = 0x1E;
int      g_render_irq_scanline = 183;
int      g_render_irq_fired = 1;
uint8_t  g_render_irq_ppuctrl_before = 0;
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
    0xFFECEEEC, 0xFFA8CCEC, 0xFFBCBCEC, 0xFFD4B2EC,
    0xFFECAEEC, 0xFFECAED4, 0xFFECB4B0, 0xFFE4C490,
    0xFFCCD278, 0xFFB4DE78, 0xFFA8E290, 0xFF98E2B4,
    0xFFA0D6E4, 0xFFA0A2A0, 0xFF000000, 0xFF000000,
};

static int              s_mirroring = 3;
static int              s_render_pad_px = 0;
static uint64_t         s_kirby_mask = 0ULL;
static PpuSpriteAlphaFn s_registered_hook = NULL;
static uint32_t         s_fb[240 * 426];

int mapper_get_mirroring(void) { return s_mirroring; }

void ppu_renderer_set_sprite_alpha_hook(PpuSpriteAlphaFn fn, void *user) {
    (void)user;
    s_registered_hook = fn;
}

const uint8_t *ppu_renderer_get_pre_irq_chr(void) {
    return g_chr_ram;
}

int kirby_wide_actors_get_render_pad_px(void) {
    return s_render_pad_px;
}

uint64_t kirby_ability_colors_active_mask(void) {
    return s_kirby_mask;
}

static int g_failures = 0;
static int g_tests_run = 0;

#define EXPECT(cond, msg) do { \
    if (!(cond)) { \
        fprintf(stderr, "FAIL [%s:%d]: %s\n", __FILE__, __LINE__, msg); \
        g_failures++; \
    } \
} while (0)

static int near_f(float a, float b, float eps) {
    return fabsf(a - b) <= eps;
}

static void clear_oam(void) {
    memset(g_ppu_oam, 0xFF, sizeof(g_ppu_oam));
    memset(g_oam_x16, 0, sizeof(g_oam_x16));
}

static void set_oam(int slot, int sx, int sy, uint8_t tile, uint8_t attr) {
    g_ppu_oam[slot * 4 + 0] = (uint8_t)(sy - 1);
    g_ppu_oam[slot * 4 + 1] = tile;
    g_ppu_oam[slot * 4 + 2] = attr;
    g_ppu_oam[slot * 4 + 3] = (uint8_t)(sx & 0xFF);
    g_oam_x16[slot] = (int16_t)sx;
}

static void setup_room(uint16_t room_id, int skip_grace) {
    memset(g_ram, 0, sizeof(g_ram));
    memset(g_sram, 0, sizeof(g_sram));
    memset(g_chr_ram, 0, sizeof(g_chr_ram));
    memset(g_ppu_pal, 0x0F, sizeof(g_ppu_pal));
    clear_oam();

    s_mirroring = 3;
    s_render_pad_px = 0;
    s_kirby_mask = 0ULL;
    g_ws_oam_sidecar = 0;

    g_ram[0x055E] = (uint8_t)(room_id & 0xFF);
    g_ram[0x055F] = (uint8_t)((room_id >> 8) & 0xFF);
    g_ram[0x051E] = 0x00;
    g_ram[0x0180] = 0x01;
    g_ppuctrl = 0x00;
    g_ppumask = 0x1E;
    g_render_irq_fired = 1;
    g_render_irq_scanline = 183;
    g_render_irq_ppuctrl_before = 0x00;

    g_sram[0x67EE - 0x6000] = 4; /* 4-screen room (1024 px wide) */

    /* Universal backdrop = 0x21 (blue), sprite pal 0 = 0x30 (white) */
    g_ppu_pal[0]  = 0x21;
    g_ppu_pal[17] = 0x30;
    g_ppu_pal[18] = 0x26;
    g_ppu_pal[19] = 0x0F;

    /* Tile 1: solid 8x8 color index 1 */
    for (int r = 0; r < 8; r++) g_chr_ram[1 * 16 + r] = 0xFF;
    /* Tile 2 (8x16 top) + Tile 3 (8x16 bottom): single pixel at (x=7, y=7) of bottom tile */
    g_chr_ram[3 * 16 + 7] = 0x01;

    /* Put Kirby in slot 0 at center (128, 96) */
    set_oam(0, 128, 96, 1, 0);

    kirby_sprite_interpolator_init();
    kirby_sprite_interpolator_set_enabled(1);

    if (skip_grace) {
        /* Advance past the 4-frame room-entry grace window */
        for (uint64_t f = 1; f <= 5; f++) {
            kirby_sprite_interpolator_update(f);
        }
    }
}

static void test_init_disable_and_reset_behavior(void) {
    g_tests_run++;
    setup_room(0x0001, 0);
    EXPECT(s_registered_hook == kirby_sprite_interpolator_get_alpha, "init registers alpha hook");
    EXPECT(kirby_sprite_interpolator_is_enabled() == 1, "enabled getter returns 1");

    /* Disabled mode returns -1.0f and leaves framebuffer untouched */
    kirby_sprite_interpolator_set_enabled(0);
    EXPECT(kirby_sprite_interpolator_is_enabled() == 0, "disabled getter returns 0");
    set_oam(10, 240, 80, 1, 0);
    kirby_sprite_interpolator_update(1);
    EXPECT(kirby_sprite_interpolator_get_alpha(10, 240, 80, NULL) < 0.0f, "disabled get_alpha == -1");

    for (int i = 0; i < 256 * 240; i++) s_fb[i] = 0xFF112233u;
    kirby_sprite_interpolator_render_ghosts(s_fb, 256, 240, 0);
    EXPECT(s_fb[80 * 256 + 240] == 0xFF112233u, "disabled render_ghosts is no-op");

    /* Out-of-bounds OAM slots return -1.0f safely */
    kirby_sprite_interpolator_set_enabled(1);
    EXPECT(kirby_sprite_interpolator_get_alpha(-1, 0, 0, NULL) < 0.0f, "negative oam_slot -> -1");
    EXPECT(kirby_sprite_interpolator_get_alpha(64, 0, 0, NULL) < 0.0f, "oam_slot 64 -> -1");
    EXPECT(kirby_sprite_interpolator_get_alpha(999, 0, 0, NULL) < 0.0f, "oam_slot 999 -> -1");

    /* Room entry 4-frame grace window: initial enemy at perimeter starts fully opaque */
    set_oam(10, 240, 80, 1, 0);
    kirby_sprite_interpolator_update(1);
    EXPECT(near_f(kirby_sprite_interpolator_get_alpha(10, 240, 80, NULL), 1.0f, 1e-5f),
           "room-entry grace keeps initial edge enemy opaque");

    /* Pause / leaving active room resets state and re-arms room-entry grace */
    g_ram[0x051E] = 0x07; /* Pause */
    kirby_sprite_interpolator_update(2);
    EXPECT(kirby_sprite_interpolator_get_alpha(10, 240, 80, NULL) < 0.0f, "paused get_alpha == -1");
    g_ram[0x051E] = 0x00;

    /* Room ID change clears tracked clusters */
    setup_room(0x0002, 1);
    set_oam(10, 240, 80, 1, 0);
    kirby_sprite_interpolator_update(6);
    EXPECT(near_f(kirby_sprite_interpolator_get_alpha(10, 240, 80, NULL), 0.0f, 1e-5f),
           "post-grace perimeter enemy starts at alpha 0.0");
    g_ram[0x055E] = 0x03; /* Room transition */
    kirby_sprite_interpolator_update(7);
    EXPECT(near_f(kirby_sprite_interpolator_get_alpha(10, 240, 80, NULL), 1.0f, 1e-5f),
           "room change clears state and makes new room enemies opaque");
}

static void test_smoothstep_fade_perimeter_vs_interior(void) {
    g_tests_run++;
    setup_room(0x0010, 1);

    /* Spawn enemy at right perimeter (x=240, y=80) */
    set_oam(10, 240, 80, 1, 0);
    float prev_alpha = -1.0f;
    for (int age = 0; age <= 20; age++) {
        kirby_sprite_interpolator_update((uint64_t)(10 + age));
        float a = kirby_sprite_interpolator_get_alpha(10, 240, 80, NULL);
        float expected;
        if (age >= 18) {
            expected = 1.0f;
        } else {
            float u = (float)age / 18.0f;
            expected = u * u * (3.0f - 2.0f * u);
        }
        EXPECT(near_f(a, expected, 1e-5f), "smoothstep S-curve matches exact fractional alpha");
        EXPECT(a >= prev_alpha, "spawn fade alpha monotonically non-decreasing");
        prev_alpha = a;
    }

    /* Left (x=10), top (y=12), bottom (y=164 -> center_y=172 >= 168) perimeters all start at 0.0 */
    setup_room(0x0011, 1);
    set_oam(10, 10,  80, 1, 0);
    set_oam(11, 128, 10, 1, 0);
    set_oam(12, 128, 164, 1, 0);
    /* Interior enemy (x=100, y=90) starts immediately opaque (1.0f) */
    set_oam(13, 180, 90, 1, 0);
    kirby_sprite_interpolator_update(10);
    EXPECT(near_f(kirby_sprite_interpolator_get_alpha(10, 10, 80, NULL), 0.0f, 1e-5f), "left perimeter starts at 0.0");
    EXPECT(near_f(kirby_sprite_interpolator_get_alpha(11, 128, 10, NULL), 0.0f, 1e-5f), "top perimeter starts at 0.0");
    EXPECT(near_f(kirby_sprite_interpolator_get_alpha(12, 128, 164, NULL), 0.0f, 1e-5f), "bottom perimeter starts at 0.0");
    EXPECT(near_f(kirby_sprite_interpolator_get_alpha(13, 180, 90, NULL), 1.0f, 1e-5f), "interior spawn starts opaque 1.0");

    /* Player effect near Kirby (within 32px of Kirby at x=26, y=80, outside outer 16px band): starts opaque */
    setup_room(0x0012, 0);
    set_oam(0, 26, 80, 1, 0); /* Kirby near left side */
    for (uint64_t f = 1; f <= 5; f++) kirby_sprite_interpolator_update(f);
    set_oam(10, 24, 80, 1, 0); /* center_x=28: > 16 (not outer edge), <= 32 (perimeter), near Kirby */
    kirby_sprite_interpolator_update(6);
    EXPECT(near_f(kirby_sprite_interpolator_get_alpha(10, 24, 80, NULL), 1.0f, 1e-5f),
           "near-Kirby effect bypasses perimeter fade-in");
}

static void test_cluster_grouping_and_exemptions(void) {
    g_tests_run++;
    setup_room(0x0020, 1);

    /* 2x2 multi-sprite enemy at right edge (slots 10..13) */
    set_oam(10, 232, 80, 1, 0);
    set_oam(11, 240, 80, 1, 0);
    set_oam(12, 232, 96, 1, 0);
    set_oam(13, 240, 96, 1, 0);
    /* HUD sprite (sy = 190 >= 184) and hidden sprite (y = 0xF0 >= 0xEF) */
    set_oam(14, 240, 190, 1, 0);
    g_ppu_oam[15 * 4 + 0] = 0xF0;
    /* Kirby Warp Star slots marked via ability_colors active mask (slots 20..21) */
    s_kirby_mask = (1ULL << 20) | (1ULL << 21);
    set_oam(20, 240, 40, 1, 0);
    set_oam(21, 248, 40, 1, 0);

    kirby_sprite_interpolator_update(10);
    kirby_sprite_interpolator_update(11); /* age = 1 */

    float expected_a1 = (1.0f / 18.0f) * (1.0f / 18.0f) * (3.0f - 2.0f / 18.0f);
    for (int s = 10; s <= 13; s++) {
        EXPECT(near_f(kirby_sprite_interpolator_get_alpha(s, 0, 0, NULL), expected_a1, 1e-5f),
               "all 4 sprites in cluster share identical alpha");
    }
    EXPECT(kirby_sprite_interpolator_get_alpha(0, 0, 0, NULL) < 0.0f, "legacy Kirby slot 0 exempt");
    EXPECT(kirby_sprite_interpolator_get_alpha(14, 0, 0, NULL) < 0.0f, "HUD sprite exempt");
    EXPECT(kirby_sprite_interpolator_get_alpha(15, 0, 0, NULL) < 0.0f, "hidden sprite exempt");
    EXPECT(kirby_sprite_interpolator_get_alpha(20, 0, 0, NULL) < 0.0f, "active-mask Kirby slot 20 exempt");
    EXPECT(kirby_sprite_interpolator_get_alpha(21, 0, 0, NULL) < 0.0f, "active-mask Kirby slot 21 exempt");
}

static void test_matching_teleport_wrap_and_flicker(void) {
    g_tests_run++;
    setup_room(0x0030, 1);

    /* Spawn at right edge (x=240), move left -4px/frame for 5 frames (within max_dist=28) */
    int sx = 240;
    for (int f = 0; f < 6; f++) {
        set_oam(10, sx, 80, 1, 0);
        kirby_sprite_interpolator_update((uint64_t)(10 + f));
        sx -= 4;
    }
    /* Age should now be 5 */
    float a5 = kirby_sprite_interpolator_get_alpha(10, 0, 0, NULL);
    float exp_a5 = (5.0f / 18.0f) * (5.0f / 18.0f) * (3.0f - 2.0f * (5.0f / 18.0f));
    EXPECT(near_f(a5, exp_a5, 1e-5f), "moving sprite matched smoothly across 6 frames");

    /* Fast camera scroll (+40 px) while sprite stays at same world X (screen_x -= 40):
     * dsx = 40 > 28, but dwx = 0 <= 28 -> MUST still match! */
    g_ram[0xDD] = 40;
    set_oam(10, (sx + 4) - 40, 80, 1, 0);
    kirby_sprite_interpolator_update(16);
    float a6 = kirby_sprite_interpolator_get_alpha(10, 0, 0, NULL);
    float exp_a6 = (6.0f / 18.0f) * (6.0f / 18.0f) * (3.0f - 2.0f * (6.0f / 18.0f));
    EXPECT(near_f(a6, exp_a6, 1e-5f), "fast camera scroll still matches via world_x");

    /* Large-jump teleport rejection: jump to opposite perimeter (x=10, delta > 150) -> resets age to 0! */
    set_oam(10, 10, 80, 1, 0);
    kirby_sprite_interpolator_update(17);
    EXPECT(near_f(kirby_sprite_interpolator_get_alpha(10, 0, 0, NULL), 0.0f, 1e-5f),
           "large teleport rejected as new perimeter cluster (alpha resets to 0.0)");

    /* OAM 8-bit wrap-around rejection: sprite at x=250 wraps to x=4 (delta = 246 > 28) */
    setup_room(0x0031, 1);
    set_oam(10, 250, 80, 1, 0);
    for (int f = 0; f < 5; f++) kirby_sprite_interpolator_update((uint64_t)(10 + f));
    EXPECT(kirby_sprite_interpolator_get_alpha(10, 0, 0, NULL) > 0.1f, "cluster aged before wrap");
    set_oam(10, 4, 80, 1, 0);
    kirby_sprite_interpolator_update(15);
    EXPECT(near_f(kirby_sprite_interpolator_get_alpha(10, 0, 0, NULL), 0.0f, 1e-5f),
           "OAM wrap-around (250 -> 4) rejected from matching old cluster");

    /* Flicker persistence: disappear for 3 frames, reappear within 48px -> preserves age! */
    setup_room(0x0032, 1);
    set_oam(10, 240, 80, 1, 0);
    for (int f = 0; f <= 9; f++) kirby_sprite_interpolator_update((uint64_t)(10 + f));
    EXPECT(near_f(kirby_sprite_interpolator_get_alpha(10, 0, 0, NULL), 0.5f, 1e-5f), "age 9 == 0.5f");
    /* Hide for 3 frames */
    g_ppu_oam[10 * 4 + 0] = 0xFF;
    for (int f = 0; f < 3; f++) kirby_sprite_interpolator_update((uint64_t)(20 + f));
    /* Reappear 36px away (<= 48px flicker tolerance) */
    set_oam(10, 204, 80, 1, 0);
    kirby_sprite_interpolator_update(23);
    float a10 = kirby_sprite_interpolator_get_alpha(10, 0, 0, NULL);
    float exp_a10 = (10.0f / 18.0f) * (10.0f / 18.0f) * (3.0f - 2.0f * (10.0f / 18.0f));
    EXPECT(near_f(a10, exp_a10, 1e-5f), "flicker recovery within 48px preserves age");

    /* Expire after 6 missed frames */
    g_ppu_oam[10 * 4 + 0] = 0xFF;
    for (int f = 0; f < 6; f++) kirby_sprite_interpolator_update((uint64_t)(24 + f));
    set_oam(10, 240, 80, 1, 0);
    kirby_sprite_interpolator_update(30);
    EXPECT(near_f(kirby_sprite_interpolator_get_alpha(10, 0, 0, NULL), 0.0f, 1e-5f),
           "cluster expires after 6 missed frames");
}

static void test_ghost_lifecycle_rendering_and_widescreen(void) {
    g_tests_run++;
    setup_room(0x0040, 1);

    /* Age enemy at right edge (x=240, y=80) to full opacity (18 frames) */
    set_oam(10, 240, 80, 1, 0x00);
    for (int f = 0; f <= 18; f++) kirby_sprite_interpolator_update((uint64_t)(10 + f));
    EXPECT(near_f(kirby_sprite_interpolator_get_alpha(10, 0, 0, NULL), 1.0f, 1e-5f), "enemy fully opaque");

    /* Despawn enemy -> spawns ghost on missed frame 1 */
    g_ppu_oam[10 * 4 + 0] = 0xFF;
    kirby_sprite_interpolator_update(30);

    /* Render ghost across its 10-frame decay lifecycle */
    uint32_t bg = g_nes_palette[g_ppu_pal[0] & 0x3F];
    uint32_t prev_r = 256;
    for (int age = 0; age < 10; age++) {
        for (int i = 0; i < 256 * 240; i++) s_fb[i] = bg;
        kirby_sprite_interpolator_render_ghosts(s_fb, 256, 240, 0);
        uint32_t px = s_fb[80 * 256 + 240];
        uint32_t r = (px >> 16) & 0xFFu;
        if (age < 9) {
            EXPECT(px != bg, "active ghost draws blended pixel");
            EXPECT(r < prev_r, "ghost opacity decays strictly each frame");
            prev_r = r;
        } else {
            /* age == 9 => alpha = 1 - 10/10 = 0.0 -> skipped */
            EXPECT(px == bg, "ghost at final frame (alpha 0) draws nothing");
        }
        kirby_sprite_interpolator_update((uint64_t)(31 + age));
    }

    /* Ghost expired on frame 10 */
    for (int i = 0; i < 256 * 240; i++) s_fb[i] = bg;
    kirby_sprite_interpolator_render_ghosts(s_fb, 256, 240, 0);
    EXPECT(s_fb[80 * 256 + 240] == bg, "expired ghost draws nothing");

    /* Behind-BG priority (attr bit 5 = 0x20) + 8x16 H/V flip */
    setup_room(0x0041, 1);
    g_render_irq_ppuctrl_before = 0x20; /* 8x16 sprites */
    set_oam(10, 240, 80, 0x02, 0xE0); /* flip_h | flip_v | behind_bg -> tile 3 (7,7) lands at (240, 80) */
    for (int f = 0; f <= 18; f++) kirby_sprite_interpolator_update((uint64_t)(10 + f));
    g_ppu_oam[10 * 4 + 0] = 0xFF;
    kirby_sprite_interpolator_update(30);

    /* Non-backdrop pixel at (240, 80): behind-BG ghost must NOT overwrite it */
    for (int i = 0; i < 256 * 240; i++) s_fb[i] = 0xFF123456u;
    kirby_sprite_interpolator_render_ghosts(s_fb, 256, 240, 0);
    EXPECT(s_fb[80 * 256 + 240] == 0xFF123456u, "behind-BG ghost skips non-backdrop pixels");

    /* Backdrop pixel at (240, 80): behind-BG flipped 8x16 ghost DOES draw at (240, 80) */
    s_fb[80 * 256 + 240] = bg;
    kirby_sprite_interpolator_render_ghosts(s_fb, 256, 240, 0);
    EXPECT(s_fb[80 * 256 + 240] != bg, "8x16 H/V-flipped behind-BG ghost draws over backdrop");

    /* Interior despawn must NOT spawn a ghost */
    setup_room(0x0042, 1);
    set_oam(10, 128, 80, 1, 0);
    kirby_sprite_interpolator_update(10);
    g_ppu_oam[10 * 4 + 0] = 0xFF;
    kirby_sprite_interpolator_update(11);
    for (int i = 0; i < 256 * 240; i++) s_fb[i] = bg;
    kirby_sprite_interpolator_render_ghosts(s_fb, 256, 240, 0);
    EXPECT(s_fb[80 * 256 + 128] == bg, "interior despawn does not spawn ghost");

    /* Widescreen sidecar negative X tracking + ghost rendering */
    setup_room(0x0043, 1);
    s_render_pad_px = 85;
    g_ws_oam_sidecar = 1;
    g_ram[0xDD] = 100; /* cam_x = 100, so sx = -70 -> world_x = 30 (in bounds!) */
    set_oam(10, -70, 80, 1, 0);
    for (int f = 0; f <= 18; f++) kirby_sprite_interpolator_update((uint64_t)(10 + f));
    EXPECT(near_f(kirby_sprite_interpolator_get_alpha(10, 0, 0, NULL), 1.0f, 1e-5f),
           "widescreen negative-X edge enemy tracked to full opacity");
    g_ppu_oam[10 * 4 + 0] = 0xFF;
    kirby_sprite_interpolator_update(30);
    for (int i = 0; i < 426 * 240; i++) s_fb[i] = bg;
    kirby_sprite_interpolator_render_ghosts(s_fb, 426, 240, 85);
    /* fb_x = native_x0(85) + sx(-70) = 15 */
    EXPECT(s_fb[80 * 426 + 15] != bg, "widescreen negative-X ghost renders at fb_x=15");
}

static void test_max_oam_cluster_and_ghost_boundaries(void) {
    g_tests_run++;

    /* 1. All 64 OAM slots active: 4 Kirby slots + 60 well-spaced sprites (> MAX_CLUSTERS = 32) */
    setup_room(0x0050, 1);
    for (int s = 0; s < 4; s++) set_oam(s, 128, 96, 1, 0);
    for (int s = 4; s < 64; s++) {
        int idx = s - 4;
        int col = idx % 10;
        int row = idx / 10;
        /* Spacing 24px horizontally, 26px vertically -> 60 separate clusters */
        set_oam(s, 8 + col * 24, 16 + row * 26, 1, 0);
    }
    kirby_sprite_interpolator_update(10);
    /* All 64 slots safely queryable; first 32 clusters tracked, remainder return -1 or valid [0,1] */
    int tracked_valid = 0;
    for (int s = 4; s < 64; s++) {
        float a = kirby_sprite_interpolator_get_alpha(s, 0, 0, NULL);
        EXPECT((a >= 0.0f && a <= 1.0f) || a == -1.0f, "max OAM slot alpha in valid range");
        if (a >= 0.0f) tracked_valid++;
    }
    EXPECT(tracked_valid == 32, "MAX_CLUSTERS (32) cap enforced cleanly without OOB");

    /* 2. Single cluster with 24 overlapping sprites (> MAX_CLUSTER_SPRITES = 16) */
    setup_room(0x0051, 1);
    for (int s = 4; s < 28; s++) {
        set_oam(s, 240 + (s & 3), 80 + ((s >> 2) & 3), 1, 0);
    }
    kirby_sprite_interpolator_update(10);
    for (int s = 4; s < 28; s++) {
        EXPECT(near_f(kirby_sprite_interpolator_get_alpha(s, 0, 0, NULL), 0.0f, 1e-5f),
               "oversized cluster (>16 sprites) stays safe and assigns alpha");
    }

    /* 3. > MAX_GHOSTS (16) simultaneous edge despawns: evicts oldest without OOB */
    setup_room(0x0052, 1);
    /* Place 20 distinct edge sprites along left/right edges (10 left, 10 right, spaced 22px apart in Y?)
     * Keep Y < 184: 7 left (y=8,32,56,80,104,128,152) + 7 right + 6 across 2 waves = 20 ghosts */
    for (int i = 0; i < 7; i++) {
        set_oam(4 + i,      8,   8 + i * 24, 1, 0);
        set_oam(4 + 7 + i,  240, 8 + i * 24, 1, 0);
    }
    for (int f = 0; f <= 18; f++) kirby_sprite_interpolator_update((uint64_t)(10 + f));
    /* Despawn all 14 -> 14 ghosts active */
    for (int s = 4; s < 18; s++) g_ppu_oam[s * 4 + 0] = 0xFF;
    kirby_sprite_interpolator_update(30);

    /* Spawn 6 more edge sprites at offset Y positions, age 1 frame, then despawn -> 20 total (> 16) */
    for (int i = 0; i < 6; i++) {
        set_oam(20 + i, 244, 16 + i * 24, 1, 0);
    }
    kirby_sprite_interpolator_update(31);
    kirby_sprite_interpolator_update(32);
    for (int i = 0; i < 6; i++) g_ppu_oam[(20 + i) * 4 + 0] = 0xFF;
    kirby_sprite_interpolator_update(33);

    uint32_t bg = g_nes_palette[g_ppu_pal[0] & 0x3F];
    for (int i = 0; i < 256 * 240; i++) s_fb[i] = bg;
    kirby_sprite_interpolator_render_ghosts(s_fb, 256, 240, 0);
    /* Newest ghosts render cleanly without memory corruption */
    EXPECT(s_fb[16 * 256 + 244] != bg, "ghost pool eviction retains newest ghosts safely");
}

int main(void) {
    test_init_disable_and_reset_behavior();
    test_smoothstep_fade_perimeter_vs_interior();
    test_cluster_grouping_and_exemptions();
    test_matching_teleport_wrap_and_flicker();
    test_ghost_lifecycle_rendering_and_widescreen();
    test_max_oam_cluster_and_ghost_boundaries();

    if (g_failures != 0) {
        fprintf(stderr, "test_sprite_interpolator: %d failure(s) across %d test groups\n",
                g_failures, g_tests_run);
        return 1;
    }
    printf("PASS: test_sprite_interpolator (%d test groups passed)\n", g_tests_run);
    return 0;
}
