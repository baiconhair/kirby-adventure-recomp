#include "kirby_spatial_sfx.h"
#include "apu.h"
#include "config.h"
#include "mapper.h"
#include "nes_runtime.h"
#include "nes_video.h"
#include <math.h>
#include <stdint.h>
#include <string.h>

#define SPATIAL_SFX_SLOTS    5
#define SPATIAL_ENTITY_SLOTS 0x12

typedef struct {
    uint8_t active;
    int8_t  entity_slot; /* 0..17 while entity alive, -1 once frozen */
    uint8_t entity_type;
    int32_t last_world_x;
} SpatialSfxSlot;

static int s_enabled   = 0;
static int s_width_pct = 75;

static int            s_entity_depth = 0;
static SpatialSfxSlot s_slots[SPATIAL_SFX_SLOTS];

/* Pre-allocation snapshot for bank 14 $8028 diffing */
static uint8_t s_alloc_active    = 0;
static uint8_t s_alloc_init_mask = 0;
static uint8_t s_pre_timer[SPATIAL_SFX_SLOTS];
static uint8_t s_pre_mask[SPATIAL_SFX_SLOTS];
static uint8_t s_pre_prio[SPATIAL_SFX_SLOTS];

/* Per-hardware-channel (Pulse1, Pulse2, Tri, Noise, DMC) slew state */
static float   s_ch_pan[SPATIAL_SFX_SLOTS];
static uint8_t s_ch_owned[SPATIAL_SFX_SLOTS];
static uint8_t s_last_room_id = 0;

static int clamp_width(int width_pct) {
    if (width_pct < 0) return 0;
    if (width_pct > 100) return 100;
    return width_pct;
}

static int spatial_is_in_stage(void) {
    if (mapper_get_mirroring() != 3) return 0;
    if (!(g_ppumask & 0x08)) return 0;
    uint8_t num_screens = g_sram[0x67EE - 0x6000];
    if (num_screens == 0 || num_screens > 32) return 0;
    uint8_t room_id = g_ram[0x055E];
    if (room_id == 0) return 0;
    return 1;
}

static int32_t read_slot_world_x(int slot) {
    uint8_t lo = g_sram[(0x6074 - 0x6000) + slot];
    uint8_t hi = g_sram[(0x6086 - 0x6000) + slot];
    return (int32_t)(int16_t)((uint16_t)lo | ((uint16_t)hi << 8));
}

static void record_slot_source(int s) {
    if (s < 0 || s >= SPATIAL_SFX_SLOTS) return;
    if (!spatial_is_in_stage()) {
        s_slots[s].active = 0;
        return;
    }

    int eslot = 0;
    if (s_entity_depth > 0 && g_ram[0x6E] < SPATIAL_ENTITY_SLOTS) {
        eslot = (int)g_ram[0x6E];
    }

    s_slots[s].active       = 1;
    s_slots[s].entity_slot  = (int8_t)eslot;
    s_slots[s].entity_type  = g_ram[0x0576 + eslot];
    s_slots[s].last_world_x = read_slot_world_x(eslot);
}

void kirby_spatial_sfx_reset(void) {
    s_entity_depth    = 0;
    s_alloc_active    = 0;
    s_alloc_init_mask = 0;
    s_last_room_id    = 0;
    memset(s_slots, 0, sizeof(s_slots));
    memset(s_ch_pan, 0, sizeof(s_ch_pan));
    memset(s_ch_owned, 0, sizeof(s_ch_owned));
    apu_reset_channel_pans();
}

void kirby_spatial_sfx_init(void) {
    s_enabled   = g_nes_config.stereo_sfx ? 1 : 0;
    s_width_pct = clamp_width(g_nes_config.stereo_sfx_width);
    kirby_spatial_sfx_reset();
}

void kirby_spatial_sfx_set_enabled(int enabled) {
    int next = enabled ? 1 : 0;
    if (next == s_enabled) return;
    s_enabled = next;
    if (!s_enabled) {
        kirby_spatial_sfx_reset();
    }
}

int kirby_spatial_sfx_is_enabled(void) {
    return s_enabled;
}

void kirby_spatial_sfx_set_width(int width_pct) {
    s_width_pct = clamp_width(width_pct);
}

int kirby_spatial_sfx_get_width(void) {
    return s_width_pct;
}

void kirby_spatial_sfx_on_entity_loop_enter(void) {
    s_entity_depth++;
}

void kirby_spatial_sfx_on_entity_loop_exit(void) {
    if (s_entity_depth > 0) {
        s_entity_depth--;
    }
}

void kirby_spatial_sfx_pre_alloc(void) {
    if (!s_enabled) return;
    s_alloc_active    = 1;
    s_alloc_init_mask = 0;
    for (int s = 0; s < SPATIAL_SFX_SLOTS; s++) {
        s_pre_timer[s] = g_ram[0x0641 + s];
        s_pre_mask[s]  = g_ram[0x06D7 + s];
        s_pre_prio[s]  = g_ram[0x06DC + s];
    }
}

void kirby_spatial_sfx_on_slot_init(int slot) {
    if (!s_enabled || !s_alloc_active) return;
    if (slot >= 0 && slot < SPATIAL_SFX_SLOTS) {
        s_alloc_init_mask |= (uint8_t)(1u << slot);
    }
}

void kirby_spatial_sfx_post_alloc(void) {
    if (!s_enabled || !s_alloc_active) {
        s_alloc_active = 0;
        return;
    }
    s_alloc_active = 0;

    if (s_alloc_init_mask != 0) {
        for (int s = 0; s < SPATIAL_SFX_SLOTS; s++) {
            if (s_alloc_init_mask & (1u << s)) {
                record_slot_source(s);
            }
        }
        return;
    }

    /* Fallback diff in case slot init did not traverse dispatch_bank_14(0x80CC). */
    for (int s = 0; s < SPATIAL_SFX_SLOTS; s++) {
        uint8_t t = g_ram[0x0641 + s];
        uint8_t m = g_ram[0x06D7 + s];
        uint8_t p = g_ram[0x06DC + s];
        if (t != 0 && (s_pre_timer[s] == 0 || t != s_pre_timer[s] ||
                       m != s_pre_mask[s] || p != s_pre_prio[s])) {
            record_slot_source(s);
        }
    }
}

void kirby_spatial_sfx_post_tick(void) {
    if (!s_enabled) return;

    if (!spatial_is_in_stage()) {
        if (s_last_room_id != 0) {
            memset(s_slots, 0, sizeof(s_slots));
            s_last_room_id = 0;
        }
        for (int ch = 0; ch < SPATIAL_SFX_SLOTS; ch++) {
            s_ch_owned[ch] = 0;
            if (s_ch_pan[ch] != 0.0f) {
                s_ch_pan[ch] *= 0.65f;
                if (fabsf(s_ch_pan[ch]) < 0.005f) s_ch_pan[ch] = 0.0f;
                apu_set_channel_pan(ch, s_ch_pan[ch]);
            }
        }
        return;
    }

    uint8_t room_id = g_ram[0x055E];
    if (room_id != s_last_room_id) {
        /* Keep SFX alive across room transitions, just freeze stale entity links */
        for (int s = 0; s < SPATIAL_SFX_SLOTS; s++) {
            if (s_slots[s].entity_slot >= 2) {
                s_slots[s].entity_slot = -1;
            }
        }
        s_last_room_id = room_id;
    }

    /* Update live emitter positions (or freeze when an enemy slot is freed/reused) */
    for (int s = 0; s < SPATIAL_SFX_SLOTS; s++) {
        if (g_ram[0x0641 + s] == 0) {
            s_slots[s].active = 0;
            continue;
        }
        if (s_slots[s].active && s_slots[s].entity_slot >= 0) {
            int es = s_slots[s].entity_slot;
            if (es >= 2) {
                uint8_t slot_flags = g_sram[(0x6128 - 0x6000) + es];
                if ((slot_flags & 0x80) != 0 || g_ram[0x0576 + es] != s_slots[s].entity_type) {
                    s_slots[s].entity_slot = -1;
                    continue;
                }
            }
            s_slots[s].last_world_x = read_slot_world_x(es);
        }
    }

    int cam_x = (int)(int16_t)(g_ram[0xDD] | (g_ram[0xDE] << 8)) + (int8_t)g_ram[0x01A3];
    float listener_x  = (float)cam_x + 128.0f;
    float half_w      = (g_render_width > 256) ? ((float)g_render_width * 0.5f) : 128.0f;
    float width_scale = (float)s_width_pct / 100.0f;
    uint8_t sfx_mask  = g_ram[0x0604];

    for (int ch = 0; ch < SPATIAL_SFX_SLOTS; ch++) {
        uint8_t bit = (uint8_t)(1u << ch);
        uint8_t owned = (sfx_mask & bit) ? 1 : 0;
        float target = 0.0f;

        if (owned) {
            for (int s = 0; s < SPATIAL_SFX_SLOTS; s++) {
                if (g_ram[0x0641 + s] != 0 && (g_ram[0x06D7 + s] & bit) != 0 && s_slots[s].active) {
                    float dx = (float)s_slots[s].last_world_x - listener_x;
                    if (fabsf(dx) <= half_w * 2.5f) {
                        float norm = dx / half_w;
                        if (norm < -1.0f) norm = -1.0f;
                        if (norm >  1.0f) norm =  1.0f;
                        target = norm * width_scale;
                    }
                    break;
                }
            }
        }

        if (owned && !s_ch_owned[ch]) {
            /* Fresh SFX acquisition: place attack immediately when channel was idle */
            if (fabsf(s_ch_pan[ch]) < 0.05f) {
                s_ch_pan[ch] = target;
            } else {
                s_ch_pan[ch] += (target - s_ch_pan[ch]) * 0.80f;
            }
        } else if (owned) {
            s_ch_pan[ch] += (target - s_ch_pan[ch]) * 0.45f;
        } else {
            /* Smooth return to center when channel is handed back to music */
            s_ch_pan[ch] *= 0.65f;
        }

        if (fabsf(target - s_ch_pan[ch]) < 0.004f) {
            s_ch_pan[ch] = target;
        }
        s_ch_owned[ch] = owned;
        apu_set_channel_pan(ch, s_ch_pan[ch]);
    }
}
