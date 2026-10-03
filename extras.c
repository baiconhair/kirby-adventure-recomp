/*
 * extras.c — Kirby's Adventure (USA) runner hooks
 * Implements game_extras.h for NESRecomp runner.
 */
#include "game_extras.h"
#include "nes_runtime.h"
#include <SDL.h>
#include <stdio.h>
#include <string.h>

/* Forward declarations of generated recompiled vectors */
void func_RESET(void);
void func_NMI(void);

const char *g_rom_path_for_extras = NULL;
int         g_watchdog_triggered  = 0;
uint32_t    g_watchdog_frame      = 0;
const char *g_watchdog_stack_dump = "";

uint32_t game_get_expected_crc32(void) {
    /* CRC32 of PRG + CHR data (16-byte iNES header excluded) */
    return 0xD7794AFCu;
}

const char *game_get_name(void) {
    return "Kirby's Adventure (USA)";
}

void game_on_init(void) {
}

void game_on_frame(uint64_t frame_count) {
    (void)frame_count;
}

void game_post_nmi(uint64_t frame_count) {
    (void)frame_count;
}

int game_handle_arg(const char *key, const char *val) {
    (void)key;
    (void)val;
    return 0;
}

const char *game_arg_usage(void) {
    return NULL;
}

int game_dispatch_override(uint16_t addr) {
    (void)addr;
    return 0;
}

uint8_t game_ram_read_hook(uint16_t pc, uint16_t addr, uint8_t val) {
    (void)pc;
    (void)addr;
    return val;
}

void game_run_nmi(void) {
    func_NMI();
}

void game_run_main(void) {
    func_RESET();
}

void game_post_render(uint32_t *framebuf) {
    (void)framebuf;
}

void game_fill_frame_record(void *record) {
    (void)record;
}

int game_handle_debug_cmd(const char *cmd, int id, const char *json) {
    (void)cmd;
    (void)id;
    (void)json;
    return 0;
}
