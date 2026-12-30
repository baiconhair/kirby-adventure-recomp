#define _POSIX_C_SOURCE 200809L
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include "apu.h"
#include "color_lut.h"
#include "config.h"
#include "crc32.h"
#include "mapper.h"
#include "mod_audio.h"
#include "mod_savestate.h"
#include "nes_runtime.h"
#include "nes_video.h"
#include "save_ram.h"
#include "savestate.h"

/* ---- Runtime / PPU / Mapper / APU globals & stubs for standalone testing ---- */
CPU6502State g_cpu;
uint8_t  g_ram[0x0800];
uint8_t  g_sram[0x2000];
uint8_t  g_chr_ram[0x2000];
uint8_t  g_ppu_oam[0x100];
uint8_t  g_ppu_pal[0x20];
uint8_t  g_ppu_nt[0x1000];
uint8_t  g_ppuctrl = 0;
uint8_t  g_ppumask = 0;
uint8_t  g_ppustatus = 0;
uint8_t  g_oamaddr = 0;
uint8_t  g_ppuscroll_x = 0;
uint8_t  g_ppuscroll_y = 0;
uint16_t g_ppuaddr = 0;
uint8_t  g_controller1_buttons = 0;
uint8_t  g_controller2_buttons = 0;
uint8_t  g_ppuscroll_x_hud = 0;
uint8_t  g_ppuscroll_y_hud = 0;
uint8_t  g_ppuctrl_hud = 0;
int32_t  g_spr0_split_active = 0;
int32_t  g_spr0_reads_ctr_legacy = 0;
int16_t  g_oam_x16[64];
int16_t  g_ws_shadow_x16[64];
int16_t  g_ws_obj_true_rel = 0;
uint8_t  g_ws_obj_rel8 = 0;
uint8_t  g_ws_obj_ctx_valid = 0;
int32_t  g_zapper_x = 0;
int32_t  g_zapper_y = 0;
int32_t  g_zapper_trigger = 0;
uint64_t g_frame_count = 0;

int       g_widescreen_left = 0;
int       g_widescreen_right = 0;
int       g_render_width = 256;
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

/* Controllable stub state for savestate / save_ram */
static char        s_exe_dir[512] = "/tmp/";
static uint8_t     s_ppuaddr_latch = 0, s_scroll_latch = 0;
static MapperState s_mapper_state;
static uint8_t     s_rt_blob[16];
static uint8_t     s_apu_blob[16];
static uint16_t    s_resume_pc = 0;
static int         s_resume_valid = 0;
static int         s_resume_charged = 0;
static uint16_t    s_last_req_pc = 0;
static uint16_t    s_last_rebase_pc = 0;
static int         s_audio_stop_calls = 0;
static int         s_session_reset_calls = 0;

void nesrecomp_exe_dir(char *out, size_t max_len) {
    snprintf(out, max_len, "%s", s_exe_dir);
}

void runtime_get_latch_state(uint8_t *a, uint8_t *s) { *a = s_ppuaddr_latch; *s = s_scroll_latch; }
void runtime_set_latch_state(uint8_t a, uint8_t s) { s_ppuaddr_latch = a; s_scroll_latch = s; }

int runtime_get_state_blob(uint8_t *buf, int cap) {
    if (!buf || cap < (int)sizeof(s_rt_blob)) return 0;
    memcpy(buf, s_rt_blob, sizeof(s_rt_blob));
    return (int)sizeof(s_rt_blob);
}

int runtime_validate_state_blob(const uint8_t *buf, int len) {
    return (buf != NULL && len == (int)sizeof(s_rt_blob)) ? 1 : 0;
}

int runtime_set_state_blob(const uint8_t *buf, int len) {
    if (!buf || len != (int)sizeof(s_rt_blob)) return 0;
    memcpy(s_rt_blob, buf, sizeof(s_rt_blob));
    return 1;
}

int apu_get_state_blob(uint8_t *buf, int cap) {
    if (!buf || cap < (int)sizeof(s_apu_blob)) return 0;
    memcpy(buf, s_apu_blob, sizeof(s_apu_blob));
    return (int)sizeof(s_apu_blob);
}

int apu_validate_state_blob(const uint8_t *buf, int len) {
    return (buf != NULL && len == (int)sizeof(s_apu_blob)) ? 1 : 0;
}

int apu_set_state_blob(const uint8_t *buf, int len) {
    if (!buf || len != (int)sizeof(s_apu_blob)) return 0;
    memcpy(s_apu_blob, buf, sizeof(s_apu_blob));
    return 1;
}

void mapper_get_state(MapperState *out) { *out = s_mapper_state; }
void mapper_set_state(const MapperState *in) { s_mapper_state = *in; }

int runtime_get_savestate_resume(uint16_t *pc, int *tick_charged) {
    if (pc) *pc = s_resume_pc;
    if (tick_charged) *tick_charged = s_resume_charged;
    return s_resume_valid;
}

void runtime_request_guest_resume(uint16_t pc, int tick_charged) {
    s_last_req_pc = pc;
    s_resume_charged = tick_charged;
}

void runtime_rebase_frame_resume(uint16_t pc, int tick_charged) {
    s_last_rebase_pc = pc;
    (void)tick_charged;
}

void runtime_notify_session_reset(void) { s_session_reset_calls++; }
void nes_mod_audio_stop_all(void) { s_audio_stop_calls++; }

/* Mod savestate hook for testing id-keyed records & validator rejection */
static uint32_t s_mod_val = 0;
static int      s_mod_allow_validate = 1;

static int test_mod_get(uint8_t *buf, int cap) {
    if (!buf || cap < 4) return -1;
    memcpy(buf, &s_mod_val, 4);
    return 4;
}

static int test_mod_set(const uint8_t *buf, int len) {
    if (!buf || len != 4) return 0;
    memcpy(&s_mod_val, buf, 4);
    return 1;
}

static int test_mod_validate(const uint8_t *buf, int len) {
    if (!s_mod_allow_validate) return 0;
    return (buf != NULL && len == 4) ? 1 : 0;
}

/* ---- Test harness ---- */
static int g_failures = 0;
static int g_tests_run = 0;

#define EXPECT(cond, msg) do { \
    if (!(cond)) { \
        fprintf(stderr, "FAIL [%s:%d]: %s\n", __FILE__, __LINE__, msg); \
        g_failures++; \
    } \
} while (0)

static void seed_machine_state(uint8_t seed) {
    g_cpu.A = (uint8_t)(0x10 + seed);
    g_cpu.X = (uint8_t)(0x20 + seed);
    g_cpu.Y = (uint8_t)(0x30 + seed);
    g_cpu.S = 0xFA;
    g_cpu.P = 0x24;
    g_cpu.N = 1; g_cpu.V = 0; g_cpu.D = 0; g_cpu.I = 1; g_cpu.Z = 0; g_cpu.C = 1;
    for (size_t i = 0; i < sizeof(g_ram); i++)     g_ram[i]     = (uint8_t)((i + seed) & 0xFF);
    for (size_t i = 0; i < sizeof(g_sram); i++)    g_sram[i]    = (uint8_t)((i * 3 + seed) & 0xFF);
    for (size_t i = 0; i < sizeof(g_chr_ram); i++) g_chr_ram[i] = (uint8_t)((i * 5 + seed) & 0xFF);
    for (size_t i = 0; i < sizeof(g_ppu_oam); i++) g_ppu_oam[i] = (uint8_t)((i + seed * 2) & 0xFF);
    for (size_t i = 0; i < sizeof(g_ppu_pal); i++) g_ppu_pal[i] = (uint8_t)((i + seed) & 0x3F);
    for (size_t i = 0; i < sizeof(g_ppu_nt); i++)  g_ppu_nt[i]  = (uint8_t)((i * 7 + seed) & 0xFF);
    g_ppuctrl = 0x88; g_ppumask = 0x1E; g_ppustatus = 0x80; g_oamaddr = 0x04;
    g_ppuscroll_x = 42; g_ppuscroll_y = 12; g_ppuaddr = 0x2140;
    s_ppuaddr_latch = 1; s_scroll_latch = 1;
    memset(&s_mapper_state, 0, sizeof(s_mapper_state));
    s_mapper_state.current_bank = 5;
    s_mapper_state.mirroring = 3;
    for (size_t i = 0; i < sizeof(s_rt_blob); i++)  s_rt_blob[i]  = (uint8_t)(0xA0 + i + seed);
    for (size_t i = 0; i < sizeof(s_apu_blob); i++) s_apu_blob[i] = (uint8_t)(0xB0 + i + seed);
    g_controller1_buttons = 0x81; g_controller2_buttons = 0x00;
    g_frame_count = 12345u + seed;
    s_resume_pc = (uint16_t)(0xC100u + seed);
    s_resume_valid = 1;
    s_resume_charged = 1;
    s_mod_val = 0xDEADBEEFu ^ (uint32_t)seed;
}

static void test_savestate_roundtrip_crc_and_rotating_undo(const char *tmpdir) {
    g_tests_run++;
    EXPECT(nes_mod_register_savestate_hook("test.mod", test_mod_get, test_mod_set) == 1,
           "register mod savestate hook");
    EXPECT(nes_mod_register_savestate_validator("test.mod", test_mod_validate) == 1,
           "register mod savestate validator");
    s_mod_allow_validate = 1;

    seed_machine_state(7);

    /* Base size & partitions invariants */
    EXPECT(savestate_base_size() == 23720u, "V7 savestate_base_size == 23720");
    size_t cpu_end = 0, ppu_end = 0;
    savestate_partitions(&cpu_end, &ppu_end);
    EXPECT(cpu_end > 9u && ppu_end > cpu_end && ppu_end < 9u + savestate_base_size(),
           "savestate partitions strictly ordered inside base image");

    /* Undersized serialize reports exact *need */
    uint8_t tiny[64];
    size_t need = 0;
    EXPECT(savestate_serialize_ex(tiny, sizeof(tiny), &need) == 0 && need > 23720u,
           "undersized serialize fails and reports required size");

    uint8_t *img1 = (uint8_t *)malloc(32768);
    uint8_t *img2 = (uint8_t *)malloc(32768);
    EXPECT(img1 != NULL && img2 != NULL, "allocated serialize buffers");
    if (!img1 || !img2) { free(img1); free(img2); return; }

    size_t len1 = savestate_serialize(img1, 32768);
    size_t len2 = savestate_serialize(img2, 32768);
    EXPECT(len1 > 23720u && len1 == len2, "deterministic serialize length");
    uint32_t crc1 = crc32_compute(img1, len1);
    uint32_t crc2 = crc32_compute(img2, len2);
    EXPECT(crc1 == crc2 && memcmp(img1, img2, len1) == 0, "deterministic byte-identical CRC32");

    /* savestate_describe_offset names header, RAM field, and mod payload */
    char desc[64];
    savestate_describe_offset(img1, len1, 0, desc, sizeof(desc));
    EXPECT(strncmp(desc, "header+", 7) == 0, "describe_offset header");
    savestate_describe_offset(img1, len1, 9 + 11 + 0x10, desc, sizeof(desc));
    EXPECT(strncmp(desc, "ram+", 4) == 0, "describe_offset ram field");
    savestate_describe_offset(img1, len1, len1 - 2, desc, sizeof(desc));
    EXPECT(strncmp(desc, "mod[test.mod]+", 14) == 0, "describe_offset mod record payload");

    /* Scramble all state and restore */
    seed_machine_state(99);
    s_audio_stop_calls = 0;
    s_session_reset_calls = 0;
    s_last_req_pc = 0;
    s_last_rebase_pc = 0;

    EXPECT(savestate_deserialize(img1, len1, SAVESTATE_LOAD_QUIET) == 1, "deserialize succeeds");
    EXPECT(g_cpu.A == 0x17 && g_ram[0x123] == (uint8_t)((0x123 + 7) & 0xFF), "CPU & RAM restored");
    EXPECT(g_sram[0x100] == (uint8_t)((0x100 * 3 + 7) & 0xFF), "SRAM restored");
    EXPECT(g_frame_count == 12352u && s_mapper_state.current_bank == 5, "frame_count & mapper restored");
    EXPECT(s_ppuaddr_latch == 1 && s_scroll_latch == 1, "PPU latches restored");
    EXPECT(s_mod_val == (0xDEADBEEFu ^ 7u), "mod hook payload restored");
    EXPECT(s_audio_stop_calls == 1 && s_session_reset_calls == 1, "audio stop & session reset notified");
    EXPECT(s_last_req_pc == 0xC107u && s_last_rebase_pc == 0xC107u, "guest resume & rebase invoked");

    /* File save/load + 3-slot rotating undo backups */
    char u1[512], u2[512], u3[512];
    snprintf(u1, sizeof(u1), "%s/undo_1.sav", tmpdir);
    snprintf(u2, sizeof(u2), "%s/undo_2.sav", tmpdir);
    snprintf(u3, sizeof(u3), "%s/undo_3.sav", tmpdir);

    for (uint8_t step = 1; step <= 4; step++) {
        /* Rotate u2->u3, u1->u2, save fresh state into u1 */
        rename(u2, u3);
        rename(u1, u2);
        seed_machine_state(step);
        EXPECT(savestate_save(u1) == 1, "savestate_save undo_1 succeeds");
    }
    /* After 4 saves (seeds 1,2,3,4): undo_1=4, undo_2=3, undo_3=2 */
    EXPECT(savestate_load(u3) == 1 && g_frame_count == 12345u + 2u, "undo_3 holds seed 2");
    EXPECT(savestate_load(u2) == 1 && g_frame_count == 12345u + 3u, "undo_2 holds seed 3");
    EXPECT(savestate_load(u1) == 1 && g_frame_count == 12345u + 4u, "undo_1 holds seed 4");

    remove(u1); remove(u2); remove(u3);
    free(img1); free(img2);
}

static void test_savestate_rejection_guards(const char *tmpdir) {
    g_tests_run++;
    seed_machine_state(11);
    s_mod_allow_validate = 1;

    uint8_t *img = (uint8_t *)malloc(32768);
    EXPECT(img != NULL, "alloc image buffer");
    if (!img) return;
    size_t len = savestate_serialize(img, 32768);
    EXPECT(len > 23720u, "baseline serialize succeeded");

    /* Snapshot live frame_count so we verify rejected loads do NOT mutate machine state */
    seed_machine_state(55);
    uint64_t live_fc = g_frame_count;
    uint8_t  live_a  = g_cpu.A;

    /* 1. NULL / truncated header */
    EXPECT(savestate_deserialize(NULL, len, SAVESTATE_LOAD_QUIET) == 0, "NULL buf rejected");
    EXPECT(savestate_deserialize(img, 4, SAVESTATE_LOAD_QUIET) == 0, "short header rejected");

    /* 2. Bad magic */
    uint8_t *bad = (uint8_t *)malloc(len);
    memcpy(bad, img, len);
    bad[0] = 'X';
    EXPECT(savestate_deserialize(bad, len, SAVESTATE_LOAD_QUIET) == 0, "bad magic rejected");

    /* 3. Version mismatch */
    memcpy(bad, img, len);
    bad[4] = 6;
    EXPECT(savestate_deserialize(bad, len, SAVESTATE_LOAD_QUIET) == 0, "old version 6 rejected");
    bad[4] = 8;
    EXPECT(savestate_deserialize(bad, len, SAVESTATE_LOAD_QUIET) == 0, "future version 8 rejected");

    /* 4. Base size mismatch & truncation */
    memcpy(bad, img, len);
    uint32_t wrong_sz = 100;
    memcpy(bad + 5, &wrong_sz, 4);
    EXPECT(savestate_deserialize(bad, len, SAVESTATE_LOAD_QUIET) == 0, "mismatched base size rejected");
    EXPECT(savestate_deserialize(img, 9 + 23720u - 1, SAVESTATE_LOAD_QUIET) == 0, "truncated base rejected");
    EXPECT(savestate_deserialize(img, 9 + 23720u, SAVESTATE_LOAD_QUIET) == 0, "missing mod_count rejected");
    EXPECT(savestate_deserialize(img, len - 1, SAVESTATE_LOAD_QUIET) == 0, "truncated mod payload rejected");

    /* 5. Corrupt mod_count > 32 */
    memcpy(bad, img, len);
    uint16_t huge_mods = 99;
    memcpy(bad + 9 + 23720u, &huge_mods, 2);
    EXPECT(savestate_deserialize(bad, len, SAVESTATE_LOAD_QUIET) == 0, "mod_count > 32 rejected");

    /* 6. Mod validator rejection leaves live state completely untouched */
    s_mod_allow_validate = 0;
    EXPECT(savestate_deserialize(img, len, SAVESTATE_LOAD_QUIET) == 0, "validator rejection fails load");
    s_mod_allow_validate = 1;

    EXPECT(g_frame_count == live_fc && g_cpu.A == live_a, "all rejected loads leave live state untouched");

    /* 7. File load of missing / truncated file */
    char miss[512], trunc_f[512];
    snprintf(miss, sizeof(miss), "%s/no_such_state.sav", tmpdir);
    snprintf(trunc_f, sizeof(trunc_f), "%s/trunc_state.sav", tmpdir);
    remove(miss);
    EXPECT(savestate_load(miss) == 0, "savestate_load missing file returns 0");
    FILE *f = fopen(trunc_f, "wb");
    if (f) { fwrite(img, 1, 32, f); fclose(f); }
    EXPECT(savestate_load(trunc_f) == 0, "savestate_load truncated file returns 0");
    remove(trunc_f);

    free(bad);
    free(img);
}

static void test_save_ram_lifecycle_backup_import_and_sandbox(const char *tmpdir) {
    g_tests_run++;
    snprintf(s_exe_dir, sizeof(s_exe_dir), "%s/", tmpdir);
    memset(g_sram, 0xFF, sizeof(g_sram));

    /* Inactive prior to init */
    EXPECT(save_ram_active() == 0 && save_ram_exists() == 0 && save_ram_size() == 0,
           "save_ram initially inactive");

    /* battery_bit=0 without request stays inactive */
    save_ram_init("Kirby's Adventure (USA)", 0);
    EXPECT(save_ram_active() == 0, "battery_bit=0 keeps save_ram inactive");

    /* UI bind resolves path without activating persistence */
    save_ram_ui_bind("Kirby's Adventure (USA)");
    EXPECT(save_ram_active() == 0 && strstr(save_ram_path(), "kirbys_adventure_usa.srm") != NULL,
           "save_ram_ui_bind sanitizes stem cleanly");

    /* Legacy migration + init */
    char legacy[512], ext_srm[512];
    snprintf(legacy, sizeof(legacy), "%s/legacy_kirby.srm", tmpdir);
    snprintf(ext_srm, sizeof(ext_srm), "%s/external.srm", tmpdir);
    uint8_t leg_buf[0x2000], ext_buf[0x2000], bak_buf[0x2000];
    memset(leg_buf, 0x42, sizeof(leg_buf));
    memset(ext_buf, 0x77, sizeof(ext_buf));
    memset(bak_buf, 0x99, sizeof(bak_buf));
    FILE *f = fopen(legacy, "wb");
    if (f) { fwrite(leg_buf, 1, sizeof(leg_buf), f); fclose(f); }

    save_ram_set_legacy_path(legacy);
    save_ram_init("Kirby's Adventure (USA)", 1);
    EXPECT(save_ram_active() == 1 && save_ram_exists() == 1 && save_ram_size() == 0x2000,
           "legacy save migrated and loaded on save_ram_init");
    EXPECT(g_sram[0] == 0x42 && g_sram[0x1FFF] == 0x42, "g_sram populated from migrated save");

    /* Dirty mark + flush */
    g_sram[0x10] = 0xAB;
    save_ram_mark_dirty();
    save_ram_flush();
    uint8_t disk[0x2000];
    f = fopen(save_ram_path(), "rb");
    EXPECT(f != NULL && fread(disk, 1, sizeof(disk), f) == sizeof(disk), "read flushed .srm");
    if (f) fclose(f);
    EXPECT(disk[0x10] == 0xAB, "save_ram_flush wrote dirty SRAM");

    /* save_ram_backup_bytes validation & write */
    EXPECT(save_ram_backup_bytes(NULL, 0x2000) == 0, "backup_bytes rejects NULL");
    EXPECT(save_ram_backup_bytes(bak_buf, 128) == 0, "backup_bytes rejects wrong length");
    EXPECT(save_ram_backup_bytes(bak_buf, 0x2000) == 1, "backup_bytes writes 8KB .bak");
    char bak_path[600];
    snprintf(bak_path, sizeof(bak_path), "%s.bak", save_ram_path());
    f = fopen(bak_path, "rb");
    EXPECT(f != NULL && fread(disk, 1, sizeof(disk), f) == sizeof(disk), "read .srm.bak");
    if (f) fclose(f);
    EXPECT(disk[0] == 0x99 && g_sram[0x10] == 0xAB, "backup_bytes wrote .bak without mutating g_sram");

    /* save_ram_force_flush writes even when snapshot matches */
    g_sram[0x20] = 0xCD;
    save_ram_sync_snapshot();
    EXPECT(save_ram_force_flush() == 1, "save_ram_force_flush succeeds");
    f = fopen(save_ram_path(), "rb");
    EXPECT(f != NULL && fread(disk, 1, sizeof(disk), f) == sizeof(disk), "read force-flushed .srm");
    if (f) fclose(f);
    EXPECT(disk[0x20] == 0xCD, "force_flush wrote synced g_sram");

    /* save_ram_import */
    f = fopen(ext_srm, "wb");
    if (f) { fwrite(ext_buf, 1, sizeof(ext_buf), f); fclose(f); }
    EXPECT(save_ram_import("") == 0 && save_ram_import(NULL) == 0, "import rejects empty/NULL");
    EXPECT(save_ram_import(ext_srm) == 1, "save_ram_import succeeds");
    EXPECT(g_sram[0] == 0x77 && g_sram[0x1FFF] == 0x77, "import reloaded g_sram");

    /* save_ram_clear */
    EXPECT(save_ram_clear() == 1, "save_ram_clear succeeds");
    EXPECT(save_ram_exists() == 0 && g_sram[0] == 0xFF && g_sram[0x1FFF] == 0xFF,
           "clear removed file and filled g_sram with 0xFF");

    /* Netplay sandbox isolation */
    save_ram_set_sandbox("netplay");
    save_ram_init("Kirby's Adventure (USA)", 1);
    EXPECT(strstr(save_ram_path(), "/saves/netplay/kirbys_adventure_usa.srm") != NULL,
           "sandbox resolves saves/netplay/<stem>.srm");
    save_ram_sync_snapshot(); /* keep atexit(save_ram_flush) a no-op before cleanup */

    /* Cleanup temp files/dirs created by save_ram */
    char p_netdir[540], p_savedir[540];
    snprintf(p_netdir, sizeof(p_netdir), "%s/saves/netplay", tmpdir);
    snprintf(p_savedir, sizeof(p_savedir), "%s/saves", tmpdir);
    remove(save_ram_path());
    remove(bak_path);
    remove(legacy);
    remove(ext_srm);
    rmdir(p_netdir);
    rmdir(p_savedir);
}

static int present_logical_width_model(int render_w, int vis_h, int crt_aspect) {
    if (crt_aspect) {
        return (int)floor(((double)render_w * ((double)vis_h * (4.0 / 3.0) / 256.0)) + 0.5);
    }
    return render_w;
}

static void test_nes_video_aspect_crt_zoom_and_overscan(void) {
    g_tests_run++;
    memset(&g_nes_config, 0, sizeof(g_nes_config));

    /* Aspect name parsing & roundtrip */
    NesAspectMode parsed = NES_ASPECT_STOCK;
    EXPECT(nes_video_aspect_from_name("stock", &parsed) && parsed == NES_ASPECT_STOCK, "parse stock");
    EXPECT(nes_video_aspect_from_name("4:3", &parsed) && parsed == NES_ASPECT_STOCK, "parse 4:3");
    EXPECT(nes_video_aspect_from_name("16:9", &parsed) && parsed == NES_ASPECT_16_9, "parse 16:9");
    EXPECT(nes_video_aspect_from_name("16-9", &parsed) && parsed == NES_ASPECT_16_9, "parse 16-9");
    EXPECT(nes_video_aspect_from_name("21x9", &parsed) && parsed == NES_ASPECT_21_9, "parse 21x9");
    EXPECT(nes_video_aspect_from_name("32_9", &parsed) && parsed == NES_ASPECT_32_9, "parse 32_9");
    EXPECT(nes_video_aspect_from_name("adaptive", &parsed) && parsed == NES_ASPECT_FIT, "parse adaptive");
    EXPECT(!nes_video_aspect_from_name("bogus", &parsed) && !nes_video_aspect_from_name(NULL, &parsed),
           "invalid aspect names rejected");
    EXPECT(strcmp(nes_video_aspect_name(NES_ASPECT_16_9), "16:9") == 0 &&
           strcmp(nes_video_aspect_name(NES_ASPECT_21_9), "21:9") == 0, "aspect names match");

    /* Square pixels (crt_aspect = 0, zoom = 100%) */
    g_nes_config.crt_aspect = 0;
    nes_video_set_zoom_mode(NES_ZOOM_100);
    EXPECT(nes_video_width_for(NES_ASPECT_STOCK, 0, 0) == 256, "STOCK square -> 256");
    EXPECT(nes_video_width_for(NES_ASPECT_16_9, 0, 0) == 426, "16:9 square -> 426");
    EXPECT(nes_video_width_for(NES_ASPECT_21_9, 0, 0) == 560, "21:9 square -> 560");
    EXPECT(nes_video_width_for(NES_ASPECT_32_9, 0, 0) == 854, "32:9 square -> 854");
    EXPECT(nes_video_width_for(NES_ASPECT_FIT, 1920, 1080) == 426, "FIT 16:9 -> 426");
    EXPECT(nes_video_width_for(NES_ASPECT_FIT, 640, 480) == 320, "FIT 4:3 -> 320");
    EXPECT(nes_video_width_for(NES_ASPECT_FIT, 200, 400) == 256, "FIT narrow clamps to 256");
    EXPECT(nes_video_width_for(NES_ASPECT_FIT, 5000, 1000) == 854, "FIT super-wide clamps to 854");
    EXPECT(nes_video_width_for_aspect(-1.0) == 256 && nes_video_width_for_aspect(0.0) == 256,
           "non-positive aspect falls back to 256");

    /* CRT 4:3 aspect in both Original & Widescreen */
    g_nes_config.crt_aspect = 1;
    EXPECT(nes_video_width_for(NES_ASPECT_STOCK, 0, 0) == 256, "CRT STOCK render_w -> 256");
    EXPECT(nes_video_width_for(NES_ASPECT_16_9, 0, 0) == 342, "CRT 16:9 render_w -> 342");
    EXPECT(nes_video_width_for(NES_ASPECT_21_9, 0, 0) == 448, "CRT 21:9 render_w -> 448");
    EXPECT(nes_video_width_for(NES_ASPECT_32_9, 0, 0) == 682, "CRT 32:9 render_w -> 682");
    EXPECT(nes_video_width_for(NES_ASPECT_FIT, 640, 480) == 256, "CRT FIT 4:3 -> 256 (min 4:3)");
    EXPECT(nes_video_width_for(NES_ASPECT_FIT, 1920, 1080) == 342, "CRT FIT 16:9 -> 342");

    /* 224p overscan crop geometry (240p vs 224p, y_offset 0 vs 8, logical CRT widths) */
    EXPECT(present_logical_width_model(256, 240, 1) == 320, "CRT Original 240p logical width == 320 (4:3)");
    EXPECT(present_logical_width_model(256, 224, 1) == 299, "CRT Original 224p logical width == 299 (4:3)");
    EXPECT(present_logical_width_model(342, 240, 1) == 428, "CRT 16:9 240p logical width == 428");
    EXPECT(present_logical_width_model(342, 224, 1) == 399, "CRT 16:9 224p logical width == 399");
    EXPECT(present_logical_width_model(256, 224, 0) == 256, "Pixel-perfect 224p logical width == 256 (8:7)");

    /* Zoom visible height (100% -> 240, 115% -> 208, 125% -> 192; STOCK always 240) */
    g_nes_config.crt_aspect = 0;
    nes_video_set_aspect_mode(NES_ASPECT_16_9);
    nes_video_set_zoom_mode(NES_ZOOM_115);
    EXPECT(nes_video_visible_height() == 208, "16:9 + ZOOM_115 -> 208 visible height");
    nes_video_set_zoom_mode(NES_ZOOM_125);
    EXPECT(nes_video_visible_height() == 192, "16:9 + ZOOM_125 -> 192 visible height");
    nes_video_set_aspect_mode(NES_ASPECT_STOCK);
    EXPECT(nes_video_visible_height() == 240, "STOCK forces 240 visible height even under zoom");
    nes_video_set_zoom_mode(NES_ZOOM_100);

    /* Pre-window immediate apply vs post-window queued pending + margin clamping */
    EXPECT(nes_video_window_ready() == 0, "window initially not ready");
    nes_video_set_aspect_mode(NES_ASPECT_16_9);
    EXPECT(g_render_width == 426 && g_widescreen_left == 85 && g_widescreen_right == 85,
           "pre-window aspect mode commits immediately");

    nes_video_mark_window_ready();
    EXPECT(nes_video_window_ready() == 1, "window marked ready");
    nes_video_set_aspect_mode(NES_ASPECT_21_9);
    EXPECT(g_render_width == 426, "post-window request queued until commit");
    int pl = 0, pr = 0;
    EXPECT(nes_video_take_pending(&pl, &pr) == 1 && pl == 152 && pr == 152, "pending 21:9 margins == 152");
    nes_video_commit(pl, pr);
    EXPECT(g_render_width == 560 && nes_video_take_pending(&pl, &pr) == 0, "commit updates render_width and clears pending");

    /* Excess margin clamp to NES_MAX_RENDER_WIDTH (864) */
    nes_video_request_margins(500, 500);
    EXPECT(nes_video_take_pending(&pl, &pr) == 1 && (256 + pl + pr) == NES_MAX_RENDER_WIDTH,
           "oversized margins clamped to NES_MAX_RENDER_WIDTH");
    nes_video_commit(pl, pr);

    /* Resize in FIT mode queues new width */
    nes_video_set_aspect_mode(NES_ASPECT_FIT);
    nes_video_take_pending(&pl, &pr);
    nes_video_commit(pl, pr);
    nes_video_on_window_resized(1920, 1080);
    EXPECT(nes_video_take_pending(&pl, &pr) == 1 && (256 + pl + pr) == 426, "FIT resize 1920x1080 -> 426");
}

static void test_color_lut_palettes_and_env(void) {
    g_tests_run++;
    NesPaletteKind k = NES_PALETTE_RAW;
    EXPECT(nes_palette_kind_from_name("raw", &k) && k == NES_PALETTE_RAW, "parse raw");
    EXPECT(nes_palette_kind_from_name("2C02", &k) && k == NES_PALETTE_2C02, "parse 2C02");
    EXPECT(nes_palette_kind_from_name("FBX", &k) && k == NES_PALETTE_FBX, "parse FBX");
    EXPECT(!nes_palette_kind_from_name("unknown", &k) && !nes_palette_kind_from_name(NULL, &k),
           "invalid palette rejected");
    EXPECT(strcmp(nes_palette_kind_name(NES_PALETTE_RAW), "raw") == 0 &&
           strcmp(nes_palette_kind_name(NES_PALETTE_2C02), "2c02") == 0 &&
           strcmp(nes_palette_kind_name(NES_PALETTE_FBX), "fbx") == 0, "palette names match");

    /* Build a 66-pixel test row: all 64 canon palette colors + 1 non-palette overlay + 1 translucent canon color */
    uint32_t src[66], out_raw[66], out_2c02[66], out_fbx[66];
    for (int i = 0; i < 64; i++) src[i] = g_nes_palette[i];
    src[64] = 0xFF123456u; /* Non-palette sentinel (overlay/margin) */
    src[65] = (g_nes_palette[0x21] & 0x00FFFFFFu) | 0x80000000u; /* Half-alpha canon color */

    /* RAW passthrough */
    color_lut_set(NES_PALETTE_RAW);
    EXPECT(color_lut_is_passthrough() == true, "RAW is passthrough");
    color_lut_apply(src, out_raw, 66, 1);
    EXPECT(memcmp(src, out_raw, sizeof(src)) == 0, "RAW output byte-identical");

    /* 2C02 & FBX valid opaque substitutions */
    color_lut_set(NES_PALETTE_2C02);
    EXPECT(color_lut_is_passthrough() == false, "2C02 is non-passthrough");
    color_lut_apply(src, out_2c02, 66, 1);

    color_lut_set(NES_PALETTE_FBX);
    EXPECT(color_lut_is_passthrough() == false, "FBX is non-passthrough");
    color_lut_apply(src, out_fbx, 66, 1);

    int diff_2c02 = 0, diff_fbx = 0, diff_between = 0;
    for (int i = 0; i < 64; i++) {
        EXPECT((out_2c02[i] & 0xFF000000u) == 0xFF000000u, "2C02 entry opaque");
        EXPECT((out_fbx[i]  & 0xFF000000u) == 0xFF000000u, "FBX entry opaque");
        if (out_2c02[i] != out_raw[i]) diff_2c02++;
        if (out_fbx[i]  != out_raw[i]) diff_fbx++;
        if (out_2c02[i] != out_fbx[i]) diff_between++;
    }
    EXPECT(diff_2c02 > 40 && diff_fbx > 40 && diff_between > 40, "2C02 and FBX are distinct palettes");
    EXPECT(out_2c02[0x0F] == 0xFF000000u && out_fbx[0x0F] == 0xFF000000u, "black slot 0x0F stays pure black");
    EXPECT(out_2c02[64] == 0xFF123456u && out_fbx[64] == 0xFF123456u, "non-palette pixel passes through unchanged");
    EXPECT((out_2c02[65] & 0xFF000000u) == 0x80000000u && (out_fbx[65] & 0xFF000000u) == 0x80000000u,
           "source alpha byte preserved across palette swap");

    /* color_lut_init_from_env() */
    setenv("NESRECOMP_PALETTE", "fbx", 1);
    color_lut_init_from_env();
    EXPECT(color_lut_is_passthrough() == false, "env fbx activates non-passthrough");
    setenv("NESRECOMP_PALETTE", "invalid_pal", 1);
    color_lut_init_from_env();
    EXPECT(color_lut_is_passthrough() == true, "invalid env falls back to raw passthrough");
    unsetenv("NESRECOMP_PALETTE");
}

int main(void) {
    char tmpl[] = "/tmp/kirby_ss_vid_XXXXXX";
    char *tmpdir = mkdtemp(tmpl);
    EXPECT(tmpdir != NULL, "mkdtemp succeeded");
    if (!tmpdir) return 1;

    test_savestate_roundtrip_crc_and_rotating_undo(tmpdir);
    test_savestate_rejection_guards(tmpdir);
    test_save_ram_lifecycle_backup_import_and_sandbox(tmpdir);
    test_nes_video_aspect_crt_zoom_and_overscan();
    test_color_lut_palettes_and_env();

    rmdir(tmpdir);

    if (g_failures != 0) {
        fprintf(stderr, "test_runner_savestate_video: %d failure(s) across %d test groups\n",
                g_failures, g_tests_run);
        return 1;
    }
    printf("PASS: test_runner_savestate_video (%d test groups passed)\n", g_tests_run);
    return 0;
}
