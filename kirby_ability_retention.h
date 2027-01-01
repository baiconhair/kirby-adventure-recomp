#ifndef KIRBY_ABILITY_RETENTION_H
#define KIRBY_ABILITY_RETENTION_H

#include <stddef.h>
#include <stdint.h>

enum {
    KIRBY_ABILITY_RETENTION_OFF    = 0, /* Original NES: always lose ability on hit */
    KIRBY_ABILITY_RETENTION_MODERN = 1, /* Modern chance curve (hits kept + boss/spike bonus) */
    KIRBY_ABILITY_RETENTION_ALWAYS = 2, /* Never lose ability on non-lethal damage */
    KIRBY_ABILITY_RETENTION_COUNT  = 3
};

void kirby_ability_retention_init(void);
void kirby_ability_retention_reset_state(void);

void kirby_ability_retention_set_mode(int mode);
int  kirby_ability_retention_get_mode(void);

int         kirby_ability_retention_parse_mode(const char *val, int *out_mode);
const char *kirby_ability_retention_mode_name(int mode);
const char *kirby_ability_retention_mode_label(int mode);

/* Per-frame tracker: resets hits_kept when ability changes or stage ends. */
void kirby_ability_retention_on_frame(void);

/* Pure probability calculation (0..100% chance of dropping the ability). */
int kirby_ability_retention_calc_drop_chance(int hits_kept, int is_boss, int is_spikes);

/* Damage hook invoked at func_BDFD_b16 label_BE2D (when vanilla would drop).
 * Returns 1 to keep the ability (jump to label_BE50), 0 to drop normally. */
int kirby_ability_retention_should_keep_on_damage(void);

/* Interpreter PC fallback hook for $9E2D/$BE2D in 8KB bank 0x21. */
int kirby_ability_retention_on_interp_pc(uint16_t *ipc_inout);
int kirby_ability_retention_needs_interp_hook(void);

/* Determinism state snapshot (returns 0 when mode == OFF). */
size_t kirby_ability_retention_get_state_blob(uint8_t *buf, size_t cap);

/* Diagnostics / test helpers. */
int  kirby_ability_retention_get_hits_kept(void);
void kirby_ability_retention_get_stats(uint32_t *out_kept, uint32_t *out_dropped);

#endif /* KIRBY_ABILITY_RETENTION_H */
