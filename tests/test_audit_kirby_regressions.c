#include <limits.h>
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "kirby_ability_colors.h"
#include "kirby_animated_stars.h"
#include "kirby_column_oracle.h"
#include "kirby_emissive_lights.h"
#include "kirby_jump_assist.h"
#include "kirby_reflections.h"
#include "kirby_room_state.h"
#include "kirby_spatial_sfx.h"
#include "kirby_sprite_interpolator.h"
#include "kirby_wide_actors.h"
#include "kirby_widescreen_renderer.h"

#include "apu.h"
#include "color_lut.h"
#include "config.h"
#include "crc32.h"
#include "game_extras.h"
#include "mapper.h"
#include "mod_savestate.h"
#include "nes_runtime.h"
#include "nes_video.h"
#include "pillarbox_border.h"
#include "savestate.h"

/* ---- Shared runtime stubs for standalone regression tests ---- */
CPU6502State g_cpu;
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
uint64_t g_frame_count = 0;
int      g_render_width = 256;
int      g_widescreen_left = 0;
int      g_widescreen_right = 0;
int      g_force_full_render = 0;
int      g_render_irq_scanline = 175;
int      g_render_irq_fired = 1;
uint8_t  g_render_irq_ppuctrl_before = 0;
uint8_t  g_render_irq_ppumask_before = 0x1E;
uint8_t  g_render_irq_scrolly_before = 0;
int      g_ws_oam_sidecar = 0;
int16_t  g_oam_x16[64];
int      g_mmc3_win_bank8k[4] = { 0, 1, 2, 3 };
uint16_t g_rts_target = 0;
uint16_t g_rti_target = 0;
uint16_t g_rti_source = 0;
int      g_rti_bank = -1;
uint16_t g_code_window_base = 0x8000;
NesConfig g_nes_config;

const uint32_t g_nes_palette[64] = {
    0xFF545454,0xFF001E74,0xFF081090,0xFF300088,0xFF440064,0xFF5C0030,0xFF540400,0xFF3C1800,
    0xFF202A00,0xFF083A00,0xFF004000,0xFF003C00,0xFF00323C,0xFF000000,0xFF000000,0xFF000000,
    0xFF989698,0xFF084CC4,0xFF3032EC,0xFF5C1EE4,0xFF8814B0,0xFFA01464,0xFF982220,0xFF783C00,
    0xFF545A00,0xFF287200,0xFF087C00,0xFF007628,0xFF006678,0xFF000000,0xFF000000,0xFF000000,
    0xFFECEEEC,0xFF4C9AEC,0xFF787CEC,0xFFB062EC,0xFFE454EC,0xFFEC58B4,0xFFEC6A64,0xFFD48820,
    0xFFA0AA00,0xFF74C400,0xFF4CD020,0xFF38CC6C,0xFF38B4CC,0xFF3C3C3C,0xFF000000,0xFF000000,
    0xFFECEEEC,0xFFA8CCEC,0xFFBCBCEC,0xFFD4B2EC,0xFFECAEEC,0xFFECAED4,0xFFECB4B0,0xFFE4C490,
    0xFFCCD278,0xFFB4DE78,0xFFA8E290,0xFF98E2B4,0xFFA0D6E4,0xFFA0A2A0,0xFF000000,0xFF000000,
};

/* Controllable BG snapshot buffers */
static int      s_bg_snap_w = 256;
static uint32_t s_bg_col_buf[240 * NES_MAX_RENDER_WIDTH];
static uint8_t  s_bg_opq_buf[240 * NES_MAX_RENDER_WIDTH];

/* Controllable runner hooks & telemetry */
static NesSessionResetFn s_session_reset_cb = NULL;
static void             *s_session_reset_user = NULL;
static float             s_apu_pan[5];
static int               s_apu_fast_mode = 0;
static int               s_overclock_pct = 0;
static int               s_vis_height = 240;
static NesAspectMode     s_aspect_mode = NES_ASPECT_STOCK;
static int               s_aspect_apply_count = 0;
static int               s_aspect_apply_crt_val = 0;
static char              s_config_path_buf[256] = "";

uint8_t  g_open_bus = 0;
int      g_runtime_write_hooks_active = 0;
uint8_t  g_sram_fast_write = 1;
uint8_t  g_sram_dirty_pending = 0;

int mapper_get_mirroring(void) { return 3; }
int mapper_get_type(void) { return 4; }
const uint8_t *mapper_get_fixed_bank(void) { return NULL; }
uint8_t mapper_peek_prg(uint16_t addr) { (void)addr; return 0; }
void nes_write_slow(uint16_t addr, uint8_t val) {
    if (addr < 0x0800) g_ram[addr] = val;
    else if (addr >= 0x6000 && addr < 0x8000) g_sram[addr - 0x6000] = val;
}
int nes_dispatch_call(uint16_t addr, int bank) { (void)addr; (void)bank; return 0; }
void func_RESET(void) {}
void func_NMI(void) {}
void func_E9BB(void) {}
void func_D655(void) {}
void func_D796(void) {}
uint8_t runtime_get_ppu_fine_x(void) { return 0; }
uint16_t runtime_get_ppu_t(void) { return 0; }
void runtime_set_oam_dma_hook(NesOamDmaFn fn, void *user) { (void)fn; (void)user; }
void runtime_set_session_reset_hook(NesSessionResetFn fn, void *user) {
    s_session_reset_cb = fn;
    s_session_reset_user = user;
}
void runtime_set_overclock_pct(int pct) { s_overclock_pct = pct; }
int runtime_get_overclock_pct(void) { return s_overclock_pct; }
uint64_t runtime_get_overclock_used(void) { return 0; }

int nes_mod_register_savestate_hook(const char *id, NESModSavestateGet get, NESModSavestateSet set) {
    (void)id; (void)get; (void)set;
    return 1;
}

int ppu_renderer_set_custom_render(NesCustomRenderFn fn, void *user) { (void)fn; (void)user; return 1; }
void ppu_renderer_set_sprite_alpha_hook(PpuSpriteAlphaFn fn, void *user) { (void)fn; (void)user; }
void ppu_renderer_set_sprite_palette_hook(PpuSpritePaletteFn fn, void *user) { (void)fn; (void)user; }
int ppu_renderer_get_sprite_palette_override(int oam_slot, int spr_pal, uint32_t out_argb[3]) {
    (void)oam_slot; (void)spr_pal; (void)out_argb;
    return 0;
}
const uint8_t *ppu_renderer_get_pre_irq_chr(void) { return g_chr_ram; }
int ppu_renderer_get_scanline_scroll(int sy, PpuScanlineScroll *out) { (void)sy; (void)out; return 0; }
const uint8_t *ppu_renderer_get_bg_opaque_snapshot(int *out_width) {
    if (out_width) *out_width = s_bg_snap_w;
    return s_bg_snap_w > 0 ? s_bg_opq_buf : NULL;
}
const uint32_t *ppu_renderer_get_bg_color_snapshot(int *out_width) {
    if (out_width) *out_width = s_bg_snap_w;
    return s_bg_snap_w > 0 ? s_bg_col_buf : NULL;
}
void ppu_renderer_set_bg_pixel_snapshot(int framebuffer_x, int y, uint32_t color, int opaque) {
    if (y < 0 || y >= 240 || framebuffer_x < 0 || framebuffer_x >= s_bg_snap_w) return;
    size_t idx = (size_t)y * (size_t)s_bg_snap_w + (size_t)framebuffer_x;
    s_bg_opq_buf[idx] = opaque ? 1u : 0u;
    s_bg_col_buf[idx] = color;
}

void apu_reset_channel_pans(void) {
    for (int i = 0; i < 5; i++) s_apu_pan[i] = 0.0f;
}
void apu_set_channel_pan(int ch, float pan) {
    if (ch >= 0 && ch < 5) s_apu_pan[ch] = pan;
}
void apu_set_fast_mode(bool enabled) { s_apu_fast_mode = enabled ? 1 : 0; }
uint64_t apu_get_samples_pushed(void) { return 0; }

const char *config_path(void) { return s_config_path_buf[0] ? s_config_path_buf : NULL; }
int nes_video_visible_height(void) { return s_vis_height; }
void nes_video_set_zoom_mode(NesZoomMode zoom) { (void)zoom; }
void nes_video_set_aspect_mode(NesAspectMode mode) {
    s_aspect_mode = mode;
    s_aspect_apply_count++;
    s_aspect_apply_crt_val = g_nes_config.crt_aspect;
    if (mode == NES_ASPECT_16_9) {
        g_render_width = g_nes_config.crt_aspect ? 342 : 426;
        g_widescreen_left = (g_render_width - 256) / 2;
        g_widescreen_right = g_widescreen_left;
    } else {
        g_render_width = 256;
        g_widescreen_left = 0;
        g_widescreen_right = 0;
    }
}
NesAspectMode nes_video_aspect_mode(void) { return s_aspect_mode; }
int nes_video_aspect_from_name(const char *name, NesAspectMode *out) {
    if (!name || !out) return 0;
    if (strcmp(name, "16:9") == 0) { *out = NES_ASPECT_16_9; return 1; }
    if (strcmp(name, "stock") == 0 || strcmp(name, "4:3") == 0) { *out = NES_ASPECT_STOCK; return 1; }
    return 0;
}
bool nes_palette_kind_from_name(const char *name, NesPaletteKind *out) {
    if (!name || !out) return false;
    if (strcmp(name, "raw") == 0) { *out = NES_PALETTE_RAW; return true; }
    return false;
}
const char *nes_palette_kind_name(NesPaletteKind k) { (void)k; return "raw"; }
int pillarbox_border_from_name(const char *name, int *out) {
    if (!name || !out) return 0;
    if (strcmp(name, "off") == 0) { *out = 0; return 1; }
    return 0;
}
const char *pillarbox_border_name(int style) { (void)style; return "off"; }
void runner_set_pillarbox_border(int style) { g_nes_config.pillarbox_border = style; }
void runner_set_border_intensity(int intensity) { g_nes_config.border_intensity = intensity; }
void runner_screenshot(const char *path) { (void)path; }
size_t savestate_serialize_ex(uint8_t *buf, size_t cap, size_t *out_need) {
    (void)buf; (void)cap; if (out_need) *out_need = 0; return 0;
}
uint32_t crc32_compute(const uint8_t *data, size_t len) { (void)data; (void)len; return 0; }

/* ---- Test harness ---- */
static int g_failures = 0;
#define EXPECT(cond, msg) do { \
    if (!(cond)) { \
        fprintf(stderr, "FAIL [%s:%d]: %s\n", __FILE__, __LINE__, msg); \
        g_failures++; \
    } \
} while (0)

static void reset_common_state(void) {
    memset(&g_cpu, 0, sizeof(g_cpu));
    memset(g_ram, 0, sizeof(g_ram));
    memset(g_sram, 0, sizeof(g_sram));
    memset(g_chr_ram, 0, sizeof(g_chr_ram));
    memset(g_ppu_oam, 0xFF, sizeof(g_ppu_oam));
    memset(g_ppu_pal, 0x0F, sizeof(g_ppu_pal));
    memset(g_ppu_nt, 0, sizeof(g_ppu_nt));
    memset(g_oam_x16, 0, sizeof(g_oam_x16));
    memset(&g_nes_config, 0, sizeof(g_nes_config));
    memset(s_bg_col_buf, 0, sizeof(s_bg_col_buf));
    memset(s_bg_opq_buf, 0, sizeof(s_bg_opq_buf));
    s_bg_snap_w = 256;
    g_ppuctrl = 0;
    g_ppumask = 0x1E;
    g_ppuscroll_x = 0;
    g_ppuscroll_y = 0;
    g_frame_count = 1;
    g_render_width = 256;
    g_widescreen_left = 0;
    g_widescreen_right = 0;
    g_render_irq_scanline = 175;
    g_render_irq_fired = 1;
    g_render_irq_ppuctrl_before = 0;
    g_render_irq_ppumask_before = 0x1E;
    g_ws_oam_sidecar = 0;
    s_vis_height = 240;

    /* Active 1-screen room 0x0001 */
    g_ram[0x055E] = 0x01;
    g_ram[0x055F] = 0x00;
    g_ram[0x051E] = 0x00;
    g_ram[0x0180] = 0x01;
    g_sram[0x67EE - 0x6000] = 1;
    g_sram[0x67ED - 0x6000] = 1;
    g_sram[0x67F6 - 0x6000] = 0;

    /* Bright HUD + Kirby sprite palette */
    g_ppu_pal[0]  = 0x21;
    g_ppu_pal[13] = 0x37;
    g_ppu_pal[17] = 0x36;
    g_ppu_pal[18] = 0x26;
    g_ppu_pal[19] = 0x0F;
}

/* 1. Widescreen renderer: extreme world_x must not overflow/underflow exact heap buffer */
static void test_widescreen_extreme_world_x_no_oob(void) {
    reset_common_state();
    kirby_widescreen_set_oob_style(KIRBY_OOB_STYLE_FADE);
    kirby_clean_scrolling_set_enabled(1);

    const int out_w = 426;
    const int out_h = 240;
    const int native_x0 = 85;
    uint32_t *fb = (uint32_t *)calloc((size_t)out_w * (size_t)out_h, sizeof(uint32_t));
    EXPECT(fb != NULL, "calloc widescreen fb");
    if (!fb) return;

    /* Entry guard checks */
    EXPECT(kirby_widescreen_render(NULL, out_w, out_h, native_x0, NULL, NULL) == 0, "NULL out rejected");
    EXPECT(kirby_widescreen_render(fb, 0, out_h, 0, NULL, NULL) == 0, "zero out_w rejected");
    EXPECT(kirby_widescreen_render(fb, out_w, out_h, -1, NULL, NULL) == 0, "negative native_x0 rejected");
    EXPECT(kirby_widescreen_render(fb, out_w, out_h, out_w + 1, NULL, NULL) == 0, "native_x0 > out_w rejected");

    /* Extreme negative world_x: left_over = 8 - (-500) = 508 -> native_x0 + left_over > out_w */
    int16_t neg_x = -500;
    g_ram[0xDD] = (uint8_t)(neg_x & 0xFF);
    g_ram[0xDE] = (uint8_t)((uint16_t)neg_x >> 8);
    g_ppu_oam[0] = 32; g_ppu_oam[1] = 1; g_ppu_oam[2] = 0; g_ppu_oam[3] = 250;
    g_chr_ram[16] = 0xFF;
    g_ws_oam_sidecar = 1;
    g_oam_x16[0] = 340; /* fb_x = 85 + 340 = 425..432 -> crosses out_w = 426 */
    g_frame_count = 10;
    EXPECT(kirby_widescreen_render(fb, out_w, out_h, native_x0, fb, NULL) == 1,
           "extreme negative world_x renders safely without heap overflow");

    /* Extreme positive world_x: right_start_sx = (256 - 8) - 800 = -552 -> native_x0 + right_start_sx < 0 */
    int16_t big_x = 800;
    g_ram[0xDD] = (uint8_t)(big_x & 0xFF);
    g_ram[0xDE] = (uint8_t)((uint16_t)big_x >> 8);
    g_oam_x16[0] = -90; /* fb_x = 85 - 90 = -5..2 -> crosses 0 */
    g_frame_count = 11;
    EXPECT(kirby_widescreen_render(fb, out_w, out_h, native_x0, fb, NULL) == 1,
           "extreme positive world_x renders safely without heap underflow");

    free(fb);
}

/* 2. Widescreen renderer: stale BG snapshot invalidation & pre-IRQ play_mask */
static void test_widescreen_snapshot_and_play_mask(void) {
    reset_common_state();
    kirby_reflections_set_enabled(1);
    kirby_emissive_lights_set_enabled(0);
    kirby_clean_scrolling_set_enabled(0);
    kirby_widescreen_set_oob_style(KIRBY_OOB_STYLE_OFF);

    uint32_t *fb = (uint32_t *)calloc(426u * 240u, sizeof(uint32_t));
    EXPECT(fb != NULL, "calloc fb");
    if (!fb) return;

    /* Pre-IRQ play_mask has bit 1 set (no left-8 clip); post-IRQ g_ppumask clears bit 1 */
    g_render_irq_fired = 1;
    g_render_irq_ppumask_before = 0x1E;
    g_ppumask = 0x18; /* bit 1 cleared (HUD mask) */
    g_frame_count = 42;

    EXPECT(kirby_widescreen_render(fb, 426, 240, 85, fb, NULL) == 1, "ws render with reflections");
    KirbyWsBgSnapshot snap;
    EXPECT(kirby_widescreen_get_bg_snapshot(&snap) == 1, "snapshot valid");
    EXPECT(snap.bg_color != NULL, "bg_color valid when reflections enabled");
    EXPECT(snap.left_end == 85, "left_end uses pre-IRQ play_mask (0 clip_over, not 8)");

    /* Disable reflections and re-render SAME frame_count: bg_color must be NULL (not stale) */
    kirby_reflections_set_enabled(0);
    EXPECT(kirby_widescreen_render(fb, 426, 240, 85, fb, NULL) == 1, "ws re-render without reflections");
    EXPECT(kirby_widescreen_get_bg_snapshot(&snap) == 1 && snap.bg_color == NULL,
           "bg_color cleared when recording disabled on same frame_count");

    /* Leave room and call render on SAME frame_count: entire snapshot must be invalidated */
    g_ram[0x055F] = 0xFF;
    EXPECT(kirby_widescreen_render(fb, 426, 240, 85, fb, NULL) == 0, "inactive room returns 0");
    EXPECT(kirby_widescreen_get_bg_snapshot(&snap) == 0,
           "snapshot invalidated on early-out even with matching frame_count");

    free(fb);
}

/* 3. Animated stars: widescreen BG snapshot coordinates */
static void test_animated_stars_widescreen_snapshot_coords(void) {
    reset_common_state();
    g_ram[0x055E] = 0xA5;
    g_ram[0x055F] = 0x00;
    g_ram[0x051E] = 0x01;
    g_ram[0x0180] = 0x01;
    g_ram[0x44] = 0x00; g_ram[0x45] = 0x35; g_ram[0x46] = 0x36; g_ram[0x47] = 0x1C;
    g_ram[0xEB] = 48; /* world_x = 48 */
    g_ram[0xEA] = 0;

    g_ppu_pal[0] = 0x0F;
    g_ppu_pal[13] = 0x37;
    g_sram[0x7F00 - 0x6000 + 0] = 0xFF;
    g_sram[0x7F00 - 0x6000 + 1] = 0x09;
    g_sram[0x7F00 - 0x6000 + 2] = 0x09;
    g_sram[0x7A00 - 0x6000 + 2] = 1;
    g_sram[0x7E00 - 0x6000 + 1] = 3;
    g_sram[0x7E00 - 0x6000 + 2] = 3;
    g_chr_ram[1 * 16 + 0] = 0x80; /* pixel (0,0) = color index 1 */

    for (int mr = 0; mr < 12; mr++) {
        for (int mc = 0; mc < 16; mc++) {
            /* mc=2 (wx=32 -> sx=-16, fb_x=69 left margin) and mc=4 (wx=64 -> sx=16, fb_x=101 native) */
            uint8_t mid = 0;
            if (mc == 2 || mc == 4) mid = (mr == 2) ? 2 : 1;
            g_sram[0x68C8 - 0x6000 + mr * 16 + mc] = mid;
        }
    }

    kirby_animated_stars_init();
    kirby_animated_stars_set_enabled(1);

    uint32_t *fb = (uint32_t *)calloc(426u * 240u, sizeof(uint32_t));
    EXPECT(fb != NULL, "calloc stars fb");
    if (!fb) return;

    /* Case A: custom-render widescreen (ppu_renderer snapshot width == 256, out_w == 426, native_x0 == 85) */
    s_bg_snap_w = 256;
    memset(s_bg_opq_buf, 0, sizeof(s_bg_opq_buf));
    memset(s_bg_col_buf, 0, sizeof(s_bg_col_buf));
    kirby_animated_stars_render(fb, 426, 240, 85);

    EXPECT(s_bg_opq_buf[32 * 256 + 16] == 1, "native star at sx=16 updates ppu_renderer snapshot at x=16");
    EXPECT(s_bg_opq_buf[32 * 256 + 101] == 0, "native star does NOT shift right by +native_x0 into x=101");
    EXPECT(s_bg_opq_buf[32 * 256 + 69] == 0, "left-margin star at fb_x=69 (sx=-16) does NOT corrupt native x=69");

    /* Case B: ppu_dot widescreen (ppu_renderer snapshot width == out_w == 426) */
    s_bg_snap_w = 426;
    memset(s_bg_opq_buf, 0, sizeof(s_bg_opq_buf));
    kirby_animated_stars_render(fb, 426, 240, 85);
    EXPECT(s_bg_opq_buf[32 * 426 + 69] == 1, "ppu_dot snapshot updates left-margin star directly at fb_x=69");
    EXPECT(s_bg_opq_buf[32 * 426 + 101] == 1, "ppu_dot snapshot updates native star directly at fb_x=101");

    free(fb);
}

/* 4. Water reflections: sid==22 $7A00 boundary + ppu_dot widescreen snapshot indexing + >64B map hash */
static void test_reflections_sid22_and_ppu_dot_coords(void) {
    reset_common_state();
    kirby_reflections_init();
    kirby_reflections_set_enabled(1);
    kirby_underwater_translucency_set_enabled(0);

    uint32_t *fb = (uint32_t *)calloc(426u * 240u, sizeof(uint32_t));
    EXPECT(fb != NULL, "calloc refl fb");
    if (!fb) return;

    /* A. sid == 22 must not read $7A00..$7A07 as water metatiles */
    g_sram[0x67F6 - 0x6000] = 22;
    g_sram[0x7F00 - 0x6000 + 0] = 0xFF; /* dry air */
    g_sram[0x7F00 - 0x6000 + 5] = 0x30; /* open water */
    for (int i = 0; i < 8; i++) g_sram[0x7A00 - 0x6000 + i] = 5; /* tile-ID table at $7A00 */
    kirby_reflections_render(fb, 256, 240, 0);
    EXPECT(kirby_reflections_rendered_pixels() == 0, "sid=22 $7A00 overrun does not trigger phantom water");

    /* B. ppu_dot widescreen (bg_snap_w == out_w == 426, native_x0 == 85, no ws snapshot) */
    reset_common_state();
    kirby_reflections_init();
    kirby_reflections_set_enabled(1);
    g_sram[0x7F00 - 0x6000 + 0] = 0xFF; /* air */
    g_sram[0x7F00 - 0x6000 + 1] = 0x30; /* water */
    for (int mr = 0; mr < 12; mr++) {
        for (int mc = 0; mc < 16; mc++) {
            g_sram[0x68C8 - 0x6000 + mr * 16 + mc] = (mr >= 5) ? 1 : 0;
        }
    }
    /* Waterline is at y = 80. Place an opaque BG pixel at fb_x = 120 (sx = 35), y = 79 in 426-wide snap */
    s_bg_snap_w = 426;
    for (int y = 0; y < 240; y++) {
        for (int x = 0; x < 426; x++) {
            s_bg_col_buf[y * 426 + x] = (y >= 80) ? 0xFF0040AAu : 0xFF4C9AECu;
            s_bg_opq_buf[y * 426 + x] = (y >= 80) ? 1u : 0u;
            fb[y * 426 + x] = s_bg_col_buf[y * 426 + x];
        }
    }
    /* Put a bright red BG column strictly at fb_x = 120, y = 70..79 */
    for (int y = 70; y < 80; y++) {
        s_bg_col_buf[y * 426 + 120] = 0xFFFF0000u;
        s_bg_opq_buf[y * 426 + 120] = 1u;
        fb[y * 426 + 120] = 0xFFFF0000u;
    }
    /* Make sure ws snapshot is invalidated so sample_bg_pixel uses bg_col_snap/bg_opq_snap */
    g_frame_count = 777;
    kirby_reflections_render(fb, 426, 240, 85);
    /* Reflection of fb_x=120, y=79 lands at fb_x=120, y=80 (not shifted to fb_x=205!) */
    EXPECT(fb[80 * 426 + 120] != 0xFF0040AAu, "ppu_dot widescreen reflection lands at exact fb_x=120");
    EXPECT(fb[80 * 426 + 205] == 0xFF0040AAu, "ppu_dot widescreen reflection does NOT shift by +85 to fb_x=205");

    free(fb);
}

/* 5. Emissive lights: sid==22 $7A00 guard + init cache reset + >64B screen map hash */
static void test_emissive_lights_sid22_and_cache_reset(void) {
    reset_common_state();
    kirby_emissive_lights_init();
    kirby_emissive_lights_set_enabled(1);

    uint32_t *fb = (uint32_t *)calloc(256u * 240u, sizeof(uint32_t));
    EXPECT(fb != NULL, "calloc emissive fb");
    if (!fb) return;

    /* Put sid=22 with prop=0x28 at (mr=10, mc=8) and bogus meta=2 (prop=0x21) at $7A00 (which would be mr=11, mc=8) */
    g_sram[0x67F6 - 0x6000] = 22;
    g_sram[0x7F00 - 0x6000 + 1] = 0x28;
    g_sram[0x7F00 - 0x6000 + 2] = 0x21;
    g_sram[(0x68C8 - 0x6000) + 22 * 192 + 10 * 16 + 8] = 1;
    g_sram[0x7A00 - 0x6000 + 0] = 2;
    /* Kirby slot inactive so only goal door could emit light */
    g_sram[(0x6128 - 0x6000) + 1] = 0x80;
    for (int s = 2; s < 18; s++) g_sram[(0x6128 - 0x6000) + s] = 0x80;

    kirby_emissive_lights_render(fb, 256, 240, 0);
    EXPECT(kirby_emissive_lights_active_sources() == 0,
           "sid=22 $7A00 overrun does not create phantom goal door light");

    /* Now place a real goal door in sid=0 at (mr=5, mc=4), verify 1 source */
    g_sram[0x67F6 - 0x6000] = 0;
    g_sram[(0x68C8 - 0x6000) + 4 * 16 + 4] = 1;
    g_sram[(0x68C8 - 0x6000) + 5 * 16 + 4] = 2;
    kirby_emissive_lights_render(fb, 256, 240, 0);
    EXPECT(kirby_emissive_lights_active_sources() == 1, "real goal door produces 1 emissive source");

    /* Remove goal door in-place (same room_id/map) and call init -> cache must reset */
    g_sram[(0x68C8 - 0x6000) + 5 * 16 + 4] = 0;
    kirby_emissive_lights_init();
    kirby_emissive_lights_render(fb, 256, 240, 0);
    EXPECT(kirby_emissive_lights_active_sources() == 0,
           "kirby_emissive_lights_init resets goal door cache");

    free(fb);
}

/* 6. Spatial SFX: room_id == 0x0000 must not be confused with "no room" sentinel */
static void test_spatial_sfx_room_0000_sentinel(void) {
    reset_common_state();
    g_nes_config.stereo_sfx = 1;
    g_nes_config.stereo_sfx_width = 100;
    kirby_spatial_sfx_init();

    /* Enter World 1 Vegetable Valley hub (room_id == 0x0000!) */
    g_ram[0x055E] = 0x00;
    g_ram[0x055F] = 0x00;
    g_ram[0x051E] = 0x00;
    g_ram[0x0180] = 0x01;
    g_ram[0xDD] = 0; g_ram[0xDE] = 0;

    /* Entity slot 2 at far right (wx = 256 -> dx = +128 -> pan = +1.0) */
    g_ram[0x6E] = 2;
    g_sram[(0x6128 - 0x6000) + 2] = 0x11;
    g_sram[(0x6074 - 0x6000) + 2] = 0x00;
    g_sram[(0x6086 - 0x6000) + 2] = 0x01; /* wx = 256 */
    g_ram[0x0576 + 2] = 0x05;

    /* Allocate SFX slot 0 owned by hardware channel 0 */
    kirby_spatial_sfx_on_entity_loop_enter();
    kirby_spatial_sfx_pre_alloc();
    g_ram[0x0641 + 0] = 10;   /* timer */
    g_ram[0x06D7 + 0] = 0x01; /* channel 0 mask */
    g_ram[0x0604]     = 0x01; /* SFX owns ch 0 */
    kirby_spatial_sfx_on_slot_init(0);
    kirby_spatial_sfx_post_alloc();
    kirby_spatial_sfx_on_entity_loop_exit();

    kirby_spatial_sfx_post_tick();
    EXPECT(s_apu_pan[0] > 0.9f, "room 0x0000 entity at far right pans strongly right");

    /* First-frame enemy SFX after reset must NOT be falsely frozen: move enemy to left (wx = 0) */
    g_sram[(0x6074 - 0x6000) + 2] = 0x00;
    g_sram[(0x6086 - 0x6000) + 2] = 0x00; /* wx = 0 -> target pan = -1.0 */
    for (int i = 0; i < 10; i++) kirby_spatial_sfx_post_tick();
    EXPECT(s_apu_pan[0] < -0.5f, "first-frame enemy SFX tracks live entity X instead of freezing");

    /* Exit stage (e.g. title/transition): s_slots MUST be cleared despite room_id == 0x0000 */
    g_ram[0x055F] = 0xFF;
    for (int i = 0; i < 20; i++) kirby_spatial_sfx_post_tick();
    EXPECT(fabsf(s_apu_pan[0]) < 0.01f, "pan decays to center outside stage");

    /* Re-enter room 0x0000 with timer/mask still non-zero: stale slot 0 must NOT pan right */
    g_ram[0x055F] = 0x00;
    kirby_spatial_sfx_post_tick();
    EXPECT(fabsf(s_apu_pan[0]) < 0.01f,
           "leaving room 0x0000 cleared s_slots so no stale pan leaks on re-entry");
}

/* 7. Sprite interpolator: NULL guard, disable clear, savestate jump clear, sidecar Kirby X */
static void test_sprite_interpolator_fixes(void) {
    reset_common_state();
    kirby_sprite_interpolator_init();
    kirby_sprite_interpolator_set_enabled(1);

    uint32_t *fb = (uint32_t *)calloc(256u * 240u, sizeof(uint32_t));
    EXPECT(fb != NULL, "calloc interp fb");
    if (!fb) return;

    /* NULL and zero-dimension guards */
    kirby_sprite_interpolator_render_ghosts(NULL, 256, 240, 0);
    kirby_sprite_interpolator_render_ghosts(fb, 0, 240, 0);
    kirby_sprite_interpolator_render_ghosts(fb, 256, 0, 0);

    /* Solid tile 1 in CHR for ghost sprite */
    for (int r = 0; r < 8; r++) g_chr_ram[1 * 16 + r] = 0xFF;
    g_ppu_pal[17] = 0x36;

    /* Frame 1..5: place enemy sprite at slot 8 near left edge (x=8, y=50) so it becomes tracked */
    g_ppu_oam[8 * 4 + 0] = 49;
    g_ppu_oam[8 * 4 + 1] = 1;
    g_ppu_oam[8 * 4 + 2] = 0;
    g_ppu_oam[8 * 4 + 3] = 8;
    for (uint64_t f = 1; f <= 6; f++) {
        g_frame_count = f;
        kirby_sprite_interpolator_update(f);
    }

    /* Frame 7: hide slot 8 -> spawns a ghost at (8, 50) */
    g_ppu_oam[8 * 4 + 0] = 0xFF;
    g_frame_count = 7;
    kirby_sprite_interpolator_update(7);

    /* Verify ghost draws into fb */
    memset(fb, 0, 256u * 240u * sizeof(uint32_t));
    kirby_sprite_interpolator_render_ghosts(fb, 256, 240, 0);
    EXPECT(fb[50 * 256 + 8] != 0, "edge despawn spawns visible ghost");

    /* Disable then re-enable -> stale ghost MUST be cleared */
    kirby_sprite_interpolator_set_enabled(0);
    kirby_sprite_interpolator_set_enabled(1);
    memset(fb, 0, 256u * 240u * sizeof(uint32_t));
    kirby_sprite_interpolator_render_ghosts(fb, 256, 240, 0);
    EXPECT(fb[50 * 256 + 8] == 0, "disabling smooth sprites clears lingering ghosts");

    /* Spawn another ghost, then simulate savestate rewind (frame 100 -> frame 10 in same room) */
    g_ppu_oam[8 * 4 + 0] = 49;
    for (uint64_t f = 95; f <= 100; f++) {
        g_frame_count = f;
        kirby_sprite_interpolator_update(f);
    }
    g_ppu_oam[8 * 4 + 0] = 0xFF;
    kirby_sprite_interpolator_update(101);
    /* Savestate jump backwards to frame 10 */
    kirby_sprite_interpolator_update(10);
    memset(fb, 0, 256u * 240u * sizeof(uint32_t));
    kirby_sprite_interpolator_render_ghosts(fb, 256, 240, 0);
    EXPECT(fb[50 * 256 + 8] == 0, "savestate frame discontinuity clears lingering ghosts");

    free(fb);
}

/* 8. Column oracle: signed int overflow in screen_row * num_screens */
static void test_column_oracle_overflow(void) {
    reset_common_state();
    g_sram[0x67EE - 0x6000] = 16;
    uint8_t tiles[24], pals[24];
    EXPECT(kirby_decode_world_column_row(0, INT_MAX, tiles, pals) == 0,
           "INT_MAX screen_row returns 0 without signed overflow UB");
    EXPECT(kirby_decode_world_column_row(0, 200000000, tiles, pals) == 0,
           "large screen_row returns 0 without signed overflow UB");
    EXPECT(kirby_decode_world_column_row(0, -1, tiles, pals) == 0,
           "negative screen_row returns 0");
}

/* 9. NULL pointer guards across ability_colors, jump_assist, wide_actors */
static void test_null_guards(void) {
    reset_common_state();
    kirby_ability_colors_set_mode(KIRBY_ABILITY_COLORS_NES);
    EXPECT(kirby_ability_colors_get_sprite_palette(0, 4, NULL, NULL) == 0,
           "ability_colors NULL out_argb returns 0");

    kirby_jump_assist_init();
    kirby_jump_assist_set_jump_buffer_frames(6);
    g_ram[0x6E] = 1;
    g_mmc3_win_bank8k[0] = 0x21;
    kirby_jump_assist_on_state_transition(NULL);
    EXPECT(kirby_jump_assist_on_interp_pc(NULL) == 0,
           "jump_assist NULL ipc_inout returns 0");

    kirby_wide_actors_set_enabled(1);
    EXPECT(kirby_wide_actors_get_cull_bounds(2, NULL, NULL) == 0,
           "wide_actors_get_cull_bounds NULL outputs return 0");
}

/* 10. extras.c: INI edge lines (no UB), CLI bool/overclock/CRT+widescreen env order, zoom guard, session reset */
static void test_extras_cli_config_zoom_and_reset(void) {
    reset_common_state();

    /* Write temp INI with empty key, empty values with \n / \r\n / trailing spaces */
    const char *tmp_ini = "/tmp/test_audit_kirby_cfg.ini";
    FILE *fp = fopen(tmp_ini, "wb");
    EXPECT(fp != NULL, "create temp config.ini");
    if (fp) {
        fputs("[Enhancements]\n", fp);
        fputs("=emptykey\n", fp);
        fputs("SmoothSprites=\n", fp);
        fputs("WideActors=\r\n", fp);
        fputs("EmissiveLights=   ", fp);
        fclose(fp);
    }
    snprintf(s_config_path_buf, sizeof(s_config_path_buf), "%s", tmp_ini);

    /* CLI boolean & negative overclock checks */
    EXPECT(game_handle_arg("--smooth-sprites", "off") == 1 && !kirby_sprite_interpolator_is_enabled(),
           "--smooth-sprites off disables smooth sprites");
    EXPECT(game_handle_arg("--wide-actors", "false") == 1 && !kirby_wide_actors_is_enabled(),
           "--wide-actors false disables wide actors");
    EXPECT(game_handle_arg("--fast-apu", "off") == 1 && s_apu_fast_mode == 0,
           "--fast-apu off disables fast APU");
    EXPECT(game_handle_arg("--overclock", "-50") == 1 && g_nes_config.overclock_pct == 0 && s_overclock_pct == 0,
           "--overclock -50 clamps to 0");

    /* CLI --widescreen 16:9 + env NESRECOMP_CRT_ASPECT=1 ordering */
    g_nes_config.crt_aspect = 0;
    EXPECT(game_handle_arg("--widescreen", "16:9") == 1, "--widescreen 16:9 accepted");
    EXPECT(g_render_width == 426, "initial CLI --widescreen 16:9 sets 426 before env CRT");
    setenv("NESRECOMP_CRT_ASPECT", "1", 1);
    s_aspect_apply_count = 0;
    game_on_init();
    unsetenv("NESRECOMP_CRT_ASPECT");
    EXPECT(g_nes_config.crt_aspect == 1, "NESRECOMP_CRT_ASPECT=1 applied");
    EXPECT(s_aspect_apply_count >= 1 && s_aspect_apply_crt_val == 1 && g_render_width == 342,
           "game_on_init re-applies CLI --widescreen after NESRECOMP_CRT_ASPECT=1 (width=342)");

    /* Zoom compose guards against width <= 0 or vis_h <= 48 */
    uint32_t dummy[16] = {0};
    int out_h = 0;
    s_vis_height = 208;
    EXPECT(game_compose_zoom_frame(dummy, dummy, 0, &out_h) == 0, "zoom width=0 rejected");
    s_vis_height = 48;
    EXPECT(game_compose_zoom_frame(dummy, dummy, 256, &out_h) == 0, "zoom vis_h=48 rejected");
    s_vis_height = 240;

    /* Unified session reset hook resets ability colors + spatial SFX + visual caches */
    EXPECT(s_session_reset_cb != NULL, "game_on_init registers unified session reset hook");
    kirby_ability_colors_set_mode(KIRBY_ABILITY_COLORS_NES);
    kirby_ability_colors_mark_oam_range(0, 1, 0xDDA3, 0x00, 0x08, 0xFC, 0xFC);
    kirby_ability_colors_on_oam_dma(0x02);
    EXPECT(kirby_ability_colors_active_mask() == 0x03ULL, "ability colors mask set before reset");

    s_apu_pan[0] = 0.75f;
    if (s_session_reset_cb) s_session_reset_cb(s_session_reset_user);
    EXPECT(kirby_ability_colors_active_mask() == 0ULL, "session reset clears ability colors mask");
    EXPECT(fabsf(s_apu_pan[0]) < 0.001f, "session reset resets spatial SFX channel pans");

    remove(tmp_ini);
    s_config_path_buf[0] = '\0';
}

int main(void) {
    test_widescreen_extreme_world_x_no_oob();
    test_widescreen_snapshot_and_play_mask();
    test_animated_stars_widescreen_snapshot_coords();
    test_reflections_sid22_and_ppu_dot_coords();
    test_emissive_lights_sid22_and_cache_reset();
    test_spatial_sfx_room_0000_sentinel();
    test_sprite_interpolator_fixes();
    test_column_oracle_overflow();
    test_null_guards();
    test_extras_cli_config_zoom_and_reset();

    if (g_failures != 0) {
        fprintf(stderr, "test_audit_kirby_regressions: %d failure(s)\n", g_failures);
        return 1;
    }
    printf("PASS: test_audit_kirby_regressions (all 10 regression suites passed)\n");
    return 0;
}
