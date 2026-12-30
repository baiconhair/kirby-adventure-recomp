#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "config.h"
#include "kirby_wide_actors.h"
#include "mapper.h"
#include "nes_runtime.h"

/* Minimal runtime stubs for standalone unit testing of kirby_wide_actors.c */
CPU6502State g_cpu;
uint8_t g_ram[0x0800];
uint8_t g_sram[0x2000];
uint8_t g_ppu_oam[0x100];
uint8_t g_open_bus = 0;
int g_runtime_write_hooks_active = 0;
uint8_t g_sram_fast_write = 0;
uint8_t g_sram_dirty_pending = 0;
uint16_t g_code_window_base = 0xE000;
uint8_t g_ppumask = 0x1E;
int g_render_width = 426;
int g_ws_oam_sidecar = 0;
int16_t g_oam_x16[64];
uint16_t g_rts_target = 0;
NesConfig g_nes_config;

static int s_mirroring = 3;
static uint8_t s_fake_prg[0x10000];

void nes_write_slow(uint16_t addr, uint8_t val) {
    if (addr < 0x0800u) {
        g_ram[addr] = val;
    } else if (addr >= 0x6000u && addr < 0x8000u) {
        g_sram[addr - 0x6000u] = val;
    }
}

int mapper_get_mirroring(void) {
    return s_mirroring;
}

uint8_t mapper_peek_prg(uint16_t addr) {
    return s_fake_prg[addr];
}

void func_D796(void) {
    g_cpu.S++;
    uint8_t lo = g_ram[0x100 + g_cpu.S];
    g_cpu.S++;
    uint8_t hi = g_ram[0x100 + g_cpu.S];
    g_rts_target = (uint16_t)(((uint16_t)hi << 8) | lo);
}

/* Mock of func_E9BB: pops dummy RTS address, allocates first free slot 0x09..max_slot-1,
 * records entity id in $0576+slot, and calls kirby_wide_actors_on_native_spawn_committed(). */
void func_E9BB(void) {
    g_cpu.S++;
    uint8_t lo = g_ram[0x100 + g_cpu.S];
    g_cpu.S++;
    uint8_t hi = g_ram[0x100 + g_cpu.S];
    g_rts_target = (uint16_t)(((uint16_t)hi << 8) | lo);

    uint8_t e = g_cpu.Y;
    uint16_t f1_ptr = (uint16_t)g_ram[0xF1] | ((uint16_t)g_ram[0xF2] << 8);
    uint8_t enemy_type = s_fake_prg[(f1_ptr + e) & 0xFFFF];
    int is_item = (enemy_type >= 0x35 && enemy_type < 0x38) ||
                  (enemy_type == 0x49) ||
                  (enemy_type >= 0x91 && enemy_type <= 0x92) ||
                  (enemy_type >= 0xF0 && enemy_type <= 0xFB);
    int max_slot = is_item ? 0x12 : 0x10;

    for (int slot = 0x09; slot < max_slot; slot++) {
        if ((g_sram[(0x6128 + slot) - 0x6000] & 0x80) != 0) {
            g_sram[(0x6128 + slot) - 0x6000] = 0x00;
            g_ram[0x0576 + slot] = e;
            kirby_wide_actors_on_native_spawn_committed(e);
            return;
        }
    }
}

#define ED_PTR 0xA000
#define EF_PTR 0xA100
#define F1_PTR 0xA200

static void reset_env(void) {
    memset(&g_cpu, 0, sizeof(g_cpu));
    g_cpu.S = 0xFD;
    memset(g_ram, 0, sizeof(g_ram));
    memset(g_sram, 0, sizeof(g_sram));
    memset(g_ppu_oam, 0, sizeof(g_ppu_oam));
    memset(g_oam_x16, 0, sizeof(g_oam_x16));
    memset(s_fake_prg, 0, sizeof(s_fake_prg));
    memset(&g_nes_config, 0, sizeof(g_nes_config));

    s_mirroring = 3;
    g_ppumask = 0x1E;
    g_render_width = 426; /* pad_px = ((426 - 256) / 2 + 15) / 16 * 16 = 96 */
    g_nes_config.widescreen = 1;

    /* Active gameplay state */
    g_ram[0x0180] = 0x04;
    g_ram[0x051E] = 0x00;
    g_ram[0x055A] = 0x01;
    g_ram[0x055E] = 0x02;
    g_ram[0x055F] = 0x00;
    g_ram[0x057E] = 6; /* 6 horizontal screens */

    g_sram[0x67EE - 0x6000] = 6; /* num_screens */
    g_sram[0x67EF - 0x6000] = 1; /* total_v_screens */
    g_sram[0x6034 - 0x6000] = 0; /* VM free list non-empty */

    /* All actor slots 0x09..0x11 free */
    for (int slot = 0x09; slot < 0x12; slot++) {
        g_sram[(0x6128 + slot) - 0x6000] = 0x80;
        g_ram[0x0576 + slot] = 0xFF;
    }

    g_ram[0xED] = ED_PTR & 0xFF; g_ram[0xEE] = ED_PTR >> 8;
    g_ram[0xEF] = EF_PTR & 0xFF; g_ram[0xF0] = EF_PTR >> 8;
    g_ram[0xF1] = F1_PTR & 0xFF; g_ram[0xF2] = F1_PTR >> 8;

    kirby_wide_actors_init();
    kirby_wide_actors_set_enabled(1);
    assert(kirby_wide_actors_get_pad_px() == 96);
}

static void set_cam(int cam_x, int cam_y) {
    g_ram[0xDD] = (uint8_t)(cam_x & 0xFF);
    g_ram[0xDE] = (uint8_t)((cam_x >> 8) & 0xFF);
    g_ram[0xE0] = (uint8_t)(cam_y & 0xFF);
    g_ram[0xE1] = (uint8_t)((cam_y >> 8) & 0xFF);
}

static void set_entity(uint8_t idx, uint8_t col, uint8_t row, uint8_t type) {
    s_fake_prg[EF_PTR + idx] = (uint8_t)((col << 4) | (row & 0x0F));
    s_fake_prg[F1_PTR + idx] = type;
}

static int find_entity_slot(uint8_t entity_id) {
    for (int slot = 0x09; slot < 0x12; slot++) {
        if ((g_sram[(0x6128 + slot) - 0x6000] & 0x80) == 0 &&
            g_ram[0x0576 + slot] == entity_id) {
            return slot;
        }
    }
    return -1;
}

static void kill_entity(uint8_t entity_id) {
    int slot = find_entity_slot(entity_id);
    assert(slot >= 0);
    g_sram[(0x6128 + slot) - 0x6000] = 0x80;
    g_ram[0x0576 + slot] = 0xFF;
}

/* Test 1: Room-init with g_ppumask=0 -> fade-in 0x1E -> margin enemy dies -> crosses 4:3 seam */
static void test_room_init_blanking_preserves_locks(void) {
    reset_env();
    /* Screen 0: entity 0 at col=5, row=2 (center 4:3)
     * Screen 1: entity 1 at col=2, row=2 (x=296, right margin when cam_x=0) */
    s_fake_prg[ED_PTR + 0] = 1;
    s_fake_prg[ED_PTR + 1] = 2;
    set_entity(0, 5, 2, 0x01);
    set_entity(1, 2, 2, 0x01);

    set_cam(0, 0);
    g_ppumask = 0x00;
    g_ram[0x0180] = 0x00; /* simulate transition flag still clearing during room load */

    kirby_wide_actors_on_room_load();

    /* Native 4:3 loop spawns entity 0 */
    g_ram[0x4B] = 0; g_ram[0x4C] = 0;
    g_cpu.Y = 0;
    assert(kirby_wide_actors_allow_native_spawn() == 1);
    g_ram[0x100 + g_cpu.S] = 0xFF; g_cpu.S--;
    g_ram[0x100 + g_cpu.S] = 0xFE; g_cpu.S--;
    func_E9BB();
    assert(find_entity_slot(0) >= 0);

    /* At label_E93F: $4B incremented by 1, $11 holds orig_x_lo=0, $01 holds 0x00|row */
    g_ram[0x4B] = 1;
    g_ram[0x4C] = 0;
    g_ram[0x11] = 0;
    g_ram[0x01] = 0x02;
    kirby_wide_actors_hook_room_init();
    assert(find_entity_slot(1) >= 0);

    /* Frame 1 still blanked during room fade-in; frame 2 rendering turns on */
    kirby_wide_actors_update(1);
    g_ppumask = 0x1E;
    g_ram[0x0180] = 0x04;
    kirby_wide_actors_update(2);

    /* Kill margin enemy 1, advance cam_x so its tile (x=288..303) crosses 4:3 seam (cam_x+248) */
    kill_entity(1);
    set_cam(48, 0);
    kirby_wide_actors_update(3);

    g_ram[0x4B] = 1; g_ram[0x4C] = 0;
    g_cpu.Y = 1;
    assert(kirby_wide_actors_allow_native_spawn() == 0);
    printf("PASS: test_room_init_blanking_preserves_locks\n");
}

/* Test 2: Mid-room blanking (g_ppumask=0 for 10 frames) and pause ($051E=0x07) preserve locks */
static void test_mid_room_blanking_and_pause_preserve_locks(void) {
    reset_env();
    s_fake_prg[ED_PTR + 0] = 0;
    s_fake_prg[ED_PTR + 1] = 1;
    set_entity(0, 2, 2, 0x01); /* x=296 */

    set_cam(0, 0);
    kirby_wide_actors_on_room_load();
    g_ram[0x4B] = 1; g_ram[0x4C] = 0; g_ram[0x11] = 0; g_ram[0x01] = 0x02;
    kirby_wide_actors_hook_room_init();
    assert(find_entity_slot(0) >= 0);
    kirby_wide_actors_update(10);
    kill_entity(0);

    /* 10 frames blanked (e.g. screen flash) */
    g_ppumask = 0x00;
    for (uint64_t f = 11; f <= 20; f++) {
        kirby_wide_actors_update(f);
    }
    /* 10 frames paused */
    g_ppumask = 0x1E;
    g_ram[0x051E] = 0x07;
    for (uint64_t f = 21; f <= 30; f++) {
        kirby_wide_actors_update(f);
    }
    /* Resume gameplay */
    g_ram[0x051E] = 0x00;
    kirby_wide_actors_update(31);

    g_ram[0x4B] = 1; g_ram[0x4C] = 0;
    g_cpu.Y = 0;
    assert(kirby_wide_actors_allow_native_spawn() == 0);
    printf("PASS: test_mid_room_blanking_and_pause_preserve_locks\n");
}

/* Test 3: Lock is legitimately released once spawn coordinate exits widescreen viewport */
static void test_unlock_after_exiting_widescreen_viewport(void) {
    reset_env();
    s_fake_prg[ED_PTR + 0] = 0;
    s_fake_prg[ED_PTR + 1] = 1;
    set_entity(0, 2, 2, 0x01); /* wx = 296 */

    set_cam(0, 0);
    kirby_wide_actors_on_room_load();
    g_ram[0x4B] = 1; g_ram[0x4C] = 0; g_ram[0x11] = 0; g_ram[0x01] = 0x02;
    kirby_wide_actors_hook_room_init();
    kill_entity(0);
    kirby_wide_actors_update(1);

    /* Still locked while near viewport (min_wx = 400 - 96 - 16 = 288 < 296) */
    set_cam(400, 0);
    kirby_wide_actors_update(2);
    g_ram[0x4B] = 1; g_ram[0x4C] = 0; g_cpu.Y = 0;
    assert(kirby_wide_actors_allow_native_spawn() == 0);

    /* Move further right so min_wx = 420 - 96 - 16 = 308 > 296 -> unlocked */
    set_cam(420, 0);
    kirby_wide_actors_update(3);
    g_ram[0x4B] = 1; g_ram[0x4C] = 0; g_cpu.Y = 0;
    assert(kirby_wide_actors_allow_native_spawn() == 1);
    printf("PASS: test_unlock_after_exiting_widescreen_viewport\n");
}

/* Test 4: Slot saturation preserves 4:3 fallback and locks immediately on commit */
static void test_slot_saturation_fallback_and_immediate_commit_lock(void) {
    reset_env();
    /* Entity 0 on screen 1 col 5 (x=336..351, right edge for cam_x=0: cam_x+248+96=344) */
    s_fake_prg[ED_PTR + 0] = 0;
    s_fake_prg[ED_PTR + 1] = 1;
    set_entity(0, 5, 2, 0x01);

    /* Fill all 7 enemy slots 0x09..0x0F with dummy entities */
    for (int slot = 0x09; slot < 0x10; slot++) {
        g_sram[(0x6128 + slot) - 0x6000] = 0x00;
        g_ram[0x0576 + slot] = (uint8_t)(0x80 + slot);
    }

    set_cam(0, 0);
    kirby_wide_actors_on_room_load();
    kirby_wide_actors_update(1);
    kirby_wide_actors_stream_wide_edge(1);
    assert(find_entity_slot(0) < 0);

    /* Free one slot; entity 0 must STILL be allowed on 4:3 seam fallback */
    g_sram[(0x6128 + 0x09) - 0x6000] = 0x80;
    g_ram[0x0576 + 0x09] = 0xFF;

    g_ram[0x4B] = 1; g_ram[0x4C] = 0;
    g_cpu.Y = 0;
    assert(kirby_wide_actors_allow_native_spawn() == 1);

    /* Simulate $EA56 commit and immediate kill WITHOUT calling kirby_wide_actors_update() */
    g_ram[0x100 + g_cpu.S] = 0xFF; g_cpu.S--;
    g_ram[0x100 + g_cpu.S] = 0xFE; g_cpu.S--;
    func_E9BB();
    assert(find_entity_slot(0) == 0x09);
    kill_entity(0);

    /* Must already be locked immediately after commit */
    g_cpu.Y = 0;
    assert(kirby_wide_actors_allow_native_spawn() == 0);
    printf("PASS: test_slot_saturation_fallback_and_immediate_commit_lock\n");
}

/* Test 5: Unaligned cam_x % 16 == 12 scans the extra rightmost column at label_E93F */
static void test_unaligned_cam_x_room_init_right_column(void) {
    reset_env();
    /* cam_x = 12, screen_base_x = 0, pad_px = 96 -> exact_cam_x + 256 + pad_px = 364.
     * Column at x = 352 is screen 1, col 6 (wx = 360). */
    s_fake_prg[ED_PTR + 0] = 0;
    s_fake_prg[ED_PTR + 1] = 1;
    set_entity(0, 6, 3, 0x01);

    set_cam(12, 0);
    kirby_wide_actors_on_room_load();
    g_ram[0x4B] = 1;  /* orig_x_screen (0) + 1 after func_E8DC loop */
    g_ram[0x4C] = 0;
    g_ram[0x11] = 12; /* exact orig_x_lo */
    g_ram[0x01] = 0x03;
    kirby_wide_actors_hook_room_init();

    assert(find_entity_slot(0) >= 0);
    kill_entity(0);
    kirby_wide_actors_update(1);
    g_ram[0x4B] = 1; g_ram[0x4C] = 0; g_cpu.Y = 0;
    assert(kirby_wide_actors_allow_native_spawn() == 0);
    printf("PASS: test_unaligned_cam_x_room_init_right_column\n");
}

/* Test 6: Savestate reload mid-room re-seeds normal enemies in viewport,
 * skips bosses/triggers (0xB0..0xDF), items (is_item_entity), and switches (0x17..0x19) */
static void test_savestate_reload_reseeds_common_not_boss(void) {
    reset_env();
    /* Screen 0: all entities at row=3 (wy=56, inside [16, 168]), none in active slots. */
    s_fake_prg[ED_PTR + 0] = 6;
    set_entity(0, 4, 3, 0x01); /* normal enemy -> LOCKED */
    set_entity(1, 6, 3, 0xB5); /* boss/miniboss trigger -> NOT locked */
    set_entity(2, 7, 3, 0x35); /* item (is_item_entity) -> NOT locked */
    set_entity(3, 8, 3, 0x49); /* item (is_item_entity) -> NOT locked */
    set_entity(4, 9, 3, 0xF1); /* item (is_item_entity) -> NOT locked */
    set_entity(5, 10, 3, 0x17); /* permanent pickup/switch -> NOT locked */

    set_cam(0, 0);
    kirby_wide_actors_on_room_load();
    kirby_wide_actors_update(500);

    /* Simulate savestate reload jumping frame count backward */
    kirby_wide_actors_update(200);

    g_ram[0x4B] = 0; g_ram[0x4C] = 0;
    g_cpu.Y = 0;
    assert(kirby_wide_actors_allow_native_spawn() == 0);

    for (uint8_t id = 1; id <= 5; id++) {
        g_cpu.Y = id;
        assert(kirby_wide_actors_allow_native_spawn() == 1);
    }
    printf("PASS: test_savestate_reload_reseeds_common_not_boss\n");
}

/* Test 7: Grid-aligned savestate snapshot locks last already-streamed edge columns
 * without swallowing the brand-new incoming columns for both r < 8 and r > 8 */
static void test_savestate_reseed_does_not_swallow_new_edge_columns(void) {
    const int test_cam_xs[2] = { 259, 268 }; /* k=16, r=3 and r=12 (both base_x=256) */
    for (int i = 0; i < 2; i++) {
        int save_cam_x = test_cam_xs[i];
        reset_env();
        /* Screen 0: entity 2 at col 11 (wx=184, last streamed left -> LOCKED)
         *           entity 3 at col 10 (wx=168, new incoming left -> NOT locked)
         * Screen 1: empty
         * Screen 2: entity 0 at col 5 (wx=600, last streamed right -> LOCKED)
         *           entity 1 at col 6 (wx=616, new incoming right -> NOT locked) */
        s_fake_prg[ED_PTR + 0] = 2;
        s_fake_prg[ED_PTR + 1] = 2;
        s_fake_prg[ED_PTR + 2] = 4;
        set_entity(0, 11, 3, 0x01); /* wx=184 */
        set_entity(1, 10, 3, 0x01); /* wx=168 */
        set_entity(2, 5, 3, 0x01);  /* wx=600 */
        set_entity(3, 6, 3, 0x01);  /* wx=616 */

        set_cam(save_cam_x, 0);
        kirby_wide_actors_on_room_load();
        kirby_wide_actors_update(500);

        /* Savestate reload at save_cam_x */
        kirby_wide_actors_update(200);

        /* Camera scrolls right to 272 before the first PRG-mapped hook runs */
        set_cam(272, 0);
        kirby_wide_actors_stream_wide_edge(1);
        /* Brand-new right edge entity 3 (wx=616) MUST spawn cleanly */
        assert(find_entity_slot(3) >= 0);

        /* Already-streamed edge entities 0 (wx=184) and 2 (wx=600) MUST be locked */
        g_ram[0x4B] = 0; g_ram[0x4C] = 0; g_cpu.Y = 0;
        assert(kirby_wide_actors_allow_native_spawn() == 0);
        g_ram[0x4B] = 2; g_ram[0x4C] = 0; g_cpu.Y = 2;
        assert(kirby_wide_actors_allow_native_spawn() == 0);

        /* Brand-new left edge entity 1 (wx=168) MUST NOT be locked and spawns on left scroll */
        set_cam(255, 0);
        kirby_wide_actors_stream_wide_edge(0);
        assert(find_entity_slot(1) >= 0);
    }
    printf("PASS: test_savestate_reseed_does_not_swallow_new_edge_columns\n");
}

/* Test 8: Enabling WideActors mid-room (s_tracked_room_key == 0xFFFFFFFF) uses
 * RESEED_ACTIVE_ONLY: locks active slot entities, leaves unspawned margin entities unlocked */
static void test_mid_room_enable_uses_active_only_reseed(void) {
    reset_env();
    kirby_wide_actors_set_enabled(0);
    set_cam(0, 0);
    kirby_wide_actors_update(100); /* clears s_tracked_room_key to 0xFFFFFFFF */

    /* Screen 0: entity 0 active in slot 0x09 (center 4:3)
     * Screen 1: entity 1 inactive in right margin (wx=296, wy=56) */
    s_fake_prg[ED_PTR + 0] = 1;
    s_fake_prg[ED_PTR + 1] = 2;
    set_entity(0, 5, 3, 0x01);
    set_entity(1, 2, 3, 0x01);
    g_sram[(0x6128 + 0x09) - 0x6000] = 0x00;
    g_ram[0x0576 + 0x09] = 0x00;

    kirby_wide_actors_set_enabled(1);
    kirby_wide_actors_update(101); /* schedules RESEED_ACTIVE_ONLY */

    /* Triggers reseed: entity 1 (inactive margin) must NOT be locked */
    g_ram[0x4B] = 1; g_ram[0x4C] = 0; g_cpu.Y = 1;
    assert(kirby_wide_actors_allow_native_spawn() == 1);

    /* Entity 0 was active during reseed, so killing it now must leave it locked */
    kill_entity(0);
    g_ram[0x4B] = 0; g_ram[0x4C] = 0; g_cpu.Y = 0;
    assert(kirby_wide_actors_allow_native_spawn() == 0);
    printf("PASS: test_mid_room_enable_uses_active_only_reseed\n");
}

/* Test 9: WideActors state blob serialization for determinism hashing */
static void test_state_blob_serialization(void) {
    reset_env();
    uint8_t buf_a[4096];
    uint8_t buf_b[4096];

    kirby_wide_actors_set_enabled(0);
    assert(kirby_wide_actors_get_state_blob(buf_a, sizeof(buf_a)) == 0);

    kirby_wide_actors_set_enabled(1);
    assert(kirby_wide_actors_get_state_blob(buf_a, 16) == 0);

    size_t len_a = kirby_wide_actors_get_state_blob(buf_a, sizeof(buf_a));
    size_t len_b = kirby_wide_actors_get_state_blob(buf_b, sizeof(buf_b));
    assert(len_a > 0 && len_a == len_b);
    assert(memcmp(buf_a, buf_b, len_a) == 0);

    /* Mutating a wide-view lock must change the serialized state blob */
    set_cam(0, 0);
    s_fake_prg[ED_PTR + 0] = 1;
    set_entity(0, 5, 3, 0x01);
    g_ram[0x4B] = 0; g_ram[0x4C] = 0; g_cpu.Y = 0;
    assert(kirby_wide_actors_allow_native_spawn() == 1);
    g_sram[(0x6128 + 0x09) - 0x6000] = 0x00;
    g_ram[0x0576 + 0x09] = 0x00;
    kirby_wide_actors_on_native_spawn_committed(0);
    kirby_wide_actors_update(10);

    size_t len_c = kirby_wide_actors_get_state_blob(buf_b, sizeof(buf_b));
    assert(len_c == len_a);
    assert(memcmp(buf_a, buf_b, len_a) != 0);
    printf("PASS: test_state_blob_serialization\n");
}

/* Test 10: Attract-mode demo ($07F4 != 0) suspends WideActors while preserving
 * user preference, resumes cleanly on exit, and reconciles savestate jumps. */
static void test_attract_demo_suspends_and_resumes_wide_actors(void) {
    reset_env();
    /* Screen 0: entity 0 (normal enemy, center 4:3, col=4, row=3 -> wx=72, wy=56)
     *           entity 1 (boss trigger 0xB5, col=6, row=3 -> wx=104, wy=56)
     * Screen 1: entity 2 (normal enemy, right margin, col=2, row=2 -> wx=296, wy=40)
     *           entity 3 (normal enemy, right edge stream, col=5, row=2 -> wx=344, wy=40) */
    s_fake_prg[ED_PTR + 0] = 2;
    s_fake_prg[ED_PTR + 1] = 4;
    set_entity(0, 4, 3, 0x01);
    set_entity(1, 6, 3, 0xB5);
    set_entity(2, 2, 2, 0x01);
    set_entity(3, 5, 2, 0x01);

    set_cam(0, 0);

    /* 1. Normal gameplay (demo flag == 0): WideActors fully active */
    assert(g_ram[KIRBY_DEMO_FLAG_ADDR] == 0);
    assert(kirby_wide_actors_is_enabled() == 1);
    assert(g_wide_actors_enabled == 1);
    assert(g_wide_actors_render_enabled == 1);
    assert(kirby_wide_actors_get_pad_px() == 96);
    assert(kirby_wide_actors_get_render_pad_px() == 96);
    assert(kirby_wide_actors_is_suspended_for_demo() == 0);
    {
        int min_x = 0, max_x = 0;
        assert(kirby_wide_actors_get_cull_bounds(0x08, &min_x, &max_x) == 1);
        assert(min_x == -136 && max_x == 391);
        assert(kirby_wide_actors_get_cull_bounds(0x09, &min_x, &max_x) == 1);
        assert(min_x == -136 && max_x == 391);
    }

    /* 2. Entering attract-mode demo (demo flag = 1): enemy wide-spawning suspends
     * immediately, while 16-bit sprites & Kirby projectile culling stay active */
    g_ram[KIRBY_DEMO_FLAG_ADDR] = 1;
    /* Even BEFORE sync_effective_enabled() runs, fast-path must guard on KIRBY_DEMO_FLAG_ADDR */
    {
        int min_x = 0, max_x = 0;
        assert(kirby_wide_actors_get_cull_bounds(0x09, &min_x, &max_x) == 0);
        assert(kirby_wide_actors_get_cull_bounds(0x08, &min_x, &max_x) == 1);
        assert(min_x == -112 && max_x == 367);
    }
    kirby_wide_actors_on_room_load();
    assert(g_wide_actors_enabled == 0);
    assert(g_wide_actors_render_enabled == 1);
    assert(kirby_wide_actors_get_pad_px() == 0);
    assert(kirby_wide_actors_get_render_pad_px() == 96);
    assert(kirby_wide_actors_is_suspended_for_demo() == 1);
    assert(kirby_wide_actors_is_enabled() == 1); /* user preference preserved */
    {
        int min_x = 0, max_x = 0;
        /* Kirby projectile slots 0x02..0x08 use tight widescreen bounds [-16-pad, 271+pad] */
        for (uint8_t s = 0x02; s <= 0x08; s++) {
            assert(kirby_wide_actors_get_cull_bounds(s, &min_x, &max_x) == 1);
            assert(min_x == -112 && max_x == 367);
        }
        /* Non-projectile slots (Kirby/enemies/items) fall back to native 4:3 culling */
        assert(kirby_wide_actors_get_cull_bounds(0x00, &min_x, &max_x) == 0);
        assert(kirby_wide_actors_get_cull_bounds(0x01, &min_x, &max_x) == 0);
        assert(kirby_wide_actors_get_cull_bounds(0x09, &min_x, &max_x) == 0);
        assert(kirby_wide_actors_get_cull_bounds(0x0C, &min_x, &max_x) == 0);
        assert(kirby_wide_actors_get_cull_bounds(0x11, &min_x, &max_x) == 0);
    }

    /* Margin hooks must NOT spawn any entities during demo */
    g_ram[0x4B] = 1; g_ram[0x4C] = 0; g_ram[0x11] = 0; g_ram[0x01] = 0x02;
    kirby_wide_actors_hook_room_init();
    assert(find_entity_slot(2) < 0);
    kirby_wide_actors_stream_wide_edge(1);
    assert(find_entity_slot(3) < 0);

    /* Native 4:3 spawn must remain allowed */
    g_ram[0x4B] = 1; g_ram[0x4C] = 0; g_cpu.Y = 2;
    assert(kirby_wide_actors_allow_native_spawn() == 1);
    kirby_wide_actors_update(10);
    assert(g_wide_actors_enabled == 0);
    assert(kirby_wide_actors_is_suspended_for_demo() == 1);

    /* 3. Exiting attract-mode demo (demo flag = 0): WideActors resumes automatically */
    g_ram[KIRBY_DEMO_FLAG_ADDR] = 0;
    kirby_wide_actors_update(11);
    assert(g_wide_actors_enabled == 1);
    assert(kirby_wide_actors_get_pad_px() == 96);
    assert(kirby_wide_actors_is_suspended_for_demo() == 0);
    assert(kirby_wide_actors_is_enabled() == 1);

    kirby_wide_actors_on_room_load();
    g_ram[0x4B] = 1; g_ram[0x4C] = 0; g_ram[0x11] = 0; g_ram[0x01] = 0x02;
    kirby_wide_actors_hook_room_init();
    assert(find_entity_slot(2) >= 0);
    kill_entity(2);
    g_ram[0x4B] = 1; g_ram[0x4C] = 0; g_cpu.Y = 2;
    assert(kirby_wide_actors_allow_native_spawn() == 0);

    /* 4. Disabling WideActors during demo stays disabled after exiting demo */
    g_ram[KIRBY_DEMO_FLAG_ADDR] = 1;
    kirby_wide_actors_update(12);
    assert(kirby_wide_actors_is_suspended_for_demo() == 1);
    kirby_wide_actors_set_enabled(0);
    assert(kirby_wide_actors_is_enabled() == 0);
    assert(g_wide_actors_render_enabled == 0);
    assert(kirby_wide_actors_get_render_pad_px() == 0);
    assert(kirby_wide_actors_is_suspended_for_demo() == 0);
    {
        int min_x = 0, max_x = 0;
        assert(kirby_wide_actors_get_cull_bounds(0x08, &min_x, &max_x) == 0);
        assert(kirby_wide_actors_get_cull_bounds(0x09, &min_x, &max_x) == 0);
    }
    g_ram[KIRBY_DEMO_FLAG_ADDR] = 0;
    kirby_wide_actors_update(13);
    assert(g_wide_actors_enabled == 0);
    assert(g_wide_actors_render_enabled == 0);
    assert(kirby_wide_actors_get_pad_px() == 0);

    /* 5. Savestate transitions crossing gameplay <-> demo */
    kirby_wide_actors_set_enabled(1);
    kirby_wide_actors_on_room_load();
    /* Lock entity 2 in gameplay */
    g_ram[0x4B] = 1; g_ram[0x4C] = 0; g_ram[0x11] = 0; g_ram[0x01] = 0x02;
    kirby_wide_actors_hook_room_init();
    assert(find_entity_slot(2) >= 0);
    kill_entity(2);
    kirby_wide_actors_update(14);
    g_ram[0x4B] = 1; g_ram[0x4C] = 0; g_cpu.Y = 2;
    assert(kirby_wide_actors_allow_native_spawn() == 0);

    /* Savestate jump: gameplay (frame 14) -> attract demo (frame 120, demo flag = 1) */
    g_ram[KIRBY_DEMO_FLAG_ADDR] = 1;
    kirby_wide_actors_update(120);
    assert(g_wide_actors_enabled == 0);
    assert(kirby_wide_actors_is_suspended_for_demo() == 1);
    g_ram[0x4B] = 1; g_ram[0x4C] = 0; g_cpu.Y = 2;
    assert(kirby_wide_actors_allow_native_spawn() == 1);

    /* Savestate jump: attract demo (frame 120) -> gameplay (frame 500, demo flag = 0) */
    g_ram[KIRBY_DEMO_FLAG_ADDR] = 0;
    kirby_wide_actors_update(500);
    assert(g_wide_actors_enabled == 1);
    assert(kirby_wide_actors_is_suspended_for_demo() == 0);
    /* Must schedule RESEED_FULL_VIEWPORT: common enemy 0 locked, boss trigger 1 allowed */
    g_ram[0x4B] = 0; g_ram[0x4C] = 0;
    g_cpu.Y = 0;
    assert(kirby_wide_actors_allow_native_spawn() == 0);
    g_cpu.Y = 1;
    assert(kirby_wide_actors_allow_native_spawn() == 1);
    printf("PASS: test_attract_demo_suspends_and_resumes_wide_actors\n");
}

/* Test 11: Warp Star despawn clears wide-view lock so normal backtracking respawns cleanly */
static void test_warpstar_despawn_clears_lock_for_clean_respawn(void) {
    reset_env();
    /* Place Warp Star (entity 4, type 0xF7) at screen 3, col 8, row 6 (wx=904, wy=104) */
    s_fake_prg[ED_PTR + 0] = 0;
    s_fake_prg[ED_PTR + 1] = 0;
    s_fake_prg[ED_PTR + 2] = 0;
    s_fake_prg[ED_PTR + 3] = 5;
    s_fake_prg[ED_PTR + 4] = 5;
    s_fake_prg[ED_PTR + 5] = 5;
    for (uint8_t i = 0; i < 4; i++) set_entity(i, 0, 0, 0x01);
    set_entity(4, 8, 6, 0xF7);

    set_cam(560, 0);
    kirby_wide_actors_on_room_load();
    kirby_wide_actors_update(1);
    kirby_wide_actors_stream_wide_edge(1); /* 560 + 248 + 96 = 904 */
    int ws_slot = find_entity_slot(4);
    assert(ws_slot >= 0x09 && ws_slot < 0x12);

    /* Simulate Warp Star despawning at cam_x = 552 (dx = 352 >= 256 + 96):
     * slot becomes inactive ($6128 + slot |= 0x80) while keeping stale $0576 + slot == 4. */
    set_cam(552, 0);
    kirby_wide_actors_on_warpstar_despawn((uint8_t)ws_slot);
    g_sram[(0x6128 + ws_slot) - 0x6000] = 0x80;
    kirby_wide_actors_update(2);

    /* Player walks right without any projectile stealing ws_slot: Warp Star must respawn cleanly */
    set_cam(560, 0);
    kirby_wide_actors_update(3);
    kirby_wide_actors_stream_wide_edge(1);
    assert(find_entity_slot(4) >= 0x09);
    printf("PASS: test_warpstar_despawn_clears_lock_for_clean_respawn\n");
}

/* Test 12: Stale-slot projectile reuse on Warp Star promotes wide-view lock against 4:3 double-spawn */
static void test_warpstar_stale_slot_skip_promotes_lock_against_43_double_spawn(void) {
    reset_env();
    /* Place Warp Star (entity 4, type 0xF7) at screen 3, col 8, row 6 (wx=904, wy=104) */
    s_fake_prg[ED_PTR + 0] = 0;
    s_fake_prg[ED_PTR + 1] = 0;
    s_fake_prg[ED_PTR + 2] = 0;
    s_fake_prg[ED_PTR + 3] = 5;
    s_fake_prg[ED_PTR + 4] = 5;
    s_fake_prg[ED_PTR + 5] = 5;
    for (uint8_t i = 0; i < 4; i++) set_entity(i, 0, 0, 0x01);
    set_entity(4, 8, 6, 0xF7);

    set_cam(560, 0);
    kirby_wide_actors_on_room_load();
    kirby_wide_actors_update(1);
    kirby_wide_actors_stream_wide_edge(1);
    int ws_slot = find_entity_slot(4);
    assert(ws_slot >= 0x09);

    /* Despawn at cam_x = 552, leaving stale $0576 + ws_slot == 4 */
    set_cam(552, 0);
    kirby_wide_actors_on_warpstar_despawn((uint8_t)ws_slot);
    g_sram[(0x6128 + ws_slot) - 0x6000] = 0x80;
    assert(g_ram[0x0576 + ws_slot] == 4);

    /* Shotzo projectile (cls 0x51) reuses ws_slot via $CBA2 without clearing $0576 + ws_slot */
    g_sram[(0x6128 + ws_slot) - 0x6000] = 0x51;
    kirby_wide_actors_update(2);

    /* Walk right 8 px to cam_x = 560: wide edge sees active slot with stale e=4 -> skips & promotes lock */
    set_cam(560, 0);
    kirby_wide_actors_stream_wide_edge(1);
    assert(g_sram[(0x6128 + ws_slot) - 0x6000] == 0x51); /* still projectile, Warp Star did not spawn */

    /* Projectile expires well before native 4:3 seam at cam_x = 656 */
    g_sram[(0x6128 + ws_slot) - 0x6000] = 0x80;
    set_cam(656, 0);
    kirby_wide_actors_update(3);

    /* Native 4:3 spawner at cam_x = 656 must STILL be blocked by the promoted wide-view lock */
    g_ram[0x4B] = 3; g_ram[0x4C] = 0;
    g_cpu.Y = 4;
    assert(kirby_wide_actors_allow_native_spawn() == 0);

    /* If player later backtracks past cam_x = 535 (wx=904 > cam_x + 368), lock unlocks again */
    set_cam(535, 0);
    kirby_wide_actors_update(4);
    set_cam(560, 0);
    kirby_wide_actors_update(5);
    kirby_wide_actors_stream_wide_edge(1);
    assert(find_entity_slot(4) >= 0x09);
    printf("PASS: test_warpstar_stale_slot_skip_promotes_lock_against_43_double_spawn\n");
}

/* Test 13: Non-Warp-Star items (e.g. 0x36 Maxim Tomato/1-Up) are NOT skip-locked by stale slots */
static void test_non_warpstar_item_not_skip_locked_by_stale_slot(void) {
    reset_env();
    /* Place item (entity 0, type 0x36) at screen 3, col 8, row 6 (wx=904, wy=104) */
    s_fake_prg[ED_PTR + 0] = 0;
    s_fake_prg[ED_PTR + 1] = 0;
    s_fake_prg[ED_PTR + 2] = 0;
    s_fake_prg[ED_PTR + 3] = 1;
    s_fake_prg[ED_PTR + 4] = 1;
    s_fake_prg[ED_PTR + 5] = 1;
    set_entity(0, 8, 6, 0x36);

    set_cam(560, 0);
    kirby_wide_actors_on_room_load();
    kirby_wide_actors_update(1);

    /* Simulate unrelated active projectile in slot 10 carrying stale $0576 + 10 == 0 */
    g_sram[(0x6128 + 10) - 0x6000] = 0x51;
    g_ram[0x0576 + 10] = 0;

    /* Wide edge skips entity 0 while stale slot is active, but must NOT promote s_spawned_in_wide_view[0] */
    kirby_wide_actors_stream_wide_edge(1);

    /* Once the projectile expires before cam_x = 656, native 4:3 spawn must still be allowed */
    g_sram[(0x6128 + 10) - 0x6000] = 0x80;
    set_cam(656, 0);
    kirby_wide_actors_update(2);
    g_ram[0x4B] = 3; g_ram[0x4C] = 0;
    g_cpu.Y = 0;
    assert(kirby_wide_actors_allow_native_spawn() == 1);
    printf("PASS: test_non_warpstar_item_not_skip_locked_by_stale_slot\n");
}

/* Test 14: Triggers 0x8F, 0xAD..0xAF, 0xFC..0xFD (cls 0x0C) and 0xFE..0xFF (cls 0x6F)
 * are excluded from wide-edge spawning and protected from savestate viewport re-seed,
 * while 0xFB (Cannon) and 0xF0..0xFA (Warp Stars) remain valid items. */
static void test_trigger_exclusions_and_item_classification(void) {
    static const uint8_t k_triggers[] = { 0x8F, 0xAD, 0xAE, 0xAF, 0xFC, 0xFD, 0xFE, 0xFF };
    reset_env();
    /* Place all 8 trigger types in right-edge stream column (screen 1, col 5, wx=344) */
    s_fake_prg[ED_PTR + 0] = 0;
    s_fake_prg[ED_PTR + 1] = (uint8_t)(sizeof(k_triggers) + 1);
    for (size_t i = 0; i < sizeof(k_triggers); i++) {
        set_entity((uint8_t)i, 5, (uint8_t)(i + 1), k_triggers[i]);
    }
    /* Also place Cannon (0xFB) at row 10 in the same column */
    uint8_t cannon_id = (uint8_t)sizeof(k_triggers);
    set_entity(cannon_id, 5, 10, 0xFB);

    set_cam(0, 0);
    kirby_wide_actors_on_room_load();
    kirby_wide_actors_update(1);
    kirby_wide_actors_stream_wide_edge(1); /* 0 + 248 + 96 = 344 -> screen 1, col 5 */

    for (size_t i = 0; i < sizeof(k_triggers); i++) {
        assert(find_entity_slot((uint8_t)i) < 0);
    }
    assert(find_entity_slot(cannon_id) >= 0x09);

    /* Verify triggers are also protected from savestate viewport re-seed */
    reset_env();
    s_fake_prg[ED_PTR + 0] = (uint8_t)sizeof(k_triggers);
    for (size_t i = 0; i < sizeof(k_triggers); i++) {
        set_entity((uint8_t)i, (uint8_t)(i + 2), 3, k_triggers[i]);
    }
    set_cam(0, 0);
    kirby_wide_actors_on_room_load();
    kirby_wide_actors_update(500);
    kirby_wide_actors_update(200); /* triggers RESEED_FULL_VIEWPORT */
    g_ram[0x4B] = 0; g_ram[0x4C] = 0;
    for (size_t i = 0; i < sizeof(k_triggers); i++) {
        g_cpu.Y = (uint8_t)i;
        assert(kirby_wide_actors_allow_native_spawn() == 1);
    }
    printf("PASS: test_trigger_exclusions_and_item_classification\n");
}

/* Test 15: KEEP_FREE = 3 slot reservation (enemies max_slot=0x0F, items max_slot=0x10) */
static void test_keep_free_3_slot_reservation(void) {
    reset_env();
    /* Screen 1 col 5 (wx=344): entity 0 = enemy (0x01), entity 1 = item (0x35), entity 2 = Warp Star (0xF7) */
    s_fake_prg[ED_PTR + 0] = 0;
    s_fake_prg[ED_PTR + 1] = 3;
    set_entity(0, 5, 2, 0x01);
    set_entity(1, 5, 4, 0x35);
    set_entity(2, 5, 6, 0xF7);

    /* Occupy slots 0x09..0x0E (6 slots busy, 3 slots 0x0F..0x11 free) */
    for (int slot = 0x09; slot < 0x0F; slot++) {
        g_sram[(0x6128 + slot) - 0x6000] = 0x00;
        g_ram[0x0576 + slot] = (uint8_t)(0x80 + slot);
    }

    set_cam(0, 0);
    kirby_wide_actors_on_room_load();
    kirby_wide_actors_update(1);
    kirby_wide_actors_stream_wide_edge(1);

    /* Enemy 0 must NOT wide-spawn (max_slot=0x0F is full) */
    assert(find_entity_slot(0) < 0);
    /* Item 1 CAN wide-spawn into slot 0x0F (max_slot=0x10 had 1 free slot) */
    assert(find_entity_slot(1) == 0x0F);
    /* Warp Star 2 must NOT wide-spawn into reserved slots 0x10..0x11 */
    assert(find_entity_slot(2) < 0);
    printf("PASS: test_keep_free_3_slot_reservation\n");
}

/* Test 16: Heavy Mole tunnel (room 0x000C) suppresses wide-edge spawning */
static void test_heavy_mole_room_suppresses_wide_spawning(void) {
    reset_env();
    g_ram[0x055E] = 0x0C;
    g_ram[0x055F] = 0x00;
    s_fake_prg[ED_PTR + 0] = 0;
    s_fake_prg[ED_PTR + 1] = 1;
    set_entity(0, 5, 2, 0x01);

    set_cam(0, 0);
    kirby_wide_actors_on_room_load();
    kirby_wide_actors_update(1);
    kirby_wide_actors_stream_wide_edge(1);
    assert(find_entity_slot(0) < 0);
    printf("PASS: test_heavy_mole_room_suppresses_wide_spawning\n");
}

int main(void) {
    test_room_init_blanking_preserves_locks();
    test_mid_room_blanking_and_pause_preserve_locks();
    test_unlock_after_exiting_widescreen_viewport();
    test_slot_saturation_fallback_and_immediate_commit_lock();
    test_unaligned_cam_x_room_init_right_column();
    test_savestate_reload_reseeds_common_not_boss();
    test_savestate_reseed_does_not_swallow_new_edge_columns();
    test_mid_room_enable_uses_active_only_reseed();
    test_state_blob_serialization();
    test_attract_demo_suspends_and_resumes_wide_actors();
    test_warpstar_despawn_clears_lock_for_clean_respawn();
    test_warpstar_stale_slot_skip_promotes_lock_against_43_double_spawn();
    test_non_warpstar_item_not_skip_locked_by_stale_slot();
    test_trigger_exclusions_and_item_classification();
    test_keep_free_3_slot_reservation();
    test_heavy_mole_room_suppresses_wide_spawning();
    printf("All 16 WideActors lock lifecycle tests PASSED.\n");
    return 0;
}
