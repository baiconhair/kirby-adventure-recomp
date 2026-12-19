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
                  (enemy_type >= 0xF0);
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

/* Test 6: Savestate reload mid-room re-seeds normal enemies in viewport, skips bosses/triggers */
static void test_savestate_reload_reseeds_common_not_boss(void) {
    reset_env();
    /* Screen 0: entity 0 (normal enemy 0x01) at col=4, row=3 (wx=72, wy=56)
     *           entity 1 (boss trigger 0xB5) at col=6, row=3 (wx=104, wy=56)
     * Both inside viewport [0-96, 0+256+96] x [0, 184], neither in active slots. */
    s_fake_prg[ED_PTR + 0] = 2;
    set_entity(0, 4, 3, 0x01);
    set_entity(1, 6, 3, 0xB5);

    set_cam(0, 0);
    kirby_wide_actors_on_room_load();
    kirby_wide_actors_update(500);

    /* Simulate savestate reload jumping frame count backward */
    kirby_wide_actors_update(200);

    g_ram[0x4B] = 0; g_ram[0x4C] = 0;
    g_cpu.Y = 0;
    assert(kirby_wide_actors_allow_native_spawn() == 0);

    g_cpu.Y = 1;
    assert(kirby_wide_actors_allow_native_spawn() == 1);
    printf("PASS: test_savestate_reload_reseeds_common_not_boss\n");
}

int main(void) {
    test_room_init_blanking_preserves_locks();
    test_mid_room_blanking_and_pause_preserve_locks();
    test_unlock_after_exiting_widescreen_viewport();
    test_slot_saturation_fallback_and_immediate_commit_lock();
    test_unaligned_cam_x_room_init_right_column();
    test_savestate_reload_reseeds_common_not_boss();
    printf("All 6 WideActors lock lifecycle tests PASSED.\n");
    return 0;
}
