#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "kirby_spatial_sfx.h"
#include "apu.h"
#include "config.h"
#include "nes_runtime.h"
#include "nes_video.h"

/* Minimal runtime stubs for standalone unit testing of kirby_spatial_sfx.c */
uint8_t   g_ram[0x0800];
uint8_t   g_sram[0x2000];
uint8_t   g_ppu_nt[0x1000];
uint8_t   g_ppumask = 0x1E;
int       g_render_width = 256;
NesConfig g_nes_config;

static int   s_mirroring = 3;
static float s_apu_pan[5];
static int   s_apu_set_calls = 0;
static int   s_apu_reset_calls = 0;

int mapper_get_mirroring(void) { return s_mirroring; }

void apu_set_channel_pan(int ch, float pan) {
    if (ch >= 0 && ch < 5) {
        s_apu_pan[ch] = pan;
    }
    s_apu_set_calls++;
}

void apu_reset_channel_pans(void) {
    for (int i = 0; i < 5; i++) s_apu_pan[i] = 0.0f;
    s_apu_reset_calls++;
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

static void set_entity_x(int eslot, int16_t wx, uint8_t cls, uint8_t spawn_type) {
    g_sram[(0x6074 - 0x6000) + eslot] = (uint8_t)(wx & 0xFF);
    g_sram[(0x6086 - 0x6000) + eslot] = (uint8_t)(((uint16_t)wx >> 8) & 0xFF);
    g_sram[(0x6128 - 0x6000) + eslot] = cls;
    g_ram[0x0576 + eslot] = spawn_type;
}

static void set_camera_x(int16_t cam_x, int8_t shake_x) {
    g_ram[0xDD] = (uint8_t)(cam_x & 0xFF);
    g_ram[0xDE] = (uint8_t)(((uint16_t)cam_x >> 8) & 0xFF);
    g_ram[0x01A3] = (uint8_t)shake_x;
}

static void setup_stage(uint16_t room_id, int width_pct) {
    memset(g_ram, 0, sizeof(g_ram));
    memset(g_sram, 0, sizeof(g_sram));
    memset(&g_nes_config, 0, sizeof(g_nes_config));

    s_mirroring = 3;
    g_render_width = 256;
    g_ppumask = 0x1E;
    g_ram[0x055E] = (uint8_t)(room_id & 0xFF);
    g_ram[0x055F] = (uint8_t)((room_id >> 8) & 0xFF);
    g_ram[0x051E] = 0x00;
    g_ram[0x0180] = 0x01;
    g_sram[0x67EE - 0x6000] = 4;

    g_nes_config.stereo_sfx = 1;
    g_nes_config.stereo_sfx_width = width_pct;

    s_apu_set_calls = 0;
    s_apu_reset_calls = 0;
    kirby_spatial_sfx_init();
    /* Settle room_id tracking before triggering SFX (avoids false first-tick room-change freeze
     * due to s_last_room_id=0 in kirby_spatial_sfx_reset()). */
    kirby_spatial_sfx_post_tick();
    s_apu_set_calls = 0;
}

static void trigger_sfx_slot(int sfx_slot, uint8_t ch_mask, int eslot) {
    g_ram[0x6E] = (uint8_t)eslot;
    kirby_spatial_sfx_on_entity_loop_enter();
    kirby_spatial_sfx_pre_alloc();
    g_ram[0x0641 + sfx_slot] = 20;      /* active timer */
    g_ram[0x06D7 + sfx_slot] = ch_mask; /* hardware channel bitmask */
    g_ram[0x06DC + sfx_slot] = 5;       /* priority */
    g_ram[0x0604] |= ch_mask;           /* SFX owns channel(s) */
    kirby_spatial_sfx_on_slot_init(sfx_slot);
    kirby_spatial_sfx_post_alloc();
    kirby_spatial_sfx_on_entity_loop_exit();
}

static void test_init_config_clamping_and_disabled_mode(void) {
    g_tests_run++;

    /* Config clamping on init */
    memset(&g_nes_config, 0, sizeof(g_nes_config));
    g_nes_config.stereo_sfx = 0;
    g_nes_config.stereo_sfx_width = -25;
    s_apu_reset_calls = 0;
    kirby_spatial_sfx_init();
    EXPECT(kirby_spatial_sfx_is_enabled() == 0, "init respects stereo_sfx=0");
    EXPECT(kirby_spatial_sfx_get_width() == 0, "negative width clamped to 0");
    EXPECT(s_apu_reset_calls == 1, "init resets APU channel pans");

    g_nes_config.stereo_sfx = 1;
    g_nes_config.stereo_sfx_width = 250;
    kirby_spatial_sfx_init();
    EXPECT(kirby_spatial_sfx_is_enabled() == 1, "init respects stereo_sfx=1");
    EXPECT(kirby_spatial_sfx_get_width() == 100, "width > 100 clamped to 100");

    /* Runtime width clamping */
    kirby_spatial_sfx_set_width(-5);
    EXPECT(kirby_spatial_sfx_get_width() == 0, "set_width clamps < 0");
    kirby_spatial_sfx_set_width(140);
    EXPECT(kirby_spatial_sfx_get_width() == 100, "set_width clamps > 100");
    kirby_spatial_sfx_set_width(75);
    EXPECT(kirby_spatial_sfx_get_width() == 75, "set_width accepts 75");

    /* Disabled / mono mode: no pan writes, disabling resets active pan */
    setup_stage(0x0001, 100);
    set_camera_x(100, 0);
    set_entity_x(9, 356, 0x11, 0x05); /* full right */
    trigger_sfx_slot(0, 0x01, 9);
    kirby_spatial_sfx_post_tick();
    EXPECT(near_f(s_apu_pan[0], 1.0f, 1e-4f), "active SFX pans right before disable");

    int resets_before = s_apu_reset_calls;
    kirby_spatial_sfx_set_enabled(0);
    EXPECT(s_apu_reset_calls == resets_before + 1, "disabling calls apu_reset_channel_pans");
    EXPECT(near_f(s_apu_pan[0], 0.0f, 1e-5f), "disabling centers pan");

    /* Redundant disable is a no-op */
    kirby_spatial_sfx_set_enabled(0);
    EXPECT(s_apu_reset_calls == resets_before + 1, "redundant set_enabled(0) is no-op");

    int sets_before = s_apu_set_calls;
    kirby_spatial_sfx_post_tick();
    EXPECT(s_apu_set_calls == sets_before, "post_tick is no-op while disabled");
}

static void test_pan_calculation_width_shake_and_widescreen(void) {
    g_tests_run++;

    /* 4:3 (g_render_width=256, half_w=128), cam_x=100 => listener_x=228 */
    setup_stage(0x0010, 100);
    set_camera_x(100, 0);

    /* Center (wx=228 -> dx=0 -> 0.0) */
    set_entity_x(9, 228, 0x11, 0x01);
    trigger_sfx_slot(0, 0x01, 9);
    kirby_spatial_sfx_post_tick();
    EXPECT(near_f(s_apu_pan[0], 0.0f, 1e-4f), "center entity -> pan 0.0");

    /* Half left (wx=164 -> dx=-64 -> -0.5) */
    setup_stage(0x0010, 100);
    set_camera_x(100, 0);
    set_entity_x(9, 164, 0x11, 0x01);
    trigger_sfx_slot(0, 0x01, 9);
    kirby_spatial_sfx_post_tick();
    EXPECT(near_f(s_apu_pan[0], -0.5f, 1e-4f), "half-left entity -> pan -0.5");

    /* Full left & full right at 75% width */
    setup_stage(0x0010, 75);
    set_camera_x(100, 0);
    set_entity_x(9, 100, 0x11, 0x01);  /* dx = -128 -> -0.75 */
    set_entity_x(10, 356, 0x11, 0x02); /* dx = +128 -> +0.75 */
    trigger_sfx_slot(0, 0x01, 9);
    trigger_sfx_slot(1, 0x02, 10);
    kirby_spatial_sfx_post_tick();
    EXPECT(near_f(s_apu_pan[0], -0.75f, 1e-4f), "full left at 75% width -> -0.75");
    EXPECT(near_f(s_apu_pan[1], +0.75f, 1e-4f), "full right at 75% width -> +0.75");

    /* 0% width always yields 0.0 */
    setup_stage(0x0010, 0);
    set_camera_x(100, 0);
    set_entity_x(9, 356, 0x11, 0x01);
    trigger_sfx_slot(0, 0x01, 9);
    kirby_spatial_sfx_post_tick();
    EXPECT(near_f(s_apu_pan[0], 0.0f, 1e-4f), "0% width -> pan 0.0");

    /* Signed camera shake offset ($01A3 = -16): listener_x = 100 - 16 + 128 = 212 */
    setup_stage(0x0010, 100);
    set_camera_x(100, -16);
    set_entity_x(9, 276, 0x11, 0x01); /* dx = 276 - 212 = +64 -> +0.5 */
    trigger_sfx_slot(0, 0x01, 9);
    kirby_spatial_sfx_post_tick();
    EXPECT(near_f(s_apu_pan[0], +0.5f, 1e-4f), "signed camera shake shifts listener_x");

    /* Widescreen 16:9 (g_render_width = 426 -> half_w = 213.0f) */
    setup_stage(0x0010, 100);
    g_render_width = 426;
    set_camera_x(100, 0); /* listener_x = 228 */
    set_entity_x(9, 334, 0x11, 0x01); /* dx = 106 -> 106 / 213 ~= 0.49765 */
    trigger_sfx_slot(0, 0x01, 9);
    kirby_spatial_sfx_post_tick();
    EXPECT(near_f(s_apu_pan[0], 106.0f / 213.0f, 1e-4f), "16:9 widescreen uses half_w = g_render_width / 2");
}

static void test_clamping_extremes_and_edge_coordinates(void) {
    g_tests_run++;

    /* Just beyond viewport edge (|dx| = 200 <= 2.5 * 128 = 320): clamped to +/-1.0 * width */
    setup_stage(0x0020, 80);
    set_camera_x(500, 0); /* listener_x = 628 */
    set_entity_x(9, 428, 0x11, 0x01);  /* dx = -200 -> clamped -0.8 */
    set_entity_x(10, 948, 0x11, 0x02); /* dx = +320 (exact 2.5*half_w boundary) -> clamped +0.8 */
    trigger_sfx_slot(0, 0x01, 9);
    trigger_sfx_slot(1, 0x02, 10);
    kirby_spatial_sfx_post_tick();
    EXPECT(near_f(s_apu_pan[0], -0.8f, 1e-4f), "beyond-left edge clamped to -width");
    EXPECT(near_f(s_apu_pan[1], +0.8f, 1e-4f), "exact 2.5*half_w boundary clamped to +width");

    /* Beyond 2.5*half_w (dx = +321) and int16_t extremes (-32768, +32767): centered to 0.0 */
    setup_stage(0x0020, 100);
    set_camera_x(500, 0);
    set_entity_x(9,  949,    0x11, 0x01); /* dx = +321 > 320 */
    set_entity_x(10, -32768, 0x11, 0x02); /* INT16_MIN */
    set_entity_x(11, 32767,  0x11, 0x03); /* INT16_MAX */
    trigger_sfx_slot(0, 0x01, 9);
    trigger_sfx_slot(1, 0x02, 10);
    trigger_sfx_slot(2, 0x04, 11);
    kirby_spatial_sfx_post_tick();
    EXPECT(near_f(s_apu_pan[0], 0.0f, 1e-4f), "dx=321 (> 2.5*half_w) falls back to center 0.0");
    EXPECT(near_f(s_apu_pan[1], 0.0f, 1e-4f), "INT16_MIN world_x safely centers to 0.0");
    EXPECT(near_f(s_apu_pan[2], 0.0f, 1e-4f), "INT16_MAX world_x safely centers to 0.0");

    /* Negative camera coordinate (cam_x = -32 -> listener_x = 96) */
    setup_stage(0x0020, 100);
    set_camera_x(-32, 0);
    set_entity_x(9, -32, 0x11, 0x01); /* dx = -128 -> -1.0 */
    trigger_sfx_slot(0, 0x01, 9);
    kirby_spatial_sfx_post_tick();
    EXPECT(near_f(s_apu_pan[0], -1.0f, 1e-4f), "negative cam_x / entity_x pans accurately");
}

static void test_alloc_fallback_and_entity_loop_nesting(void) {
    g_tests_run++;

    /* Fallback diff allocation path (no kirby_spatial_sfx_on_slot_init call) */
    setup_stage(0x0030, 100);
    set_camera_x(0, 0); /* listener_x = 128 */
    set_entity_x(11, 256, 0x11, 0x07); /* dx = +128 -> +1.0 */
    g_ram[0x6E] = 11;
    kirby_spatial_sfx_on_entity_loop_enter();
    kirby_spatial_sfx_on_entity_loop_enter(); /* nested depth = 2 */
    kirby_spatial_sfx_on_entity_loop_exit();  /* depth = 1 -> still inside loop! */
    kirby_spatial_sfx_pre_alloc();
    g_ram[0x0641 + 2] = 15;   /* slot 2 timer transitions 0 -> 15 */
    g_ram[0x06D7 + 2] = 0x08; /* Noise channel (bit 3) */
    g_ram[0x0604] = 0x08;
    /* Pass invalid slot indices to on_slot_init (must be ignored, keeping fallback active) */
    kirby_spatial_sfx_on_slot_init(-1);
    kirby_spatial_sfx_on_slot_init(5);
    kirby_spatial_sfx_post_alloc();
    kirby_spatial_sfx_on_entity_loop_exit(); /* depth = 0 */
    kirby_spatial_sfx_on_entity_loop_exit(); /* extra exit must not underflow */

    kirby_spatial_sfx_post_tick();
    EXPECT(near_f(s_apu_pan[3], +1.0f, 1e-4f), "fallback diff + nested entity loop pans channel 3 right");

    /* Allocation outside entity loop (depth == 0) binds to slot 0 (camera) */
    setup_stage(0x0030, 100);
    set_camera_x(0, 0); /* listener_x = 128 */
    set_entity_x(0, 0, 0x00, 0x00);    /* slot 0 at x=0 -> dx=-128 -> -1.0 */
    set_entity_x(9, 256, 0x11, 0x01);  /* slot 9 at x=256 */
    g_ram[0x6E] = 9;
    kirby_spatial_sfx_pre_alloc();
    g_ram[0x0641 + 0] = 10;
    g_ram[0x06D7 + 0] = 0x01;
    g_ram[0x0604] = 0x01;
    kirby_spatial_sfx_on_slot_init(0);
    kirby_spatial_sfx_post_alloc();
    kirby_spatial_sfx_post_tick();
    EXPECT(near_f(s_apu_pan[0], -1.0f, 1e-4f), "outside entity loop falls back to entity slot 0");

    /* Out-of-range g_ram[0x6E] >= 0x12 inside entity loop also falls back to slot 0 */
    setup_stage(0x0030, 100);
    set_camera_x(0, 0);
    set_entity_x(0, 192, 0x00, 0x00); /* dx = +64 -> +0.5 */
    trigger_sfx_slot(0, 0x01, 0x20);
    kirby_spatial_sfx_post_tick();
    EXPECT(near_f(s_apu_pan[0], +0.5f, 1e-4f), "invalid g_ram[0x6E] >= 0x12 falls back to slot 0");
}

static void test_slew_rates_music_return_and_leave_stage(void) {
    g_tests_run++;

    setup_stage(0x0040, 100);
    set_camera_x(0, 0); /* listener_x = 128 */
    set_entity_x(9, 256, 0x11, 0x01); /* target = +1.0 */
    trigger_sfx_slot(0, 0x01, 9);

    /* Tick 1: fresh idle channel snaps immediately to +1.0 */
    kirby_spatial_sfx_post_tick();
    EXPECT(near_f(s_apu_pan[0], 1.0f, 1e-4f), "idle channel snaps immediately on attack");

    /* Move entity to center (wx=128 -> target=0.0): ongoing slew = 0.45 -> pan = 1.0 + (0-1)*0.45 = 0.55 */
    set_entity_x(9, 128, 0x11, 0x01);
    kirby_spatial_sfx_post_tick();
    EXPECT(near_f(s_apu_pan[0], 0.55f, 1e-4f), "ongoing movement slews at 0.45");

    /* Release channel back to music (g_ram[0x0604] = 0): decays by 0.65 -> 0.55 * 0.65 = 0.3575 */
    g_ram[0x0604] = 0x00;
    kirby_spatial_sfx_post_tick();
    EXPECT(near_f(s_apu_pan[0], 0.55f * 0.65f, 1e-4f), "release to music decays by 0.65");

    /* Re-acquire non-idle channel (|pan| >= 0.05) toward -1.0 -> 0.80 slew rate */
    float p_before = s_apu_pan[0];
    set_entity_x(9, 0, 0x11, 0x01); /* target = -1.0 */
    g_ram[0x0604] = 0x01;
    kirby_spatial_sfx_post_tick();
    float expected_reacq = p_before + (-1.0f - p_before) * 0.80f;
    EXPECT(near_f(s_apu_pan[0], expected_reacq, 1e-4f), "non-idle re-acquisition slews at 0.80");

    /* Leave stage (pause): pan decays smoothly to 0.0 */
    g_ram[0x051E] = 0x07;
    float p_pause_start = s_apu_pan[0];
    kirby_spatial_sfx_post_tick();
    EXPECT(near_f(s_apu_pan[0], p_pause_start * 0.65f, 1e-4f), "leaving stage decays pan by 0.65");
    for (int i = 0; i < 30; i++) kirby_spatial_sfx_post_tick();
    EXPECT(near_f(s_apu_pan[0], 0.0f, 1e-6f), "leaving stage converges to exact 0.0");
}

static void test_entity_freeze_on_despawn_reuse_and_room_change(void) {
    g_tests_run++;

    /* 1. Despawn ($6128+es |= 0x80) freezes last_world_x */
    setup_stage(0x0050, 100);
    set_camera_x(0, 0);
    set_entity_x(9, 256, 0x11, 0x0A); /* +1.0 */
    trigger_sfx_slot(0, 0x01, 9);
    kirby_spatial_sfx_post_tick();
    EXPECT(near_f(s_apu_pan[0], 1.0f, 1e-4f), "initial enemy pan == +1.0");

    /* Mark slot 9 inactive and move its stale X to 0 -> pan must stay frozen at +1.0 */
    set_entity_x(9, 0, 0x80, 0x0A);
    kirby_spatial_sfx_post_tick();
    EXPECT(near_f(s_apu_pan[0], 1.0f, 1e-4f), "despawned enemy freezes SFX pan at last_world_x");

    /* 2. Slot reuse ($0576+es changes) also freezes last_world_x */
    setup_stage(0x0051, 100);
    set_camera_x(0, 0);
    set_entity_x(10, 0, 0x11, 0x0B); /* -1.0 */
    trigger_sfx_slot(1, 0x02, 10);
    kirby_spatial_sfx_post_tick();
    EXPECT(near_f(s_apu_pan[1], -1.0f, 1e-4f), "initial slot 10 pan == -1.0");
    set_entity_x(10, 256, 0x12, 0x0C); /* Different spawn type in same slot */
    kirby_spatial_sfx_post_tick();
    EXPECT(near_f(s_apu_pan[1], -1.0f, 1e-4f), "reused entity slot freezes SFX pan");

    /* 3. Room transition: enemy SFX (es >= 2) freezes, Kirby SFX (es == 1) keeps tracking live */
    setup_stage(0x0052, 100);
    set_camera_x(0, 0);
    set_entity_x(1, 256, 0x01, 0x00); /* Kirby at +1.0 */
    set_entity_x(9, 0,   0x11, 0x05); /* Enemy at -1.0 */
    trigger_sfx_slot(0, 0x01, 1);
    trigger_sfx_slot(1, 0x02, 9);
    kirby_spatial_sfx_post_tick();
    EXPECT(near_f(s_apu_pan[0], +1.0f, 1e-4f) && near_f(s_apu_pan[1], -1.0f, 1e-4f),
           "both Kirby and enemy pans initialized");

    /* Change room ID and move both entities to opposite sides */
    g_ram[0x055E] = 0x53;
    set_entity_x(1, 0,   0x01, 0x00); /* Kirby moved to -1.0 */
    set_entity_x(9, 256, 0x11, 0x05); /* Enemy moved to +1.0 */
    kirby_spatial_sfx_post_tick();
    EXPECT(s_apu_pan[0] < 0.5f, "Kirby SFX keeps tracking live across room transition");
    EXPECT(near_f(s_apu_pan[1], -1.0f, 1e-4f), "enemy SFX frozen across room transition");
}

int main(void) {
    test_init_config_clamping_and_disabled_mode();
    test_pan_calculation_width_shake_and_widescreen();
    test_clamping_extremes_and_edge_coordinates();
    test_alloc_fallback_and_entity_loop_nesting();
    test_slew_rates_music_return_and_leave_stage();
    test_entity_freeze_on_despawn_reuse_and_room_change();

    if (g_failures != 0) {
        fprintf(stderr, "test_spatial_sfx: %d failure(s) across %d test groups\n",
                g_failures, g_tests_run);
        return 1;
    }
    printf("PASS: test_spatial_sfx (%d test groups passed)\n", g_tests_run);
    return 0;
}
