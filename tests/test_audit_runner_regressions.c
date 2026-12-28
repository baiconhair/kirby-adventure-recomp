/*
 * test_audit_runner_regressions.c — standalone regression tests for bugs found
 * during the nesrecomp/runner/ audit.
 *
 * Covers:
 *   - config.c: long HdPackDir (>256B), overlong comment draining, BorderIntensity
 *     long-to-int narrowing clamp, NULL/empty paths, atomic write & snapshot safety.
 *   - save_ram.c: atomic save_ram_flush(), self-import preservation, short .srm
 *     0xFF tail fill, failed import preservation, save_ram_size().
 *   - apu.c: state-blob round-trip, atomic rejection & LUT/shift/NaN validation on
 *     corrupt blobs, NaN pan safety, NULL/zero generate guards.
 *   - savestate.c + nes_rb_state.c: atomic rejection before machine mutation on
 *     invalid runtime/APU blobs, atomic save (no leftover .tmp), NULL path guards,
 *     corrupt mod record length wraparound in savestate_describe_offset(),
 *     nes_rb_state_describe() short/NULL buffer safety, nes_rb_state_load() overflow.
 *   - mapper.c: mapper_set_state() out-of-range bank clamping.
 *   - nes_video.c + pillarbox_border.c: Inf/NaN aspect & INT_MAX margin overflow
 *     guards, NaN clamp safety.
 *   - keybinds.c + input_script.c: trim("") empty-string UB fix, deadzone clamping,
 *     CMD_WAIT <= 0, 127-char SCREENSHOT NUL termination, record_tick() rewind
 *     underflow guard.
 *
 * Zero libSDL2 / ROM dependency.
 */
#include <math.h>
#include <limits.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>
#include <SDL.h>

#include "apu.h"
#include "apu_shadow.h"
#include "config.h"
#include "foreign_controller.h"
#include "input_script.h"
#include "keybinds.h"
#include "logical_input.h"
#include "mapper.h"
#include "mod_audio.h"
#include "mod_savestate.h"
#include "nes_rb_state.h"
#include "nes_runtime.h"
#include "nes_video.h"
#include "pillarbox_border.h"
#include "save_ram.h"
#include "savestate.h"

#define CHECK(cond) do { \
    if (!(cond)) { \
        fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
        exit(1); \
    } \
} while (0)

/* ---- Minimal runtime/SDL stubs for standalone linking ---- */
CPU6502State g_cpu;
uint8_t      g_ram[0x0800];
uint8_t      g_sram[0x2000];
uint8_t      g_chr_ram[0x2000];
int          g_chr_is_rom = 0;
uint8_t      g_ppu_oam[0x100];
uint8_t      g_ppu_pal[0x20];
uint8_t      g_ppu_nt[0x1000];
uint8_t      g_ppuctrl = 0, g_ppumask = 0, g_ppustatus = 0, g_oamaddr = 0;
uint8_t      g_ppuscroll_x = 0, g_ppuscroll_y = 0;
uint16_t     g_ppuaddr = 0;
uint8_t      g_controller1_buttons = 0, g_controller2_buttons = 0;
uint8_t      g_ppuscroll_x_hud = 0, g_ppuscroll_y_hud = 0, g_ppuctrl_hud = 0;
int          g_spr0_split_active = 0;
int          g_spr0_reads_ctr_legacy = 0;
int16_t      g_oam_x16[64];
int16_t      g_ws_shadow_x16[64];
int16_t      g_ws_obj_true_rel = 0;
uint8_t      g_ws_obj_rel8 = 0;
uint8_t      g_ws_obj_ctx_valid = 0;
int          g_zapper_x = 0, g_zapper_y = 0, g_zapper_trigger = 0;
uint64_t     g_frame_count = 0;
int          g_render_width = 256;
int          g_widescreen_left = 0;
int          g_widescreen_right = 0;
int          g_nes_expected_exit = 0;
uint8_t      g_logical_input[4];
const uint8_t *g_fast_read_8k[8];
const char  *g_last_recomp_func = "(test)";

static uint8_t s_stub_ppuaddr_latch = 0;
static uint8_t s_stub_scroll_latch  = 0;
static uint8_t s_stub_rt_blob[64];
static int     s_stub_session_reset_calls = 0;
static int     s_stub_audio_stop_calls = 0;

void runtime_get_latch_state(uint8_t *ppuaddr_latch, uint8_t *scroll_latch) {
    if (ppuaddr_latch) *ppuaddr_latch = s_stub_ppuaddr_latch;
    if (scroll_latch)  *scroll_latch  = s_stub_scroll_latch;
}
void runtime_set_latch_state(uint8_t ppuaddr_latch, uint8_t scroll_latch) {
    s_stub_ppuaddr_latch = ppuaddr_latch;
    s_stub_scroll_latch  = scroll_latch;
}
int runtime_get_savestate_resume(uint16_t *pc, int *tick_charged) {
    if (pc) *pc = 0x8000;
    if (tick_charged) *tick_charged = 0;
    return 1;
}
void runtime_request_guest_resume(uint16_t pc, int tick_charged) {
    (void)pc; (void)tick_charged;
}
void runtime_rebase_frame_resume(uint16_t pc, int tick_charged) {
    (void)pc; (void)tick_charged;
}
void runtime_notify_session_reset(void) {
    s_stub_session_reset_calls++;
}
int runtime_get_state_blob(uint8_t *buf, int cap) {
    if (!buf || cap < (int)sizeof(s_stub_rt_blob)) return 0;
    memcpy(buf, s_stub_rt_blob, sizeof(s_stub_rt_blob));
    return (int)sizeof(s_stub_rt_blob);
}
int runtime_validate_state_blob(const uint8_t *buf, int len) {
    return (buf != NULL && len == (int)sizeof(s_stub_rt_blob)) ? 1 : 0;
}
int runtime_set_state_blob(const uint8_t *buf, int len) {
    if (!runtime_validate_state_blob(buf, len)) return 0;
    memcpy(s_stub_rt_blob, buf, sizeof(s_stub_rt_blob));
    return 1;
}

uint8_t apu_dmc_read(uint16_t addr) { (void)addr; return 0xAA; }
void apu_shadow_init(void) {}
bool apu_shadow_enabled(void) { return false; }
int16_t apu_shadow_sample(int16_t canon, const ApuChannelLevels *lv) {
    (void)lv;
    return canon;
}
int recomp_audio_debug_enabled(void) { return 0; }
void recomp_audio_debug_eventf(const char *tag, const char *fmt, ...) {
    (void)tag; (void)fmt;
}
void nes_mod_audio_stop_all(void) { s_stub_audio_stop_calls++; }

const ForeignController *nes_foreign_active(void) { return NULL; }
ForeignState *nes_foreign_state(void) { return NULL; }

Uint64 SDL_GetPerformanceCounter(void) { return 1000u; }
Uint64 SDL_GetPerformanceFrequency(void) { return 1000000u; }
SDL_Keycode SDL_GetKeyFromScancode(SDL_Scancode sc) { return (SDL_Keycode)sc; }
int SDL_PushEvent(SDL_Event *ev) { (void)ev; return 1; }
SDL_Scancode SDL_GetScancodeFromName(const char *name) {
    if (!name) return SDL_SCANCODE_UNKNOWN;
    if (strcmp(name, "Z") == 0 || strcmp(name, "z") == 0) return SDL_SCANCODE_Z;
    if (strcmp(name, "X") == 0 || strcmp(name, "x") == 0) return SDL_SCANCODE_X;
    if (strcmp(name, "Return") == 0) return SDL_SCANCODE_RETURN;
    if (strcmp(name, "Backslash") == 0) return SDL_SCANCODE_BACKSLASH;
    if (strcmp(name, "Up") == 0) return SDL_SCANCODE_UP;
    if (strcmp(name, "Down") == 0) return SDL_SCANCODE_DOWN;
    if (strcmp(name, "Left") == 0) return SDL_SCANCODE_LEFT;
    if (strcmp(name, "Right") == 0) return SDL_SCANCODE_RIGHT;
    return SDL_SCANCODE_UNKNOWN;
}
const char *SDL_GetScancodeName(SDL_Scancode sc) {
    switch (sc) {
    case SDL_SCANCODE_Z: return "Z";
    case SDL_SCANCODE_X: return "X";
    case SDL_SCANCODE_RETURN: return "Return";
    case SDL_SCANCODE_BACKSLASH: return "Backslash";
    case SDL_SCANCODE_UP: return "Up";
    case SDL_SCANCODE_DOWN: return "Down";
    case SDL_SCANCODE_LEFT: return "Left";
    case SDL_SCANCODE_RIGHT: return "Right";
    default: return "";
    }
}
SDL_GameControllerButton SDL_GameControllerGetButtonFromString(const char *str) {
    if (!str) return SDL_CONTROLLER_BUTTON_INVALID;
    if (strcmp(str, "a") == 0) return SDL_CONTROLLER_BUTTON_A;
    if (strcmp(str, "b") == 0) return SDL_CONTROLLER_BUTTON_B;
    return SDL_CONTROLLER_BUTTON_INVALID;
}
const char *SDL_GameControllerGetStringForButton(SDL_GameControllerButton b) {
    if (b == SDL_CONTROLLER_BUTTON_A) return "a";
    if (b == SDL_CONTROLLER_BUTTON_B) return "b";
    return NULL;
}

static int file_exists_local(const char *path) {
    FILE *f = fopen(path, "rb");
    if (!f) return 0;
    fclose(f);
    return 1;
}

/* ---- 1. config.c regression tests ---- */
static void test_config_regressions(void) {
    const char *ini = "/tmp/test_audit_runner_config.ini";
    const char *ini_tmp = "/tmp/test_audit_runner_config.ini.tmp";
    remove(ini);
    remove(ini_tmp);

    /* NULL/empty path guards */
    nesrecomp_exe_dir(NULL, 0);
    config_load(NULL);
    config_load("");
    CHECK(g_nes_config.volume == 100);

    /* Long HdPackDir (~380 chars, > old line[256] cap), overlong comment with
     * embedded '=', and BorderIntensity > INT_MAX narrowing test. */
    char long_dir[400];
    strcpy(long_dir, "/tmp/hdpack/");
    while (strlen(long_dir) < 380) strcat(long_dir, "segment_0123456789/");

    char huge_comment[1400];
    memset(huge_comment, 'c', sizeof(huge_comment) - 1);
    huge_comment[0] = '#';
    huge_comment[sizeof(huge_comment) - 1] = '\0';
    memcpy(huge_comment + 1150, " Volume = 1 ", 12);

    FILE *f = fopen(ini, "w");
    CHECK(f != NULL);
    fprintf(f, "[Display]\n");
    fprintf(f, "HdPackDir = %s\n", long_dir);
    fprintf(f, "%s\n", huge_comment);
    fprintf(f, "BorderIntensity = 4294967296\n");
    fprintf(f, "Volume = 77\n");
    fclose(f);

    config_load(ini);
    CHECK(strcmp(g_nes_config.hdpack_dir, long_dir) == 0);
    CHECK(g_nes_config.border_intensity == 100);
    CHECK(g_nes_config.volume == 77);

    /* Negative overflow on BorderIntensity -> clamps to 0. */
    f = fopen(ini, "w");
    CHECK(f != NULL);
    fprintf(f, "BorderIntensity = -999999999999999999\n");
    fclose(f);
    config_load(ini);
    CHECK(g_nes_config.border_intensity == 0);

    /* Atomic config_save leaves no .tmp and failed save does not clobber snapshot. */
    g_nes_config.volume = 65;
    config_save(ini);
    CHECK(file_exists_local(ini));
    CHECK(!file_exists_local(ini_tmp));

    g_nes_config.volume = 12;
    config_save("/tmp/nonexistent_dir_audit_runner_99999/config.ini");
    /* Saving persisted snapshot must still hold 65, not 12! */
    config_save_persisted(ini);
    config_load(ini);
    CHECK(g_nes_config.volume == 65);

    remove(ini);
    remove(ini_tmp);
    printf("PASS: test_config_regressions\n");
}

/* ---- 2. save_ram.c regression tests ---- */
static void test_save_ram_regressions(void) {
    char tmp_dir[] = "/tmp/test_audit_sram_XXXXXX";
    CHECK(mkdtemp(tmp_dir) != NULL);
    setenv("RECOMPLAUNCHER_DATA", tmp_dir, 1);

    memset(g_sram, 0xFF, sizeof(g_sram));
    save_ram_request_enable("audit_sram_test");
    save_ram_init("audit_sram_test", 1);
    CHECK(save_ram_active() == 1);

    /* Write pattern and flush atomically. */
    for (int i = 0; i < 0x2000; i++) g_sram[i] = (uint8_t)((i * 7 + 3) & 0xFF);
    save_ram_mark_dirty();
    save_ram_flush();
    CHECK(save_ram_exists() == 1);
    CHECK(save_ram_size() == 0x2000);

    char tmp_check[1120];
    snprintf(tmp_check, sizeof(tmp_check), "%s.tmp", save_ram_path());
    CHECK(!file_exists_local(tmp_check));

    /* Self-import (src == live s_path) MUST NOT truncate the file to 0 bytes! */
    uint8_t expected[0x2000];
    memcpy(expected, g_sram, sizeof(expected));
    memset(g_sram, 0x00, sizeof(g_sram));
    CHECK(save_ram_import(save_ram_path()) == 1);
    CHECK(save_ram_size() == 0x2000);
    CHECK(memcmp(g_sram, expected, sizeof(expected)) == 0);

    /* Failed import must return 0 and preserve existing save file. */
    CHECK(save_ram_import("/tmp/nonexistent_srm_audit_runner.srm") == 0);
    CHECK(save_ram_size() == 0x2000);

    /* Short import (< 8 KB) must 0xFF-fill trailing bytes instead of leaving stale RAM. */
    char short_srm[1120];
    snprintf(short_srm, sizeof(short_srm), "%s/short.srm", tmp_dir);
    FILE *sf = fopen(short_srm, "wb");
    CHECK(sf != NULL);
    uint8_t short_data[256];
    for (int i = 0; i < 256; i++) short_data[i] = (uint8_t)(0xA0 ^ i);
    CHECK(fwrite(short_data, 1, sizeof(short_data), sf) == sizeof(short_data));
    fclose(sf);

    memset(g_sram, 0x55, sizeof(g_sram));
    CHECK(save_ram_import(short_srm) == 1);
    CHECK(memcmp(g_sram, short_data, sizeof(short_data)) == 0);
    for (int i = 256; i < 0x2000; i++) {
        CHECK(g_sram[i] == 0xFF);
    }

    /* Clean up */
    char bak_path[1120];
    snprintf(bak_path, sizeof(bak_path), "%s.bak", save_ram_path());
    remove(save_ram_path());
    remove(bak_path);
    remove(short_srm);
    char saves_dir[1120];
    snprintf(saves_dir, sizeof(saves_dir), "%s/saves", tmp_dir);
    rmdir(saves_dir);
    rmdir(tmp_dir);
    unsetenv("RECOMPLAUNCHER_DATA");
    printf("PASS: test_save_ram_regressions\n");
}

/* ---- 3. apu.c regression tests ---- */
static void test_apu_regressions(void) {
    apu_init();
    apu_write(0x4015, 0x0F);
    apu_write(0x4000, 0xBF);
    apu_write(0x4002, 0x54);
    apu_write(0x4003, 0x08);
    apu_clock_cycles(1000);

    uint8_t valid_blob[256];
    int valid_len = apu_get_state_blob(valid_blob, (int)sizeof(valid_blob));
    CHECK(valid_len > 0 && valid_len <= 256);
    CHECK(apu_validate_state_blob(valid_blob, valid_len) == 1);

    /* Corrupt blob cases: each must fail validation & set WITHOUT mutating live state. */
    CHECK(apu_validate_state_blob(NULL, valid_len) == 0);
    CHECK(apu_validate_state_blob(valid_blob, valid_len - 1) == 0);
    CHECK(apu_validate_state_blob(valid_blob, valid_len + 1) == 0);
    CHECK(apu_set_state_blob(valid_blob, valid_len - 1) == 0);

    /* Pulse 1 field offsets in blob:
     * 0:duty, 1:flags, 2:vol, 3:sweep_period, 4:sweep_shift, 5:sweep_div,
     * 6..7:timer, 8..11:timer_acc_f, 12:seq, 13:env_div, 14:env_vol, 15:env_start,
     * 16:length, 17:which (total 18 bytes per pulse).
     * Pulse 2: [18..35].
     * Triangle: 36:flags, 37:linear_load, 38:linear, 39..40:timer, 41..44:timer_acc_f,
     *           45:seq, 46:length.
     * Noise: 47:flags, 48:vol, 49:period_idx, 50..53:timer_acc_f, ...
     * DMC: 59:flags, 60:rate_idx, ..., 71:bits_left, 72:output, 73..76:timer_acc_f.
     * FC: 77:flags, 78..81:fc_cycle_acc, 82..85:dmc_stall. */
    CHECK(valid_len == 86);

    uint8_t bad[256];
    /* Invalid pulse1 duty */
    memcpy(bad, valid_blob, (size_t)valid_len);
    bad[0] = 99;
    CHECK(apu_validate_state_blob(bad, valid_len) == 0);
    CHECK(apu_set_state_blob(bad, valid_len) == 0);

    /* Invalid pulse1 sweep_shift (would UB shift >= 32) */
    memcpy(bad, valid_blob, (size_t)valid_len);
    bad[4] = 40;
    CHECK(apu_set_state_blob(bad, valid_len) == 0);

    /* Invalid pulse1 vol (would OOB s_pulse_lut) */
    memcpy(bad, valid_blob, (size_t)valid_len);
    bad[2] = 25;
    CHECK(apu_set_state_blob(bad, valid_len) == 0);

    /* NaN timer_acc_f (would UB float-to-int cast) */
    memcpy(bad, valid_blob, (size_t)valid_len);
    uint32_t nan_bits = 0x7FC00000u;
    memcpy(bad + 8, &nan_bits, 4);
    CHECK(apu_set_state_blob(bad, valid_len) == 0);

    /* Negative timer_acc_f */
    memcpy(bad, valid_blob, (size_t)valid_len);
    float neg_f = -10.0f;
    memcpy(bad + 8, &neg_f, 4);
    CHECK(apu_set_state_blob(bad, valid_len) == 0);

    /* Invalid triangle seq (would OOB TRI_TABLE) */
    memcpy(bad, valid_blob, (size_t)valid_len);
    bad[45] = 64;
    CHECK(apu_set_state_blob(bad, valid_len) == 0);

    /* Invalid noise period_idx (would OOB NOISE_PERIOD) */
    memcpy(bad, valid_blob, (size_t)valid_len);
    bad[49] = 30;
    CHECK(apu_set_state_blob(bad, valid_len) == 0);

    /* Invalid DMC rate_idx & output (would OOB DMC_RATE / s_tnd_lut) */
    memcpy(bad, valid_blob, (size_t)valid_len);
    bad[60] = 30;
    CHECK(apu_set_state_blob(bad, valid_len) == 0);
    memcpy(bad, valid_blob, (size_t)valid_len);
    bad[72] = 200;
    CHECK(apu_set_state_blob(bad, valid_len) == 0);

    /* Invalid frame counter cycle_acc */
    memcpy(bad, valid_blob, (size_t)valid_len);
    uint32_t huge_fc = 999999u;
    memcpy(bad + 78, &huge_fc, 4);
    CHECK(apu_set_state_blob(bad, valid_len) == 0);

    /* Verify live APU state remained byte-identical after all rejected restores. */
    uint8_t after_blob[256];
    int after_len = apu_get_state_blob(after_blob, (int)sizeof(after_blob));
    CHECK(after_len == valid_len);
    CHECK(memcmp(after_blob, valid_blob, (size_t)valid_len) == 0);

    /* NaN pan & NULL/zero generate guards */
    apu_set_output_active(true);
    apu_set_channel_pan(0, (float)NAN);
    apu_clock_cycles(200);
    int16_t lr[16];
    apu_generate(NULL, 8);
    apu_generate_stereo(NULL, 8);
    apu_generate(lr, 0);
    apu_generate_stereo(lr, -5);
    apu_generate_stereo(lr, 8);
    apu_set_output_active(false);
    printf("PASS: test_apu_regressions\n");
}

/* ---- 4. savestate.c + mapper.c + nes_rb_state.c regression tests ---- */
static void test_savestate_and_rb_regressions(void) {
    static uint8_t fake_prg[4 * 0x4000];
    memset(fake_prg, 0xEA, sizeof(fake_prg));
    mapper_init(fake_prg, 4, 2, 0); /* UxROM, 4 banks */
    apu_init();

    g_cpu.A = 0x11;
    g_ram[0x42] = 0x22;
    g_sram[0x10] = 0x33;
    g_ppuctrl = 0x80;
    g_frame_count = 1234;
    memset(s_stub_rt_blob, 0x5A, sizeof(s_stub_rt_blob));

    uint8_t img[65536];
    size_t need = 0;
    size_t len = savestate_serialize_ex(img, sizeof(img), &need);
    CHECK(len > 0 && len == need);

    /* Mutate live machine to sentinel values. */
    g_cpu.A = 0xFE;
    g_ram[0x42] = 0xFD;
    g_sram[0x10] = 0xFC;
    g_ppuctrl = 0x05;
    g_frame_count = 9999;

    /* Locate runtime_blob_size in SaveStateData by searching for the 0x5A pattern
     * (preceded by uint16_t runtime_blob_size == 64). */
    size_t rt_size_off = 0;
    for (size_t off = 9; off + 2 + sizeof(s_stub_rt_blob) <= len; off++) {
        uint16_t sz16 = 0;
        memcpy(&sz16, img + off, 2);
        if (sz16 == (uint16_t)sizeof(s_stub_rt_blob) &&
            img[off + 2] == 0x5A && img[off + 3] == 0x5A &&
            img[off + 2 + sizeof(s_stub_rt_blob) - 1] == 0x5A) {
            rt_size_off = off;
            break;
        }
    }
    CHECK(rt_size_off > 0);

    /* Corrupt runtime_blob_size to 10 (invalid for runtime_validate_state_blob).
     * savestate_deserialize MUST return 0 AND leave live machine untouched! */
    uint8_t bad_img[65536];
    memcpy(bad_img, img, len);
    uint16_t bad_rt_sz = 10;
    memcpy(bad_img + rt_size_off, &bad_rt_sz, 2);
    CHECK(savestate_deserialize(bad_img, len, SAVESTATE_LOAD_QUIET) == 0);
    CHECK(g_cpu.A == 0xFE);
    CHECK(g_ram[0x42] == 0xFD);
    CHECK(g_sram[0x10] == 0xFC);
    CHECK(g_ppuctrl == 0x05);
    CHECK(g_frame_count == 9999);

    /* Corrupt APU blob's first byte (pulse1 duty = 99).
     * apu_blob immediately follows runtime_blob[256] + uint16_t apu_blob_size. */
    size_t apu_blob_off = rt_size_off + 2 + 256 + 2;
    memcpy(bad_img, img, len);
    bad_img[apu_blob_off] = 99;
    CHECK(savestate_deserialize(bad_img, len, SAVESTATE_LOAD_QUIET) == 0);
    CHECK(g_cpu.A == 0xFE);
    CHECK(g_ram[0x42] == 0xFD);
    CHECK(g_sram[0x10] == 0xFC);
    CHECK(g_ppuctrl == 0x05);
    CHECK(g_frame_count == 9999);

    /* Valid deserialize restores original values cleanly. */
    CHECK(savestate_deserialize(img, len, SAVESTATE_LOAD_QUIET) == 1);
    CHECK(g_cpu.A == 0x11);
    CHECK(g_ram[0x42] == 0x22);
    CHECK(g_sram[0x10] == 0x33);
    CHECK(g_ppuctrl == 0x80);
    CHECK(g_frame_count == 1234);

    /* mapper_set_state out-of-range bank clamping (UxROM 4 banks). */
    MapperState ms;
    mapper_get_state(&ms);
    ms.current_bank = 999;
    mapper_set_state(&ms);
    CHECK(g_current_bank >= 0 && g_current_bank < 4);
    ms.current_bank = -5;
    mapper_set_state(&ms);
    CHECK(g_current_bank >= 0 && g_current_bank < 4);

    /* Atomic savestate_save + NULL/empty guards */
    const char *ss_path = "/tmp/test_audit_runner_state.sav";
    const char *ss_tmp  = "/tmp/test_audit_runner_state.sav.tmp";
    remove(ss_path);
    remove(ss_tmp);
    CHECK(savestate_save(NULL) == 0);
    CHECK(savestate_save("") == 0);
    CHECK(savestate_load(NULL) == 0);
    CHECK(savestate_load("") == 0);
    CHECK(savestate_save(ss_path) == 1);
    CHECK(file_exists_local(ss_path));
    CHECK(!file_exists_local(ss_tmp));
    g_cpu.A = 0x99;
    CHECK(savestate_load(ss_path) == 1);
    CHECK(g_cpu.A == 0x11);
    remove(ss_path);
    remove(ss_tmp);

    /* savestate_describe_offset with corrupt huge mod record length (no wraparound UB) */
    uint8_t mod_img[32768];
    size_t base_end = 9 + savestate_base_size();
    CHECK(base_end + 2 + 64 + 4 < sizeof(mod_img));
    memset(mod_img, 0, sizeof(mod_img));
    uint16_t mod_cnt = 1;
    memcpy(mod_img + base_end, &mod_cnt, 2);
    memcpy(mod_img + base_end + 2, "badmod", 7);
    uint32_t huge_rl = 0xFFFFFFFFu;
    memcpy(mod_img + base_end + 2 + 64, &huge_rl, 4);
    char desc[64];
    savestate_describe_offset(mod_img, base_end + 2 + 64 + 4,
                              base_end + 2 + 64 + 4 + 10, desc, sizeof(desc));
    CHECK(desc[0] != '\0');

    /* nes_rb_state_describe NULL/short buffer safety & nes_rb_state_load overflow guard */
    nes_rb_state_describe(NULL, 0, 10, desc, sizeof(desc));
    CHECK(desc[0] != '\0');
    uint8_t tiny[2] = { 0, 0 };
    nes_rb_state_describe(tiny, 2, 10, desc, sizeof(desc));
    CHECK(desc[0] != '\0');

    uint8_t bad_rb[32];
    memset(bad_rb, 0, sizeof(bad_rb));
    uint32_t ovf_v7 = 0xFFFFFFFFu;
    memcpy(bad_rb, &ovf_v7, 4);
    CHECK(nes_rb_state_load(bad_rb, sizeof(bad_rb)) == 0);
    printf("PASS: test_savestate_and_rb_regressions\n");
}

/* ---- 5. nes_video.c + pillarbox_border.c regression tests ---- */
static void test_video_and_pillarbox_regressions(void) {
    g_nes_config.crt_aspect = 0;
    CHECK(nes_video_width_for_aspect((double)INFINITY) == 256);
    CHECK(nes_video_width_for_aspect((double)NAN) == 256);
    int w_huge = nes_video_width_for_aspect(1e18);
    CHECK(w_huge >= 256 && w_huge <= NES_MAX_RENDER_WIDTH && (w_huge % 2) == 0);

    g_nes_config.crt_aspect = 1;
    int w_crt_huge = nes_video_width_for_aspect(1e18);
    CHECK(w_crt_huge >= 256 && w_crt_huge <= NES_MAX_RENDER_WIDTH && (w_crt_huge % 2) == 0);
    g_nes_config.crt_aspect = 0;

    /* Must not signed-overflow when computing 256 + left + right. */
    nes_video_request_margins(INT_MAX, INT_MAX);
    CHECK(g_render_width <= NES_MAX_RENDER_WIDTH);
    CHECK(g_widescreen_left >= 0 && g_widescreen_right >= 0);

    /* Reset margins back to stock */
    nes_video_request_margins(0, 0);
    CHECK(g_render_width == 256);

    /* Pillarbox NaN resistance on already-initialized state */
    PillarboxBorderState pbs;
    pillarbox_border_reset(&pbs);
    uint32_t src[16 * 16];
    uint32_t tex[PILLARBOX_TEX_W * PILLARBOX_TEX_H];
    for (int i = 0; i < 16 * 16; i++) src[i] = 0xFF204080u;
    CHECK(pillarbox_border_render(&pbs, src, 16, 16, PILLARBOX_BORDER_BLUR, 50, tex) == 1);
    pbs.cur_r[0] = (float)NAN;
    (void)pillarbox_border_render(&pbs, src, 16, 16, PILLARBOX_BORDER_BLUR, 50, tex);
    CHECK((tex[0] & 0xFF000000u) == 0xFF000000u);
    printf("PASS: test_video_and_pillarbox_regressions\n");
}

/* ---- 6. keybinds.c + input_script.c regression tests ---- */
static void test_keybinds_and_script_regressions(void) {
    char tmp_dir[] = "/tmp/test_audit_kb_XXXXXX";
    CHECK(mkdtemp(tmp_dir) != NULL);
    setenv("RECOMPLAUNCHER_DATA", tmp_dir, 1);

    char kb_ini[1024];
    snprintf(kb_ini, sizeof(kb_ini), "%s/keybinds.ini", tmp_dir);
    FILE *f = fopen(kb_ini, "w");
    CHECK(f != NULL);
    /* Empty values + blank lines + out-of-range deadzones trigger trim("") & clamp. */
    fprintf(f, "\n   \n# comment\n[player1]\na = \nb = X\n\n[gamepad1]\ndeadzone = -500\n\n[gamepad2]\ndeadzone = 99999\n");
    fclose(f);

    keybinds_init(NULL);
    CHECK(keybinds_get()->p1.b == SDL_SCANCODE_X);
    CHECK(keybinds_get_pad(1)->deadzone == 0);
    CHECK(keybinds_get_pad(2)->deadzone == 32767);
    remove(kb_ini);
    rmdir(tmp_dir);
    unsetenv("RECOMPLAUNCHER_DATA");

    /* input_script: comment-only line (trim("")), WAIT -5, 127-char SCREENSHOT */
    const char *scr_path = "/tmp/test_audit_runner_script.inp";
    char long_shot[128];
    long_shot[0] = '/';
    memset(long_shot + 1, 'a', 126);
    long_shot[127] = '\0';

    f = fopen(scr_path, "w");
    CHECK(f != NULL);
    fprintf(f, "# pure comment line\n\nWAIT -5\nSCREENSHOT %s\nEXIT 0\n", long_shot);
    fclose(f);

    CHECK(script_load(scr_path) == 1);
    script_tick(0, g_ram);
    CHECK(script_check_exit() == 0);

    char shot_buf[160];
    CHECK(script_wants_screenshot(shot_buf, 0) == 0);
    CHECK(script_wants_screenshot(shot_buf, (int)sizeof(shot_buf)) == 1);
    CHECK(strcmp(shot_buf, long_shot) == 0);
    remove(scr_path);

    /* record_tick with rewound frame must not underflow uint64_t delta. */
    const char *rec_path = "/tmp/test_audit_runner_rec.inp";
    remove(rec_path);
    record_open(rec_path);
    record_tick(100, 0x80, 0);
    record_tick(50, 0x00, 0); /* frame < s_rec_last_frame */
    record_close();

    f = fopen(rec_path, "r");
    CHECK(f != NULL);
    char rbuf[512];
    size_t rn = fread(rbuf, 1, sizeof(rbuf) - 1, f);
    fclose(f);
    rbuf[rn] = '\0';
    CHECK(strstr(rbuf, "18446744") == NULL);
    CHECK(strstr(rbuf, "RELEASE A") != NULL);
    remove(rec_path);
    printf("PASS: test_keybinds_and_script_regressions\n");
}

int main(void) {
    test_config_regressions();
    test_save_ram_regressions();
    test_apu_regressions();
    test_savestate_and_rb_regressions();
    test_video_and_pillarbox_regressions();
    test_keybinds_and_script_regressions();
    printf("All audit runner regression tests passed.\n");
    return 0;
}
