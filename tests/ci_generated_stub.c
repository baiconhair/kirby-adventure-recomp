/*
 * Minimal stub definitions for CI link checks when generated/ sources are not
 * present (no ROM available in CI). Not part of normal game builds.
 */
#include <stdint.h>

int g_recomp_push_all_jsr = 1;
uint16_t g_rts_target = 0;
uint16_t g_rti_target = 0;
uint16_t g_rti_source = 0;
int g_rti_bank = -1;

void func_RESET(void) {}
void func_NMI(void) {}
void func_IRQ(void) {}

void func_E9BB(void) {}
void func_D655(void) {}
void func_D796(void) {}

int call_by_address(uint16_t addr) {
    (void)addr;
    return 0;
}

int call_by_address_cb(uint16_t addr, int caller_bank) {
    (void)addr;
    (void)caller_bank;
    return 0;
}
