/*
 * test_input_script.c — standalone unit tests for input_script.c:
 *   - dynamic command buffer (> 4096 commands without silent truncation)
 *   - ASSERT_RAM8 message parsing across 3 tokens
 *   - NESRECOMP_SCRIPT_STRICT=1 exit code 1 on ASSERT_RAM8 fail & WAIT_RAM8 timeout
 *   - legacy non-strict behavior preserved when NESRECOMP_SCRIPT_STRICT is unset/0
 */
#define _POSIX_C_SOURCE 200809L
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <SDL.h>

#include "foreign_controller.h"
#include "input_script.h"
#include "nes_runtime.h"
#include "save_ram.h"
#include "savestate.h"

#define CHECK(cond) do { \
    if (!(cond)) { \
        fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
        exit(1); \
    } \
} while (0)

/* Minimal runner stubs for linking input_script.c standalone */
uint8_t g_ram[0x0800];
uint8_t g_sram[0x2000];
uint8_t g_ppu_nt[0x1000];
int g_zapper_x = 0;
int g_zapper_y = 0;
int g_zapper_trigger = 0;
int g_nes_expected_exit = 0;

int savestate_save(const char *path) { (void)path; return 1; }
int savestate_load(const char *path) { (void)path; return 1; }
void save_ram_mark_dirty(void) {}
const ForeignController *nes_foreign_active(void) { return NULL; }
ForeignState *nes_foreign_state(void) { return NULL; }
int SDL_PushEvent(SDL_Event *event) { (void)event; return 1; }
SDL_Keycode SDL_GetKeyFromScancode(SDL_Scancode scancode) { return (SDL_Keycode)scancode; }

static void test_dynamic_buffer_over_4096(void) {
    char path[] = "/tmp/test_script_dyn_XXXXXX";
    int fd = mkstemp(path);
    CHECK(fd >= 0);
    FILE *f = fdopen(fd, "w");
    CHECK(f != NULL);

    /* 5000 commands: 2500 HOLD/RELEASE pairs + final RAM sentinel check */
    for (int i = 0; i < 2500; i++) {
        fprintf(f, "HOLD A\nRELEASE A\n");
    }
    fprintf(f, "WRITE_RAM8 0123 AB\n");
    fprintf(f, "ASSERT_RAM8 0123 AB sentinel after 5000\n");
    fprintf(f, "EXIT 0\n");
    fclose(f);

    setenv("NESRECOMP_SCRIPT_STRICT", "1", 1);
    memset(g_ram, 0, sizeof(g_ram));
    g_nes_expected_exit = 0;

    CHECK(script_load(path) == 1);
    script_tick(0, g_ram);
    CHECK(g_ram[0x0123] == 0xAB);
    CHECK(script_check_exit() == 0);
    CHECK(g_nes_expected_exit == 1);

    remove(path);
    unsetenv("NESRECOMP_SCRIPT_STRICT");
    printf("PASS: test_dynamic_buffer_over_4096\n");
}

static void test_assert_strict_and_legacy_modes(void) {
    char path[] = "/tmp/test_script_assert_XXXXXX";
    int fd = mkstemp(path);
    CHECK(fd >= 0);
    FILE *f = fdopen(fd, "w");
    CHECK(f != NULL);
    fprintf(f, "ASSERT_RAM8 055E 05 expected world2 hub\nEXIT 0\n");
    fclose(f);

    /* Capture stderr to verify message parsing fix (no '055E 05 ' prefix leak) */
    char err_path[] = "/tmp/test_script_err_XXXXXX";
    int efd = mkstemp(err_path);
    CHECK(efd >= 0);
    int saved_stderr = dup(STDERR_FILENO);
    CHECK(saved_stderr >= 0);
    CHECK(dup2(efd, STDERR_FILENO) >= 0);

    /* Strict mode -> exit code 1 */
    setenv("NESRECOMP_SCRIPT_STRICT", "1", 1);
    memset(g_ram, 0, sizeof(g_ram));
    g_ram[0x055E] = 0x00;
    g_nes_expected_exit = 0;
    CHECK(script_load(path) == 1);
    script_tick(0, g_ram);
    CHECK(script_check_exit() == 1);
    CHECK(g_nes_expected_exit == 1);

    /* Legacy mode (unset) -> continues to EXIT 0 */
    unsetenv("NESRECOMP_SCRIPT_STRICT");
    g_nes_expected_exit = 0;
    CHECK(script_load(path) == 1);
    script_tick(0, g_ram);
    CHECK(script_check_exit() == 0);

    fflush(stderr);
    CHECK(dup2(saved_stderr, STDERR_FILENO) >= 0);
    close(saved_stderr);
    close(efd);

    FILE *ef = fopen(err_path, "r");
    CHECK(ef != NULL);
    char buf[1024];
    size_t n = fread(buf, 1, sizeof(buf) - 1, ef);
    fclose(ef);
    buf[n] = '\0';
    CHECK(strstr(buf, "got 00 expected world2 hub") != NULL);
    CHECK(strstr(buf, "got 00 055E") == NULL);

    remove(path);
    remove(err_path);
    printf("PASS: test_assert_strict_and_legacy_modes\n");
}

static void test_wait_ram8_timeout_strict(void) {
    char path[] = "/tmp/test_script_wait_XXXXXX";
    int fd = mkstemp(path);
    CHECK(fd >= 0);
    FILE *f = fdopen(fd, "w");
    CHECK(f != NULL);
    fprintf(f, "WAIT_RAM8 055E FF\nEXIT 0\n");
    fclose(f);

    /* Strict mode: timeout (> 1800 frames) -> exit code 1 */
    setenv("NESRECOMP_SCRIPT_STRICT", "1", 1);
    memset(g_ram, 0, sizeof(g_ram));
    g_nes_expected_exit = 0;
    CHECK(script_load(path) == 1);
    script_tick(0, g_ram);
    CHECK(script_check_exit() == -1);
    script_tick(1801, g_ram);
    CHECK(script_check_exit() == 1);
    CHECK(g_nes_expected_exit == 1);

    /* Non-strict mode: timeout -> advances to EXIT 0 on the next tick */
    setenv("NESRECOMP_SCRIPT_STRICT", "0", 1);
    g_nes_expected_exit = 0;
    CHECK(script_load(path) == 1);
    script_tick(0, g_ram);
    script_tick(1801, g_ram);
    CHECK(script_check_exit() == -1);
    script_tick(1802, g_ram);
    CHECK(script_check_exit() == 0);

    remove(path);
    unsetenv("NESRECOMP_SCRIPT_STRICT");
    printf("PASS: test_wait_ram8_timeout_strict\n");
}

static void test_cmd_wait_exact_frames(void) {
    char path[] = "/tmp/test_script_wait_exact_XXXXXX";
    int fd = mkstemp(path);
    CHECK(fd >= 0);
    FILE *f = fdopen(fd, "w");
    CHECK(f != NULL);
    /* WAIT 0 and WAIT -3 must skip immediately; WAIT 1 holds for 1 frame; WAIT 3 for 3 frames. */
    fprintf(f,
            "WAIT 0\n"
            "WAIT -3\n"
            "HOLD A\n"
            "WAIT 1\n"
            "HOLD B\n"
            "WAIT 3\n"
            "RELEASE A\n"
            "RELEASE B\n"
            "EXIT 0\n");
    fclose(f);

    memset(g_ram, 0, sizeof(g_ram));
    CHECK(script_load(path) == 1);

    const int expected[5] = {
        0x80, /* frame 0: A */
        0xC0, /* frame 1: A | B */
        0xC0, /* frame 2: A | B */
        0xC0, /* frame 3: A | B */
        0x00, /* frame 4: released + EXIT 0 */
    };
    for (int frame = 0; frame < 5; frame++) {
        script_tick((uint64_t)frame, g_ram);
        CHECK(script_get_buttons() == expected[frame]);
        if (frame < 4) {
            CHECK(script_check_exit() == -1);
        } else {
            CHECK(script_check_exit() == 0);
        }
    }

    remove(path);
    printf("PASS: test_cmd_wait_exact_frames\n");
}

static void test_record_to_script_exact_roundtrip(void) {
    char path[] = "/tmp/test_script_roundtrip_XXXXXX";
    int fd = mkstemp(path);
    CHECK(fd >= 0);
    close(fd);

    /* NES bit order in input_script.c: A=0x80, B=0x40, SELECT=0x20, START=0x10, UP=0x08, RIGHT=0x01 */
    const uint8_t seq[] = {
        0x00, /* frame 0 */
        0x00, /* frame 1 */
        0x10, /* frame 2: START */
        0x10, /* frame 3 */
        0x00, /* frame 4: release START */
        0x81, /* frame 5: A|RIGHT (delta=1 -> WAIT 1) */
        0x89, /* frame 6: A|UP|RIGHT (delta=1 -> WAIT 1) */
        0x89, /* frame 7 */
        0x89, /* frame 8 */
        0x08, /* frame 9: UP only */
        0x00, /* frame 10: release UP */
        0x00, /* frame 11 */
    };
    const int nframes = (int)(sizeof(seq) / sizeof(seq[0]));

    record_open(path);
    for (int f = 0; f < nframes; f++) {
        record_tick((uint64_t)f, seq[f], 0);
    }
    record_close();

    memset(g_ram, 0, sizeof(g_ram));
    CHECK(script_load(path) == 1);
    for (int f = 0; f < nframes; f++) {
        script_tick((uint64_t)f, g_ram);
        CHECK(script_get_buttons() == (int)seq[f]);
    }
    CHECK(script_check_exit() == 0);

    remove(path);
    printf("PASS: test_record_to_script_exact_roundtrip\n");
}

int main(void) {
    test_dynamic_buffer_over_4096();
    test_assert_strict_and_legacy_modes();
    test_wait_ram8_timeout_strict();
    test_cmd_wait_exact_frames();
    test_record_to_script_exact_roundtrip();
    printf("All input_script tests passed.\n");
    return 0;
}
