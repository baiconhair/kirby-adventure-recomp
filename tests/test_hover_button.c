#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "kirby_jump_assist.h"
#include "nes_runtime.h"

/* Minimal runtime stubs for standalone unit testing of kirby_jump_assist.c */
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
    return 1;
}

static int s_fails = 0;
static int s_checks = 0;

#define CHECK(cond, msg) do { \
    s_checks++; \
    if (!(cond)) { \
        fprintf(stderr, "FAIL [%s:%d]: %s\n", __FILE__, __LINE__, (msg)); \
        s_fails++; \
    } \
} while (0)

static void reset_world(void) {
    memset(&g_cpu, 0, sizeof(g_cpu));
    memset(g_ram, 0, sizeof(g_ram));
    memset(g_sram, 0, sizeof(g_sram));
    memset(g_ppu_nt, 0, sizeof(g_ppu_nt));
    g_ppumask = 0x1E;
    g_frame_count = 100;
    g_mmc3_win_bank8k[0] = 0x21;
    s_mock_mirroring = 3;
    s_dispatch_calls = 0;
    s_last_dispatch_addr = 0;
    s_last_dispatch_x = 0;

    /* Active gameplay room: 1 screen wide, 1 screen tall, sid 0 */
    g_ram[0x6E] = 1;       /* Kirby entity slot */
    g_ram[0x0180] = 0x04;  /* Active stage IRQ mode */
    g_ram[0x051E] = 0x00;  /* bg_mode 0, not paused */
    g_ram[0x055E] = 0x00;
    g_ram[0x055F] = 0x00;  /* valid room */
    g_sram[0x67EE - 0x6000] = 1; /* num_screens = 1 */
    g_sram[0x67ED - 0x6000] = 1; /* total_screens = 1 */
    g_sram[0x67F6 - 0x6000] = 0; /* map[0] -> sid 0 */

    /* Metatile table: meta 0 -> prop 0x00 (air), meta 1 -> prop 0x0D (solid 0x02),
     * meta 2 -> prop 0x22 (thin platform 0x01), meta 3 -> prop 0x79 (spikes 0x0D),
     * meta 4 -> prop 0x30 (water 0xA0). */
    g_sram[(0x7F00 - 0x6000) + 0] = 0x00;
    g_sram[(0x7F00 - 0x6000) + 1] = 0x0D;
    g_sram[(0x7F00 - 0x6000) + 2] = 0x22;
    g_sram[(0x7F00 - 0x6000) + 3] = 0x79;
    g_sram[(0x7F00 - 0x6000) + 4] = 0x30;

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

static void set_screen0_tile(int mc, int mr, uint8_t meta_id) {
    g_sram[(0x68C8 - 0x6000) + mr * 16 + mc] = meta_id;
}

static void test_parse_and_names(void) {
    CHECK(kirby_jump_assist_parse_hover_button_mode("up", 1) == KIRBY_HOVER_BUTTON_UP, "parse up");
    CHECK(kirby_jump_assist_parse_hover_button_mode("off", 1) == KIRBY_HOVER_BUTTON_UP, "parse off");
    CHECK(kirby_jump_assist_parse_hover_button_mode("0", 2) == KIRBY_HOVER_BUTTON_UP, "parse 0");
    CHECK(kirby_jump_assist_parse_hover_button_mode("both", 0) == KIRBY_HOVER_BUTTON_BOTH, "parse both");
    CHECK(kirby_jump_assist_parse_hover_button_mode("A+Up", 0) == KIRBY_HOVER_BUTTON_BOTH, "parse A+Up");
    CHECK(kirby_jump_assist_parse_hover_button_mode("1", 0) == KIRBY_HOVER_BUTTON_BOTH, "parse 1");
    CHECK(kirby_jump_assist_parse_hover_button_mode("jump", 0) == KIRBY_HOVER_BUTTON_JUMP, "parse jump");
    CHECK(kirby_jump_assist_parse_hover_button_mode("a-only", 0) == KIRBY_HOVER_BUTTON_JUMP, "parse a-only");
    CHECK(kirby_jump_assist_parse_hover_button_mode("2", 0) == KIRBY_HOVER_BUTTON_JUMP, "parse 2");
    CHECK(kirby_jump_assist_parse_hover_button_mode("invalid", 1) == KIRBY_HOVER_BUTTON_BOTH, "parse fallback");
    CHECK(strcmp(kirby_jump_assist_hover_button_mode_name(KIRBY_HOVER_BUTTON_UP), "up") == 0, "name up");
    CHECK(strcmp(kirby_jump_assist_hover_button_mode_name(KIRBY_HOVER_BUTTON_BOTH), "both") == 0, "name both");
    CHECK(strcmp(kirby_jump_assist_hover_button_mode_name(KIRBY_HOVER_BUTTON_JUMP), "jump") == 0, "name jump");
}

static void test_stock_up_mode(void) {
    reset_world();
    kirby_jump_assist_set_hover_button_mode(KIRBY_HOVER_BUTTON_UP);
    CHECK(g_game_interp_pc_hook_enabled == 0, "up mode keeps interp hook gate disabled when JB/CT=0");

    uint8_t a = 0;
    g_ram[0x05E1] = 0x05; /* falling */
    g_ram[0xE6] = 0x80;   /* A held */
    g_ram[0xE7] = 0x80;   /* A pressed */
    CHECK(kirby_jump_assist_eval_inflate_input(&a) == 0 && a == 0, "up mode: mid-air A does not inflate");

    g_ram[0xE6] = 0x08;   /* Up held */
    g_ram[0xE7] = 0x08;
    CHECK(kirby_jump_assist_eval_inflate_input(&a) == 1 && a == 0x08, "up mode: Up inflates");
    CHECK(kirby_jump_assist_hover_flap_mask() == 0x88, "up mode: flap mask is 0x88");
}

static void test_both_mode(void) {
    reset_world();
    kirby_jump_assist_set_hover_button_mode(KIRBY_HOVER_BUTTON_BOTH);
    CHECK(g_game_interp_pc_hook_enabled == 1, "both mode enables interp hook gate");

    uint8_t a = 0;

    /* Grounded A must NOT inflate (must jump) */
    g_ram[0x05E1] = 0x00;
    g_ram[0xE6] = 0x80;
    g_ram[0xE7] = 0x80;
    CHECK(kirby_jump_assist_eval_inflate_input(&a) == 0, "both mode: grounded A does not inflate");

    /* Grounded Up still inflates */
    g_ram[0xE6] = 0x08;
    g_ram[0xE7] = 0x00;
    CHECK(kirby_jump_assist_eval_inflate_input(&a) == 1 && a == 0x08, "both mode: grounded Up inflates");

    /* Airborne A held without edge press (full hop) must NOT inflate */
    g_ram[0x05E1] = 0x04;
    g_ram[0xE6] = 0x80;
    g_ram[0xE7] = 0x00;
    CHECK(kirby_jump_assist_eval_inflate_input(&a) == 0, "both mode: held A without edge press does not inflate");

    /* Airborne new A press inflates */
    g_ram[0xE7] = 0x80;
    CHECK(kirby_jump_assist_eval_inflate_input(&a) == 1 && a == 0x80, "both mode: mid-air A press inflates");
    CHECK(kirby_jump_assist_hover_flap_mask() == 0x88, "both mode: flap mask stays 0x88");
}

static void test_jump_only_mode(void) {
    reset_world();
    kirby_jump_assist_set_hover_button_mode(KIRBY_HOVER_BUTTON_JUMP);

    uint8_t a = 0;

    /* Grounded Up blocked */
    g_ram[0x05E1] = 0x00;
    g_ram[0xE6] = 0x08;
    g_ram[0xE7] = 0x08;
    CHECK(kirby_jump_assist_eval_inflate_input(&a) == 0, "jump mode: grounded Up blocked");

    /* Airborne Up blocked */
    g_ram[0x05E1] = 0x05;
    CHECK(kirby_jump_assist_eval_inflate_input(&a) == 0, "jump mode: airborne Up blocked");

    /* Airborne A press inflates */
    g_ram[0xE6] = 0x80;
    g_ram[0xE7] = 0x80;
    CHECK(kirby_jump_assist_eval_inflate_input(&a) == 1 && a == 0x80, "jump mode: mid-air A inflates");

    /* Flap mask blocks Up in dry air */
    CHECK(kirby_jump_assist_hover_flap_mask() == 0x80, "jump mode: flap mask is 0x80 in dry air");

    /* Underwater: flap mask restored to 0x88 so Up still swims */
    g_ram[0x05F7] = 1;
    CHECK(kirby_jump_assist_hover_flap_mask() == 0x88, "jump mode: underwater flap mask restored to 0x88");

    /* Demo / non-live input: reverts to stock behavior */
    g_ram[0x05F7] = 0;
    kirby_jump_assist_on_demo_input();
    g_ram[0xE6] = 0x08;
    g_ram[0xE7] = 0x00;
    CHECK(kirby_jump_assist_eval_inflate_input(&a) == 1, "jump mode: demo input uses stock Up");
    CHECK(kirby_jump_assist_hover_flap_mask() == 0x88, "jump mode: demo input uses stock 0x88 flap mask");
}

static void test_coyote_priority(void) {
    reset_world();
    kirby_jump_assist_set_coyote_time_frames(6);
    kirby_jump_assist_set_hover_button_mode(KIRBY_HOVER_BUTTON_JUMP);

    /* Step off ledge: grounded posture transitioning to dry fall 0x0B arms coyote */
    g_ram[0x05E1] = 0x01;
    uint8_t state = 0x0B;
    kirby_jump_assist_on_state_transition(&state);
    CHECK(state == 0x0B, "walking off ledge without A enters fall and arms coyote");

    /* Next frame: falling, A pressed -> hover MUST defer to coyote jump */
    g_ram[0x05E1] = 0x05;
    g_ram[0x05BE] = 1;
    g_ram[0xE6] = 0x80;
    g_ram[0xE7] = 0x80;
    uint8_t a = 0;
    CHECK(kirby_jump_assist_eval_inflate_input(&a) == 0, "coyote armed: A does NOT inflate");

    int rerun = kirby_jump_assist_post_script();
    CHECK(rerun == 1 && s_dispatch_calls == 1 && s_last_dispatch_x == 0x09,
          "coyote armed: post_script fires coyote air jump (state 0x09)");
}

static void test_jump_buffer_ground_proximity(void) {
    reset_world();
    kirby_jump_assist_set_jump_buffer_frames(6);
    kirby_jump_assist_set_hover_button_mode(KIRBY_HOVER_BUTTON_JUMP);

    /* Put Kirby at x=64, y=80 -> feet_y = 87. Row 6 is y=96..111 (9 px below feet). */
    set_kirby_pos(64, 80);
    g_ram[0x05E1] = 0x05; /* falling */
    g_ram[0x05BE] = 2;    /* vy = 2 px/frame -> lookahead = clamp(12, 8, 16) = 12 px (reaches y=99) */
    g_ram[0xE6] = 0x80;
    g_ram[0xE7] = 0x80;

    uint8_t a = 0;
    /* 1. Over pit (air): A inflates */
    CHECK(kirby_jump_assist_eval_inflate_input(&a) == 1, "JB+Hover over pit: A inflates");

    /* 2. Solid ground at row 6 (9 px below feet): A suppressed for Jump Buffer (posture 0x05 and 0x04 descending) */
    set_screen0_tile(4, 6, 1); /* solid block at x=64..79, y=96..111 */
    CHECK(kirby_jump_assist_eval_inflate_input(&a) == 0, "JB+Hover near solid ground (0x05): A suppressed for JB");
    g_ram[0x05E1] = 0x04; /* short-hop descending */
    CHECK(kirby_jump_assist_eval_inflate_input(&a) == 0, "JB+Hover near solid ground (0x04 descending): A suppressed for JB");
    g_ram[0x05BE] = (uint8_t)-2; /* ascending: must still hover */
    CHECK(kirby_jump_assist_eval_inflate_input(&a) == 1, "JB+Hover near solid ground (0x04 ascending): A inflates");
    g_ram[0x05E1] = 0x05;
    g_ram[0x05BE] = 2;

    /* 3. Thin platform at row 6: A suppressed for Jump Buffer */
    set_screen0_tile(4, 6, 2);
    CHECK(kirby_jump_assist_eval_inflate_input(&a) == 0, "JB+Hover near thin platform: A suppressed for JB");

    /* 4. Spikes at row 6: emergency hover MUST be allowed */
    set_screen0_tile(4, 6, 3);
    CHECK(kirby_jump_assist_eval_inflate_input(&a) == 1, "JB+Hover above spikes: A inflates (safety)");

    /* 5. Water at row 6: hover MUST be allowed */
    set_screen0_tile(4, 6, 4);
    CHECK(kirby_jump_assist_eval_inflate_input(&a) == 1, "JB+Hover above water: A inflates");

    /* 6. Solid ground far away (row 8 = y=128, 41 px below feet): A inflates */
    set_screen0_tile(4, 6, 0);
    set_screen0_tile(4, 8, 1);
    CHECK(kirby_jump_assist_eval_inflate_input(&a) == 1, "JB+Hover far above solid ground: A inflates");

    /* 7. JumpBuffer = 0 near solid ground: A inflates */
    set_screen0_tile(4, 6, 1);
    kirby_jump_assist_set_jump_buffer_frames(0);
    CHECK(kirby_jump_assist_eval_inflate_input(&a) == 1, "JB=0 near solid ground: A inflates");
}

static void test_interp_pc_hooks_and_blob(void) {
    reset_world();
    kirby_jump_assist_set_hover_button_mode(KIRBY_HOVER_BUTTON_JUMP);

    /* $8B06 with Up held -> redirected to $8B0C (CLC; RTS) */
    g_ram[0x05E1] = 0x05;
    g_ram[0xE6] = 0x08;
    g_ram[0xE7] = 0x00;
    uint16_t pc = 0x8B06;
    CHECK(kirby_jump_assist_on_interp_pc(&pc) == 1 && pc == 0x8B0C && g_cpu.Z == 1,
          "interp $8B06 jump-only blocks Up");

    /* $8B06 with mid-air A pressed -> redirected to $8B0E (SEC; RTS) */
    g_ram[0xE6] = 0x80;
    g_ram[0xE7] = 0x80;
    pc = 0x8B06;
    CHECK(kirby_jump_assist_on_interp_pc(&pc) == 1 && pc == 0x8B0E && g_cpu.A == 0x80 && g_cpu.Z == 0,
          "interp $8B06 jump-only allows mid-air A");

    /* All 4 flap sites with Up held (no A) -> A=0, Z=1, pc += 4 */
    static const uint16_t flap_pcs[4] = { 0x888D, 0x88B2, 0x894D, 0x89F7 };
    g_ram[0xE6] = 0x08; /* Up only */
    for (int i = 0; i < 4; i++) {
        pc = flap_pcs[i];
        CHECK(kirby_jump_assist_on_interp_pc(&pc) == 1 &&
              pc == (uint16_t)(flap_pcs[i] + 4) && g_cpu.A == 0 && g_cpu.Z == 1,
              "interp flap site blocks Up in jump-only mode");
    }

    /* All 4 flap sites with A held -> A=0x80, Z=0, N=1, pc += 4 */
    g_ram[0xE6] = 0x80;
    for (int i = 0; i < 4; i++) {
        pc = flap_pcs[i];
        CHECK(kirby_jump_assist_on_interp_pc(&pc) == 1 &&
              pc == (uint16_t)(flap_pcs[i] + 4) && g_cpu.A == 0x80 && g_cpu.Z == 0 && g_cpu.N == 1,
              "interp flap site accepts A in jump-only mode");
    }

    /* State blob: UP with JB/CT=0 returns 0; UP with JB>0 returns base size; JUMP returns larger ext size */
    uint8_t buf[256];
    kirby_jump_assist_set_hover_button_mode(KIRBY_HOVER_BUTTON_UP);
    kirby_jump_assist_set_jump_buffer_frames(0);
    CHECK(kirby_jump_assist_get_state_blob(buf, sizeof(buf)) == 0, "state blob 0 when all off");
    kirby_jump_assist_set_jump_buffer_frames(6);
    size_t base_sz = kirby_jump_assist_get_state_blob(buf, sizeof(buf));
    CHECK(base_sz > 0, "state blob >0 when JB active");
    kirby_jump_assist_set_hover_button_mode(KIRBY_HOVER_BUTTON_JUMP);
    size_t ext_sz = kirby_jump_assist_get_state_blob(buf, sizeof(buf));
    CHECK(ext_sz > base_sz, "state blob extended when HoverButton != up");
}

int main(void) {
    test_parse_and_names();
    test_stock_up_mode();
    test_both_mode();
    test_jump_only_mode();
    test_coyote_priority();
    test_jump_buffer_ground_proximity();
    test_interp_pc_hooks_and_blob();

    if (s_fails == 0) {
        printf("[test_hover_button] PASS (%d/%d checks)\n", s_checks, s_checks);
        return 0;
    }
    fprintf(stderr, "[test_hover_button] FAIL (%d failed of %d checks)\n", s_fails, s_checks);
    return 1;
}
