/*
 * test_jump_assist.c — comprehensive standalone unit tests for kirby_jump_assist.c.
 *
 * Covers Coyote Time window counting & expiry, Frame-0 vs mid-air Coyote Jump,
 * Jump Buffer queuing, refresh, expiry & native consumption, JB/CT interaction,
 * water/spike/slope/multi-screen proximity lookahead, transitions between
 * ground/air/swim/door/pause/death/demo/savestate states, disabled & boundary
 * values, interp PC hooks, telemetry stats, and deterministic state blob output.
 *
 * Zero SDL2 / ROM dependency.
 */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "kirby_jump_assist.h"
#include "nes_runtime.h"

/* ---- Runtime stubs ---- */
extern int g_game_interp_pc_hook_enabled;
CPU6502State g_cpu;
uint8_t  g_ram[0x0800];
uint8_t  g_sram[0x2000];
uint8_t  g_ppu_nt[0x1000];
uint8_t  g_ppumask = 0x1E;
uint64_t g_frame_count = 100;
int      g_mmc3_win_bank8k[4] = { 0x21, 0x14, 0x3E, 0x3F };
uint16_t g_rts_target = 0;
uint16_t g_rti_target = 0;
uint16_t g_rti_source = 0;
int      g_rti_bank = -1;

static int s_mock_mirroring = 3;
static int s_dispatch_calls = 0;
static int s_dispatch_return = 1;
static int s_dispatch_reenter_transition = 0;
static uint16_t s_last_dispatch_addr = 0;
static uint8_t  s_last_dispatch_x = 0;

int mapper_get_mirroring(void) {
    return s_mock_mirroring;
}

int nes_dispatch_call(uint16_t addr, int bank) {
    (void)bank;
    s_dispatch_calls++;
    s_last_dispatch_addr = addr;
    s_last_dispatch_x = g_cpu.X;
    if (s_dispatch_reenter_transition) {
        /* Simulate $8CEE re-entering the transition hook; must be suppressed. */
        uint8_t dummy = 0x0B;
        kirby_jump_assist_on_state_transition(&dummy);
    }
    return s_dispatch_return;
}

/* ---- Test harness ---- */
static int s_checks = 0;
static int s_fails = 0;

#define CHECK(cond, msg) do { \
    s_checks++; \
    if (!(cond)) { \
        fprintf(stderr, "FAIL [%s:%d]: %s\n", __FILE__, __LINE__, (msg)); \
        s_fails++; \
    } \
} while (0)

static void reset_world(void) {
    memset(&g_cpu, 0, sizeof(g_cpu));
    g_cpu.S = 0xF0;
    memset(g_ram, 0, sizeof(g_ram));
    memset(g_sram, 0, sizeof(g_sram));
    memset(g_ppu_nt, 0, sizeof(g_ppu_nt));
    g_ppumask = 0x1E;
    g_frame_count = 100;
    g_mmc3_win_bank8k[0] = 0x21;
    s_mock_mirroring = 3;
    s_dispatch_calls = 0;
    s_dispatch_return = 1;
    s_dispatch_reenter_transition = 0;
    s_last_dispatch_addr = 0;
    s_last_dispatch_x = 0;

    /* Active 2x2 room layout by default (2 screens wide, 4 total screens) */
    g_ram[0x6E] = 1;       /* Kirby entity slot */
    g_ram[0x0180] = 0x04;  /* Active stage IRQ mode */
    g_ram[0x051E] = 0x00;  /* bg_mode 0, unpaused */
    g_ram[0x055E] = 0x01;
    g_ram[0x055F] = 0x00;  /* valid room */
    g_sram[0x67EE - 0x6000] = 1; /* num_screens = 1 */
    g_sram[0x67ED - 0x6000] = 1; /* total_screens = 1 */
    g_sram[0x67F6 - 0x6000] = 0; /* map[0] -> sid 0 */

    /* Metatile property table ($7F00):
     *   meta 0 -> prop 0x00 (col 0x20: air)
     *   meta 1 -> prop 0x0D (col 0x02: solid)
     *   meta 2 -> prop 0x22 (col 0x01: thin platform)
     *   meta 3 -> prop 0x79 (col 0x0D: spikes/hazard)
     *   meta 4 -> prop 0x30 (col 0xA0: water, bit 7 set)
     *   meta 5 -> prop 0x10 (col 0x05: dry slope)
     */
    g_sram[(0x7F00 - 0x6000) + 0] = 0x00;
    g_sram[(0x7F00 - 0x6000) + 1] = 0x0D;
    g_sram[(0x7F00 - 0x6000) + 2] = 0x22;
    g_sram[(0x7F00 - 0x6000) + 3] = 0x79;
    g_sram[(0x7F00 - 0x6000) + 4] = 0x30;
    g_sram[(0x7F00 - 0x6000) + 5] = 0x10;

    kirby_jump_assist_init();
    kirby_jump_assist_set_jump_buffer_frames(0);
    kirby_jump_assist_set_coyote_time_frames(0);
    kirby_jump_assist_set_hover_button_mode(KIRBY_HOVER_BUTTON_UP);
    kirby_jump_assist_on_live_input();
}

static void set_kirby_pos(int16_t kx, int16_t ky) {
    g_sram[(0x6074 - 0x6000) + 1] = (uint8_t)(kx & 0xFF);
    g_sram[(0x6086 - 0x6000) + 1] = (uint8_t)((kx >> 8) & 0xFF);
    g_sram[(0x6098 - 0x6000) + 1] = (uint8_t)(ky & 0xFF);
    g_sram[(0x60AA - 0x6000) + 1] = (uint8_t)((ky >> 8) & 0xFF);
}

static void set_screen_tile(int sid, int mc, int mr, uint8_t meta_id) {
    g_sram[(0x68C8 - 0x6000) + sid * 192 + mr * 16 + mc] = meta_id;
}

static void advance_frame(void) {
    g_frame_count++;
}

/* 1. Disabled/boundary values, clamping, and interp PC hook gate */
static void test_config_boundaries_and_gate(void) {
    reset_world();

    CHECK(kirby_jump_assist_get_jump_buffer_frames() == 0, "JB default 0");
    CHECK(kirby_jump_assist_get_coyote_time_frames() == 0, "CT default 0");
    CHECK(kirby_jump_assist_get_hover_button_mode() == KIRBY_HOVER_BUTTON_UP, "Hover default UP");
    CHECK(g_game_interp_pc_hook_enabled == 0, "interp hook gate off when all disabled");

    /* Clamping */
    kirby_jump_assist_set_jump_buffer_frames(-5);
    CHECK(kirby_jump_assist_get_jump_buffer_frames() == 0, "JB clamps negative to 0");
    kirby_jump_assist_set_jump_buffer_frames(99);
    CHECK(kirby_jump_assist_get_jump_buffer_frames() == 15, "JB clamps >15 to 15");
    CHECK(g_game_interp_pc_hook_enabled == 1, "JB > 0 enables interp hook gate");

    kirby_jump_assist_set_jump_buffer_frames(0);
    CHECK(g_game_interp_pc_hook_enabled == 0, "JB back to 0 disables interp hook gate");

    kirby_jump_assist_set_coyote_time_frames(-1);
    CHECK(kirby_jump_assist_get_coyote_time_frames() == 0, "CT clamps negative to 0");
    kirby_jump_assist_set_coyote_time_frames(42);
    CHECK(kirby_jump_assist_get_coyote_time_frames() == 15, "CT clamps >15 to 15");
    CHECK(g_game_interp_pc_hook_enabled == 1, "CT > 0 enables interp hook gate");

    kirby_jump_assist_set_coyote_time_frames(0);
    kirby_jump_assist_set_hover_button_mode(-3);
    CHECK(kirby_jump_assist_get_hover_button_mode() == KIRBY_HOVER_BUTTON_UP, "Hover clamps <0 to UP");
    kirby_jump_assist_set_hover_button_mode(99);
    CHECK(kirby_jump_assist_get_hover_button_mode() == KIRBY_HOVER_BUTTON_JUMP, "Hover clamps >2 to JUMP");
    CHECK(g_game_interp_pc_hook_enabled == 1, "Hover != UP enables interp hook gate");

    /* Setting JB=0 disarms an already armed jump buffer */
    reset_world();
    kirby_jump_assist_set_jump_buffer_frames(6);
    g_ram[0x05E1] = 0x05;
    g_ram[0xE7] = 0x80;
    kirby_jump_assist_post_script();
    kirby_jump_assist_set_jump_buffer_frames(0);
    g_ram[0x05E1] = 0x00;
    CHECK(kirby_jump_assist_consume_jump_buffer() == 0, "setting JB=0 disarms pending JB");

    /* Setting CT=0 disarms an already armed coyote timer */
    reset_world();
    kirby_jump_assist_set_coyote_time_frames(6);
    g_ram[0x05E1] = 0x01;
    uint8_t st = 0x0B;
    kirby_jump_assist_on_state_transition(&st);
    kirby_jump_assist_set_coyote_time_frames(0);
    g_ram[0x05E1] = 0x05;
    g_ram[0xE7] = 0x80;
    CHECK(kirby_jump_assist_post_script() == 0 && s_dispatch_calls == 0, "setting CT=0 disarms pending CT");
}

/* 2. Coyote Time: all 8 dry fall groups, Frame-0 vs armed, exact window counting & expiry */
static void test_coyote_time_window_and_expiry(void) {
    static const uint8_t dry_falls[8] = { 0x0B, 0x27, 0x56, 0x69, 0x85, 0xA0, 0xBC, 0xD7 };

    /* 2a. Frame-0 Coyote rewrite for all 8 Kirby ability/state groups */
    reset_world();
    kirby_jump_assist_set_coyote_time_frames(6);
    for (int i = 0; i < 8; i++) {
        g_ram[0x05E1] = (uint8_t)(i & 3); /* jump-capable grounded posture 0..3 */
        g_ram[0xE7] = 0x80;               /* A pressed on exact ledge-off frame */
        uint8_t st = dry_falls[i];
        kirby_jump_assist_on_state_transition(&st);
        CHECK(st == (uint8_t)(dry_falls[i] - 2), "Frame-0 coyote rewrites dry fall to jump (target-2)");
    }
    uint32_t jb_t = 0, ct0_t = 0, cta_t = 0;
    kirby_jump_assist_get_stats(&jb_t, &ct0_t, &cta_t);
    CHECK(ct0_t == 8 && cta_t == 0 && jb_t == 0, "Frame-0 coyote counter incremented 8 times");

    /* 2b. Grounded posture 0x06/0x07 (non-jump-capable) does NOT Frame-0 rewrite, arms CT instead */
    reset_world();
    kirby_jump_assist_set_coyote_time_frames(4);
    g_ram[0x05E1] = 0x06;
    g_ram[0xE7] = 0x80;
    uint8_t st = 0x0B;
    kirby_jump_assist_on_state_transition(&st);
    CHECK(st == 0x0B, "posture 0x06 does not Frame-0 rewrite, arms coyote");
    /* Next frame in fall posture 0x05 triggers COYOTE_AIR */
    advance_frame();
    g_ram[0x05E1] = 0x05;
    g_ram[0x05BE] = 1;
    CHECK(kirby_jump_assist_post_script() == 1 && s_dispatch_calls == 1 && s_last_dispatch_x == 0x09,
          "armed CT from posture 0x06 triggers COYOTE_AIR in fall");

    /* 2c. Exact Coyote window boundary: CT=4 -> tick +4 triggers, tick +5 expires */
    for (int wait_ticks = 1; wait_ticks <= 5; wait_ticks++) {
        reset_world();
        kirby_jump_assist_set_coyote_time_frames(4);
        /* Arm CT at tick 0 */
        g_ram[0x05E1] = 0x01;
        g_ram[0xE7] = 0x00;
        st = 0x27; /* Group 2 fall -> jump 0x25 */
        kirby_jump_assist_on_state_transition(&st);

        g_ram[0x05E1] = 0x05;
        g_ram[0x05BE] = 2; /* falling downward */
        for (int t = 1; t < wait_ticks; t++) {
            advance_frame();
            g_ram[0xE7] = 0x00;
            CHECK(kirby_jump_assist_post_script() == 0, "no trigger before A press");
        }
        advance_frame();
        g_ram[0xE7] = 0x80;
        uint8_t saved_s = g_cpu.S;
        s_dispatch_reenter_transition = 1;
        int fired = kirby_jump_assist_post_script();
        if (wait_ticks <= 4) {
            CHECK(fired == 1 && s_dispatch_calls == 1 && s_last_dispatch_addr == 0x8CEE &&
                  s_last_dispatch_x == 0x25 && g_cpu.S == saved_s && g_cpu.X == 1,
                  "CT triggers inside window (<= 4 ticks) and restores stack/X");
        } else {
            CHECK(fired == 0 && s_dispatch_calls == 0, "CT expires strictly past window (tick 5 > 4)");
        }
    }

    /* 2d. Bank guard, upward vy cancel, failed dispatch stack cleanup */
    reset_world();
    kirby_jump_assist_set_coyote_time_frames(6);
    g_ram[0x05E1] = 0x01;
    st = 0x0B;
    kirby_jump_assist_on_state_transition(&st);
    advance_frame();
    g_ram[0x05E1] = 0x05;
    g_ram[0x05BE] = 1;
    g_ram[0xE7] = 0x80;
    g_mmc3_win_bank8k[0] = 0x10; /* wrong bank */
    CHECK(kirby_jump_assist_post_script() == 0 && s_dispatch_calls == 0, "CT skips dispatch when bank != 0x21");

    /* Restore bank 0x21 and test failed dispatch return 0 -> stack still restored */
    g_mmc3_win_bank8k[0] = 0x21;
    s_dispatch_return = 0;
    uint8_t sp_before = g_cpu.S;
    advance_frame();
    CHECK(kirby_jump_assist_post_script() == 1 && s_dispatch_calls == 1 && g_cpu.S == sp_before,
          "CT restores S cleanly even if nes_dispatch_call returns 0");

    /* Upward velocity (vy < 0) cancels CT */
    reset_world();
    kirby_jump_assist_set_coyote_time_frames(6);
    g_ram[0x05E1] = 0x01;
    st = 0x0B;
    kirby_jump_assist_on_state_transition(&st);
    advance_frame();
    g_ram[0x05E1] = 0x05;
    g_ram[0x05BE] = (uint8_t)-2; /* ascending */
    g_ram[0xE7] = 0x00;
    kirby_jump_assist_post_script(); /* cancels CT */
    advance_frame();
    g_ram[0x05BE] = 2;
    g_ram[0xE7] = 0x80;
    CHECK(kirby_jump_assist_post_script() == 0 && s_dispatch_calls == 0, "negative vy disarms CT permanently");

    /* Landing transition cancels CT */
    reset_world();
    kirby_jump_assist_set_coyote_time_frames(6);
    g_ram[0x05E1] = 0x01;
    st = 0x0B;
    kirby_jump_assist_on_state_transition(&st);
    uint8_t land = 0x02;
    kirby_jump_assist_on_state_transition(&land);
    advance_frame();
    g_ram[0x05E1] = 0x05;
    g_ram[0x05BE] = 1;
    g_ram[0xE7] = 0x80;
    CHECK(kirby_jump_assist_post_script() == 0 && s_dispatch_calls == 0, "landing state transition disarms CT");
}

/* 3. Jump Buffer queuing, refresh, expiry, native consumption, and JB+CT synergy */
static void test_jump_buffer_lifecycle(void) {
    /* 3a. Exact JB window boundary: JB=5 -> ticks 0..5 consume, tick 6 expires */
    for (int wait_ticks = 0; wait_ticks <= 6; wait_ticks++) {
        reset_world();
        kirby_jump_assist_set_jump_buffer_frames(5);

        /* Arm JB while falling */
        g_ram[0x05E1] = 0x05;
        g_ram[0xE7] = 0x80;
        kirby_jump_assist_post_script();

        /* Wait wait_ticks more frames without pressing A */
        g_ram[0xE7] = 0x00;
        for (int t = 0; t < wait_ticks; t++) {
            advance_frame();
            kirby_jump_assist_post_script();
        }

        /* Land (posture 0x00) and attempt consumption */
        g_ram[0x05E1] = 0x00;
        int consumed = kirby_jump_assist_consume_jump_buffer();
        if (wait_ticks <= 5) {
            CHECK(consumed == 1, "JB consumes within window (<= 5 ticks)");
            CHECK(kirby_jump_assist_consume_jump_buffer() == 0, "JB consumed only once");
        } else {
            CHECK(consumed == 0, "JB expires strictly past window (tick 6 > 5)");
        }
    }

    /* 3b. Re-pressing A refreshes JB tick */
    reset_world();
    kirby_jump_assist_set_jump_buffer_frames(3);
    g_ram[0x05E1] = 0x05;
    g_ram[0xE7] = 0x80;
    kirby_jump_assist_post_script(); /* tick 1 */
    g_ram[0xE7] = 0x00;
    advance_frame(); kirby_jump_assist_post_script(); /* tick 2 */
    advance_frame(); kirby_jump_assist_post_script(); /* tick 3 */
    g_ram[0xE7] = 0x80;
    advance_frame(); kirby_jump_assist_post_script(); /* tick 4: refreshes jb_tick = 4 */
    g_ram[0xE7] = 0x00;
    advance_frame(); kirby_jump_assist_post_script(); /* tick 5 */
    advance_frame(); kirby_jump_assist_post_script(); /* tick 6 (6-4 = 2 <= 3) */
    g_ram[0x05E1] = 0x02;
    CHECK(kirby_jump_assist_consume_jump_buffer() == 1, "re-pressing A refreshes JB window");

    /* 3c. Native $8AE8 interp PC hook consumes JB -> redirects to $8AF0 without mutating g_ram[0xE7] */
    reset_world();
    kirby_jump_assist_set_jump_buffer_frames(6);
    g_ram[0x05E1] = 0x04;
    g_ram[0xE7] = 0x80;
    kirby_jump_assist_post_script();
    advance_frame();
    g_ram[0x05E1] = 0x00;
    g_ram[0xE7] = 0x00;
    uint16_t pc = 0x8AE8;
    CHECK(kirby_jump_assist_on_interp_pc(&pc) == 1 && pc == 0x8AF0 &&
          g_cpu.A == 0x80 && g_cpu.N == 1 && g_cpu.Z == 0 && g_ram[0xE7] == 0x00,
          "$8AE8 interp hook consumes JB -> $8AF0 with A=0x80, N=1, Z=0 without mutating $E7");
    /* Second call on $8AE8 returns 0 because JB already consumed */
    pc = 0x8AE8;
    CHECK(kirby_jump_assist_on_interp_pc(&pc) == 0 && pc == 0x8AE8, "$8AE8 returns 0 after JB consumed");

    /* 3d. Disallowed state (e.g. 0x30) does NOT arm JB */
    reset_world();
    kirby_jump_assist_set_jump_buffer_frames(6);
    uint8_t other = 0x30;
    kirby_jump_assist_on_state_transition(&other);
    g_ram[0x05E1] = 0x05;
    g_ram[0xE7] = 0x80;
    kirby_jump_assist_post_script();
    g_ram[0x05E1] = 0x00;
    CHECK(kirby_jump_assist_consume_jump_buffer() == 0, "non-air/land state 0x30 does not arm JB");

    /* 3e. JB + CT synergy: armed JB triggers Frame-0 jump even when CT==0 */
    reset_world();
    kirby_jump_assist_set_jump_buffer_frames(6);
    kirby_jump_assist_set_coyote_time_frames(0);
    g_ram[0x05E1] = 0x05;
    g_ram[0xE7] = 0x80;
    kirby_jump_assist_post_script(); /* arms JB */
    g_ram[0x05E1] = 0x01;
    g_ram[0xE7] = 0x00;
    uint8_t st = 0x0B;
    kirby_jump_assist_on_state_transition(&st);
    CHECK(st == 0x09, "armed JB triggers Frame-0 ledge jump even with CT=0");

    /* 3f. JB + CT synergy: armed JB triggers COYOTE_AIR without fresh A press */
    reset_world();
    kirby_jump_assist_set_jump_buffer_frames(6);
    kirby_jump_assist_set_coyote_time_frames(6);
    g_ram[0x05E1] = 0x05;
    g_ram[0xE7] = 0x80;
    kirby_jump_assist_post_script(); /* arms JB */
    g_ram[0x05E1] = 0x06; /* non-jump-capable grounded -> arms CT without Frame-0 rewrite */
    g_ram[0xE7] = 0x00;
    st = 0x0B;
    kirby_jump_assist_on_state_transition(&st);
    CHECK(st == 0x0B, "posture 0x06 arms CT while JB remains armed");
    advance_frame();
    g_ram[0x05E1] = 0x05;
    g_ram[0x05BE] = 1;
    g_ram[0xE7] = 0x00; /* NO fresh A press */
    CHECK(kirby_jump_assist_post_script() == 1 && s_dispatch_calls == 1 && s_last_dispatch_x == 0x09,
          "armed JB fires COYOTE_AIR without fresh A press");

    /* 3g. Airborne cancel mask: Up cancels in UP/BOTH mode, does NOT cancel in JUMP mode; B cancels in all modes */
    reset_world();
    kirby_jump_assist_set_jump_buffer_frames(6);
    kirby_jump_assist_set_hover_button_mode(KIRBY_HOVER_BUTTON_BOTH);
    g_ram[0x05E1] = 0x05;
    g_ram[0xE7] = 0x80;
    kirby_jump_assist_post_script();
    advance_frame();
    g_ram[0xE7] = 0x08; /* Up */
    kirby_jump_assist_post_script();
    g_ram[0x05E1] = 0x00;
    CHECK(kirby_jump_assist_consume_jump_buffer() == 0, "airborne Up cancels JB in BOTH mode");

    reset_world();
    kirby_jump_assist_set_jump_buffer_frames(6);
    kirby_jump_assist_set_hover_button_mode(KIRBY_HOVER_BUTTON_JUMP);
    g_ram[0x05E1] = 0x05;
    g_ram[0xE7] = 0x80;
    kirby_jump_assist_post_script();
    advance_frame();
    g_ram[0xE7] = 0x08; /* Up does NOT cancel in JUMP mode */
    kirby_jump_assist_post_script();
    g_ram[0x05E1] = 0x00;
    CHECK(kirby_jump_assist_consume_jump_buffer() == 1, "airborne Up preserves JB in JUMP mode");

    /* B cancels in JUMP mode */
    g_ram[0x05E1] = 0x05;
    g_ram[0xE7] = 0x80;
    advance_frame(); kirby_jump_assist_post_script();
    g_ram[0xE7] = 0x40; /* B */
    advance_frame(); kirby_jump_assist_post_script();
    g_ram[0x05E1] = 0x00;
    CHECK(kirby_jump_assist_consume_jump_buffer() == 0, "airborne B cancels JB in JUMP mode");

    /* Inflate-start & crouch/slide state transitions cancel JB */
    static const uint8_t cancel_states[] = { 0x12, 0x2E, 0x72, 0x8D, 0xA9, 0xC6, 0x0F, 0x10, 0x2B, 0x2C, 0xC2, 0xC3 };
    for (size_t i = 0; i < sizeof(cancel_states); i++) {
        reset_world();
        kirby_jump_assist_set_jump_buffer_frames(6);
        g_ram[0x05E1] = 0x05;
        g_ram[0xE7] = 0x80;
        kirby_jump_assist_post_script();
        uint8_t cs = cancel_states[i];
        kirby_jump_assist_on_state_transition(&cs);
        g_ram[0x05E1] = 0x00;
        CHECK(kirby_jump_assist_consume_jump_buffer() == 0, "inflate/crouch/slide transition cancels JB");
    }
}

/* 4. Water/spike/slope/multi-screen proximity lookahead */
static void test_hazard_and_multiscreen_proximity(void) {
    reset_world();
    kirby_jump_assist_set_jump_buffer_frames(6);
    kirby_jump_assist_set_hover_button_mode(KIRBY_HOVER_BUTTON_JUMP);

    /* Multi-screen 2x2 room with bg_mode = 2 (shifts map_index by +num_screens = +2):
     *   num_screens = 2, total_screens = 4
     *   row 0, col 1 -> base_idx = 1 -> map_index = 1 + 2 = 3 -> sid = 2
     *   row 1, col 1 -> base_idx = 3 -> map_index = 3 + 2 = 5 -> sid = 3
     */
    g_ram[0x051E] = 2; /* bg_mode = 2 */
    g_sram[0x67EE - 0x6000] = 2; /* num_screens = 2 */
    g_sram[0x67ED - 0x6000] = 4; /* total_screens = 4 */
    g_sram[(0x67F6 - 0x6000) + 3] = 2; /* sid 2 for row 0, col 1 */
    g_sram[(0x67F6 - 0x6000) + 5] = 3; /* sid 3 for row 1, col 1 */

    /* Place Kirby in screen col 1, screen row 1: wx = 256 + 64 = 320, wy = 192 + 80 = 272 -> feet_y = 279.
     * Local row 6 in sid 3 is local_wy = 96..111 (wy = 288..303, 9px below feet).
     * Local col 4 is wx = 320..335; left foot wx-6 = 314 is col 3! */
    set_kirby_pos(320, 272);
    g_ram[0x05E1] = 0x05;
    g_ram[0x05BE] = 2; /* lookahead = clamp(12, 8, 16) = 12px */
    g_ram[0xE6] = 0x80;
    g_ram[0xE7] = 0x80;

    uint8_t a = 0;
    /* Slope tile at (sid=3, mc=4, mr=6) -> safe landable ground -> hover suppressed for JB! */
    set_screen_tile(3, 4, 6, 5); /* slope */
    CHECK(kirby_jump_assist_eval_inflate_input(&a) == 0, "slope in multi-screen bg_mode>=2 suppresses hover for JB");
    uint32_t ha = 0, hjb = 0;
    kirby_jump_assist_get_hover_stats(&ha, &hjb);
    CHECK(hjb == 1 && ha == 0, "hover_jb_suppressions telemetry incremented");

    /* Add spikes under LEFT foot (mc=3, mr=6) while center/right still over slope -> emergency hover allowed! */
    set_screen_tile(3, 3, 6, 3); /* spikes */
    CHECK(kirby_jump_assist_eval_inflate_input(&a) == 1 && a == 0x80,
          "spikes under left foot (-6px) override solid ground under center -> emergency hover allowed");

    /* Replace spikes with water under left foot -> emergency hover allowed! */
    set_screen_tile(3, 3, 6, 4); /* water */
    CHECK(kirby_jump_assist_eval_inflate_input(&a) == 1 && a == 0x80,
          "water under left foot (-6px) overrides solid ground -> hover allowed");

    /* Clear left foot hazard, test right foot (+6px -> mc=5 when kx=334) over spikes */
    set_screen_tile(3, 3, 6, 0);
    set_kirby_pos(334, 272); /* center=334 (mc=4 slope), right foot=340 (mc=5 spikes) */
    set_screen_tile(3, 5, 6, 3);
    CHECK(kirby_jump_assist_eval_inflate_input(&a) == 1 && a == 0x80,
          "spikes under right foot (+6px) allow emergency hover");

    /* Pause screen ($051E == 0x07) makes room inactive -> no proximity suppression */
    set_screen_tile(3, 5, 6, 0);
    set_kirby_pos(320, 272);
    g_ram[0x051E] = 0x07; /* paused */
    CHECK(kirby_jump_assist_eval_inflate_input(&a) == 1, "paused room disables JB ground proximity suppression");

    /* vy == 0 -> not falling -> hover allowed */
    g_ram[0x051E] = 0x02;
    g_ram[0x05BE] = 0;
    CHECK(kirby_jump_assist_eval_inflate_input(&a) == 1, "vy == 0 allows hover");

    /* Lookahead clamp upper bound (16px): vy=4 * jb=6 = 24 -> clamped to 16px.
     * feet_y = 279; row 6 starts at wy=288 (9px), row 7 starts at wy=304 (25px > 16px). */
    set_screen_tile(3, 4, 6, 0);
    set_screen_tile(3, 4, 7, 1); /* solid at 25px below feet */
    g_ram[0x05BE] = 4;
    CHECK(kirby_jump_assist_eval_inflate_input(&a) == 1, "lookahead clamped to max 16px (25px away still hovers)");

    /* Lookahead clamp lower bound (8px): vy=1 * jb=1 = 1 -> clamped to 8px.
     * feet_y = 281 (ky=274) -> row 6 starts at wy=288 (7px <= 8px) -> suppressed! */
    kirby_jump_assist_set_jump_buffer_frames(1);
    set_screen_tile(3, 4, 6, 1);
    set_kirby_pos(320, 274); /* feet_y = 281, row 6 at 288 = 7px below */
    g_ram[0x05BE] = 1;
    CHECK(kirby_jump_assist_eval_inflate_input(&a) == 0, "lookahead clamped to min 8px (7px away suppresses hover)");
}

/* 5. Global cancels: underwater, door/frozen, death, non-jump postures, entity slot, demo, savestate */
static void test_state_transitions_and_global_cancels(void) {
    /* Underwater ($05F7 != 0), world frozen/door ($05FB & 0x80), death ($0597 & 0x80) */
    for (int mode = 0; mode < 3; mode++) {
        reset_world();
        kirby_jump_assist_set_jump_buffer_frames(6);
        kirby_jump_assist_set_coyote_time_frames(6);

        /* Arm both JB and CT */
        g_ram[0x05E1] = 0x05;
        g_ram[0xE7] = 0x80;
        kirby_jump_assist_post_script();
        g_ram[0x05E1] = 0x06;
        g_ram[0xE7] = 0x00;
        uint8_t st = 0x0B;
        kirby_jump_assist_on_state_transition(&st);

        if (mode == 0) g_ram[0x05F7] = 1;          /* swim/underwater */
        if (mode == 1) g_ram[0x05FB] = 0x80;       /* door / world frozen */
        if (mode == 2) g_ram[0x0597] = 0x80;       /* death pending */

        advance_frame();
        g_ram[0x05E1] = 0x05;
        g_ram[0x05BE] = 1;
        g_ram[0xE7] = 0x80;
        CHECK(kirby_jump_assist_post_script() == 0 && s_dispatch_calls == 0,
              "swim/door/death suppresses and cancels CT");
        g_ram[0x05E1] = 0x00;
        CHECK(kirby_jump_assist_consume_jump_buffer() == 0,
              "swim/door/death suppresses and cancels JB");
    }

    /* Non-jumpable postures: 0x08 (ladder), 0x09 (inhale), 0x0A (attack), 0x0C (damage), 0x0D (inflated) */
    static const uint8_t bad_postures[] = { 0x08, 0x09, 0x0A, 0x0C, 0x0D };
    for (size_t i = 0; i < sizeof(bad_postures); i++) {
        reset_world();
        kirby_jump_assist_set_jump_buffer_frames(6);
        g_ram[0x05E1] = 0x05;
        g_ram[0xE7] = 0x80;
        kirby_jump_assist_post_script();
        advance_frame();
        g_ram[0x05E1] = bad_postures[i];
        g_ram[0xE7] = 0x00;
        kirby_jump_assist_post_script(); /* cancels JB */
        g_ram[0x05E1] = 0x00;
        CHECK(kirby_jump_assist_consume_jump_buffer() == 0, "ladder/inhale/attack/damage/inflated cancels JB");
    }

    /* Non-Kirby entity slot ($6E != 1) ignored everywhere */
    reset_world();
    kirby_jump_assist_set_jump_buffer_frames(6);
    kirby_jump_assist_set_coyote_time_frames(6);
    g_ram[0x6E] = 2; /* enemy slot */
    g_ram[0x05E1] = 0x05;
    g_ram[0xE7] = 0x80;
    CHECK(kirby_jump_assist_post_script() == 0, "non-Kirby slot ignored by post_script");
    uint8_t st = 0x0B;
    g_ram[0x05E1] = 0x01;
    kirby_jump_assist_on_state_transition(&st);
    CHECK(st == 0x0B, "non-Kirby slot ignored by on_state_transition");
    uint16_t pc = 0x8AE8;
    CHECK(kirby_jump_assist_on_interp_pc(&pc) == 0, "non-Kirby slot ignored by on_interp_pc");

    /* Entity loop enter: stack return PC 0xE4A1 -> live input; other -> demo (cancels JB/CT) */
    reset_world();
    kirby_jump_assist_set_jump_buffer_frames(6);
    g_cpu.S = 0xFA;
    g_ram[0x100 + 0xFB] = 0xA1;
    g_ram[0x100 + 0xFC] = 0xE4;
    kirby_jump_assist_on_entity_loop_enter();
    g_ram[0x05E1] = 0x05;
    g_ram[0xE7] = 0x80;
    kirby_jump_assist_post_script();
    /* Switch return PC to demo caller 0xE500 -> clears JB */
    g_ram[0x100 + 0xFB] = 0x00;
    g_ram[0x100 + 0xFC] = 0xE5;
    kirby_jump_assist_on_entity_loop_enter();
    g_ram[0x05E1] = 0x00;
    CHECK(kirby_jump_assist_consume_jump_buffer() == 0, "demo caller in entity_loop_enter cancels JB");

    /* Savestate discontinuity: backward jump & >30 forward jump clear JB; <=30 forward jump preserves JB */
    reset_world();
    kirby_jump_assist_set_jump_buffer_frames(6);
    g_ram[0x05E1] = 0x05;
    g_ram[0xE7] = 0x80;
    kirby_jump_assist_post_script(); /* last_nmi = 100 */
    g_ram[0xE7] = 0x00;
    g_frame_count = 130; /* +30 frames (within pause tolerance) */
    kirby_jump_assist_post_script();
    g_ram[0x05E1] = 0x00;
    CHECK(kirby_jump_assist_consume_jump_buffer() == 1, "+30 frame gap preserves armed JB");

    /* Forward jump > 30 clears JB */
    g_ram[0x05E1] = 0x05;
    g_ram[0xE7] = 0x80;
    advance_frame(); kirby_jump_assist_post_script();
    g_ram[0xE7] = 0x00;
    g_frame_count += 31; /* > 30 -> savestate load discontinuity */
    kirby_jump_assist_post_script();
    g_ram[0x05E1] = 0x00;
    CHECK(kirby_jump_assist_consume_jump_buffer() == 0, ">30 frame gap clears armed JB");

    /* Backward frame jump clears JB */
    g_ram[0x05E1] = 0x05;
    g_ram[0xE7] = 0x80;
    advance_frame(); kirby_jump_assist_post_script();
    g_ram[0xE7] = 0x00;
    g_frame_count -= 10; /* savestate rewind */
    kirby_jump_assist_post_script();
    g_ram[0x05E1] = 0x00;
    CHECK(kirby_jump_assist_consume_jump_buffer() == 0, "backward frame jump clears armed JB");
}

/* 6. $8CEE interp hook, stats reset, and state blob determinism */
static void test_interp_8cee_stats_and_blob(void) {
    reset_world();
    kirby_jump_assist_set_coyote_time_frames(6);
    g_ram[0x05E1] = 0x01;
    g_ram[0xE7] = 0x80;
    g_cpu.X = 0x0B;
    uint16_t pc = 0x8CEE;
    /* $8CEE invokes on_state_transition(&g_cpu.X) and returns 0 (does not redirect PC) */
    CHECK(kirby_jump_assist_on_interp_pc(&pc) == 0 && pc == 0x8CEE && g_cpu.X == 0x09,
          "interp $8CEE rewrites g_cpu.X on Frame-0 coyote without redirecting PC");

    /* Wrong bank or unknown PC returns 0 */
    g_mmc3_win_bank8k[0] = 0x12;
    pc = 0x8AE8;
    CHECK(kirby_jump_assist_on_interp_pc(&pc) == 0, "wrong bank ignores interp PC");
    g_mmc3_win_bank8k[0] = 0x21;
    pc = 0x9999;
    CHECK(kirby_jump_assist_on_interp_pc(&pc) == 0, "unhooked PC returns 0");

    /* Stats reset */
    uint32_t jb = 9, ct0 = 9, cta = 9, ha = 9, hjb = 9;
    kirby_jump_assist_reset_stats();
    kirby_jump_assist_get_stats(&jb, &ct0, &cta);
    kirby_jump_assist_get_hover_stats(&ha, &hjb);
    CHECK(jb == 0 && ct0 == 0 && cta == 0 && ha == 0 && hjb == 0, "reset_stats zeroes all counters");

    /* State blob capacity edge cases and determinism */
    uint8_t b1[256], b2[256];
    CHECK(kirby_jump_assist_get_state_blob(NULL, sizeof(b1)) == 0, "state blob NULL buf -> 0");
    CHECK(kirby_jump_assist_get_state_blob(b1, 4) == 0, "state blob tiny cap -> 0");

    size_t sz1 = kirby_jump_assist_get_state_blob(b1, sizeof(b1));
    CHECK(sz1 > 0, "state blob returns base size when CT active");

    /* Re-run identical sequence -> byte-identical blob */
    reset_world();
    kirby_jump_assist_set_coyote_time_frames(6);
    g_ram[0x05E1] = 0x01;
    g_ram[0xE7] = 0x80;
    g_cpu.X = 0x0B;
    pc = 0x8CEE;
    kirby_jump_assist_on_interp_pc(&pc);
    kirby_jump_assist_reset_stats();
    size_t sz2 = kirby_jump_assist_get_state_blob(b2, sizeof(b2));
    CHECK(sz1 == sz2 && memcmp(b1, b2, sz1) == 0, "state blob is byte-for-byte deterministic");

    /* Extended hover blob refuses base-only cap */
    kirby_jump_assist_set_hover_button_mode(KIRBY_HOVER_BUTTON_JUMP);
    CHECK(kirby_jump_assist_get_state_blob(b1, sz1) == 0, "extended hover blob rejects base-only cap");
    CHECK(kirby_jump_assist_get_state_blob(b1, sizeof(b1)) > sz1, "extended hover blob fits in larger cap");
}

int main(void) {
    test_config_boundaries_and_gate();
    test_coyote_time_window_and_expiry();
    test_jump_buffer_lifecycle();
    test_hazard_and_multiscreen_proximity();
    test_state_transitions_and_global_cancels();
    test_interp_8cee_stats_and_blob();

    if (s_fails == 0) {
        printf("[test_jump_assist] PASS (%d/%d checks)\n", s_checks, s_checks);
        return 0;
    }
    fprintf(stderr, "[test_jump_assist] FAIL (%d failed of %d checks)\n", s_fails, s_checks);
    return 1;
}
