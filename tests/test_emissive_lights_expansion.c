#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "kirby_emissive_lights.h"
#include "kirby_widescreen_renderer.h"
#include "nes_video.h"

/* Minimal runtime stubs for standalone unit testing of kirby_emissive_lights.c */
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

static int      s_stub_oob_style = KIRBY_OOB_STYLE_FADE;
static int      s_bg_opq_w = 256;
static uint8_t  s_bg_opq[240 * NES_MAX_RENDER_WIDTH];
static uint32_t s_bg_col[240 * NES_MAX_RENDER_WIDTH];
static uint16_t s_ws_opq[240 * NES_MAX_RENDER_WIDTH];
static uint32_t s_ws_col[240 * NES_MAX_RENDER_WIDTH];
static int      s_ws_active = 0;
static uint16_t s_ws_epoch = 2;
static int      s_ws_left_end = 0;
static int      s_ws_right_start = 256;

int mapper_get_mirroring(void) { return 3; }

int kirby_widescreen_get_oob_style(void) {
    return s_stub_oob_style;
}

int kirby_widescreen_get_bg_snapshot(KirbyWsBgSnapshot *out) {
    if (!s_ws_active || !out) return 0;
    out->bg_opaque   = s_ws_opq;
    out->bg_color    = s_ws_col;
    out->stride      = NES_MAX_RENDER_WIDTH;
    out->epoch       = s_ws_epoch;
    out->left_end    = s_ws_left_end;
    out->right_start = s_ws_right_start;
    return 1;
}

const uint8_t *ppu_renderer_get_bg_opaque_snapshot(int *out_w) {
    if (out_w) *out_w = s_bg_opq_w;
    return s_bg_opq;
}

const uint32_t *ppu_renderer_get_bg_color_snapshot(int *out_w) {
    if (out_w) *out_w = s_bg_opq_w;
    return s_bg_col;
}

#define COLOR_TERRAIN  0xFF606060u
#define COLOR_DARK_BG  0xFF300088u /* NES 0x03 / dark silhouette */
#define COLOR_SPRITE   0xFFEC58B4u
#define COLOR_HUD      0xFF202020u

static int g_failures = 0;

static void check(int cond, const char *label) {
    if (!cond) {
        fprintf(stderr, "FAIL: %s\n", label);
        g_failures++;
    }
}

static void setup_base_room(uint16_t room_id, int dark_room) {
    memset(g_ram, 0, sizeof(g_ram));
    memset(g_sram, 0, sizeof(g_sram));
    memset(g_ppu_pal, 0x0F, sizeof(g_ppu_pal));
    memset(s_bg_opq, 1, sizeof(s_bg_opq));
    s_ws_active = 0;
    s_bg_opq_w = 256;
    s_stub_oob_style = KIRBY_OOB_STYLE_FADE;

    /* Mark all 18 entity slots inactive by default */
    for (int s = 0; s < 18; s++) {
        g_sram[(0x6128 - 0x6000) + s] = 0xFF;
        g_sram[(0x62C6 - 0x6000) + s] = 0xFF;
    }

    g_ram[0x055E] = (uint8_t)(room_id & 0xFFu);
    g_ram[0x055F] = (uint8_t)((room_id >> 8) & 0xFFu);
    g_ram[0x051E] = 0x00; /* normal bg_mode */
    g_ram[0x0180] = 0x01; /* stage HUD IRQ */
    g_ram[0x05E3] = 0xFF; /* Normal Kirby (no ability) */
    g_ram[0x059A] = 0x7F; /* No active boss */
    g_ppumask = 0x1E;
    g_render_irq_fired = 1;
    g_render_irq_scanline = 175;
    g_render_irq_ppumask_before = 0x1E;
    g_frame_count = 4;

    /* 2-screen room (512px wide), no goal doors */
    g_sram[0x67EE - 0x6000] = 2;
    g_sram[0x67ED - 0x6000] = 2;
    g_sram[0x67F6 - 0x6000] = 0;
    g_sram[0x67F7 - 0x6000] = 1;
    memset(&g_sram[0x7F00 - 0x6000], 0xFF, 256);

    if (dark_room) {
        /* Authentic dark room palette (rooms 0x00EA / 0x010D):
         * BG 0..2 pitch black with 0x13 dark outline; HUD row 3; Kirby row 3. */
        g_ppu_pal[0]  = 0x0F;
        g_ppu_pal[3]  = 0x13;
        g_ppu_pal[7]  = 0x13;
    } else {
        /* Normal cave/stage palette */
        g_ppu_pal[0]  = 0x0F;
        g_ppu_pal[1]  = 0x10;
        g_ppu_pal[2]  = 0x21;
        g_ppu_pal[3]  = 0x30;
        g_ppu_pal[5]  = 0x16;
        g_ppu_pal[6]  = 0x27;
        g_ppu_pal[7]  = 0x37;
        g_ppu_pal[9]  = 0x1A;
        g_ppu_pal[10] = 0x2A;
        g_ppu_pal[11] = 0x3A;
    }
    /* HUD palette (BG sub-palette 3): row 3 */
    g_ppu_pal[12] = 0x0F;
    g_ppu_pal[13] = 0x37;
    g_ppu_pal[14] = 0x27;
    g_ppu_pal[15] = 0x07;
    /* Kirby sprite palette (SPR sub-palette 0): row 3 */
    g_ppu_pal[16] = 0x0F;
    g_ppu_pal[17] = 0x35;
    g_ppu_pal[18] = 0x25;
    g_ppu_pal[19] = 0x0F;

    kirby_emissive_lights_init();
    kirby_emissive_lights_set_enabled(1);
}

static void set_slot(int slot, uint8_t cls, uint8_t sub0, uint8_t frame, int16_t wx, int16_t wy) {
    g_sram[(0x6128 - 0x6000) + slot] = cls;
    g_sram[(0x61CA - 0x6000) + slot] = sub0;
    g_sram[(0x62C6 - 0x6000) + slot] = frame;
    g_sram[(0x62FC - 0x6000) + slot] = 0x00;
    g_sram[(0x6074 - 0x6000) + slot] = (uint8_t)(wx & 0xFF);
    g_sram[(0x6086 - 0x6000) + slot] = (uint8_t)((wx >> 8) & 0xFF);
    g_sram[(0x6098 - 0x6000) + slot] = (uint8_t)(wy & 0xFF);
    g_sram[(0x60AA - 0x6000) + slot] = (uint8_t)((wy >> 8) & 0xFF);
}

static void fill_fb(uint32_t *fb, int w, int h, uint32_t bg_c) {
    for (int y = 0; y < h; y++) {
        uint32_t c = (y < 176) ? bg_c : COLOR_HUD;
        for (int x = 0; x < w; x++) {
            fb[y * w + x] = c;
            if (x < s_bg_opq_w) {
                s_bg_col[y * s_bg_opq_w + x] = c;
                s_bg_opq[y * s_bg_opq_w + x] = 1;
            }
        }
    }
}

static uint32_t s_fb[240 * NES_MAX_RENDER_WIDTH];

/* ---- Test 1: Bug E1 (cls 0x51 Shotzo cannonball removed, cls 0x53 Laser Beam added) ---- */
static void test_bug_e1_shotzo_vs_laser(void) {
    /* Shotzo cannonball (cls 0x51) must NOT glow */
    setup_base_room(0x002F, 0);
    set_slot(10, 0x51, 0x01, 0x00, 128, 88);
    fill_fb(s_fb, 256, 240, COLOR_TERRAIN);
    kirby_emissive_lights_render(s_fb, 256, 240, 0);
    check(kirby_emissive_lights_active_sources() == 0, "E1: cls 0x51 Shotzo cannonball emits 0 sources");
    check(kirby_emissive_lights_rendered_pixels() == 0, "E1: cls 0x51 Shotzo cannonball lights 0 pixels");

    /* Real Laser Beam (cls 0x53) MUST emit cyan glow regardless of sub0 */
    setup_base_room(0x002F, 0);
    set_slot(10, 0x53, 0x01, 0x00, 128, 88);
    fill_fb(s_fb, 256, 240, COLOR_TERRAIN);
    kirby_emissive_lights_render(s_fb, 256, 240, 0);
    check(kirby_emissive_lights_active_sources() == 1, "E1: cls 0x53 Laser Beam emits 1 source");
    check(kirby_emissive_lights_rendered_pixels() > 400, "E1: cls 0x53 Laser Beam lights terrain");
    uint32_t center = s_fb[88 * 256 + 128];
    uint32_t r = (center >> 16) & 0xFFu, b = center & 0xFFu;
    check(b > r, "E1: cls 0x53 Laser Beam tint is cyan (B > R)");

    /* Also works when sub0 == 0x00 */
    setup_base_room(0x002F, 0);
    set_slot(10, 0x53, 0x00, 0x02, 128, 88);
    fill_fb(s_fb, 256, 240, COLOR_TERRAIN);
    kirby_emissive_lights_render(s_fb, 256, 240, 0);
    check(kirby_emissive_lights_active_sources() == 1, "E1: cls 0x53 Laser Beam with sub0=0x00 emits 1 source");
}

/* Sets metasprite table pointer ($62D8/$62EA) and 8K PRG bank ($62FC), matching VM opcode 0x1A. */
static void set_slot_spr_tbl(int slot, uint8_t bank, uint16_t ptr) {
    g_sram[(0x62FC - 0x6000) + slot] = bank;
    g_sram[(0x62D8 - 0x6000) + slot] = (uint8_t)(ptr & 0xFFu);
    g_sram[(0x62EA - 0x6000) + slot] = (uint8_t)((ptr >> 8) & 0xFFu);
}

/* ---- Test 2: Bug E2 (Flying Warp Star cls 0x06 sub0=0x03 lifecycle) ---- */
static void test_bug_e2_flying_warp_star(void) {
    /* Mounted flying Warp Star: Kirby slot 1 disabled, slot 10 = cls 0x06 sub0=0x03, b37:$841A */
    setup_base_room(0x002F, 0);
    set_slot(10, 0x06, 0x03, 0x42, 128, 88);
    set_slot_spr_tbl(10, 0x37u, 0x841Au);
    fill_fb(s_fb, 256, 240, COLOR_TERRAIN);
    kirby_emissive_lights_render(s_fb, 256, 240, 0);
    int fly_px = kirby_emissive_lights_rendered_pixels();
    check(kirby_emissive_lights_active_sources() == 1, "E2: mounted Warp Star (b37:$841A) emits 1 source");
    check(fly_px > 1200, "E2: mounted Warp Star illuminates wide golden radius");
    uint32_t center = s_fb[88 * 256 + 128];
    check(((center >> 16) & 0xFFu) > (center & 0xFFu), "E2: mounted Warp Star tint is warm gold (R > B)");

    /* Idle Warp Star sub0=0x00 frame=0x10 still works and has smaller radius than mounted flight */
    setup_base_room(0x002F, 0);
    set_slot(10, 0x06, 0x00, 0x10, 128, 88);
    fill_fb(s_fb, 256, 240, COLOR_TERRAIN);
    kirby_emissive_lights_render(s_fb, 256, 240, 0);
    int idle_px = kirby_emissive_lights_rendered_pixels();
    check(kirby_emissive_lights_active_sources() == 1, "E2: idle Warp Star sub0=0x00 emits 1 source");
    check(fly_px > idle_px && idle_px > 500, "E2: mounted Warp Star glows wider than idle Warp Star");

    /* Empty Warp Star flying off alone (b1C:$9CCB and b1C:$94C2) uses idle-sized r=30 warm golden glow */
    static const uint16_t empty_ptrs[2] = { 0x9CCBu, 0x94C2u };
    for (int i = 0; i < 2; i++) {
        setup_base_room(0x002F, 0);
        set_slot(10, 0x06, 0x03, (i == 0) ? 0x11 : 0x0A, 128, 88);
        set_slot_spr_tbl(10, 0x1Cu, empty_ptrs[i]);
        fill_fb(s_fb, 256, 240, COLOR_TERRAIN);
        kirby_emissive_lights_render(s_fb, 256, 240, 0);
        int empty_px = kirby_emissive_lights_rendered_pixels();
        uint32_t ec = s_fb[88 * 256 + 128];
        check(kirby_emissive_lights_active_sources() == 1, "E2: empty flying Warp Star emits 1 source");
        check(empty_px == idle_px && empty_px < fly_px, "E2: empty flying Warp Star matches r=30 idle glow");
        check(((ec >> 16) & 0xFFu) > (ec & 0xFFu), "E2: empty flying Warp Star tint is warm gold (R > B)");
    }

    /* Post-crash Kirby tumbling (b1C:$8D9A) & landing (b1A:$8000): 0 sources for Normal or Cutter */
    static const uint8_t non_emissive_ab[2] = { 0xFF, 0x02 /* Cutter, as in Slot 4 */ };
    for (int i = 0; i < 2; i++) {
        setup_base_room(0x012F, 0);
        g_ram[0x05E3] = non_emissive_ab[i];
        set_slot(14, 0x06, 0x03, 0x4C, 85, 104);
        set_slot_spr_tbl(14, 0x1Cu, 0x8D9Au);
        fill_fb(s_fb, 256, 240, COLOR_TERRAIN);
        kirby_emissive_lights_render(s_fb, 256, 240, 0);
        check(kirby_emissive_lights_active_sources() == 0, "E2: post-crash tumble (b1C:$8D9A) emits 0 for Normal/Cutter");
        check(kirby_emissive_lights_rendered_pixels() == 0, "E2: post-crash tumble lights 0 pixels for Normal/Cutter");

        setup_base_room(0x012F, 0);
        g_ram[0x05E3] = non_emissive_ab[i];
        set_slot(14, 0x06, 0x03, 0x24, 110, 150);
        set_slot_spr_tbl(14, 0x1Au, 0x8000u);
        fill_fb(s_fb, 256, 240, COLOR_TERRAIN);
        kirby_emissive_lights_render(s_fb, 256, 240, 0);
        check(kirby_emissive_lights_active_sources() == 0, "E2: post-crash landing (b1A:$8000) emits 0 for Normal/Cutter");
    }

    /* Post-crash tumble with emissive Copy Ability (Spark): forwards PASSIVE aura only (even if $05E1==0x0C) */
    setup_base_room(0x012F, 0);
    g_ram[0x05E3] = 0x01; /* Spark */
    g_ram[0x05E1] = 0x0C; /* stale attack posture must NOT boost tumble aura */
    set_slot(14, 0x06, 0x03, 0x4C, 128, 88);
    set_slot_spr_tbl(14, 0x1Cu, 0x8D9Au);
    fill_fb(s_fb, 256, 240, COLOR_TERRAIN);
    kirby_emissive_lights_render(s_fb, 256, 240, 0);
    int tumble_spark_px = kirby_emissive_lights_rendered_pixels();
    uint32_t sc = s_fb[88 * 256 + 128];
    check(kirby_emissive_lights_active_sources() == 1, "E2: post-crash tumble forwards Spark passive aura");
    check(tumble_spark_px > 0 && tumble_spark_px < idle_px, "E2: forwarded Spark passive aura is smaller than Warp Star");
    check((sc & 0xFFu) > ((sc >> 16) & 0xFFu), "E2: forwarded Spark passive aura tint is cyan (B > R)");

    /* Compare against visible slot 1 with Spark passive ($05E1==0x00) -> exact pixel count match */
    setup_base_room(0x012F, 0);
    g_ram[0x05E3] = 0x01; /* Spark */
    g_ram[0x05E1] = 0x00;
    set_slot(1, 0x01, 0x1C, 0x00, 128, 88);
    fill_fb(s_fb, 256, 240, COLOR_TERRAIN);
    kirby_emissive_lights_render(s_fb, 256, 240, 0);
    int passive_spark_px = kirby_emissive_lights_rendered_pixels();
    check(tumble_spark_px == passive_spark_px, "E2: tumble Spark aura matches passive Spark (ignores stale $05E1==0x0C)");

    /* Do NOT double-emit when slot 1 is already visible */
    setup_base_room(0x012F, 0);
    g_ram[0x05E3] = 0x01;
    set_slot(1, 0x01, 0x1C, 0x00, 128, 88);
    set_slot(14, 0x06, 0x03, 0x4C, 128, 88);
    set_slot_spr_tbl(14, 0x1Cu, 0x8D9Au);
    fill_fb(s_fb, 256, 240, COLOR_TERRAIN);
    kirby_emissive_lights_render(s_fb, 256, 240, 0);
    check(kirby_emissive_lights_active_sources() == 1, "E2: tumble does not double-emit when slot 1 is visible");

    /* Post-crash landing with Invincibility Candy ($05FB & 0x40) forwards Candy glow */
    setup_base_room(0x012F, 0);
    g_ram[0x05FB] = 0x40;
    set_slot(14, 0x06, 0x03, 0x24, 128, 88);
    set_slot_spr_tbl(14, 0x1Au, 0x8000u);
    fill_fb(s_fb, 256, 240, COLOR_TERRAIN);
    kirby_emissive_lights_render(s_fb, 256, 240, 0);
    check(kirby_emissive_lights_active_sources() == 1, "E2: post-crash landing forwards Invincibility Candy glow");
    check(kirby_emissive_lights_rendered_pixels() > 700, "E2: forwarded Invincibility Candy lights terrain");

    /* Unknown/zero metasprite table under sub0=0x03 must NOT emit */
    setup_base_room(0x002F, 0);
    set_slot(10, 0x06, 0x03, 0x05, 128, 88);
    fill_fb(s_fb, 256, 240, COLOR_TERRAIN);
    kirby_emissive_lights_render(s_fb, 256, 240, 0);
    check(kirby_emissive_lights_active_sources() == 0, "E2: sub0=0x03 with unknown/zero metasprite table emits 0");

    /* Post-flight landing state sub0=0x05 must NOT glow */
    setup_base_room(0x002F, 0);
    set_slot(10, 0x06, 0x05, 0x05, 128, 88);
    fill_fb(s_fb, 256, 240, COLOR_TERRAIN);
    kirby_emissive_lights_render(s_fb, 256, 240, 0);
    check(kirby_emissive_lights_active_sources() == 0, "E2: cls 0x06 sub0=0x05 does not falsely glow");
}

/* ---- Test 3: Bug E3 (cls 0x05 1-UP false positive & Invincibility Candy pickup) ---- */
static void test_bug_e3_items_and_candy(void) {
    /* 1-UP (sub0=0x01, frame=0x01) must NOT glow */
    setup_base_room(0x002F, 0);
    set_slot(10, 0x05, 0x01, 0x01, 128, 88);
    fill_fb(s_fb, 256, 240, COLOR_TERRAIN);
    kirby_emissive_lights_render(s_fb, 256, 240, 0);
    check(kirby_emissive_lights_active_sources() == 0, "E3: 1-UP (cls 0x05 sub0=1 frame=1) emits 0 sources");

    /* Maxim Tomato (0/0), Pep Brew (3/4), Meta Knight Sword (5/0x73) must NOT glow */
    static const uint8_t non_lit[3][2] = { {0x00, 0x00}, {0x03, 0x04}, {0x05, 0x73} };
    for (int i = 0; i < 3; i++) {
        setup_base_room(0x002F, 0);
        set_slot(10, 0x05, non_lit[i][0], non_lit[i][1], 128, 88);
        fill_fb(s_fb, 256, 240, COLOR_TERRAIN);
        kirby_emissive_lights_render(s_fb, 256, 240, 0);
        check(kirby_emissive_lights_active_sources() == 0, "E3: non-emissive cls 0x05 item emits 0 sources");
    }

    /* Ability Star (sub0=0x01, frame != 0x01) MUST glow */
    setup_base_room(0x002F, 0);
    set_slot(10, 0x05, 0x01, 0x10, 128, 88);
    fill_fb(s_fb, 256, 240, COLOR_TERRAIN);
    kirby_emissive_lights_render(s_fb, 256, 240, 0);
    check(kirby_emissive_lights_active_sources() == 1, "E3: Ability Star (sub0=1 frame=0x10) emits 1 source");
    check(kirby_emissive_lights_rendered_pixels() > 300, "E3: Ability Star lights terrain");

    /* Invincibility Candy pickup (sub0=0x02, frame=0x03) MUST emit cycling rainbow glow */
    setup_base_room(0x002F, 0);
    set_slot(10, 0x05, 0x02, 0x03, 128, 88);
    g_frame_count = 0;
    fill_fb(s_fb, 256, 240, COLOR_TERRAIN);
    kirby_emissive_lights_render(s_fb, 256, 240, 0);
    uint32_t c_f0 = s_fb[88 * 256 + 128];
    check(kirby_emissive_lights_active_sources() == 1, "E3: Candy pickup (sub0=2 frame=3) emits 1 source");
    check(kirby_emissive_lights_rendered_pixels() > 500, "E3: Candy pickup lights terrain");

    g_frame_count = 4; /* next rainbow phase */
    fill_fb(s_fb, 256, 240, COLOR_TERRAIN);
    kirby_emissive_lights_render(s_fb, 256, 240, 0);
    uint32_t c_f4 = s_fb[88 * 256 + 128];
    check(c_f0 != c_f4, "E3: Candy pickup rainbow color cycles across frames");

    /* Active Kirby Invincibility Candy ($05FB & 0x40) */
    setup_base_room(0x002F, 0);
    set_slot(1, 0x01, 0x00, 0x00, 128, 88);
    g_ram[0x05FB] = 0x40;
    fill_fb(s_fb, 256, 240, COLOR_TERRAIN);
    kirby_emissive_lights_render(s_fb, 256, 240, 0);
    check(kirby_emissive_lights_active_sources() == 1, "E3: Kirby $05FB&0x40 Candy emits 1 source");
    check(kirby_emissive_lights_rendered_pixels() > 700, "E3: Kirby $05FB&0x40 Candy lights terrain");
}

/* ---- Test 4: Bug E4 (cls 0x0D sub0=0x0A cross-fire explosion) ---- */
static void test_bug_e4_cross_fire_explosion(void) {
    setup_base_room(0x002F, 0);
    set_slot(10, 0x0D, 0x0A, 0x01, 128, 88);
    fill_fb(s_fb, 256, 240, COLOR_TERRAIN);
    kirby_emissive_lights_render(s_fb, 256, 240, 0);
    check(kirby_emissive_lights_active_sources() == 1, "E4: cls 0x0D sub0=0x0A cross-fire emits 1 source");
    check(kirby_emissive_lights_rendered_pixels() > 700, "E4: cls 0x0D sub0=0x0A lights terrain");

    setup_base_room(0x002F, 0);
    set_slot(10, 0x0D, 0x0B, 0x01, 128, 88);
    fill_fb(s_fb, 256, 240, COLOR_TERRAIN);
    kirby_emissive_lights_render(s_fb, 256, 240, 0);
    check(kirby_emissive_lights_active_sources() == 1, "E4: cls 0x0D sub0=0x0B emits 1 source");

    setup_base_room(0x002F, 0);
    set_slot(10, 0x0D, 0x0C, 0x04, 128, 88);
    fill_fb(s_fb, 256, 240, COLOR_TERRAIN);
    kirby_emissive_lights_render(s_fb, 256, 240, 0);
    check(kirby_emissive_lights_active_sources() == 1, "E4: cls 0x0D sub0=0x0C emits 1 source");

    setup_base_room(0x002F, 0);
    set_slot(10, 0x0D, 0x00, 0x01, 128, 88);
    fill_fb(s_fb, 256, 240, COLOR_TERRAIN);
    kirby_emissive_lights_render(s_fb, 256, 240, 0);
    check(kirby_emissive_lights_active_sources() == 0, "E4: cls 0x0D sub0=0x00 emits 0 sources");
}

/* ---- Test 5: Bug E5 (Monochrome rooms 0x009A..0x00A2 & Credits 0x0011 HUD row 2) ---- */
static void test_bug_e5_monochrome_hud_row(void) {
    /* Monochrome room 0x009A: HUD = 0x20, 0x10, 0x00 (row 2), spr0 dimmed to row 2 -> MUST render */
    setup_base_room(0x009A, 0);
    g_ppu_pal[13] = 0x20; g_ppu_pal[14] = 0x10; g_ppu_pal[15] = 0x00;
    g_ppu_pal[17] = 0x25; g_ppu_pal[18] = 0x15; g_ppu_pal[19] = 0x0F;
    set_slot(10, 0x53, 0x01, 0x00, 128, 88);
    fill_fb(s_fb, 256, 240, COLOR_TERRAIN);
    kirby_emissive_lights_render(s_fb, 256, 240, 0);
    check(kirby_emissive_lights_rendered_pixels() > 0, "E5: monochrome room 0x009A renders with HUD row 2");

    /* Final Credits room 0x0011: HUD = 0x0F, 0x00, 0x20 (row 2), spr0 row 2 -> MUST render */
    setup_base_room(0x0011, 0);
    g_ppu_pal[13] = 0x0F; g_ppu_pal[14] = 0x00; g_ppu_pal[15] = 0x20;
    g_ppu_pal[17] = 0x25; g_ppu_pal[18] = 0x15; g_ppu_pal[19] = 0x0F;
    set_slot(10, 0x53, 0x01, 0x00, 128, 88);
    fill_fb(s_fb, 256, 240, COLOR_TERRAIN);
    kirby_emissive_lights_render(s_fb, 256, 240, 0);
    check(kirby_emissive_lights_rendered_pixels() > 0, "E5: credits room 0x0011 renders with HUD row 2");

    /* Monochrome room 0x009A fading out (HUD row 1, spr0 row 1) -> MUST suppress */
    setup_base_room(0x009A, 0);
    g_ppu_pal[13] = 0x10; g_ppu_pal[14] = 0x00; g_ppu_pal[15] = 0x0F;
    g_ppu_pal[17] = 0x15; g_ppu_pal[18] = 0x05; g_ppu_pal[19] = 0x0F;
    set_slot(10, 0x53, 0x01, 0x00, 128, 88);
    fill_fb(s_fb, 256, 240, COLOR_TERRAIN);
    kirby_emissive_lights_render(s_fb, 256, 240, 0);
    check(kirby_emissive_lights_rendered_pixels() == 0, "E5: monochrome room fade-out (row 1) suppresses");

    /* Normal room 0x002F fade-out step 1 (HUD row 2, spr0 row 2) -> MUST still suppress */
    setup_base_room(0x002F, 0);
    g_ppu_pal[13] = 0x27; g_ppu_pal[14] = 0x17; g_ppu_pal[15] = 0x07;
    g_ppu_pal[17] = 0x25; g_ppu_pal[18] = 0x15; g_ppu_pal[19] = 0x0F;
    set_slot(10, 0x53, 0x01, 0x00, 128, 88);
    fill_fb(s_fb, 256, 240, COLOR_TERRAIN);
    kirby_emissive_lights_render(s_fb, 256, 240, 0);
    check(kirby_emissive_lights_rendered_pixels() == 0, "E5: normal room fade step 1 (row 2) still suppresses");
}

/* ---- Test 6: All newly added verified emitters (Section 1.2) ---- */
static void test_new_emitters_section_1_2(void) {
    /* Fire Lion (0x4D) alive vs dead */
    setup_base_room(0x002F, 0);
    set_slot(10, 0x4D, 0x1B, 0x00, 128, 88);
    fill_fb(s_fb, 256, 240, COLOR_TERRAIN);
    kirby_emissive_lights_render(s_fb, 256, 240, 0);
    check(kirby_emissive_lights_active_sources() == 1 && kirby_emissive_lights_rendered_pixels() > 800,
          "1.2: Fire Lion (0x4D) alive emits warm glow");

    setup_base_room(0x002F, 0);
    set_slot(10, 0x4D, 0x00, 0x00, 128, 88);
    fill_fb(s_fb, 256, 240, COLOR_TERRAIN);
    kirby_emissive_lights_render(s_fb, 256, 240, 0);
    check(kirby_emissive_lights_active_sources() == 0, "1.2: Fire Lion (0x4D) dead (sub0=0) emits 0");

    /* Kracko Jr. (0x3E): boss slot alive, boss slot dead, and non-boss sub-cloud */
    setup_base_room(0x000B, 0);
    g_ram[0x059A] = 12;
    set_slot(12, 0x3E, 0x20, 0x00, 128, 88);
    fill_fb(s_fb, 256, 240, COLOR_TERRAIN);
    kirby_emissive_lights_render(s_fb, 256, 240, 0);
    check(kirby_emissive_lights_active_sources() == 1 && kirby_emissive_lights_rendered_pixels() > 700,
          "1.2: Kracko Jr. (0x3E) boss slot alive emits electric glow");

    setup_base_room(0x000B, 0);
    g_ram[0x059A] = 12;
    set_slot(12, 0x3E, 0x00, 0x00, 128, 88);
    fill_fb(s_fb, 256, 240, COLOR_TERRAIN);
    kirby_emissive_lights_render(s_fb, 256, 240, 0);
    check(kirby_emissive_lights_active_sources() == 0, "1.2: Kracko Jr. (0x3E) boss slot defeated emits 0");

    setup_base_room(0x000B, 0);
    g_ram[0x059A] = 12;
    set_slot(13, 0x3E, 0x00, 0x01, 128, 88);
    fill_fb(s_fb, 256, 240, COLOR_TERRAIN);
    kirby_emissive_lights_render(s_fb, 256, 240, 0);
    check(kirby_emissive_lights_active_sources() == 1 && kirby_emissive_lights_rendered_pixels() > 300,
          "1.2: Kracko Jr. (0x3E) electric sub-cloud emits glow");

    /* Hot Head (0x29): passive vs attacking */
    setup_base_room(0x002F, 0);
    set_slot(10, 0x29, 0x02, 0x00, 128, 88);
    fill_fb(s_fb, 256, 240, COLOR_TERRAIN);
    kirby_emissive_lights_render(s_fb, 256, 240, 0);
    int hh_passive = kirby_emissive_lights_rendered_pixels();
    check(kirby_emissive_lights_active_sources() == 1 && hh_passive > 150, "1.2: Hot Head (0x29) passive glow");

    set_slot(11, 0x56, 0x02, 0x00, 144, 88); /* nearby Hot Head flame stream */
    fill_fb(s_fb, 256, 240, COLOR_TERRAIN);
    kirby_emissive_lights_render(s_fb, 256, 240, 0);
    check(kirby_emissive_lights_active_sources() == 2 &&
          kirby_emissive_lights_rendered_pixels() > hh_passive * 2,
          "1.2: Hot Head (0x29) boosts while breathing fire");

    /* UFO (0x28), Laser Ball (0x16), Waddle Doo (0x0F), Pengy (0x3A), Chilly (0x3B), Mr. Frosty (0x48) */
    static const struct { uint8_t cls; uint8_t sub0; const char *name; } enemy_cases[] = {
        { 0x28, 0x02, "1.2: UFO (0x28)" },
        { 0x16, 0x02, "1.2: Laser Ball (0x16)" },
        { 0x0F, 0x02, "1.2: Waddle Doo (0x0F)" },
        { 0x3A, 0x02, "1.2: Pengy (0x3A)" },
        { 0x3B, 0x02, "1.2: Chilly (0x3B)" },
        { 0x48, 0x14, "1.2: Mr. Frosty (0x48)" },
        { 0x5E, 0x00, "1.2: Ice Cube (0x5E)" },
        { 0x5F, 0x00, "1.2: Bonkers Bomb (0x5F)" },
    };
    for (size_t i = 0; i < sizeof(enemy_cases) / sizeof(enemy_cases[0]); i++) {
        setup_base_room(0x002F, 0);
        set_slot(10, enemy_cases[i].cls, enemy_cases[i].sub0, 0x00, 128, 88);
        fill_fb(s_fb, 256, 240, COLOR_TERRAIN);
        kirby_emissive_lights_render(s_fb, 256, 240, 0);
        check(kirby_emissive_lights_active_sources() == 1 && kirby_emissive_lights_rendered_pixels() > 120,
              enemy_cases[i].name);
    }

    /* Waddle Doo boost while 0x50 beam is nearby */
    setup_base_room(0x002F, 0);
    set_slot(10, 0x0F, 0x02, 0x00, 128, 88);
    set_slot(11, 0x50, 0x01, 0x00, 144, 88);
    fill_fb(s_fb, 256, 240, COLOR_TERRAIN);
    kirby_emissive_lights_render(s_fb, 256, 240, 0);
    check(kirby_emissive_lights_active_sources() == 2 && kirby_emissive_lights_rendered_pixels() > 500,
          "1.2: Waddle Doo (0x0F) + beam (0x50) emit boosted glow");

    /* Cannon / Fuse (0x0B): idle -> 0, fuse timer > 0 -> 1, Kirby inside ($DDAA) -> 1 */
    setup_base_room(0x002F, 0);
    set_slot(10, 0x0B, 0x00, 0x00, 128, 88);
    fill_fb(s_fb, 256, 240, COLOR_TERRAIN);
    kirby_emissive_lights_render(s_fb, 256, 240, 0);
    check(kirby_emissive_lights_active_sources() == 0, "1.2: idle Cannon (0x0B) emits 0 sources");

    g_sram[(0x61EE - 0x6000) + 10] = 6; /* burning fuse timer */
    fill_fb(s_fb, 256, 240, COLOR_TERRAIN);
    kirby_emissive_lights_render(s_fb, 256, 240, 0);
    check(kirby_emissive_lights_active_sources() == 1 && kirby_emissive_lights_rendered_pixels() > 400,
          "1.2: burning Cannon fuse ($61EE > 0) emits orange spark");

    g_sram[(0x61EE - 0x6000) + 10] = 0;
    g_sram[(0x6182 - 0x6000) + 10] = 0xAA;
    g_sram[(0x6194 - 0x6000) + 10] = 0xDD; /* Kirby inside cannon (draw_fn == $DDAA) */
    fill_fb(s_fb, 256, 240, COLOR_TERRAIN);
    kirby_emissive_lights_render(s_fb, 256, 240, 0);
    check(kirby_emissive_lights_active_sources() == 1 && kirby_emissive_lights_rendered_pixels() > 400,
          "1.2: Cannon with Kirby inside (draw_fn=$DDAA) emits glow");

    /* Paint Roller drawings (cls 0x5B): only $6224 in {5, 6, 8} glow */
    for (uint8_t dt = 0; dt <= 8; dt++) {
        setup_base_room(0x0009, 0);
        set_slot(10, 0x5B, 0x02, 0x00, 128, 88);
        g_sram[(0x6224 - 0x6000) + 10] = dt;
        fill_fb(s_fb, 256, 240, COLOR_TERRAIN);
        kirby_emissive_lights_render(s_fb, 256, 240, 0);
        int expect = (dt == 5 || dt == 6 || dt == 8) ? 1 : 0;
        check(kirby_emissive_lights_active_sources() == expect,
              expect ? "1.2: Paint Roller bomb/spark/electric (0x5B) emits 1 source"
                     : "1.2: Paint Roller non-emissive drawing (0x5B) emits 0 sources");
    }

    /* Kirby Copy Abilities: Ice (0x0C), Freeze (0x0D), Mike (0x06), Crash (0x13), Light (0x14) */
    static const uint8_t ice_abs[2] = { 0x0C, 0x0D };
    for (int i = 0; i < 2; i++) {
        setup_base_room(0x002F, 0);
        set_slot(1, 0x01, 0x00, 0x00, 128, 88);
        g_ram[0x05E3] = ice_abs[i];
        g_ram[0x05E1] = 0x00; /* passive */
        fill_fb(s_fb, 256, 240, COLOR_TERRAIN);
        kirby_emissive_lights_render(s_fb, 256, 240, 0);
        int p_px = kirby_emissive_lights_rendered_pixels();
        check(kirby_emissive_lights_active_sources() == 1 && p_px > 100, "1.2: Kirby Ice/Freeze passive aura");

        g_ram[0x05E1] = 0x0C; /* active attack */
        fill_fb(s_fb, 256, 240, COLOR_TERRAIN);
        kirby_emissive_lights_render(s_fb, 256, 240, 0);
        int a_px = kirby_emissive_lights_rendered_pixels();
        check(a_px > p_px * 2, "1.2: Kirby Ice/Freeze attack expands brightly");
    }

    /* Mike (0x06): no passive aura, huge shockwave during attack ($05E1 == 0x0C), suppressed underwater */
    setup_base_room(0x002F, 0);
    set_slot(1, 0x01, 0x00, 0x00, 128, 88);
    g_ram[0x05E3] = 0x06;
    g_ram[0x05E1] = 0x00;
    fill_fb(s_fb, 256, 240, COLOR_TERRAIN);
    kirby_emissive_lights_render(s_fb, 256, 240, 0);
    check(kirby_emissive_lights_active_sources() == 0, "1.2: Kirby Mike passive emits 0 sources");

    g_ram[0x05E1] = 0x0C;
    fill_fb(s_fb, 256, 240, COLOR_TERRAIN);
    kirby_emissive_lights_render(s_fb, 256, 240, 0);
    check(kirby_emissive_lights_active_sources() == 1 && kirby_emissive_lights_rendered_pixels() > 1600,
          "1.2: Kirby Mike attack emits wide shockwave");

    g_ram[0x05F7] = 1; /* underwater */
    fill_fb(s_fb, 256, 240, COLOR_TERRAIN);
    kirby_emissive_lights_render(s_fb, 256, 240, 0);
    check(kirby_emissive_lights_active_sources() == 0, "1.2: Kirby Mike attack suppressed underwater");
}

/* ---- Test 7: Dark-Room Torch Mode (rooms 0x00EA & 0x010D) ---- */
static void test_dark_room_torch_mode(void) {
    setup_base_room(0x00EA, 1);
    /* Place Cool Spook + Fire Lion + Laser Beam in dark room */
    set_slot(10, 0x37, 0x02, 0x00, 64, 88);
    set_slot(11, 0x53, 0x01, 0x00, 160, 88);
    fill_fb(s_fb, 256, 240, COLOR_DARK_BG);
    /* Stamp a foreground sprite pixel directly over Cool Spook center: must stay untouched */
    s_fb[88 * 256 + 64] = COLOR_SPRITE;

    kirby_emissive_lights_render(s_fb, 256, 240, 0);
    check(kirby_emissive_lights_active_sources() == 2, "DarkRoom: 2 active torch sources in 0x00EA");
    check(kirby_emissive_lights_rendered_pixels() > 1500, "DarkRoom: torch mode reveals terrain silhouettes");
    check(s_fb[88 * 256 + 64] == COLOR_SPRITE, "DarkRoom: foreground sprite pixel untouched");
    check(s_fb[88 * 256 + 70] != COLOR_DARK_BG, "DarkRoom: nearby BG terrain revealed around Cool Spook");
    check(s_fb[88 * 256 + 166] != COLOR_DARK_BG, "DarkRoom: nearby BG terrain revealed around Laser Beam");
    check(s_fb[200 * 256 + 64] == COLOR_HUD, "DarkRoom: HUD rows below split_y untouched");
}

/* ---- Test 8: 16-light priority cap ---- */
static void test_priority_cap(void) {
    setup_base_room(0x002F, 0);
    /* Put 4 Goal Doors in room metatiles (prio 155) */
    g_sram[0x7F00 - 0x6000 + 1] = 0x28;
    g_sram[0x7F00 - 0x6000 + 2] = 0x21;
    for (int i = 0; i < 4; i++) {
        g_sram[(0x68C8 - 0x6000) + 4 * 16 + (2 + i * 3)] = 1;
        g_sram[(0x68C8 - 0x6000) + 5 * 16 + (2 + i * 3)] = 2;
    }
    /* Put Kirby Invincibility Candy (prio 250) at (24, 140) */
    set_slot(1, 0x01, 0x00, 0x00, 24, 140);
    g_ram[0x05FB] = 0x40;
    /* Fill slots 2..8 with 7 low-ish priority player beam shots (prio 170) */
    for (int s = 2; s <= 8; s++) {
        set_slot(s, 0x03, 0x03, 0x2D, (int16_t)(80 + s * 8), 140);
    }
    /* Fill slots 9..16 with 8 low-priority passive Waddle Doos (prio 105) */
    for (int s = 9; s <= 16; s++) {
        set_slot(s, 0x0F, 0x02, 0x00, (int16_t)(60 + (s - 9) * 16), 24);
    }
    /* Slot 17: Flying Warp Star (prio 210) at (232, 140) — submitted LAST, must evict low-prio light! */
    set_slot(17, 0x06, 0x03, 0x42, 232, 140);
    set_slot_spr_tbl(17, 0x37u, 0x841Au);

    /* Total candidates = 1 (Kirby) + 7 (shots) + 8 (Waddle Doos) + 1 (Warp Star) + 4 (Goal Doors) = 21 */
    fill_fb(s_fb, 256, 240, COLOR_TERRAIN);
    kirby_emissive_lights_render(s_fb, 256, 240, 0);

    check(kirby_emissive_lights_active_sources() == 16, "Cap: active sources strictly capped at 16");
    check(s_fb[140 * 256 + 24] != COLOR_TERRAIN, "Cap: Kirby Candy (prio 250) preserved");
    check(s_fb[140 * 256 + 232] != COLOR_TERRAIN, "Cap: Flying Warp Star (prio 210) evicted low-prio light");
}

/* ---- Test 9: 4:3 left-8px clip & 16:9 widescreen bounds + OOB styles ---- */
static void test_43_and_169_bounds(void) {
    /* 4:3 left-8px sprite clip when !(ppumask & 0x04) */
    setup_base_room(0x002F, 0);
    g_render_irq_ppumask_before = 0x1A; /* bit 2 clear -> clip_left = 8 */
    set_slot(10, 0x53, 0x01, 0x00, 6, 88);
    fill_fb(s_fb, 256, 240, COLOR_TERRAIN);
    kirby_emissive_lights_render(s_fb, 256, 240, 0);
    check(s_fb[88 * 256 + 4] == COLOR_TERRAIN, "4:3: x < 8 clipped when ppumask bit 2 is clear");
    check(s_fb[88 * 256 + 10] != COLOR_TERRAIN, "4:3: x >= 8 still illuminated");

    /* 16:9 widescreen (426x240, native_x0 = 85), cam_x = 0, room width = 512 */
    const int W = 426;
    const int X0 = 85;
    setup_base_room(0x002F, 0);
    s_bg_opq_w = 256; /* custom-render mode: native snapshot is 256px wide */
    s_ws_active = 1;
    s_ws_epoch = 4;
    s_ws_left_end = X0;
    s_ws_right_start = X0 + 256;
    for (int y = 0; y < 240; y++) {
        for (int x = 0; x < W; x++) {
            s_ws_opq[y * NES_MAX_RENDER_WIDTH + x] = (uint16_t)(s_ws_epoch | 1u);
            s_ws_col[y * NES_MAX_RENDER_WIDTH + x] = COLOR_TERRAIN;
        }
    }

    /* Light at right widescreen margin (wx = 300 -> fb_x = 85 + 300 = 385 >= 341) */
    set_slot(10, 0x4D, 0x1B, 0x00, 300, 88);
    /* Light near left room edge (wx = 4 -> fb_x = 89, spills into OOB wx < 0 for fb_x < 85) */
    set_slot(11, 0x53, 0x01, 0x00, 4, 88);

    /* OOB_STYLE_OFF: pixels left of room_left_fb (fb_x < 85) must stay untouched, right WS band lit */
    s_stub_oob_style = KIRBY_OOB_STYLE_OFF;
    fill_fb(s_fb, W, 240, COLOR_TERRAIN);
    kirby_emissive_lights_render(s_fb, W, 240, X0);
    check(s_fb[88 * W + 385] != COLOR_TERRAIN, "16:9: right widescreen band illuminated");
    check(s_fb[88 * W + 80] == COLOR_TERRAIN, "16:9 OOB OFF: left OOB pixel untouched");
    check(s_fb[88 * W + 89] != COLOR_TERRAIN, "16:9 OOB OFF: in-bounds pixel illuminated");
    check(s_fb[180 * W + 385] == COLOR_HUD, "16:9: HUD below split_y untouched");

    /* OOB_STYLE_RAW vs OOB_STYLE_FADE: OOB pixel at fb_x=78 (wx=-7) lit in both, brighter in RAW */
    s_stub_oob_style = KIRBY_OOB_STYLE_RAW;
    fill_fb(s_fb, W, 240, COLOR_TERRAIN);
    kirby_emissive_lights_render(s_fb, W, 240, X0);
    uint32_t raw_oob = s_fb[88 * W + 78];

    s_stub_oob_style = KIRBY_OOB_STYLE_FADE;
    fill_fb(s_fb, W, 240, COLOR_TERRAIN);
    kirby_emissive_lights_render(s_fb, W, 240, X0);
    uint32_t fade_oob = s_fb[88 * W + 78];

    check(raw_oob != COLOR_TERRAIN && fade_oob != COLOR_TERRAIN,
          "16:9 OOB RAW/FADE: left OOB margin receives light");
    check((raw_oob & 0xFFu) > (fade_oob & 0xFFu),
          "16:9 OOB FADE: attenuates OOB light compared to RAW");

    /* Left widescreen band INSIDE room (cam_x = 128 -> room_left_fb = 85 - 128 = -43) */
    g_ram[0xDD] = 128;
    g_ram[0xDE] = 0;
    set_slot(10, 0x06, 0x03, 0x42, 60, 88); /* fb_x = 85 + 60 - 128 = 17 (in left WS band) */
    set_slot_spr_tbl(10, 0x37u, 0x841Au);
    g_sram[(0x6128 - 0x6000) + 11] = 0xFF;
    s_stub_oob_style = KIRBY_OOB_STYLE_OFF;
    fill_fb(s_fb, W, 240, COLOR_TERRAIN);
    kirby_emissive_lights_render(s_fb, W, 240, X0);
    check(s_fb[88 * W + 17] != COLOR_TERRAIN, "16:9: left widescreen band inside room illuminated");
    check(s_fb[88 * W + 0] != COLOR_TERRAIN, "16:9: left edge pixel x=0 illuminated safely");
}

/* ---- Test 10: Disabled & door transition guards ---- */
static void test_guards(void) {
    setup_base_room(0x002F, 0);
    set_slot(10, 0x53, 0x01, 0x00, 128, 88);
    kirby_emissive_lights_set_enabled(0);
    fill_fb(s_fb, 256, 240, COLOR_TERRAIN);
    kirby_emissive_lights_render(s_fb, 256, 240, 0);
    check(kirby_emissive_lights_active_sources() == 0 && kirby_emissive_lights_rendered_pixels() == 0,
          "Guard: disabled draws nothing");

    kirby_emissive_lights_set_enabled(1);
    g_ram[0x05FB] = 0x80; /* door transition */
    fill_fb(s_fb, 256, 240, COLOR_TERRAIN);
    kirby_emissive_lights_render(s_fb, 256, 240, 0);
    check(kirby_emissive_lights_active_sources() == 0 && kirby_emissive_lights_rendered_pixels() == 0,
          "Guard: door transition ($05FB & 0x80) draws nothing");
}

/* ---- Test 11: Smooth decay for Kirby attacks, consumed abilities, projectiles, explosions & dark rooms ---- */
static uint32_t px_luma(uint32_t c) {
    uint32_t r = (c >> 16) & 0xFFu;
    uint32_t g = (c >> 8)  & 0xFFu;
    uint32_t b =  c        & 0xFFu;
    return (r * 77u + g * 150u + b * 29u) >> 8;
}

static void test_attack_and_projectile_smooth_decay(void) {
    /* 1. Fireball attack (12f) decays monotonically to passive while following Kirby */
    setup_base_room(0x002F, 0);
    g_frame_count = 10;
    g_ram[0x05E3] = 0x04; /* Fireball */
    g_ram[0x05E1] = 0x00; /* passive baseline */
    set_slot(1, 0x01, 0x00, 0x00, 128, 88);
    fill_fb(s_fb, 256, 240, COLOR_TERRAIN);
    kirby_emissive_lights_render(s_fb, 256, 240, 0);
    int passive_px = kirby_emissive_lights_rendered_pixels();
    uint32_t passive_luma = px_luma(s_fb[88 * 256 + 128]);

    /* Attack frame */
    g_frame_count = 11;
    g_ram[0x05E1] = 0x0C;
    fill_fb(s_fb, 256, 240, COLOR_TERRAIN);
    kirby_emissive_lights_render(s_fb, 256, 240, 0);
    int prev_px = kirby_emissive_lights_rendered_pixels();
    uint32_t prev_luma = px_luma(s_fb[88 * 256 + 128]);
    check(prev_px > passive_px * 2 && prev_luma > passive_luma, "Decay Fireball: attack brighter/wider than passive");

    /* End attack and move Kirby right each frame: decay must follow Kirby and shrink monotonically */
    g_ram[0x05E1] = 0x00;
    int kx = 128;
    for (int f = 1; f <= 12; f++) {
        g_frame_count = (uint64_t)(11 + f);
        kx += 2;
        set_slot(1, 0x01, 0x00, 0x00, (int16_t)kx, 88);
        fill_fb(s_fb, 256, 240, COLOR_TERRAIN);
        kirby_emissive_lights_render(s_fb, 256, 240, 0);
        int cur_px = kirby_emissive_lights_rendered_pixels();
        uint32_t cur_luma = px_luma(s_fb[88 * 256 + kx]);
        check(kirby_emissive_lights_active_sources() == 1, "Decay Fireball: single merged aura (no double-emit)");
        check(cur_px <= prev_px && cur_luma <= prev_luma, "Decay Fireball: monotonic shrink & dim");
        if (f == 1) {
            check(cur_px > passive_px && cur_px < prev_px, "Decay Fireball: frame 1 begins contracting smoothly");
        }
        if (f == 12) {
            check(cur_px == passive_px && cur_luma == passive_luma, "Decay Fireball: settles at exact passive at f=12");
        }
        prev_px = cur_px;
        prev_luma = cur_luma;
    }

    /* Repeated render on same g_frame_count (df == 0) must not advance fade */
    setup_base_room(0x002F, 0);
    g_frame_count = 20;
    g_ram[0x05E3] = 0x04;
    g_ram[0x05E1] = 0x0C;
    set_slot(1, 0x01, 0x00, 0x00, 128, 88);
    fill_fb(s_fb, 256, 240, COLOR_TERRAIN);
    kirby_emissive_lights_render(s_fb, 256, 240, 0);
    g_frame_count = 21;
    g_ram[0x05E1] = 0x00;
    fill_fb(s_fb, 256, 240, COLOR_TERRAIN);
    kirby_emissive_lights_render(s_fb, 256, 240, 0);
    int df0_px_a = kirby_emissive_lights_rendered_pixels();
    fill_fb(s_fb, 256, 240, COLOR_TERRAIN);
    kirby_emissive_lights_render(s_fb, 256, 240, 0);
    int df0_px_b = kirby_emissive_lights_rendered_pixels();
    check(df0_px_a == df0_px_b, "Decay: df==0 repeat render does not advance timer");

    /* 2. Single-use ability consumed (Crash: $05E3 -> 0xFF, 18f) fades smoothly to 0 */
    setup_base_room(0x002F, 0);
    g_frame_count = 30;
    g_ram[0x05E3] = 0x13; /* Crash */
    g_ram[0x05E1] = 0x0C;
    set_slot(1, 0x01, 0x00, 0x00, 128, 88);
    fill_fb(s_fb, 256, 240, COLOR_TERRAIN);
    kirby_emissive_lights_render(s_fb, 256, 240, 0);
    prev_px = kirby_emissive_lights_rendered_pixels();

    g_ram[0x05E3] = 0xFF; /* consumed */
    g_ram[0x05E1] = 0x00;
    for (int f = 1; f <= 18; f++) {
        g_frame_count = (uint64_t)(30 + f);
        fill_fb(s_fb, 256, 240, COLOR_TERRAIN);
        kirby_emissive_lights_render(s_fb, 256, 240, 0);
        int cur_px = kirby_emissive_lights_rendered_pixels();
        check(cur_px <= prev_px, "Decay Crash: monotonic shrink to 0");
        if (f == 1) check(cur_px > 1000 && cur_px < prev_px, "Decay Crash: still bright on f=1 after consume");
        if (f == 18) check(cur_px == 0 && kirby_emissive_lights_active_sources() == 0, "Decay Crash: fully gone at f=18");
        prev_px = cur_px;
    }

    /* 3. Switching ability cancels previous color; re-attack restores peak immediately */
    setup_base_room(0x002F, 0);
    g_frame_count = 40;
    g_ram[0x05E3] = 0x04; /* Fireball (warm orange) */
    g_ram[0x05E1] = 0x0C;
    set_slot(1, 0x01, 0x00, 0x00, 128, 88);
    fill_fb(s_fb, 256, 240, COLOR_TERRAIN);
    kirby_emissive_lights_render(s_fb, 256, 240, 0);
    int fire_peak_px = kirby_emissive_lights_rendered_pixels();

    g_frame_count = 41;
    g_ram[0x05E1] = 0x00; /* fading */
    fill_fb(s_fb, 256, 240, COLOR_TERRAIN);
    kirby_emissive_lights_render(s_fb, 256, 240, 0);

    g_frame_count = 42;
    g_ram[0x05E3] = 0x01; /* switch to Spark (cool cyan) */
    fill_fb(s_fb, 256, 240, COLOR_TERRAIN);
    kirby_emissive_lights_render(s_fb, 256, 240, 0);
    uint32_t sc = s_fb[88 * 256 + 128];
    check((sc & 0xFFu) > ((sc >> 16) & 0xFFu), "Decay: switching Fireball->Spark drops orange fade immediately");

    g_frame_count = 43;
    g_ram[0x05E3] = 0x04; /* re-test re-attack */
    g_ram[0x05E1] = 0x0C;
    fill_fb(s_fb, 256, 240, COLOR_TERRAIN);
    kirby_emissive_lights_render(s_fb, 256, 240, 0);
    g_frame_count = 44;
    g_ram[0x05E1] = 0x00;
    fill_fb(s_fb, 256, 240, COLOR_TERRAIN);
    kirby_emissive_lights_render(s_fb, 256, 240, 0);
    g_frame_count = 45;
    g_ram[0x05E1] = 0x0C;
    fill_fb(s_fb, 256, 240, COLOR_TERRAIN);
    kirby_emissive_lights_render(s_fb, 256, 240, 0);
    check(kirby_emissive_lights_rendered_pixels() >= fire_peak_px - 20, "Decay: re-attack mid-fade restores peak immediately");

    /* 4. Entering water during Fireball fades smoothly to 0 */
    g_frame_count = 46;
    g_ram[0x05E1] = 0x00;
    g_ram[0x05F7] = 1; /* underwater */
    fill_fb(s_fb, 256, 240, COLOR_TERRAIN);
    kirby_emissive_lights_render(s_fb, 256, 240, 0);
    int uw_f1 = kirby_emissive_lights_rendered_pixels();
    check(uw_f1 > 0 && uw_f1 < fire_peak_px, "Decay underwater: Fireball fades instead of hard cut");

    /* 5. Fireball trail (cls=0x02 frame=0x06) leaves fixed afterglow (8f) even if slot is reused */
    setup_base_room(0x002F, 0);
    g_frame_count = 50;
    g_ram[0x05E3] = 0x04;
    set_slot(3, 0x02, 0x01, 0x06, 96, 88); /* Fireball dash trail */
    fill_fb(s_fb, 256, 240, COLOR_TERRAIN);
    kirby_emissive_lights_render(s_fb, 256, 240, 0);
    prev_px = kirby_emissive_lights_rendered_pixels();

    /* Immediately reuse slot 3 for a different player shot (Beam whip at x=180) */
    g_frame_count = 51;
    set_slot(3, 0x03, 0x03, 0x2D, 180, 88);
    fill_fb(s_fb, 256, 240, COLOR_TERRAIN);
    kirby_emissive_lights_render(s_fb, 256, 240, 0);
    check(s_fb[88 * 256 + 96] != COLOR_TERRAIN, "Afterglow: slot reuse preserves Fireball trail glow at old (96,88)");
    check(s_fb[88 * 256 + 180] != COLOR_TERRAIN, "Afterglow: new entity at (180,88) also emits live light");

    /* Hide slot 3 -> trail afterglow finishes by f=8 from spawn (frame 58) */
    g_sram[(0x6128 - 0x6000) + 3] = 0xFF;
    g_frame_count = 58;
    fill_fb(s_fb, 256, 240, COLOR_TERRAIN);
    kirby_emissive_lights_render(s_fb, 256, 240, 0);
    check(s_fb[88 * 256 + 96] == COLOR_TERRAIN, "Afterglow: Fireball trail fully expired at f=8");

    /* 6. Cross-fire explosion (cls=0x0D sub0=0x0A) leaves fixed 18f afterglow */
    setup_base_room(0x002F, 0);
    g_frame_count = 60;
    set_slot(10, 0x0D, 0x0A, 0x01, 128, 88);
    fill_fb(s_fb, 256, 240, COLOR_TERRAIN);
    kirby_emissive_lights_render(s_fb, 256, 240, 0);
    prev_px = kirby_emissive_lights_rendered_pixels();

    g_sram[(0x6128 - 0x6000) + 10] = 0xFF;
    g_frame_count = 61;
    fill_fb(s_fb, 256, 240, COLOR_TERRAIN);
    kirby_emissive_lights_render(s_fb, 256, 240, 0);
    int ex_f1 = kirby_emissive_lights_rendered_pixels();
    check(ex_f1 > 400 && ex_f1 < prev_px, "Afterglow: cross-fire explosion decays smoothly on f=1");
    g_frame_count = 64; /* df = 3 (remaining 17 -> 14) */
    fill_fb(s_fb, 256, 240, COLOR_TERRAIN);
    kirby_emissive_lights_render(s_fb, 256, 240, 0);
    int ex_f4 = kirby_emissive_lights_rendered_pixels();
    check(ex_f4 > 0 && ex_f4 < ex_f1, "Afterglow: cross-fire explosion shrinks monotonically");
    /* Jump > 4 frames resets temporal state cleanly */
    g_frame_count = 75;
    fill_fb(s_fb, 256, 240, COLOR_TERRAIN);
    kirby_emissive_lights_render(s_fb, 256, 240, 0);
    check(kirby_emissive_lights_rendered_pixels() == 0, "Decay reset: frame jump > 4 clears afterglows");

    /* 7. Dark-room Torch mode: consumed Light fades monotonically with NO torch-floor jump */
    setup_base_room(0x00EA, 1);
    g_frame_count = 80;
    g_ram[0x05E3] = 0x14; /* Light */
    g_ram[0x05E1] = 0x0C;
    set_slot(1, 0x01, 0x00, 0x00, 128, 88);
    fill_fb(s_fb, 256, 240, COLOR_DARK_BG);
    kirby_emissive_lights_render(s_fb, 256, 240, 0);
    prev_px = kirby_emissive_lights_rendered_pixels();

    g_ram[0x05E3] = 0xFF; /* Light consumed */
    g_ram[0x05E1] = 0x00;
    for (int f = 1; f <= 18; f++) {
        g_frame_count = (uint64_t)(80 + f);
        fill_fb(s_fb, 256, 240, COLOR_DARK_BG);
        kirby_emissive_lights_render(s_fb, 256, 240, 0);
        int cur_px = kirby_emissive_lights_rendered_pixels();
        check(cur_px <= prev_px, "DarkRoom Decay: Light shrinks monotonically with no torch floor jump");
        if (f == 18) check(cur_px == 0, "DarkRoom Decay: Light reaches 0 at f=18");
        prev_px = cur_px;
    }

    /* 8. Afterglows never evict live lights under 16-light cap */
    setup_base_room(0x002F, 0);
    g_frame_count = 100;
    set_slot(2, 0x03, 0x05, 0x00, 40, 88); /* Fire flame -> will become afterglow */
    fill_fb(s_fb, 256, 240, COLOR_TERRAIN);
    kirby_emissive_lights_render(s_fb, 256, 240, 0);

    g_frame_count = 101;
    /* Replace with 16 live emitters (slots 2..17) */
    for (int s = 2; s <= 8; s++) {
        set_slot(s, 0x03, 0x03, 0x2D, (int16_t)(80 + s * 10), 140);
    }
    for (int s = 9; s <= 17; s++) {
        set_slot(s, 0x0F, 0x02, 0x00, (int16_t)(60 + (s - 9) * 18), 32);
    }
    fill_fb(s_fb, 256, 240, COLOR_TERRAIN);
    kirby_emissive_lights_render(s_fb, 256, 240, 0);
    check(kirby_emissive_lights_active_sources() == 16, "Afterglow cap: capped at 16");
    check(s_fb[88 * 256 + 40] == COLOR_TERRAIN, "Afterglow cap: low-prio afterglow yields to 16 live lights");
    check(s_fb[32 * 256 + 60] != COLOR_TERRAIN, "Afterglow cap: live Waddle Doo (prio 105) preserved");

    /* 9. Room change, door transition, fade-out & disable all clear temporal state */
    for (int mode = 0; mode < 4; mode++) {
        setup_base_room(0x002F, 0);
        g_frame_count = 120;
        g_ram[0x05E3] = 0x13; /* Crash */
        g_ram[0x05E1] = 0x0C;
        set_slot(1, 0x01, 0x00, 0x00, 128, 88);
        fill_fb(s_fb, 256, 240, COLOR_TERRAIN);
        kirby_emissive_lights_render(s_fb, 256, 240, 0);

        g_frame_count = 121;
        g_ram[0x05E3] = 0xFF;
        g_ram[0x05E1] = 0x00;
        if (mode == 0) { /* room change */
            g_ram[0x055E] = 0x30;
        } else if (mode == 1) { /* door transition flag */
            g_ram[0x05FB] = 0x80;
            fill_fb(s_fb, 256, 240, COLOR_TERRAIN);
            kirby_emissive_lights_render(s_fb, 256, 240, 0);
            g_ram[0x05FB] = 0x00;
            g_frame_count = 122;
        } else if (mode == 2) { /* palette fade-out */
            g_ppu_pal[13] = 0x17; g_ppu_pal[17] = 0x15;
            fill_fb(s_fb, 256, 240, COLOR_TERRAIN);
            kirby_emissive_lights_render(s_fb, 256, 240, 0);
            g_ppu_pal[13] = 0x37; g_ppu_pal[17] = 0x35;
            g_frame_count = 122;
        } else { /* disabled then re-enabled */
            kirby_emissive_lights_set_enabled(0);
            kirby_emissive_lights_set_enabled(1);
        }
        fill_fb(s_fb, 256, 240, COLOR_TERRAIN);
        kirby_emissive_lights_render(s_fb, 256, 240, 0);
        check(kirby_emissive_lights_rendered_pixels() == 0, "Decay reset: room/door/fade/disable clears state");
    }
}

int main(void) {
    test_guards();
    test_bug_e1_shotzo_vs_laser();
    test_bug_e2_flying_warp_star();
    test_bug_e3_items_and_candy();
    test_bug_e4_cross_fire_explosion();
    test_bug_e5_monochrome_hud_row();
    test_new_emitters_section_1_2();
    test_dark_room_torch_mode();
    test_priority_cap();
    test_43_and_169_bounds();
    test_attack_and_projectile_smooth_decay();

    if (g_failures > 0) {
        fprintf(stderr, "%d test(s) failed\n", g_failures);
        return 1;
    }
    printf("All emissive lighting expansion tests passed!\n");
    return 0;
}
