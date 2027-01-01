/*
 * kirby_ability_retention.c — "Keep Ability on Hit" gameplay option.
 *
 * Hooks the single Kirby damage ability-drop check in func_BDFD_b16
 * (8KB PRG bank 0x21, $BE2D) so Kirby does not always lose his copy ability
 * when taking non-lethal damage:
 *   - OFF (0):    Original NES behavior (100% drop on hit).
 *   - MODERN (1): Escalating drop chance based on consecutive hits kept
 *                 (25% / 50% / 75% / 100%), with +10% in boss fights
 *                 ($059A != 0x7F) and +20% on spikes/terrain hazards
 *                 (func_A0DA_b16 caller on the 6502 stack).
 *   - ALWAYS (2): Never lose copy ability on non-lethal damage.
 *
 * Voluntary discard (SELECT at $A96B), lethal hits ($0597 < 0), locked
 * abilities ($05FB & 0x20: Star Rod / Sleep), UFO stage-end removal ($BC4C),
 * one-use abilities (Crash/Light/Mike), and attract-mode demos are untouched.
 */
#include "kirby_ability_retention.h"
#include "kirby_room_state.h"
#include "nes_runtime.h"
#include "mod_savestate.h"

#include <stdlib.h>
#include <string.h>
#include <strings.h>

#define KIRBY_RETENTION_SAVESTATE_ID "kirby_ability_retention"
#define KIRBY_RETENTION_DEFAULT_SEED 0x4B495242u /* "KIRB" */

extern int g_mmc3_win_bank8k[4];

__attribute__((weak)) void kirby_sync_interp_pc_hook_gate(void) {}

typedef struct {
    uint32_t rng_state;
    uint8_t  hits_kept;
    uint8_t  tracked_ability;
    uint8_t  reserved[2];
} AbilityRetentionStateBlob;

static int      s_mode            = KIRBY_ABILITY_RETENTION_OFF;
static int      s_ss_registered   = 0;
static uint32_t s_rng_state       = KIRBY_RETENTION_DEFAULT_SEED;
static uint8_t  s_hits_kept       = 0;
static uint8_t  s_tracked_ability = 0xFFu;
static uint32_t s_stat_kept       = 0;
static uint32_t s_stat_dropped    = 0;

static int savestate_get_cb(uint8_t *buf, int cap) {
    if (!buf || cap < (int)sizeof(AbilityRetentionStateBlob)) return -1;
    AbilityRetentionStateBlob blob;
    blob.rng_state       = s_rng_state;
    blob.hits_kept       = s_hits_kept;
    blob.tracked_ability = s_tracked_ability;
    blob.reserved[0]     = 0;
    blob.reserved[1]     = 0;
    memcpy(buf, &blob, sizeof(blob));
    return (int)sizeof(blob);
}

static int savestate_set_cb(const uint8_t *buf, int len) {
    if (!buf || len != (int)sizeof(AbilityRetentionStateBlob)) return 0;
    AbilityRetentionStateBlob blob;
    memcpy(&blob, buf, sizeof(blob));
    s_rng_state       = blob.rng_state ? blob.rng_state : KIRBY_RETENTION_DEFAULT_SEED;
    s_hits_kept       = blob.hits_kept;
    s_tracked_ability = blob.tracked_ability;
    return 1;
}

static void ensure_savestate_registered(void) {
    if (!s_ss_registered) {
        if (nes_mod_register_savestate_hook(KIRBY_RETENTION_SAVESTATE_ID,
                                            savestate_get_cb, savestate_set_cb)) {
            s_ss_registered = 1;
        }
    }
}

void kirby_ability_retention_reset_state(void) {
    s_rng_state       = KIRBY_RETENTION_DEFAULT_SEED;
    s_hits_kept       = 0;
    s_tracked_ability = 0xFFu;
    s_stat_kept       = 0;
    s_stat_dropped    = 0;
}

void kirby_ability_retention_init(void) {
    kirby_ability_retention_reset_state();
}

void kirby_ability_retention_set_mode(int mode) {
    if (mode < 0 || mode >= KIRBY_ABILITY_RETENTION_COUNT) {
        mode = KIRBY_ABILITY_RETENTION_OFF;
    }
    s_mode = mode;
    if (s_mode != KIRBY_ABILITY_RETENTION_OFF) {
        ensure_savestate_registered();
    } else {
        s_hits_kept = 0;
    }
    kirby_sync_interp_pc_hook_gate();
}

int kirby_ability_retention_get_mode(void) {
    return s_mode;
}

int kirby_ability_retention_parse_mode(const char *val, int *out_mode) {
    if (!val || !*val || !out_mode) return 0;
    if (strcasecmp(val, "off") == 0 || strcasecmp(val, "none") == 0 ||
        strcasecmp(val, "vanilla") == 0 || strcasecmp(val, "nes") == 0 ||
        strcasecmp(val, "false") == 0) {
        *out_mode = KIRBY_ABILITY_RETENTION_OFF;
        return 1;
    }
    if (strcasecmp(val, "modern") == 0 || strcasecmp(val, "chance") == 0 ||
        strcasecmp(val, "on") == 0 || strcasecmp(val, "true") == 0) {
        *out_mode = KIRBY_ABILITY_RETENTION_MODERN;
        return 1;
    }
    if (strcasecmp(val, "always") == 0 || strcasecmp(val, "keep") == 0 ||
        strcasecmp(val, "never") == 0) {
        *out_mode = KIRBY_ABILITY_RETENTION_ALWAYS;
        return 1;
    }
    char *end = NULL;
    long v = strtol(val, &end, 10);
    if (end != val && *end == '\0' && v >= 0 && v < KIRBY_ABILITY_RETENTION_COUNT) {
        *out_mode = (int)v;
        return 1;
    }
    return 0;
}

const char *kirby_ability_retention_mode_name(int mode) {
    switch (mode) {
    case KIRBY_ABILITY_RETENTION_MODERN: return "modern";
    case KIRBY_ABILITY_RETENTION_ALWAYS: return "always";
    case KIRBY_ABILITY_RETENTION_OFF:
    default:                             return "off";
    }
}

const char *kirby_ability_retention_mode_label(int mode) {
    switch (mode) {
    case KIRBY_ABILITY_RETENTION_MODERN: return "Modern";
    case KIRBY_ABILITY_RETENTION_ALWAYS: return "Always";
    case KIRBY_ABILITY_RETENTION_OFF:
    default:                             return "Off";
    }
}

static int is_non_stage_room(uint16_t room_id) {
    /* World 1-7 hubs */
    if (room_id <= 0x0006u) return 1;
    /* Fountain of Dreams */
    if (room_id == 0x000Eu || room_id == 0x0012u || room_id == 0x0013u) return 1;
    /* Museums */
    if (room_id >= 0x0014u && room_id <= 0x0017u) return 1;
    /* Warp Star Stations */
    if (room_id >= 0x001Eu && room_id <= 0x0024u) return 1;
    return 0;
}

void kirby_ability_retention_on_frame(void) {
    if (s_mode == KIRBY_ABILITY_RETENTION_OFF) return;

    /* Pause (including cleared-stage exit pause where $0180 == 0) must not
     * reset hits_kept. */
    if (kirby_is_paused()) return;

    uint8_t ab = g_ram[0x05E3];
    if (ab != s_tracked_ability) {
        s_tracked_ability = ab;
        s_hits_kept = 0;
    }
    if (ab >= 0x80u) {
        s_hits_kept = 0;
        return;
    }

    if (kirby_is_attract_demo() ||
        g_ram[0x055F] == 0xFFu ||
        g_ram[0x0180] == 0x00u ||
        g_ram[0x0180] == 0x06u ||
        is_non_stage_room(kirby_current_room_id())) {
        s_hits_kept = 0;
    }
}

int kirby_ability_retention_calc_drop_chance(int hits_kept, int is_boss, int is_spikes) {
    static const int k_base[4] = { 25, 50, 75, 100 };
    int idx = hits_kept < 0 ? 0 : (hits_kept > 3 ? 3 : hits_kept);
    int chance = k_base[idx];
    if (is_boss)   chance += 10;
    if (is_spikes) chance += 20;
    if (chance > 100) chance = 100;
    return chance;
}

/* func_A0DA_b16 (8KB bank 0x21 +0x00EE) is the sole spike/terrain hazard
 * caller of func_BDFD_b16 ($9DFD). Its JSR pushes return address $80F0/$A0F0
 * (low 13 bits == 0x00F0), which remains at the top of the 6502 stack at $BE2D. */
static int is_spike_damage_from_stack(void) {
    uint8_t lo = g_ram[0x0100u + ((uint8_t)(g_cpu.S + 1u))];
    uint8_t hi = g_ram[0x0100u + ((uint8_t)(g_cpu.S + 2u))];
    uint16_t ret_addr = (uint16_t)lo | ((uint16_t)hi << 8);
    return (ret_addr >= 0x8000u && ret_addr < 0xC000u &&
            (ret_addr & 0x1FFFu) == 0x00F0u);
}

static uint32_t next_roll_100(void) {
    uint32_t x = s_rng_state ? s_rng_state : KIRBY_RETENTION_DEFAULT_SEED;
    uint32_t mix = (uint32_t)g_frame_count ^
                   ((uint32_t)g_sram[0x0075] << 8) ^
                   ((uint32_t)g_sram[0x0099] << 16) ^
                   ((uint32_t)g_ram[0x0597] << 24);
    x ^= mix;
    if (x == 0u) x = KIRBY_RETENTION_DEFAULT_SEED;
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    s_rng_state = x ? x : KIRBY_RETENTION_DEFAULT_SEED;
    return s_rng_state % 100u;
}

int kirby_ability_retention_should_keep_on_damage(void) {
    if (s_mode == KIRBY_ABILITY_RETENTION_OFF) return 0;
    if (kirby_is_attract_demo()) return 0;

    uint8_t ab = g_ram[0x05E3];
    if (ab >= 0x80u) return 0;
    if (ab != s_tracked_ability) {
        s_tracked_ability = ab;
        s_hits_kept = 0;
    }

    if (s_mode == KIRBY_ABILITY_RETENTION_ALWAYS) {
        s_stat_kept++;
        return 1;
    }

    int is_boss   = (g_ram[0x059A] != 0x7Fu) ? 1 : 0;
    int is_spikes = is_spike_damage_from_stack();
    int drop_chance = kirby_ability_retention_calc_drop_chance((int)s_hits_kept, is_boss, is_spikes);
    uint32_t roll = next_roll_100();

    if (roll < (uint32_t)drop_chance) {
        s_hits_kept = 0;
        s_stat_dropped++;
        return 0;
    }

    if (s_hits_kept < 255u) s_hits_kept++;
    s_stat_kept++;
    return 1;
}

int kirby_ability_retention_needs_interp_hook(void) {
    return s_mode != KIRBY_ABILITY_RETENTION_OFF;
}

int kirby_ability_retention_on_interp_pc(uint16_t *ipc_inout) {
    if (!ipc_inout || s_mode == KIRBY_ABILITY_RETENTION_OFF) return 0;

    uint16_t pc = *ipc_inout;
    int match = ((pc == 0x9E2Du && g_mmc3_win_bank8k[0] == 0x21) ||
                 (pc == 0xBE2Du && g_mmc3_win_bank8k[1] == 0x21));
    if (!match) return 0;

    /* At $9E2D/$BE2D, LDA $05FB; AND #$20 already ran: Z == 1 means vanilla
     * would fall through into the ability-drop sequence ($BE2F). */
    if (g_cpu.Z && kirby_ability_retention_should_keep_on_damage()) {
        *ipc_inout = (uint16_t)((pc & 0xE000u) | 0x1E50u);
        return 1;
    }
    return 0;
}

size_t kirby_ability_retention_get_state_blob(uint8_t *buf, size_t cap) {
    if (s_mode == KIRBY_ABILITY_RETENTION_OFF) return 0;
    if (!buf || cap < sizeof(AbilityRetentionStateBlob)) return 0;
    int n = savestate_get_cb(buf, (int)cap);
    return n > 0 ? (size_t)n : 0;
}

int kirby_ability_retention_get_hits_kept(void) {
    return (int)s_hits_kept;
}

void kirby_ability_retention_get_stats(uint32_t *out_kept, uint32_t *out_dropped) {
    if (out_kept) *out_kept = s_stat_kept;
    if (out_dropped) *out_dropped = s_stat_dropped;
}
