#include "kirby_jump_assist.h"
#include "kirby_room_state.h"
#include "nes_runtime.h"
#include "game_extras.h"
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

extern uint16_t g_rts_target;
extern uint16_t g_rti_source;
extern int      g_rti_bank;

int g_game_interp_pc_hook_enabled = 0;

static int s_jump_buffer_frames = 0;
static int s_coyote_time_frames = 0;
static int s_hover_button_mode  = KIRBY_HOVER_BUTTON_UP;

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
static uint32_t s_stat_hover_a_triggers = 0;
static uint32_t s_stat_hover_jb_suppressions = 0;

static inline int clampi(int v, int lo, int hi) {
    return (v < lo) ? lo : (v > hi) ? hi : v;
}

static int ci_eq(const char *a, const char *b) {
    if (!a || !b) return 0;
    while (*a && *b) {
        if (tolower((unsigned char)*a) != tolower((unsigned char)*b)) return 0;
        a++;
        b++;
    }
    return (*a == '\0' && *b == '\0');
}

int kirby_jump_assist_needs_interp_hook(void) {
    return (s_jump_buffer_frames > 0 || s_coyote_time_frames > 0 ||
            s_hover_button_mode != KIRBY_HOVER_BUTTON_UP) ? 1 : 0;
}

__attribute__((weak)) void kirby_sync_interp_pc_hook_gate(void) {
    g_game_interp_pc_hook_enabled = kirby_jump_assist_needs_interp_hook();
}

static inline void update_interp_hook_gate(void) {
    kirby_sync_interp_pc_hook_gate();
}

/* Authentic Kirby's Adventure Terrain Collision Table ($83D3 in 8KB PRG Bank 0x12).
 * Matches kirby_reflections.c / func_EF90:
 *   bit 7 (0x80) -> submerged / water
 *   bits 0..3    -> surface type: 0x00 open, 0x01 thin platform, 0x02 solid,
 *                   0x03..0x0C slopes/ledges, 0x0D hazard/spikes. */
static const uint8_t s_ja_terrain_table_b12[128] = {
    0x20, 0x20, 0x20, 0x20, 0x20, 0x20, 0x20, 0x20,
    0x20, 0x20, 0x20, 0x20, 0x20, 0x02, 0x22, 0x02,
    0x05, 0x06, 0x03, 0x03, 0x04, 0x04, 0x02, 0x02,
    0x02, 0x02, 0x02, 0x02, 0x09, 0x09, 0x0A, 0x0A,
    0x0B, 0x0C, 0x01, 0x21, 0x2E, 0x0F, 0x20, 0x2D,
    0x20, 0x20, 0x02, 0x02, 0x02, 0x02, 0x02, 0x02,
    0xA0, 0xA0, 0xA0, 0xA0, 0xA0, 0xA0, 0xA0, 0xA0,
    0xA0, 0xA0, 0xA0, 0xA0, 0xA0, 0x82, 0xA2, 0x82,
    0x85, 0x86, 0x83, 0x83, 0x84, 0x84, 0x82, 0x82,
    0x82, 0x82, 0x82, 0x82, 0x89, 0x89, 0x8A, 0x8A,
    0x8B, 0x8C, 0x81, 0xA1, 0xAE, 0x8F, 0xA0, 0xAD,
    0xA0, 0xA0, 0x82, 0x82, 0x82, 0x82, 0x82, 0x82,
    0x42, 0x62, 0x42, 0x45, 0x46, 0x43, 0x43, 0x44,
    0x44, 0x42, 0x42, 0x42, 0x42, 0x42, 0x42, 0x49,
    0x49, 0x4A, 0x4A, 0x4B, 0x4C, 0x41, 0x29, 0x30,
    0xA9, 0x0D, 0x0D, 0x0D, 0x0D, 0x0D, 0x0D, 0x80,
};

static inline uint8_t ja_decode_terrain_col(uint8_t prop) {
    return s_ja_terrain_table_b12[(prop >= 0x7F) ? 0x00 : prop];
}

static uint8_t ja_get_terrain_prop_at_world(int wx, int wy, uint8_t num_screens,
                                            uint8_t total_screens, uint8_t bg_mode) {
    if (wx < 0 || wy < 0) return 0xFF;

    int wm_col = wx >> 4;
    int screen_col = wm_col >> 4;
    if (screen_col < 0 || screen_col >= (int)num_screens) return 0xFF;
    int sc = wm_col & 15;

    int screen_row = wy / 192;
    int local_wy = wy % 192;
    int mr = local_wy >> 4;

    int base_idx = screen_row * (int)num_screens + screen_col;
    if (total_screens > 0 && screen_row * (int)num_screens >= (int)total_screens) {
        return 0xFF;
    }

    int map_index = base_idx + ((bg_mode >= 2) ? (int)num_screens : 0);
    if (map_index < 0 || map_index >= (0x68C8 - 0x67F6)) return 0xFF;

    uint8_t sid = g_sram[(0x67F6 - 0x6000) + map_index];
    if (sid >= 23) return 0xFF;

    int sram_off = (0x68C8 - 0x6000) + (int)sid * 192 + mr * 16 + sc;
    if (sram_off < 0 || sram_off >= (0x7A00 - 0x6000)) return 0xFF;

    uint8_t meta_id = g_sram[sram_off];
    return g_sram[(0x7F00 - 0x6000) + meta_id];
}

/* Returns 1 if Kirby is falling (posture 0x05, vy > 0) within lookahead pixels
 * of safe dry landable ground (solid, thin platform, or slope), and NOT over
 * water or spike/hazard tiles (0x0D). Used so Jump Buffer takes precedence over
 * mid-air A-hover right before landing. */
static int is_falling_near_safe_ground(void) {
    if (s_jump_buffer_frames <= 0) return 0;
    uint8_t posture = g_ram[0x05E1];
    if (posture != 0x04 && posture != 0x05) return 0;
    int vy = (int)(int8_t)g_ram[0x05BE];
    if (vy <= 0) return 0;
    if (!kirby_is_in_active_room()) return 0;

    uint8_t num_screens   = g_sram[0x67EE - 0x6000];
    uint8_t total_screens = g_sram[0x67ED - 0x6000];
    uint8_t bg_mode       = g_ram[0x051E];
    if (num_screens == 0 || num_screens > 32) return 0;

    int kx = (int)(int16_t)(g_sram[(0x6074 - 0x6000) + 1] |
                            ((uint16_t)g_sram[(0x6086 - 0x6000) + 1] << 8));
    int ky = (int)(int16_t)(g_sram[(0x6098 - 0x6000) + 1] |
                            ((uint16_t)g_sram[(0x60AA - 0x6000) + 1] << 8));
    int feet_y = ky + 7;

    int lookahead_px = clampi(vy * s_jump_buffer_frames, 8, 16);
    static const int k_foot_dx[3] = { -6, 0, 6 };

    int found_safe_ground = 0;
    for (int i = 0; i < 3; i++) {
        int wx = kx + k_foot_dx[i];
        for (int dy = 1; dy <= lookahead_px; ) {
            uint8_t prop = ja_get_terrain_prop_at_world(wx, feet_y + dy,
                                                        num_screens, total_screens, bg_mode);
            uint8_t col = ja_decode_terrain_col(prop);
            uint8_t t = col & 0x0F;
            if ((col & 0x80) != 0 || t == 0x0D) {
                /* Water or spike/hazard directly beneath feet -> allow emergency hover. */
                return 0;
            }
            if (t >= 0x01 && t <= 0x0C) {
                found_safe_ground = 1;
                break;
            }
            if (dy == lookahead_px) break;
            dy += 4;
            if (dy > lookahead_px) dy = lookahead_px;
        }
    }
    return found_safe_ground;
}

static inline int is_coyote_ready_for_a(uint8_t posture) {
    return s_ct_armed &&
           (posture == 0x05) &&
           (s_current_state == s_ct_fall_state) &&
           ((int8_t)g_ram[0x05BE] >= 0) &&
           ((s_kirby_tick - s_ct_tick) <= (uint32_t)s_coyote_time_frames);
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

void kirby_jump_assist_set_hover_button_mode(int mode) {
    s_hover_button_mode = clampi(mode, KIRBY_HOVER_BUTTON_UP, KIRBY_HOVER_BUTTON_JUMP);
    update_interp_hook_gate();
}

int kirby_jump_assist_get_hover_button_mode(void) {
    return s_hover_button_mode;
}

int kirby_jump_assist_parse_hover_button_mode(const char *s, int fallback) {
    if (!s || !*s) return clampi(fallback, KIRBY_HOVER_BUTTON_UP, KIRBY_HOVER_BUTTON_JUMP);
    if (ci_eq(s, "up") || ci_eq(s, "off") || ci_eq(s, "nes") || ci_eq(s, "0"))
        return KIRBY_HOVER_BUTTON_UP;
    if (ci_eq(s, "both") || ci_eq(s, "a+up") || ci_eq(s, "up+a") || ci_eq(s, "1"))
        return KIRBY_HOVER_BUTTON_BOTH;
    if (ci_eq(s, "jump") || ci_eq(s, "a") || ci_eq(s, "a-only") || ci_eq(s, "jump-only") || ci_eq(s, "2"))
        return KIRBY_HOVER_BUTTON_JUMP;
    return clampi(fallback, KIRBY_HOVER_BUTTON_UP, KIRBY_HOVER_BUTTON_JUMP);
}

const char *kirby_jump_assist_hover_button_mode_name(int mode) {
    switch (mode) {
        case KIRBY_HOVER_BUTTON_BOTH: return "both";
        case KIRBY_HOVER_BUTTON_JUMP: return "jump";
        default:                      return "up";
    }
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
    if (s_jump_buffer_frames == 0 && s_coyote_time_frames == 0 &&
        s_hover_button_mode == KIRBY_HOVER_BUTTON_UP) return 0;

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

    /* Up (inflate/door) or B (inhale/ability) pressed while airborne cancels both.
     * In Jump-Only hover mode, Up does not inflate, so only B cancels here
     * (doors still cancel via state transition). */
    uint8_t air_cancel_mask = (s_hover_button_mode == KIRBY_HOVER_BUTTON_JUMP) ? 0x40 : 0x48;
    if ((posture == 0x04 || posture == 0x05) && (btn_pressed & air_cancel_mask) != 0) {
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
    if (!state_reg) return;
    if (s_suppress_transition_hook) return;
    if (g_ram[0x6E] != 1) return;
    if (s_jump_buffer_frames == 0 && s_coyote_time_frames == 0 &&
        s_hover_button_mode == KIRBY_HOVER_BUTTON_UP) return;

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

int kirby_jump_assist_eval_inflate_input(uint8_t *out_a) {
    uint8_t held = g_ram[0xE6];
    uint8_t pressed = g_ram[0xE7];
    uint8_t posture = g_ram[0x05E1];

    if (s_hover_button_mode == KIRBY_HOVER_BUTTON_UP ||
        !s_live_input ||
        g_ram[0x6E] != 1 ||
        g_ram[0x05F7] != 0 ||
        (g_ram[0x05FB] & 0x80) != 0 ||
        (g_ram[0x0597] & 0x80) != 0) {
        uint8_t v = held & 0x08;
        if (out_a) *out_a = v;
        return v != 0;
    }

    int allow_up = (s_hover_button_mode == KIRBY_HOVER_BUTTON_BOTH) && ((held & 0x08) != 0);
    if (allow_up) {
        if (out_a) *out_a = 0x08;
        return 1;
    }

    /* Mid-air A edge press (authentic NES inflate window: only when $8B06 runs). */
    if ((posture == 0x04 || posture == 0x05) && (pressed & 0x80) != 0) {
        if (is_coyote_ready_for_a(posture)) {
            if (out_a) *out_a = 0x00;
            return 0;
        }
        if (s_jump_buffer_frames > 0 && is_falling_near_safe_ground()) {
            s_stat_hover_jb_suppressions++;
            if (log_enabled()) {
                fprintf(stderr, "[JumpAssist] HOVER_SUPPRESSED_FOR_JB f=%llu posture=0x%02X vy=%d\n",
                        (unsigned long long)g_frame_count, posture, (int)(int8_t)g_ram[0x05BE]);
            }
            if (out_a) *out_a = 0x00;
            return 0;
        }
        s_stat_hover_a_triggers++;
        if (log_enabled()) {
            fprintf(stderr, "[JumpAssist] HOVER_A f=%llu posture=0x%02X state=0x%02X\n",
                    (unsigned long long)g_frame_count, posture, s_current_state);
        }
        if (out_a) *out_a = 0x80;
        return 1;
    }

    if (out_a) *out_a = 0x00;
    return 0;
}

uint8_t kirby_jump_assist_hover_flap_mask(void) {
    if (s_hover_button_mode == KIRBY_HOVER_BUTTON_JUMP &&
        s_live_input &&
        g_ram[0x6E] == 1 &&
        g_ram[0x05F7] == 0 &&
        (g_ram[0x05FB] & 0x80) == 0 &&
        (g_ram[0x0597] & 0x80) == 0) {
        return 0x80; /* A only while flying; Up reserved for doors/ladders/swimming */
    }
    return 0x88; /* Stock NES: A or Up */
}

int kirby_jump_assist_consume_jump_buffer(void) {
    if (g_ram[0x6E] != 1) return 0;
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
        return 1;
    }
    return 0;
}

int kirby_jump_assist_on_interp_pc(uint16_t *ipc_inout) {
    if (!ipc_inout) return 0;
    if (g_ram[0x6E] != 1) return 0;
    if (g_mmc3_win_bank8k[0] != 0x21) return 0;

    uint16_t pc = *ipc_inout;
    if (pc == 0x8AE8) {
        if (kirby_jump_assist_consume_jump_buffer()) {
            /* Execute $8AF0 (SEC; RTS) with A=0x80, N=1, Z=0 without mutating g_ram[0xE7] */
            g_cpu.A = 0x80;
            g_cpu.N = 1;
            g_cpu.Z = 0;
            *ipc_inout = 0x8AF0;
            return 1;
        }
        return 0;
    }

    if (pc == 0x8B06 && s_hover_button_mode != KIRBY_HOVER_BUTTON_UP) {
        uint8_t a_val = 0;
        int trig = kirby_jump_assist_eval_inflate_input(&a_val);
        g_cpu.A = a_val;
        g_cpu.N = (a_val >> 7) & 1;
        g_cpu.Z = (a_val == 0) ? 1 : 0;
        *ipc_inout = trig ? 0x8B0E : 0x8B0C;
        return 1;
    }

    if (s_hover_button_mode == KIRBY_HOVER_BUTTON_JUMP &&
        (pc == 0x888D || pc == 0x88B2 || pc == 0x894D || pc == 0x89F7)) {
        uint8_t mask = kirby_jump_assist_hover_flap_mask();
        if (mask != 0x88) {
            /* All 4 sites are exact 4-byte sequence: A5 E6 29 88 (LDA $E6; AND #$88). */
            uint8_t a_val = g_ram[0xE6] & mask;
            g_cpu.A = a_val;
            g_cpu.N = (a_val >> 7) & 1;
            g_cpu.Z = (a_val == 0) ? 1 : 0;
            *ipc_inout = (uint16_t)(pc + 4);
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

void kirby_jump_assist_get_hover_stats(uint32_t *hover_a_triggers,
                                       uint32_t *hover_jb_suppressions) {
    if (hover_a_triggers)      *hover_a_triggers = s_stat_hover_a_triggers;
    if (hover_jb_suppressions) *hover_jb_suppressions = s_stat_hover_jb_suppressions;
}

void kirby_jump_assist_reset_stats(void) {
    s_stat_jb_triggers = 0;
    s_stat_ct_frame0_triggers = 0;
    s_stat_ct_air_triggers = 0;
    s_stat_hover_a_triggers = 0;
    s_stat_hover_jb_suppressions = 0;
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

typedef struct {
    JumpAssistStateBlob base;
    int32_t hover_button_mode;
    uint32_t hover_a_triggers;
    uint32_t hover_jb_suppressions;
} JumpAssistHoverStateBlob;

size_t kirby_jump_assist_get_state_blob(uint8_t *buf, size_t cap) {
    if (s_jump_buffer_frames <= 0 && s_coyote_time_frames <= 0 &&
        s_hover_button_mode == KIRBY_HOVER_BUTTON_UP) return 0;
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
    if (s_hover_button_mode == KIRBY_HOVER_BUTTON_UP) {
        memcpy(buf, &blob, sizeof(blob));
        return sizeof(blob);
    }
    if (cap < sizeof(JumpAssistHoverStateBlob)) return 0;
    JumpAssistHoverStateBlob ext;
    memset(&ext, 0, sizeof(ext));
    ext.base                  = blob;
    ext.hover_button_mode     = (int32_t)s_hover_button_mode;
    ext.hover_a_triggers      = s_stat_hover_a_triggers;
    ext.hover_jb_suppressions = s_stat_hover_jb_suppressions;
    memcpy(buf, &ext, sizeof(ext));
    return sizeof(ext);
}
