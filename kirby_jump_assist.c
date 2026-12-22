#include "kirby_jump_assist.h"
#include "nes_runtime.h"
#include "game_extras.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

extern uint16_t g_rts_target;
extern uint16_t g_rti_source;
extern int      g_rti_bank;

int g_game_interp_pc_hook_enabled = 0;

static int s_jump_buffer_frames = 0;
static int s_coyote_time_frames = 0;

static int      s_live_input = 0;
static int      s_jb_armed = 0;
static uint32_t s_jb_tick = 0;
static int      s_ct_armed = 0;
static uint32_t s_ct_tick = 0;
static uint8_t  s_ct_jump_state = 0;
static uint8_t  s_ct_fall_state = 0;
static uint8_t  s_current_state = 0xFF;

static uint32_t s_kirby_tick = 0;
static uint64_t s_last_nmi_frame = 0;
static int      s_suppress_transition_hook = 0;

static uint32_t s_stat_jb_triggers = 0;
static uint32_t s_stat_ct_frame0_triggers = 0;
static uint32_t s_stat_ct_air_triggers = 0;

static inline int clampi(int v, int lo, int hi) {
    return (v < lo) ? lo : (v > hi) ? hi : v;
}

static inline void update_interp_hook_gate(void) {
    g_game_interp_pc_hook_enabled =
        (s_jump_buffer_frames > 0 || s_coyote_time_frames > 0) ? 1 : 0;
}

static inline int log_enabled(void) {
    static int s_log = -1;
    if (s_log < 0) {
        const char *e = getenv("NESRECOMP_JUMP_ASSIST_LOG");
        s_log = (e && *e && e[0] != '0') ? 1 : 0;
    }
    return s_log;
}

static inline int is_dry_fall_state(uint8_t s) {
    switch (s) {
        case 0x0B: /* Group 1: Normal ($05E0=0x00) */
        case 0x27: /* Group 2: Ability A ($05E0=0x02) */
        case 0x56: /* Group 3: Mouthful ($05E0=0x01) */
        case 0x69: /* Group 4: Ability B ($05E0=0x03) */
        case 0x85: /* Group 5: Hi-Jump / C ($05E0=0x06) */
        case 0xA0: /* Group 6: Ability D ($05E0=0x04) */
        case 0xBC: /* Group 7: Parasol / E ($05E0=0x05) */
        case 0xD7: /* Group 8: Ball Mode ($05E0=0x0B) */
            return 1;
        default:
            return 0;
    }
}

static inline int is_air_jump_or_fall_state(uint8_t s) {
    switch (s) {
        /* Jump states */
        case 0x09: case 0x25: case 0x54: case 0x67:
        case 0x83: case 0x9E: case 0xBA: case 0xD5:
        /* Apex / short-hop states */
        case 0x0A: case 0x26: case 0x55: case 0x68:
        case 0x84: case 0x9F: case 0xBB: case 0xD6:
        /* Dry fall states */
        case 0x0B: case 0x27: case 0x56: case 0x69:
        case 0x85: case 0xA0: case 0xBC: case 0xD7:
            return 1;
        default:
            return 0;
    }
}

static inline int is_land_state(uint8_t s) {
    switch (s) {
        case 0x02:
        case 0x1E:
        case 0x57:
        case 0x60:
        case 0x7C:
        case 0x97:
        case 0xB3:
        case 0xD8: /* Group 8 landing dispatcher (not 0xD0) */
            return 1;
        default:
            return 0;
    }
}

static inline int is_inflate_start_state(uint8_t s) {
    switch (s) {
        case 0x12:
        case 0x2E:
        case 0x72:
        case 0x8D:
        case 0xA9:
        case 0xC6:
            return 1;
        default:
            return 0;
    }
}

static inline int is_crouch_or_slide_state(uint8_t s) {
    switch (s) {
        case 0x0F: case 0x10:
        case 0x2B: case 0x2C:
        case 0x6D: case 0x6E:
        case 0x89: case 0x8A:
        case 0xA4: case 0xA5:
        case 0xC2: case 0xC3:
            return 1;
        default:
            return 0;
    }
}

static inline int is_grounded_posture(uint8_t posture) {
    return (posture <= 0x03 || posture == 0x06 || posture == 0x07);
}

static inline int is_jump_capable_grounded(uint8_t posture) {
    return (posture <= 0x03);
}

static inline int is_global_cancel(uint8_t posture) {
    if (!s_live_input) return 1;
    if (g_ram[0x05F7] != 0) return 1;             /* Underwater */
    if ((g_ram[0x05FB] & 0x80) != 0) return 1;    /* World frozen (doors/transforms/cutscenes) */
    if ((g_ram[0x0597] & 0x80) != 0) return 1;    /* Death pending */
    if (posture == 0x08 || posture == 0x09 ||     /* Ladder, Inhale */
        posture == 0x0A || posture == 0x0C ||     /* Attack/Exhale, Damage */
        posture == 0x0D) {                        /* Inflated */
        return 1;
    }
    return 0;
}

static inline int jb_is_valid(void) {
    return s_jump_buffer_frames > 0 && s_jb_armed &&
           (s_kirby_tick - s_jb_tick) <= (uint32_t)s_jump_buffer_frames;
}

static inline void check_savestate_discontinuity(void) {
    if (s_last_nmi_frame != 0 &&
        (g_frame_count < s_last_nmi_frame || (g_frame_count - s_last_nmi_frame) > 30)) {
        s_jb_armed = 0;
        s_ct_armed = 0;
        s_current_state = 0xFF;
    }
    s_last_nmi_frame = g_frame_count;
}

void kirby_jump_assist_init(void) {
    s_live_input = 0;
    s_jb_armed = 0;
    s_jb_tick = 0;
    s_ct_armed = 0;
    s_ct_tick = 0;
    s_ct_jump_state = 0;
    s_ct_fall_state = 0;
    s_current_state = 0xFF;
    s_kirby_tick = 0;
    s_last_nmi_frame = 0;
    s_suppress_transition_hook = 0;
    kirby_jump_assist_reset_stats();
    update_interp_hook_gate();
}

void kirby_jump_assist_set_jump_buffer_frames(int frames) {
    s_jump_buffer_frames = clampi(frames, 0, 15);
    if (s_jump_buffer_frames == 0) s_jb_armed = 0;
    update_interp_hook_gate();
}

int kirby_jump_assist_get_jump_buffer_frames(void) {
    return s_jump_buffer_frames;
}

void kirby_jump_assist_set_coyote_time_frames(int frames) {
    s_coyote_time_frames = clampi(frames, 0, 15);
    if (s_coyote_time_frames == 0) s_ct_armed = 0;
    update_interp_hook_gate();
}

int kirby_jump_assist_get_coyote_time_frames(void) {
    return s_coyote_time_frames;
}

void kirby_jump_assist_on_entity_loop_enter(void) {
    uint8_t s1 = (uint8_t)(g_cpu.S + 1);
    uint8_t s2 = (uint8_t)(g_cpu.S + 2);
    uint16_t ret_pc = (uint16_t)g_ram[0x100 + s1] | ((uint16_t)g_ram[0x100 + s2] << 8);
    if (ret_pc == 0xE4A1) {
        kirby_jump_assist_on_live_input();
    } else {
        kirby_jump_assist_on_demo_input();
    }
}

void kirby_jump_assist_on_live_input(void) {
    s_live_input = 1;
}

void kirby_jump_assist_on_demo_input(void) {
    s_live_input = 0;
    s_jb_armed = 0;
    s_ct_armed = 0;
}

int kirby_jump_assist_post_script(void) {
    if (g_ram[0x6E] != 1) return 0;
    if (s_jump_buffer_frames == 0 && s_coyote_time_frames == 0) return 0;

    check_savestate_discontinuity();
    s_kirby_tick++;

    /* Expire stale timers */
    if (s_jb_armed && (s_kirby_tick - s_jb_tick) > (uint32_t)s_jump_buffer_frames) {
        s_jb_armed = 0;
    }
    if (s_ct_armed && (s_kirby_tick - s_ct_tick) > (uint32_t)s_coyote_time_frames) {
        s_ct_armed = 0;
    }

    uint8_t posture = g_ram[0x05E1];
    uint8_t btn_pressed = g_ram[0xE7];

    if (is_global_cancel(posture)) {
        s_jb_armed = 0;
        s_ct_armed = 0;
        return 0;
    }

    /* Up (inflate/door) or B (inhale/ability) pressed while airborne cancels both */
    if ((posture == 0x04 || posture == 0x05) && (btn_pressed & 0x48) != 0) {
        s_ct_armed = 0;
        s_jb_armed = 0;
        return 0;
    }

    /* Jump Buffer arming while airborne in normal jump/apex/fall */
    if (s_jump_buffer_frames > 0 && (btn_pressed & 0x80) != 0 &&
        (posture == 0x04 || posture == 0x05) &&
        (s_current_state == 0xFF || is_air_jump_or_fall_state(s_current_state) ||
         is_land_state(s_current_state))) {
        s_jb_armed = 1;
        s_jb_tick = s_kirby_tick;
    }

    /* Coyote Time mid-air execution (runs after $CDAD so $05E1 is up-to-date) */
    if (s_ct_armed) {
        int in_fall = (posture == 0x05) &&
                      (s_current_state == s_ct_fall_state) &&
                      ((int8_t)g_ram[0x05BE] >= 0) &&
                      ((s_kirby_tick - s_ct_tick) <= (uint32_t)s_coyote_time_frames);
        if (!in_fall) {
            s_ct_armed = 0;
        } else if ((btn_pressed & 0x80) != 0 || jb_is_valid()) {
            if (g_mmc3_win_bank8k[0] == 0x21) {
                uint8_t js = s_ct_jump_state;
                s_ct_armed = 0;
                s_jb_armed = 0;
                s_current_state = js;
                s_stat_ct_air_triggers++;

                if (log_enabled()) {
                    fprintf(stderr, "[JumpAssist] COYOTE_AIR f=%llu state=0x%02X\n",
                            (unsigned long long)g_frame_count, js);
                }

                uint8_t save_s = g_cpu.S;
                uint16_t ret_pc = 0xCD90;
                g_rti_target = 0;
                g_rti_source = 0;
                g_rti_bank = -1;
                g_ram[0x100 + g_cpu.S] = (uint8_t)(ret_pc >> 8);
                g_cpu.S--;
                g_ram[0x100 + g_cpu.S] = (uint8_t)ret_pc;
                g_cpu.S--;
                g_cpu.X = js;
                s_suppress_transition_hook = 1;
                if (!nes_dispatch_call(0x8CEE, -1)) g_cpu.S += 2;
                s_suppress_transition_hook = 0;
                g_cpu.S = save_s;
                g_cpu.X = 1;
                return 1;
            }
        }
    }

    return 0;
}

void kirby_jump_assist_on_state_transition(uint8_t *state_reg) {
    if (s_suppress_transition_hook) return;
    if (g_ram[0x6E] != 1) return;
    if (s_jump_buffer_frames == 0 && s_coyote_time_frames == 0) return;

    uint8_t target = *state_reg;
    uint8_t posture = g_ram[0x05E1];

    if (!s_live_input || g_ram[0x05F7] != 0 ||
        (g_ram[0x05FB] & 0x80) != 0 || (g_ram[0x0597] & 0x80) != 0) {
        s_current_state = target;
        s_ct_armed = 0;
        s_jb_armed = 0;
        return;
    }

    if (is_dry_fall_state(target) && is_grounded_posture(posture)) {
        int jb_valid = jb_is_valid();
        int a_req = ((g_ram[0xE7] & 0x80) != 0) || jb_valid;

        if ((s_coyote_time_frames > 0 || jb_valid) && a_req &&
            is_jump_capable_grounded(posture)) {
            *state_reg = (uint8_t)(target - 2);
            s_current_state = *state_reg;
            s_ct_armed = 0;
            s_jb_armed = 0;
            s_stat_ct_frame0_triggers++;

            if (log_enabled()) {
                fprintf(stderr, "[JumpAssist] COYOTE_FRAME0 f=%llu state=0x%02X\n",
                        (unsigned long long)g_frame_count, *state_reg);
            }
            return;
        }
        if (s_coyote_time_frames > 0) {
            s_current_state = target;
            s_ct_armed = 1;
            s_ct_tick = s_kirby_tick;
            s_ct_jump_state = (uint8_t)(target - 2);
            s_ct_fall_state = target;
            return;
        }
    } else {
        s_current_state = target;
        if (target != s_ct_fall_state || is_land_state(target)) {
            s_ct_armed = 0;
        }
        if (is_inflate_start_state(target) || is_crouch_or_slide_state(target)) {
            s_jb_armed = 0;
        }
    }
}

int kirby_jump_assist_on_interp_pc(uint16_t *ipc_inout) {
    if (g_ram[0x6E] != 1) return 0;
    if (g_mmc3_win_bank8k[0] != 0x21) return 0;

    uint16_t pc = *ipc_inout;
    if (pc == 0x8AE8) {
        if (s_live_input && jb_is_valid() &&
            is_jump_capable_grounded(g_ram[0x05E1]) &&
            g_ram[0x05F7] == 0 &&
            (g_ram[0x05FB] & 0x80) == 0 &&
            (g_ram[0x0597] & 0x80) == 0) {
            s_jb_armed = 0;
            s_ct_armed = 0;
            s_stat_jb_triggers++;

            if (log_enabled()) {
                fprintf(stderr, "[JumpAssist] JUMP_BUFFER f=%llu posture=0x%02X state=0x%02X\n",
                        (unsigned long long)g_frame_count, g_ram[0x05E1], s_current_state);
            }

            /* Execute $8AF0 (SEC; RTS) with A=0x80, N=1, Z=0 without mutating g_ram[0xE7] */
            g_cpu.A = 0x80;
            g_cpu.N = 1;
            g_cpu.Z = 0;
            *ipc_inout = 0x8AF0;
            return 1;
        }
        return 0;
    }

    if (pc == 0x8CEE) {
        kirby_jump_assist_on_state_transition(&g_cpu.X);
        return 0;
    }

    return 0;
}

void kirby_jump_assist_get_stats(uint32_t *jb_triggers,
                                 uint32_t *ct_frame0_triggers,
                                 uint32_t *ct_air_triggers) {
    if (jb_triggers)        *jb_triggers = s_stat_jb_triggers;
    if (ct_frame0_triggers) *ct_frame0_triggers = s_stat_ct_frame0_triggers;
    if (ct_air_triggers)    *ct_air_triggers = s_stat_ct_air_triggers;
}

void kirby_jump_assist_reset_stats(void) {
    s_stat_jb_triggers = 0;
    s_stat_ct_frame0_triggers = 0;
    s_stat_ct_air_triggers = 0;
}

typedef struct {
    int32_t  live_input;
    int32_t  jb_armed;
    uint32_t jb_tick;
    int32_t  ct_armed;
    uint32_t ct_tick;
    uint8_t  ct_jump_state;
    uint8_t  ct_fall_state;
    uint8_t  current_state;
    uint8_t  pad0;
    uint32_t kirby_tick;
    uint64_t last_nmi_frame;
} JumpAssistStateBlob;

size_t kirby_jump_assist_get_state_blob(uint8_t *buf, size_t cap) {
    if (s_jump_buffer_frames <= 0 && s_coyote_time_frames <= 0) return 0;
    if (!buf || cap < sizeof(JumpAssistStateBlob)) return 0;
    JumpAssistStateBlob blob;
    memset(&blob, 0, sizeof(blob));
    blob.live_input     = (int32_t)s_live_input;
    blob.jb_armed       = (int32_t)s_jb_armed;
    blob.jb_tick        = s_jb_tick;
    blob.ct_armed       = (int32_t)s_ct_armed;
    blob.ct_tick        = s_ct_tick;
    blob.ct_jump_state  = s_ct_jump_state;
    blob.ct_fall_state  = s_ct_fall_state;
    blob.current_state  = s_current_state;
    blob.kirby_tick     = s_kirby_tick;
    blob.last_nmi_frame = s_last_nmi_frame;
    memcpy(buf, &blob, sizeof(blob));
    return sizeof(blob);
}
