/*
 * test_ability_retention.c — Unit tests for Kirby "Keep Ability on Hit".
 */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "nes_runtime.h"
#include "mod_savestate.h"
#include "kirby_room_state.h"
#include "kirby_ability_retention.h"

/* Minimal runtime stubs for standalone test compilation. */
CPU6502State g_cpu;
uint8_t  g_ram[0x0800];
uint8_t  g_sram[0x2000];
uint8_t  g_ppumask = 0x1E;
uint8_t  g_ppuctrl = 0x80;
uint8_t  g_ppu_nt[0x1000];
uint64_t g_frame_count = 0;
int      g_mmc3_win_bank8k[4] = { 0, 0, 0, 0 };

static int s_mirroring = 3;
int mapper_get_mirroring(void) { return s_mirroring; }

static NESModSavestateGet s_ss_get = NULL;
static NESModSavestateSet s_ss_set = NULL;
static char s_ss_id[64] = {0};

int nes_mod_register_savestate_hook(const char *id, NESModSavestateGet get,
                                    NESModSavestateSet set) {
    if (!id || !get || !set) return 0;
    snprintf(s_ss_id, sizeof(s_ss_id), "%s", id);
    s_ss_get = get;
    s_ss_set = set;
    return 1;
}

static int s_gate_sync_calls = 0;
void kirby_sync_interp_pc_hook_gate(void) {
    s_gate_sync_calls++;
}

static void reset_env(void) {
    memset(&g_cpu, 0, sizeof(g_cpu));
    memset(g_ram, 0, sizeof(g_ram));
    memset(g_sram, 0, sizeof(g_sram));
    g_ppumask = 0x1E;
    g_frame_count = 100;
    g_mmc3_win_bank8k[0] = 0x21;
    g_mmc3_win_bank8k[1] = 0;
    g_ram[0x055E] = 0x28; /* Stage room 0x0028 (Vegetable Valley 1-1) */
    g_ram[0x055F] = 0x00;
    g_ram[0x051E] = 0x01;
    g_ram[0x0180] = 0x01;
    g_ram[0x0597] = 0x27; /* Alive HP */
    g_ram[0x059A] = 0x7F; /* No boss */
    g_ram[0x05E3] = 0x0F; /* Beam */
    g_sram[0x67EE - 0x6000] = 4;
    /* Push normal enemy caller ($E3C6) on 6502 stack */
    g_cpu.S = 0xFD;
    g_ram[0x01FE] = 0xC6;
    g_ram[0x01FF] = 0xE3;

    kirby_ability_retention_init();
    kirby_ability_retention_set_mode(KIRBY_ABILITY_RETENTION_OFF);
}

static void push_ret_addr(uint16_t addr) {
    g_cpu.S = 0xFD;
    g_ram[0x01FE] = (uint8_t)(addr & 0xFFu);
    g_ram[0x01FF] = (uint8_t)(addr >> 8);
}

static void test_parse_and_labels(void) {
    int mode = -1;
    assert(kirby_ability_retention_parse_mode("off", &mode) && mode == KIRBY_ABILITY_RETENTION_OFF);
    assert(kirby_ability_retention_parse_mode("vanilla", &mode) && mode == KIRBY_ABILITY_RETENTION_OFF);
    assert(kirby_ability_retention_parse_mode("0", &mode) && mode == KIRBY_ABILITY_RETENTION_OFF);
    assert(kirby_ability_retention_parse_mode("modern", &mode) && mode == KIRBY_ABILITY_RETENTION_MODERN);
    assert(kirby_ability_retention_parse_mode("chance", &mode) && mode == KIRBY_ABILITY_RETENTION_MODERN);
    assert(kirby_ability_retention_parse_mode("1", &mode) && mode == KIRBY_ABILITY_RETENTION_MODERN);
    assert(kirby_ability_retention_parse_mode("always", &mode) && mode == KIRBY_ABILITY_RETENTION_ALWAYS);
    assert(kirby_ability_retention_parse_mode("keep", &mode) && mode == KIRBY_ABILITY_RETENTION_ALWAYS);
    assert(kirby_ability_retention_parse_mode("2", &mode) && mode == KIRBY_ABILITY_RETENTION_ALWAYS);
    assert(!kirby_ability_retention_parse_mode("invalid", &mode));
    assert(!kirby_ability_retention_parse_mode("3", &mode));
    assert(!kirby_ability_retention_parse_mode("", &mode));

    assert(strcmp(kirby_ability_retention_mode_name(KIRBY_ABILITY_RETENTION_OFF), "off") == 0);
    assert(strcmp(kirby_ability_retention_mode_name(KIRBY_ABILITY_RETENTION_MODERN), "modern") == 0);
    assert(strcmp(kirby_ability_retention_mode_name(KIRBY_ABILITY_RETENTION_ALWAYS), "always") == 0);

    assert(strcmp(kirby_ability_retention_mode_label(KIRBY_ABILITY_RETENTION_OFF), "Off") == 0);
    assert(strcmp(kirby_ability_retention_mode_label(KIRBY_ABILITY_RETENTION_MODERN), "Modern") == 0);
    assert(strcmp(kirby_ability_retention_mode_label(KIRBY_ABILITY_RETENTION_ALWAYS), "Always") == 0);
}

static void test_drop_chance_table(void) {
    /* Normal stage hits */
    assert(kirby_ability_retention_calc_drop_chance(0, 0, 0) == 25);
    assert(kirby_ability_retention_calc_drop_chance(1, 0, 0) == 50);
    assert(kirby_ability_retention_calc_drop_chance(2, 0, 0) == 75);
    assert(kirby_ability_retention_calc_drop_chance(3, 0, 0) == 100);
    assert(kirby_ability_retention_calc_drop_chance(9, 0, 0) == 100);

    /* Boss fights (+10%) */
    assert(kirby_ability_retention_calc_drop_chance(0, 1, 0) == 35);
    assert(kirby_ability_retention_calc_drop_chance(1, 1, 0) == 60);
    assert(kirby_ability_retention_calc_drop_chance(2, 1, 0) == 85);
    assert(kirby_ability_retention_calc_drop_chance(3, 1, 0) == 100);

    /* Spikes (+20%) */
    assert(kirby_ability_retention_calc_drop_chance(0, 0, 1) == 45);
    assert(kirby_ability_retention_calc_drop_chance(1, 0, 1) == 70);
    assert(kirby_ability_retention_calc_drop_chance(2, 0, 1) == 95);
    assert(kirby_ability_retention_calc_drop_chance(3, 0, 1) == 100);

    /* Boss + Spikes (clamped to 100%) */
    assert(kirby_ability_retention_calc_drop_chance(0, 1, 1) == 55);
    assert(kirby_ability_retention_calc_drop_chance(1, 1, 1) == 80);
    assert(kirby_ability_retention_calc_drop_chance(2, 1, 1) == 100);
}

static void test_off_and_always_modes(void) {
    reset_env();
    uint8_t blob[32];

    /* OFF: never keeps, emits no determinism blob */
    assert(kirby_ability_retention_should_keep_on_damage() == 0);
    assert(kirby_ability_retention_get_state_blob(blob, sizeof(blob)) == 0);
    assert(kirby_ability_retention_needs_interp_hook() == 0);

    /* ALWAYS: keeps every non-lethal hit, but suppressed during attract demo */
    kirby_ability_retention_set_mode(KIRBY_ABILITY_RETENTION_ALWAYS);
    assert(kirby_ability_retention_needs_interp_hook() == 1);
    assert(kirby_ability_retention_get_state_blob(blob, sizeof(blob)) > 0);
    for (int i = 0; i < 10; i++) {
        assert(kirby_ability_retention_should_keep_on_damage() == 1);
    }

    g_ram[KIRBY_DEMO_FLAG_ADDR] = 1;
    assert(kirby_ability_retention_should_keep_on_damage() == 0);
    g_ram[KIRBY_DEMO_FLAG_ADDR] = 0;
}

static void test_modern_escalation_and_statistical_rates(void) {
    /* Verify that across many independent first hits, normal ~25%, boss ~35%, spikes ~45%. */
    const int N = 2000;
    int drops_normal = 0, drops_boss = 0, drops_spikes = 0;

    reset_env();
    kirby_ability_retention_set_mode(KIRBY_ABILITY_RETENTION_MODERN);
    for (int i = 0; i < N; i++) {
        g_frame_count = (uint64_t)(1000 + i * 7);
        g_sram[0x0075] = (uint8_t)(i & 0xFF);
        /* Force fresh first hit by alternating ability */
        g_ram[0x05E3] = (uint8_t)(i & 1 ? 0x00 : 0x01);
        g_ram[0x059A] = 0x7F;
        push_ret_addr(0xE3C6);
        if (!kirby_ability_retention_should_keep_on_damage()) drops_normal++;
    }

    reset_env();
    kirby_ability_retention_set_mode(KIRBY_ABILITY_RETENTION_MODERN);
    for (int i = 0; i < N; i++) {
        g_frame_count = (uint64_t)(1000 + i * 7);
        g_sram[0x0075] = (uint8_t)(i & 0xFF);
        g_ram[0x05E3] = (uint8_t)(i & 1 ? 0x00 : 0x01);
        g_ram[0x059A] = 0x09; /* Active boss slot */
        push_ret_addr(0xE3C6);
        if (!kirby_ability_retention_should_keep_on_damage()) drops_boss++;
    }

    reset_env();
    kirby_ability_retention_set_mode(KIRBY_ABILITY_RETENTION_MODERN);
    for (int i = 0; i < N; i++) {
        g_frame_count = (uint64_t)(1000 + i * 7);
        g_sram[0x0075] = (uint8_t)(i & 0xFF);
        g_ram[0x05E3] = (uint8_t)(i & 1 ? 0x00 : 0x01);
        g_ram[0x059A] = 0x7F;
        push_ret_addr(0x80F0); /* func_A0DA_b16 spike caller */
        if (!kirby_ability_retention_should_keep_on_damage()) drops_spikes++;
    }

    /* Generous +/-5% tolerance bands around 25%, 35%, 45% */
    assert(drops_normal > 400 && drops_normal < 600);
    assert(drops_boss   > 600 && drops_boss   < 800);
    assert(drops_spikes > 800 && drops_spikes < 1000);
    assert(drops_normal < drops_boss && drops_boss < drops_spikes);

    /* Guarantee 4th consecutive hit (hits_kept == 3) ALWAYS drops */
    reset_env();
    kirby_ability_retention_set_mode(KIRBY_ABILITY_RETENTION_MODERN);
    int max_streak = 0;
    int cur_streak = 0;
    for (int i = 0; i < 500; i++) {
        g_frame_count = (uint64_t)(5000 + i * 13);
        int kept = kirby_ability_retention_should_keep_on_damage();
        if (kept) {
            cur_streak++;
            if (cur_streak > max_streak) max_streak = cur_streak;
            assert(kirby_ability_retention_get_hits_kept() == cur_streak);
        } else {
            cur_streak = 0;
            assert(kirby_ability_retention_get_hits_kept() == 0);
        }
    }
    assert(max_streak <= 3);
    assert(max_streak >= 1);
}

static void test_reset_rules_and_pause_preservation(void) {
    reset_env();
    kirby_ability_retention_set_mode(KIRBY_ABILITY_RETENTION_MODERN);

    /* Advance until we keep at least 1 hit */
    int kept = 0;
    for (int i = 0; i < 50 && !kept; i++) {
        g_frame_count = (uint64_t)(200 + i);
        kept = kirby_ability_retention_should_keep_on_damage();
    }
    assert(kept == 1);
    assert(kirby_ability_retention_get_hits_kept() == 1);

    /* Room transition inside the same stage (0x0028 -> 0x0029) MUST NOT reset */
    g_ram[0x055E] = 0x29;
    kirby_ability_retention_on_frame();
    assert(kirby_ability_retention_get_hits_kept() == 1);

    /* Pause (even cleared-stage pause where $0180 == 0 and $051E == 0x07) MUST NOT reset */
    g_ram[0x051E] = 0x07;
    g_ram[0x0180] = 0x00;
    kirby_ability_retention_on_frame();
    assert(kirby_ability_retention_get_hits_kept() == 1);

    /* Unpause */
    g_ram[0x051E] = 0x01;
    g_ram[0x0180] = 0x01;
    kirby_ability_retention_on_frame();
    assert(kirby_ability_retention_get_hits_kept() == 1);

    /* Entering a World Hub (room 0x0000) MUST reset */
    g_ram[0x055E] = 0x00;
    g_ram[0x055F] = 0x00;
    kirby_ability_retention_on_frame();
    assert(kirby_ability_retention_get_hits_kept() == 0);

    /* Keep a hit again, then change ability -> MUST reset */
    g_ram[0x055E] = 0x2A;
    kept = 0;
    for (int i = 0; i < 50 && !kept; i++) {
        g_frame_count = (uint64_t)(400 + i);
        kept = kirby_ability_retention_should_keep_on_damage();
    }
    assert(kirby_ability_retention_get_hits_kept() == 1);
    g_ram[0x05E3] = 0x03; /* Sword */
    kirby_ability_retention_on_frame();
    assert(kirby_ability_retention_get_hits_kept() == 0);

    /* Keep a hit again, then non-stage screen ($055F == 0xFF) -> MUST reset */
    kept = 0;
    for (int i = 0; i < 50 && !kept; i++) {
        g_frame_count = (uint64_t)(600 + i);
        kept = kirby_ability_retention_should_keep_on_damage();
    }
    assert(kirby_ability_retention_get_hits_kept() == 1);
    g_ram[0x055F] = 0xFF;
    kirby_ability_retention_on_frame();
    assert(kirby_ability_retention_get_hits_kept() == 0);
}

static void test_savestate_roundtrip_and_interp_hook(void) {
    reset_env();
    kirby_ability_retention_set_mode(KIRBY_ABILITY_RETENTION_MODERN);
    assert(s_ss_get != NULL && s_ss_set != NULL);
    assert(strcmp(s_ss_id, "kirby_ability_retention") == 0);

    /* Keep 1 hit, then snapshot */
    int kept = 0;
    for (int i = 0; i < 50 && !kept; i++) {
        g_frame_count = (uint64_t)(800 + i);
        kept = kirby_ability_retention_should_keep_on_damage();
    }
    assert(kirby_ability_retention_get_hits_kept() == 1);

    uint8_t snap[32];
    int n = s_ss_get(snap, (int)sizeof(snap));
    assert(n > 0);

    /* Run 10 deterministic rolls */
    int seq1[10];
    for (int i = 0; i < 10; i++) {
        g_frame_count = (uint64_t)(900 + i);
        seq1[i] = kirby_ability_retention_should_keep_on_damage();
    }

    /* Restore snapshot and verify identical hits_kept and roll sequence */
    assert(s_ss_set(snap, n) == 1);
    assert(kirby_ability_retention_get_hits_kept() == 1);
    for (int i = 0; i < 10; i++) {
        g_frame_count = (uint64_t)(900 + i);
        assert(kirby_ability_retention_should_keep_on_damage() == seq1[i]);
    }

    /* Interpreter PC hook at $9E2D / $BE2D */
    kirby_ability_retention_set_mode(KIRBY_ABILITY_RETENTION_ALWAYS);
    g_mmc3_win_bank8k[0] = 0x21;
    g_mmc3_win_bank8k[1] = 0x00;
    g_cpu.Z = 1;
    uint16_t pc = 0x9E2D;
    assert(kirby_ability_retention_on_interp_pc(&pc) == 1);
    assert(pc == 0x9E50);

    /* Z == 0 (vanilla already skips via $05FB & 0x20) -> do not intercept */
    g_cpu.Z = 0;
    pc = 0x9E2D;
    assert(kirby_ability_retention_on_interp_pc(&pc) == 0);
    assert(pc == 0x9E2D);

    /* Wrong bank -> do not intercept */
    g_cpu.Z = 1;
    g_mmc3_win_bank8k[0] = 0x10;
    pc = 0x9E2D;
    assert(kirby_ability_retention_on_interp_pc(&pc) == 0);

    /* Upper window ($BE2D with win[1] == 0x21) */
    g_mmc3_win_bank8k[1] = 0x21;
    pc = 0xBE2D;
    assert(kirby_ability_retention_on_interp_pc(&pc) == 1);
    assert(pc == 0xBE50);
}

int main(void) {
    test_parse_and_labels();
    test_drop_chance_table();
    test_off_and_always_modes();
    test_modern_escalation_and_statistical_rates();
    test_reset_rules_and_pause_preservation();
    test_savestate_roundtrip_and_interp_hook();
    printf("PASS: test_ability_retention (6 test groups passed)\n");
    return 0;
}
