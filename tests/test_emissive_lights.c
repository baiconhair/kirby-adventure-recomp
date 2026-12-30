#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "kirby_emissive_lights.h"
#include "kirby_widescreen_renderer.h"
#include "nes_runtime.h"
#include "nes_video.h"

/* Minimal runtime stubs for standalone unit testing of kirby_emissive_lights.c */
uint8_t  g_ram[0x0800];
uint8_t  g_sram[0x2000];
uint8_t  g_ppu_pal[0x20];
uint8_t  g_ppu_nt[0x1000];
uint8_t  g_ppumask = 0x1E;
uint64_t g_frame_count = 0;
int      g_render_irq_scanline = 183;
int      g_render_irq_fired = 1;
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
    0xFFECEEEC, 0xFFA8CCEC, 0xFFBCBCEC, 0xFFD4B2EC,
    0xFFECAEEC, 0xFFECAED4, 0xFFECB4B0, 0xFFE4C490,
    0xFFCCD278, 0xFFB4DE78, 0xFFA8E290, 0xFF98E2B4,
    0xFFA0D6E4, 0xFFA0A2A0, 0xFF000000, 0xFF000000,
};

static int s_mirroring = 3;
static int s_oob_style = KIRBY_OOB_STYLE_OFF;
static int s_bg_opq_w = 256;
static int s_bg_col_w = 256;
static uint8_t  s_bg_opq[240 * NES_MAX_RENDER_WIDTH];
static uint32_t s_bg_col[240 * NES_MAX_RENDER_WIDTH];
static int      s_use_bg_opq_snap = 1;
static int      s_use_bg_col_snap = 1;

static int      s_ws_active = 0;
static uint16_t s_ws_epoch = 2;
static int      s_ws_left_end = 0;
static int      s_ws_right_start = 426;
static uint16_t s_ws_opq[240 * NES_MAX_RENDER_WIDTH];
static uint32_t s_ws_col[240 * NES_MAX_RENDER_WIDTH];
static int      s_ws_has_col = 1;

static uint32_t s_fb[240 * NES_MAX_RENDER_WIDTH];

int mapper_get_mirroring(void) { return s_mirroring; }

int kirby_widescreen_get_oob_style(void) { return s_oob_style; }

int kirby_widescreen_get_bg_snapshot(KirbyWsBgSnapshot *out) {
    if (!s_ws_active || !out) return 0;
    out->bg_opaque   = s_ws_opq;
    out->bg_color    = s_ws_has_col ? s_ws_col : NULL;
    out->stride      = NES_MAX_RENDER_WIDTH;
    out->epoch       = s_ws_epoch;
    out->left_end    = s_ws_left_end;
    out->right_start = s_ws_right_start;
    return 1;
}

const uint8_t *ppu_renderer_get_bg_opaque_snapshot(int *out_width) {
    if (!s_use_bg_opq_snap) {
        if (out_width) *out_width = 0;
        return NULL;
    }
    if (out_width) *out_width = s_bg_opq_w;
    return s_bg_opq;
}

const uint32_t *ppu_renderer_get_bg_color_snapshot(int *out_width) {
    if (!s_use_bg_col_snap) {
        if (out_width) *out_width = 0;
        return NULL;
    }
    if (out_width) *out_width = s_bg_col_w;
    return s_bg_col;
}

static int g_failures = 0;
static int g_tests_run = 0;

#define EXPECT(cond, msg) do { \
    if (!(cond)) { \
        fprintf(stderr, "FAIL [%s:%d]: %s\n", __FILE__, __LINE__, msg); \
        g_failures++; \
    } \
} while (0)

static void set_entity(int slot, uint8_t cls, uint8_t sub0, uint8_t frame, int16_t wx, int16_t wy) {
    g_sram[(0x6128 - 0x6000) + slot] = cls;
    g_sram[(0x61CA - 0x6000) + slot] = sub0;
    g_sram[(0x62C6 - 0x6000) + slot] = frame;
    g_sram[(0x62FC - 0x6000) + slot] = 0x00;
    g_sram[(0x6074 - 0x6000) + slot] = (uint8_t)(wx & 0xFF);
    g_sram[(0x6086 - 0x6000) + slot] = (uint8_t)(((uint16_t)wx >> 8) & 0xFF);
    g_sram[(0x6098 - 0x6000) + slot] = (uint8_t)(wy & 0xFF);
    g_sram[(0x60AA - 0x6000) + slot] = (uint8_t)(((uint16_t)wy >> 8) & 0xFF);
}

static void fill_scene(int w, uint32_t color, uint8_t opq) {
    for (int y = 0; y < 240; y++) {
        for (int x = 0; x < w; x++) {
            s_fb[y * w + x] = color;
        }
        for (int x = 0; x < s_bg_opq_w; x++) {
            s_bg_opq[y * s_bg_opq_w + x] = opq;
            s_bg_col[y * s_bg_col_w + x] = color;
        }
    }
}

static void setup_base_room(uint16_t room_id) {
    memset(g_ram, 0, sizeof(g_ram));
    memset(g_sram, 0, sizeof(g_sram));
    memset(g_ppu_pal, 0x0F, sizeof(g_ppu_pal));
    memset(s_ws_opq, 0, sizeof(s_ws_opq));
    memset(s_ws_col, 0, sizeof(s_ws_col));

    /* All 18 entity slots inactive by default */
    for (int s = 0; s < 18; s++) {
        g_sram[(0x6128 - 0x6000) + s] = 0x80;
        g_sram[(0x62C6 - 0x6000) + s] = 0xFF;
    }

    s_mirroring = 3;
    s_oob_style = KIRBY_OOB_STYLE_OFF;
    s_bg_opq_w = 256;
    s_bg_col_w = 256;
    s_use_bg_opq_snap = 1;
    s_use_bg_col_snap = 1;
    s_ws_active = 0;
    s_ws_epoch = 2;
    s_ws_left_end = 0;
    s_ws_right_start = 426;
    s_ws_has_col = 1;

    g_ram[0x055E] = (uint8_t)(room_id & 0xFF);
    g_ram[0x055F] = (uint8_t)((room_id >> 8) & 0xFF);
    g_ram[0x051E] = 0x00;
    g_ram[0x0180] = 0x01;
    g_ram[0x05E3] = 0xFF; /* Normal Kirby */
    g_ram[0x059A] = 0x7F; /* No boss active */
    g_ppumask = 0x1E;
    g_render_irq_fired = 1;
    g_render_irq_scanline = 183;
    g_render_irq_ppumask_before = 0x1E;
    g_frame_count = 4;

    /* 2-screen room (512 px wide), no goal doors */
    g_sram[0x67EE - 0x6000] = 2;
    g_sram[0x67ED - 0x6000] = 2;
    g_sram[0x67F6 - 0x6000 + 0] = 0;
    g_sram[0x67F6 - 0x6000 + 1] = 1;

    /* Daytime bright playfield palette + bright HUD + bright Kirby */
    g_ppu_pal[0]  = 0x21; /* sky blue (luma ~136) */
    g_ppu_pal[1]  = 0x2A; g_ppu_pal[2] = 0x1A; g_ppu_pal[3] = 0x0F;
    g_ppu_pal[5]  = 0x37; g_ppu_pal[6] = 0x27; g_ppu_pal[7] = 0x07;
    g_ppu_pal[9]  = 0x30; g_ppu_pal[10] = 0x10; g_ppu_pal[11] = 0x00;
    g_ppu_pal[13] = 0x37; g_ppu_pal[14] = 0x27; g_ppu_pal[15] = 0x07;
    g_ppu_pal[17] = 0x35; g_ppu_pal[18] = 0x25; g_ppu_pal[19] = 0x0F;

    /* Place visible Kirby at (128, 96) */
    set_entity(1, 0x01, 0x00, 0x00, 128, 96);

    fill_scene(256, 0xFF406080u, 1);
    kirby_emissive_lights_init();
    kirby_emissive_lights_set_enabled(1);
}

static uint32_t pixel_luma(uint32_t c) {
    uint32_t r = (c >> 16) & 0xFFu;
    uint32_t g = (c >> 8)  & 0xFFu;
    uint32_t b =  c        & 0xFFu;
    return (r * 77u + g * 150u + b * 29u) >> 8;
}

static void test_init_disable_and_degenerate_inputs(void) {
    g_tests_run++;
    setup_base_room(0x0001);
    g_ram[0x05E3] = 0x00; /* Fire */

    /* Disabled state */
    kirby_emissive_lights_set_enabled(0);
    EXPECT(kirby_emissive_lights_is_enabled() == 0, "disabled getter returns 0");
    kirby_emissive_lights_render(s_fb, 256, 240, 0);
    EXPECT(kirby_emissive_lights_rendered_pixels() == 0, "disabled renders 0 pixels");
    EXPECT(kirby_emissive_lights_active_sources() == 0, "disabled reports 0 sources");
    EXPECT(s_fb[96 * 256 + 128] == 0xFF406080u, "disabled leaves fb untouched");

    /* Re-enable and verify degenerate framebuffer parameters */
    kirby_emissive_lights_set_enabled(1);
    EXPECT(kirby_emissive_lights_is_enabled() == 1, "enabled getter returns 1");

    kirby_emissive_lights_render(NULL, 256, 240, 0);
    EXPECT(kirby_emissive_lights_rendered_pixels() == 0, "NULL fb safe");

    kirby_emissive_lights_render(s_fb, 0, 240, 0);
    EXPECT(kirby_emissive_lights_rendered_pixels() == 0, "out_w=0 safe");

    kirby_emissive_lights_render(s_fb, -16, 240, 0);
    EXPECT(kirby_emissive_lights_rendered_pixels() == 0, "negative out_w safe");

    kirby_emissive_lights_render(s_fb, NES_MAX_RENDER_WIDTH + 1, 240, 0);
    EXPECT(kirby_emissive_lights_rendered_pixels() == 0, "out_w > MAX safe");

    kirby_emissive_lights_render(s_fb, 256, 224, 0);
    EXPECT(kirby_emissive_lights_rendered_pixels() == 0, "out_h != 240 safe");

    /* Sprites disabled in ppumask */
    g_render_irq_ppumask_before = 0x0E;
    kirby_emissive_lights_render(s_fb, 256, 240, 0);
    EXPECT(kirby_emissive_lights_rendered_pixels() == 0, "sprites off skips lighting");
    g_render_irq_ppumask_before = 0x1E;

    /* Not in active room: paused, title, mirroring != 3 */
    g_ram[0x051E] = 0x07;
    kirby_emissive_lights_render(s_fb, 256, 240, 0);
    EXPECT(kirby_emissive_lights_rendered_pixels() == 0, "paused room skips lighting");
    g_ram[0x051E] = 0x00;

    s_mirroring = 0;
    kirby_emissive_lights_render(s_fb, 256, 240, 0);
    EXPECT(kirby_emissive_lights_rendered_pixels() == 0, "non-MMC3-mirroring skips lighting");
    s_mirroring = 3;

    /* Door transition / frozen flag $05FB & 0x80 */
    g_ram[0x05FB] = 0x80;
    kirby_emissive_lights_render(s_fb, 256, 240, 0);
    EXPECT(kirby_emissive_lights_rendered_pixels() == 0, "transition flag skips lighting");
    g_ram[0x05FB] = 0x00;

    /* num_screens == 0 */
    g_sram[0x67EE - 0x6000] = 0;
    kirby_emissive_lights_render(s_fb, 256, 240, 0);
    EXPECT(kirby_emissive_lights_rendered_pixels() == 0, "num_screens=0 skips lighting");
    g_sram[0x67EE - 0x6000] = 2;

    /* Zero/negative hud_split_y */
    g_render_irq_scanline = -1;
    g_render_irq_fired = 1;
    /* Note: when scanline < 0, hud_split_y falls back to 184 -> renders normally */
    fill_scene(256, 0xFF406080u, 1);
    kirby_emissive_lights_render(s_fb, 256, 240, 0);
    EXPECT(kirby_emissive_lights_rendered_pixels() > 0, "negative irq scanline falls back to 184");

    /* Confirm diagnostics reset cleanly on subsequent disabled call */
    kirby_emissive_lights_set_enabled(0);
    kirby_emissive_lights_render(s_fb, 256, 240, 0);
    EXPECT(kirby_emissive_lights_rendered_pixels() == 0 &&
           kirby_emissive_lights_active_sources() == 0, "reset diagnostics on disable");
}

static void test_kirby_abilities_candy_and_elemental_damage(void) {
    g_tests_run++;

    /* Normal Kirby & non-luminous abilities emit 0 lights (Ice 0x0C & Freeze 0x0D are luminous) */
    const uint8_t non_lit[] = { 0xFF, 0x02, 0x03, 0x07, 0x08, 0x10 };
    for (size_t i = 0; i < sizeof(non_lit); i++) {
        setup_base_room(0x0010);
        g_ram[0x05E3] = non_lit[i];
        kirby_emissive_lights_render(s_fb, 256, 240, 0);
        EXPECT(kirby_emissive_lights_active_sources() == 0, "non-luminous ability emits 0 sources");
    }

    /* All 9 luminous abilities: passive aura vs active attack ($05E1 == 0x0C) */
    const uint8_t lit_abilities[] = { 0x00, 0x01, 0x04, 0x05, 0x0F, 0x13, 0x14, 0x17, 0x18 };
    for (size_t i = 0; i < sizeof(lit_abilities); i++) {
        setup_base_room(0x0011);
        g_ram[0x05E3] = lit_abilities[i];
        g_ram[0x05E1] = 0x00; /* idle */
        kirby_emissive_lights_render(s_fb, 256, 240, 0);
        int passive_px = kirby_emissive_lights_rendered_pixels();
        uint32_t passive_center = s_fb[96 * 256 + 128];
        EXPECT(kirby_emissive_lights_active_sources() == 1, "luminous ability passive emits 1 source");
        EXPECT(passive_px > 0, "luminous ability passive lights pixels");

        /* Air puff ($05E1 == 0x0A) must NOT expand into Copy Ability attack glow */
        fill_scene(256, 0xFF406080u, 1);
        g_ram[0x05E1] = 0x0A;
        kirby_emissive_lights_render(s_fb, 256, 240, 0);
        EXPECT(kirby_emissive_lights_rendered_pixels() == passive_px, "air puff stays passive");

        /* Active attack ($05E1 == 0x0C) expands radius and brightens center */
        fill_scene(256, 0xFF406080u, 1);
        g_ram[0x05E1] = 0x0C;
        kirby_emissive_lights_render(s_fb, 256, 240, 0);
        int attack_px = kirby_emissive_lights_rendered_pixels();
        uint32_t attack_center = s_fb[96 * 256 + 128];
        EXPECT(attack_px > passive_px, "attack expands lit pixel area");
        EXPECT(pixel_luma(attack_center) > pixel_luma(passive_center), "attack increases center brightness");
    }

    /* Underwater: Fire & Fireball suppressed; Spark stays passive even on 0x0C */
    setup_base_room(0x0012);
    g_ram[0x05F7] = 1;
    g_ram[0x05E3] = 0x00; /* Fire */
    kirby_emissive_lights_render(s_fb, 256, 240, 0);
    EXPECT(kirby_emissive_lights_active_sources() == 0, "Fire suppressed underwater");

    g_ram[0x05E3] = 0x04; /* Fireball */
    kirby_emissive_lights_render(s_fb, 256, 240, 0);
    EXPECT(kirby_emissive_lights_active_sources() == 0, "Fireball suppressed underwater");

    g_ram[0x05E3] = 0x01; /* Spark */
    g_ram[0x05E1] = 0x00;
    kirby_emissive_lights_render(s_fb, 256, 240, 0);
    int spark_uw_idle = kirby_emissive_lights_rendered_pixels();
    fill_scene(256, 0xFF406080u, 1);
    g_ram[0x05E1] = 0x0C;
    kirby_emissive_lights_render(s_fb, 256, 240, 0);
    EXPECT(spark_uw_idle > 0 && kirby_emissive_lights_rendered_pixels() == spark_uw_idle,
           "Spark underwater stays passive during water spit");

    /* Invincibility Candy ($05FB & 0x40) emits rainbow tint even for Normal Kirby */
    setup_base_room(0x0013);
    g_ram[0x05FB] = 0x40;
    g_frame_count = 0; /* phase 0 -> warm cream-gold */
    kirby_emissive_lights_render(s_fb, 256, 240, 0);
    uint32_t candy0 = s_fb[96 * 256 + 128];
    EXPECT(kirby_emissive_lights_active_sources() == 1, "Invincibility Candy emits 1 source");
    fill_scene(256, 0xFF406080u, 1);
    g_frame_count = 4; /* phase 1 -> pale ice-cyan */
    kirby_emissive_lights_render(s_fb, 256, 240, 0);
    uint32_t candy1 = s_fb[96 * 256 + 128];
    EXPECT(candy0 != candy1, "Invincibility Candy cycles rainbow colors across frames");

    /* Elemental damage: burning ($A350) & electrocuted ($A430) in bank 0x14 */
    setup_base_room(0x0014);
    g_ram[0x05F9] = 12;
    g_sram[(0x614C - 0x6000) + 1] = 3;
    g_sram[(0x63C0 - 0x6000) + 3] = 0x14;
    g_sram[(0x6380 - 0x6000) + 3] = 0x50;
    g_sram[(0x63A0 - 0x6000) + 3] = 0xA3;
    kirby_emissive_lights_render(s_fb, 256, 240, 0);
    uint32_t burn_c = s_fb[96 * 256 + 128];
    EXPECT(kirby_emissive_lights_active_sources() == 1, "burning elemental damage emits light");

    fill_scene(256, 0xFF406080u, 1);
    g_sram[(0x6380 - 0x6000) + 3] = 0x30;
    g_sram[(0x63A0 - 0x6000) + 3] = 0xA4;
    kirby_emissive_lights_render(s_fb, 256, 240, 0);
    uint32_t shock_c = s_fb[96 * 256 + 128];
    EXPECT(kirby_emissive_lights_active_sources() == 1, "shock elemental damage emits light");
    EXPECT(((burn_c >> 16) & 0xFFu) > ((shock_c >> 16) & 0xFFu), "burn is warmer (more R) than shock");
    EXPECT((shock_c & 0xFFu) > (burn_c & 0xFFu), "shock is cooler (more B) than burn");

    /* Wrong PRG bank (0x2E) must NOT emit */
    g_sram[(0x63C0 - 0x6000) + 3] = 0x2E;
    kirby_emissive_lights_render(s_fb, 256, 240, 0);
    EXPECT(kirby_emissive_lights_active_sources() == 0, "wrong PRG bank does not emit elemental light");

    /* Hidden/culled Kirby emits 0 */
    setup_base_room(0x0015);
    g_ram[0x05E3] = 0x00;
    g_sram[(0x62FC - 0x6000) + 1] = 0x80;
    kirby_emissive_lights_render(s_fb, 256, 240, 0);
    EXPECT(kirby_emissive_lights_active_sources() == 0, "culled Kirby emits 0");
}

static void test_entity_star_boss_goal_and_priority_cap(void) {
    g_tests_run++;

    /* Player projectiles (slots 2..8): Spit Star, Air Puff (non-lit), Freeze block (non-lit), Fire, UFO charged */
    setup_base_room(0x0020);
    set_entity(2, 0x03, 0x0A, 0x10, 100, 80); /* Spit star */
    set_entity(3, 0x03, 0x02, 0x10, 120, 80); /* Air puff -> NOT lit */
    set_entity(4, 0x03, 0x0A, 0x2F, 140, 80); /* Freeze ice block -> NOT lit */
    set_entity(5, 0x03, 0x05, 0x00, 160, 80); /* Fire flame */
    set_entity(6, 0x03, 0x19, 0x00, 180, 80); /* UFO charged */
    set_entity(7, 0x02, 0x01, 0x56, 200, 80); /* Spark arc */
    set_entity(8, 0x02, 0x01, 0x0A, 220, 80); /* Run dust -> NOT lit */
    kirby_emissive_lights_render(s_fb, 256, 240, 0);
    EXPECT(kirby_emissive_lights_active_sources() == 4, "player slots whitelist selects exactly 4 emitters");

    /* Stars, items, enemies, bosses (slots 9..17) */
    setup_base_room(0x0021);
    set_entity(9,  0x05, 0x01, 0x00, 60,  80); /* Ability Star -> lit */
    set_entity(10, 0x05, 0x00, 0x00, 80,  80); /* Normal item -> NOT lit */
    set_entity(11, 0x06, 0x00, 0x10, 100, 80); /* Warp Star -> lit */
    set_entity(12, 0x37, 0x02, 0x00, 120, 80); /* Cool Spook -> lit */
    set_entity(13, 0x41, 0x02, 0x00, 140, 80); /* Blade Knight -> NOT lit */
    set_entity(14, 0x3D, 0x7F, 0x00, 160, 80); /* Kracko lightning -> lit */
    set_entity(15, 0x3D, 0x20, 0x00, 180, 80); /* Kracko body -> NOT lit */
    g_ram[0x059A] = 16;
    set_entity(16, 0x3F, 0x3C, 0x00, 200, 80); /* Nightmare Orb body (s==boss_slot) -> lit */
    set_entity(17, 0x64, 0x09, 0x00, 220, 80); /* Dedede slam star -> lit */
    kirby_emissive_lights_render(s_fb, 256, 240, 0);
    EXPECT(kirby_emissive_lights_active_sources() == 6, "world/boss slots select exactly 6 emitters");

    /* Mr. Bright (Sun: frame >= 0x20) vs Mr. Shine (Moon: frame < 0x20) */
    setup_base_room(0x0022);
    set_entity(9, 0x45, 0x20, 0x20, 80, 96);  /* Mr. Bright */
    set_entity(10, 0x45, 0x20, 0x10, 180, 96); /* Mr. Shine */
    kirby_emissive_lights_render(s_fb, 256, 240, 0);
    EXPECT(kirby_emissive_lights_active_sources() == 2, "Mr. Shine & Mr. Bright emit 2 sources");
    uint32_t bright_c = s_fb[96 * 256 + 80];
    uint32_t shine_c  = s_fb[96 * 256 + 180];
    EXPECT(((bright_c >> 16) & 0xFFu) > ((shine_c >> 16) & 0xFFu), "Mr. Bright warmer than Mr. Shine");
    EXPECT((shine_c & 0xFFu) > (bright_c & 0xFFu), "Mr. Shine cooler than Mr. Bright");

    /* Sparky passive vs boosted when 0x52 spark is nearby */
    setup_base_room(0x0023);
    set_entity(9, 0x11, 0x02, 0x00, 128, 96); /* Sparky alone */
    kirby_emissive_lights_render(s_fb, 256, 240, 0);
    int sparky_idle_px = kirby_emissive_lights_rendered_pixels();
    fill_scene(256, 0xFF406080u, 1);
    set_entity(10, 0x52, 0x02, 0x00, 140, 96); /* Nearby spark */
    kirby_emissive_lights_render(s_fb, 256, 240, 0);
    EXPECT(kirby_emissive_lights_active_sources() == 2 &&
           kirby_emissive_lights_rendered_pixels() > sparky_idle_px,
           "Sparky + nearby 0x52 boosts glow");

    /* Goal door star detection: prop=0x21 below prop=0x28 */
    setup_base_room(0x0024);
    g_sram[0x7F00 - 0x6000 + 1] = 0x28; /* Door top */
    g_sram[0x7F00 - 0x6000 + 2] = 0x21; /* Goal door bottom */
    /* Screen 0: ordinary door at (mc=3, mr=5..6) uses 0x28/0x28 -> NOT goal */
    g_sram[(0x68C8 - 0x6000) + 5 * 16 + 3] = 1;
    g_sram[(0x68C8 - 0x6000) + 6 * 16 + 3] = 1;
    /* Goal door at (mc=8, mr=6) with 0x28 at mr=5 -> star at wx=136, wy=6*16-28=68 */
    g_sram[(0x68C8 - 0x6000) + 5 * 16 + 8] = 1;
    g_sram[(0x68C8 - 0x6000) + 6 * 16 + 8] = 2;
    kirby_emissive_lights_render(s_fb, 256, 240, 0);
    EXPECT(kirby_emissive_lights_active_sources() == 1, "goal door emits exactly 1 star light");
    EXPECT(s_fb[68 * 256 + 136] != 0xFF406080u, "goal door star lights expected center (136, 68)");
    EXPECT(s_fb[68 * 256 + 56] == 0xFF406080u, "ordinary door (mc=3) emits no light");

    /* Priority cap: > 16 emitters caps at EMISSIVE_MAX_LIGHTS (16) and preserves high-priority Kirby */
    setup_base_room(0x0025);
    g_ram[0x05E3] = 0x18; /* Star Rod (prio 140) */
    g_ram[0x05E1] = 0x0C; /* Attack (prio 220) */
    set_entity(1, 0x01, 0x00, 0x00, 40, 96);
    /* Fill all 16 remaining entity slots (2..17) with emitters -> total 17 emitters */
    for (int s = 2; s <= 8; s++) {
        set_entity(s, 0x03, 0x05, 0x00, (int16_t)(80 + s * 10), 96);
    }
    for (int s = 9; s <= 17; s++) {
        set_entity(s, 0x50, 0x01, 0x00, (int16_t)(120 + (s - 9) * 12), 140);
    }
    kirby_emissive_lights_render(s_fb, 256, 240, 0);
    EXPECT(kirby_emissive_lights_active_sources() == 16, "light count capped at EMISSIVE_MAX_LIGHTS (16)");
    EXPECT(s_fb[96 * 256 + 40] != 0xFF406080u, "high-priority Kirby light retained under cap");
}

static void test_dark_room_torchlight_dark_sky_and_fadeout(void) {
    g_tests_run++;

    /* 1. Door fade-out: HUD & Kirby both drop below NES row 3 -> env_scale == 0 */
    setup_base_room(0x0030);
    g_ram[0x05E3] = 0x00; /* Fire */
    g_ppu_pal[13] = 0x27; g_ppu_pal[14] = 0x17; g_ppu_pal[15] = 0x07;
    g_ppu_pal[17] = 0x25; g_ppu_pal[18] = 0x15; g_ppu_pal[19] = 0x0F;
    kirby_emissive_lights_render(s_fb, 256, 240, 0);
    EXPECT(kirby_emissive_lights_rendered_pixels() == 0, "palette fade-out suppresses all lighting");

    /* 2. Pitch-black dark room (Torch mode): playfield 0x0F, HUD + Kirby bright */
    setup_base_room(0x0031);
    g_ram[0x05E3] = 0x14; /* Light ability (passive) */
    for (int i = 0; i < 12; i++) g_ppu_pal[i] = 0x0F;
    g_ppu_pal[13] = 0x37; g_ppu_pal[17] = 0x35;
    fill_scene(256, 0xFF000000u, 1);
    /* Put a sprite pixel on top of BG at (136, 96): fb != bg_col -> must stay untouched! */
    s_fb[96 * 256 + 136] = 0xFFECAED4u;
    /* Put transparent sky at (138, 96): bg_opq == 0 -> must stay black! */
    s_bg_opq[96 * 256 + 138] = 0;
    kirby_emissive_lights_render(s_fb, 256, 240, 0);
    EXPECT(kirby_emissive_lights_active_sources() == 1, "dark room activates light source");
    EXPECT(kirby_emissive_lights_rendered_pixels() > 0, "torch mode reveals black opaque terrain");
    EXPECT(s_fb[96 * 256 + 128] == 0xFF000000u, "torch mode preserves inner black core d2 < 25");
    EXPECT(s_fb[96 * 256 + 134] != 0xFF000000u, "torch mode lights black opaque BG at d2 >= 25 (dx=6)");
    EXPECT(s_fb[96 * 256 + 136] == 0xFFECAED4u, "torch mode leaves sprite pixel (dst != bg_c) untouched");
    EXPECT(s_fb[96 * 256 + 138] == 0xFF000000u, "torch mode leaves transparent sky unlit");

    /* 3. Room $00EA silhouette dark room (7/9 black + dark purple 0x13) */
    setup_base_room(0x0032);
    g_ram[0x05E3] = 0x14;
    for (int i = 0; i < 12; i++) g_ppu_pal[i] = 0x0F;
    g_ppu_pal[3] = 0x13;
    g_ppu_pal[7] = 0x13;
    uint32_t purple = g_nes_palette[0x13];
    fill_scene(256, purple, 1);
    kirby_emissive_lights_render(s_fb, 256, 240, 0);
    EXPECT(s_fb[96 * 256 + 128] != purple, "silhouette 0x13 lit even at center (non-black)");

    /* 4. Full blackout (playfield 0x0F AND Kirby pal 0x0F, even if HUD still bright) */
    setup_base_room(0x0033);
    g_ram[0x05E3] = 0x14;
    for (int i = 0; i < 12; i++) g_ppu_pal[i] = 0x0F;
    g_ppu_pal[17] = 0x0F; g_ppu_pal[18] = 0x0F; g_ppu_pal[19] = 0x0F;
    fill_scene(256, 0xFF000000u, 1);
    kirby_emissive_lights_render(s_fb, 256, 240, 0);
    EXPECT(kirby_emissive_lights_rendered_pixels() == 0, "full blackout suppresses torch mode");

    /* 5. Dark sky (Mode 1): pure black backdrop + lit playfield palettes */
    setup_base_room(0x0034);
    g_ram[0x05E3] = 0x00; /* Fire */
    g_ram[0x05E1] = 0x0C; /* Attack */
    g_ppu_pal[0] = 0x0F;  /* Pure black night/space sky */
    fill_scene(256, 0xFF000000u, 0); /* Transparent sky everywhere */
    /* Place opaque colored terrain pixel at (136, 96) and opaque black outline at (137, 96) */
    s_bg_opq[96 * 256 + 136] = 1; s_fb[96 * 256 + 136] = 0xFF406080u;
    s_bg_opq[96 * 256 + 137] = 1; s_fb[96 * 256 + 137] = 0xFF000000u;
    /* Place sprite pixel over transparent sky at (138, 96) */
    s_fb[96 * 256 + 138] = 0xFFECAED4u;
    kirby_emissive_lights_render(s_fb, 256, 240, 0);
    EXPECT(s_fb[96 * 256 + 128] == 0xFF000000u, "pure black sky preserves d2 < 36 core");
    EXPECT(s_fb[96 * 256 + 135] != 0xFF000000u, "dark sky draws soft halo in open black sky (dx=7, d2=49)");
    EXPECT(s_fb[96 * 256 + 136] != 0xFF406080u, "dark sky lights opaque BG terrain");
    EXPECT(s_fb[96 * 256 + 137] == 0xFF000000u, "dark sky preserves #000000 outline on opaque BG");
    EXPECT(s_fb[96 * 256 + 138] == 0xFFECAED4u, "dark sky preserves sprite pixel over sky");

    /* 6. Daytime (Mode 0): preserves black outlines, skips transparent sky (including 4px fast skip) */
    setup_base_room(0x0035);
    g_ram[0x05E3] = 0x00;
    g_ram[0x05E1] = 0x0C;
    fill_scene(256, 0xFF406080u, 0); /* all transparent sky */
    /* One opaque terrain pixel and one black outline inside radius */
    s_bg_opq[96 * 256 + 128] = 1; s_fb[96 * 256 + 128] = 0xFF406080u;
    s_bg_opq[96 * 256 + 129] = 1; s_fb[96 * 256 + 129] = 0xFF000000u;
    kirby_emissive_lights_render(s_fb, 256, 240, 0);
    EXPECT(kirby_emissive_lights_rendered_pixels() == 1, "daytime lights only the single non-black opaque pixel");
    EXPECT(s_fb[96 * 256 + 128] != 0xFF406080u, "daytime opaque pixel lit");
    EXPECT(s_fb[96 * 256 + 129] == 0xFF000000u, "daytime black outline preserved");
    EXPECT(s_fb[96 * 256 + 120] == 0xFF406080u, "daytime transparent sky skipped");
}

static void test_bayer_dithering_world_anchor_and_edge_clipping(void) {
    g_tests_run++;

    /* World-anchored Bayer 4x4: scrolling camera by (+3, +2) while keeping entity at same world coords
     * must produce IDENTICAL dithered pixel colors at corresponding world pixels! */
    setup_base_room(0x0040);
    g_ram[0x05E3] = 0x00;
    g_ram[0x05E1] = 0x0C; /* radius = 28 */
    set_entity(1, 0x01, 0x00, 0x00, 128, 96);
    kirby_emissive_lights_render(s_fb, 256, 240, 0);
    uint32_t snap_a[21][21];
    int distinct_colors = 0;
    uint32_t prev_c = s_fb[96 * 256 + 128];
    for (int dy = -10; dy <= 10; dy++) {
        for (int dx = -10; dx <= 10; dx++) {
            uint32_t c = s_fb[(96 + dy) * 256 + (128 + dx)];
            snap_a[dy + 10][dx + 10] = c;
            if (c != prev_c) {
                distinct_colors++;
                prev_c = c;
            }
        }
    }
    EXPECT(distinct_colors > 0, "Bayer dithering produces quantized bands across falloff");
    /* Far outside radius (dx = 40 > 28): must remain untouched */
    EXPECT(s_fb[96 * 256 + 168] == 0xFF406080u, "pixel outside max radius untouched");

    /* Scroll camera by (+3, +2): world (128+dx, 96+dy) now lands at screen (125+dx, 94+dy) */
    fill_scene(256, 0xFF406080u, 1);
    g_ram[0xDD] = 3;
    g_ram[0xE0] = 2;
    kirby_emissive_lights_render(s_fb, 256, 240, 0);
    int mismatches = 0;
    for (int dy = -10; dy <= 10; dy++) {
        for (int dx = -10; dx <= 10; dx++) {
            uint32_t c = s_fb[(94 + dy) * 256 + (125 + dx)];
            if (c != snap_a[dy + 10][dx + 10]) mismatches++;
        }
    }
    EXPECT(mismatches == 0, "world-anchored Bayer 4x4 invariant across camera scroll");

    /* Circle clipping at all 4 screen edges & HUD boundary */
    const int16_t edge_coords[][2] = {
        { -5, 10 }, { 0, 0 }, { 255, 183 }, { 262, 100 }, { 128, -5 }, { 128, 188 }
    };
    for (size_t i = 0; i < sizeof(edge_coords) / sizeof(edge_coords[0]); i++) {
        setup_base_room(0x0041);
        g_ram[0x05E3] = 0x13; /* Crash attack: max radius 40 */
        g_ram[0x05E1] = 0x0C;
        set_entity(1, 0x01, 0x00, 0x00, edge_coords[i][0], edge_coords[i][1]);
        /* Mark HUD rows (184..239) with sentinel */
        for (int y = 184; y < 240; y++) {
            for (int x = 0; x < 256; x++) s_fb[y * 256 + x] = 0xFF123456u;
        }
        kirby_emissive_lights_render(s_fb, 256, 240, 0);
        int hud_corrupted = 0;
        for (int y = 184; y < 240; y++) {
            for (int x = 0; x < 256; x++) {
                if (s_fb[y * 256 + x] != 0xFF123456u) hud_corrupted++;
            }
        }
        EXPECT(hud_corrupted == 0, "circle clipping never bleeds into HUD rows");
    }

    /* 4:3 leftmost 8px BG clip when !(ppumask & 0x04) */
    setup_base_room(0x0042);
    g_ram[0x05E3] = 0x00;
    g_ram[0x05E1] = 0x0C;
    g_render_irq_ppumask_before = 0x1A; /* bit 2 (left-8 BG) clear */
    set_entity(1, 0x01, 0x00, 0x00, 6, 96);
    kirby_emissive_lights_render(s_fb, 256, 240, 0);
    int left8_lit = 0;
    for (int x = 0; x < 8; x++) {
        if (s_fb[96 * 256 + x] != 0xFF406080u) left8_lit++;
    }
    EXPECT(left8_lit == 0, "4:3 left-8px BG clip prevents lighting columns 0..7");
    EXPECT(s_fb[96 * 256 + 8] != 0xFF406080u, "column 8 immediately outside clip is lit");
}

static void test_43_vs_169_bg_mask_alignment_and_oob_styles(void) {
    g_tests_run++;

    /* 16:9 widescreen (out_w=426, native_x0=85) with 256-wide native BG snapshot (bg_opq_x0 = 85):
     * Verify light at fb_x = 85 + 16 = 101 reads bg_opq_snap[16], NOT bg_opq_snap[101]! */
    setup_base_room(0x0050);
    g_ram[0x05E3] = 0x00;
    g_ram[0x05E1] = 0x0C;
    s_bg_opq_w = 256;
    s_bg_col_w = 256;
    s_oob_style = KIRBY_OOB_STYLE_RAW;
    set_entity(1, 0x01, 0x00, 0x00, 16, 96); /* fb_x = 85 + 16 = 101 */

    fill_scene(426, 0xFF406080u, 0);
    /* Set ONLY sx=16 opaque in 256-wide snapshot, and sx=101 transparent (opposite) */
    s_bg_opq[96 * 256 + 16] = 1;
    s_bg_opq[96 * 256 + 17] = 0;
    s_bg_opq[96 * 256 + 101] = 0;
    kirby_emissive_lights_render(s_fb, 426, 240, 85);
    EXPECT(s_fb[96 * 426 + 101] != 0xFF406080u, "16:9 native_x0 offset aligns fb_x=101 with bg_opq[16]");
    EXPECT(s_fb[96 * 426 + 102] == 0xFF406080u, "16:9 transparent bg_opq[17] remains unlit");

    /* Widescreen margin bands (ws_active=1, left_end=85, right_start=341) */
    setup_base_room(0x0051);
    g_ram[0x05E3] = 0x00;
    g_ram[0x05E1] = 0x0C;
    s_oob_style = KIRBY_OOB_STYLE_RAW;
    s_ws_active = 1;
    s_ws_epoch = 4;
    s_ws_left_end = 85;
    s_ws_right_start = 341;
    g_ram[0xDD] = 32; /* cam_x = 32, so wx = 20 -> cx_fb = 85 + (20 - 32) = 73 (in left WS band!) */
    set_entity(1, 0x01, 0x00, 0x00, 20, 96);
    fill_scene(426, 0xFF406080u, 0);
    s_ws_opq[96 * NES_MAX_RENDER_WIDTH + 73] = (uint16_t)(s_ws_epoch | 1u); /* WS opaque */
    s_ws_opq[96 * NES_MAX_RENDER_WIDTH + 74] = s_ws_epoch;                 /* WS transparent */
    kirby_emissive_lights_render(s_fb, 426, 240, 85);
    EXPECT(s_fb[96 * 426 + 73] != 0xFF406080u, "WS left margin opaque pixel lit");
    EXPECT(s_fb[96 * 426 + 74] == 0xFF406080u, "WS left margin transparent pixel skipped");

    /* OOB styles at room left edge (wx < 0, cam_x = 0, native_x0 = 85 -> fb_x < 85 is OOB) */
    uint32_t oob_px[3];
    const int styles[3] = { KIRBY_OOB_STYLE_OFF, KIRBY_OOB_STYLE_FADE, KIRBY_OOB_STYLE_RAW };
    for (int i = 0; i < 3; i++) {
        setup_base_room(0x0052);
        g_ram[0x05E3] = 0x00;
        g_ram[0x05E1] = 0x0C;
        s_oob_style = styles[i];
        s_bg_opq_w = 426; /* full-width snapshot */
        s_bg_col_w = 426;
        set_entity(1, 0x01, 0x00, 0x00, 4, 96); /* cx_fb = 89, spans into OOB fb_x < 85 */
        fill_scene(426, 0xFF406080u, 1);
        kirby_emissive_lights_render(s_fb, 426, 240, 85);
        oob_px[i] = s_fb[96 * 426 + 79]; /* wx = -6 (OOB left) */
    }
    EXPECT(oob_px[0] == 0xFF406080u, "OOB_STYLE_OFF clips light at wx=0");
    EXPECT(pixel_luma(oob_px[1]) > pixel_luma(0xFF406080u) &&
           pixel_luma(oob_px[1]) < pixel_luma(oob_px[2]),
           "OOB_STYLE_FADE attenuates light between OFF and RAW");
}

int main(void) {
    test_init_disable_and_degenerate_inputs();
    test_kirby_abilities_candy_and_elemental_damage();
    test_entity_star_boss_goal_and_priority_cap();
    test_dark_room_torchlight_dark_sky_and_fadeout();
    test_bayer_dithering_world_anchor_and_edge_clipping();
    test_43_vs_169_bg_mask_alignment_and_oob_styles();

    if (g_failures != 0) {
        fprintf(stderr, "test_emissive_lights: %d failure(s) across %d test groups\n",
                g_failures, g_tests_run);
        return 1;
    }
    printf("PASS: test_emissive_lights (%d test groups passed)\n", g_tests_run);
    return 0;
}
