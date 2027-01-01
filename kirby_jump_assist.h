#ifndef KIRBY_JUMP_ASSIST_H
#define KIRBY_JUMP_ASSIST_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    KIRBY_HOVER_BUTTON_UP   = 0, /* Stock NES: Up to inflate, A or Up to flap */
    KIRBY_HOVER_BUTTON_BOTH = 1, /* Up or mid-air A to inflate, A or Up to flap */
    KIRBY_HOVER_BUTTON_JUMP = 2  /* Mid-air A only to inflate & flap; Up for doors/ladders/swim only */
} KirbyHoverButtonMode;

void kirby_jump_assist_init(void);

void kirby_jump_assist_set_jump_buffer_frames(int frames);
int  kirby_jump_assist_get_jump_buffer_frames(void);

void kirby_jump_assist_set_coyote_time_frames(int frames);
int  kirby_jump_assist_get_coyote_time_frames(void);

void kirby_jump_assist_set_hover_button_mode(int mode);
int  kirby_jump_assist_get_hover_button_mode(void);
int  kirby_jump_assist_parse_hover_button_mode(const char *s, int fallback);
const char *kirby_jump_assist_hover_button_mode_name(int mode);

/* Track live gameplay vs. attract-mode demo input updates. */
void kirby_jump_assist_on_entity_loop_enter(void);
void kirby_jump_assist_on_live_input(void);
void kirby_jump_assist_on_demo_input(void);

/* Hook called in func_CD24_body at label_CD91 (after $CDAD script pass).
 * Returns 1 if Coyote Jump queued a jump state and func_CD24_body should
 * jump back to label_CD7E once to execute the jump script on the same frame. */
int  kirby_jump_assist_post_script(void);

/* Hook called on Kirby state transitions ($8CEE / func_ACEE_b16). */
void kirby_jump_assist_on_state_transition(uint8_t *state_reg);

/* Hooks for JumpBuffer ($8AE8 / func_AAE8_b16) and HoverButton ($8B06 / flap mask). */
int     kirby_jump_assist_consume_jump_buffer(void);
int     kirby_jump_assist_eval_inflate_input(uint8_t *out_a);
uint8_t kirby_jump_assist_hover_flap_mask(void);

/* Hook called from interp_run_ex when g_game_interp_pc_hook_enabled != 0. */
int  kirby_jump_assist_on_interp_pc(uint16_t *ipc_inout);
int  kirby_jump_assist_needs_interp_hook(void);

/* Telemetry helpers for automated verification. */
void kirby_jump_assist_get_stats(uint32_t *jb_triggers,
                                 uint32_t *ct_frame0_triggers,
                                 uint32_t *ct_air_triggers);
void kirby_jump_assist_get_hover_stats(uint32_t *hover_a_triggers,
                                       uint32_t *hover_jb_suppressions);
void kirby_jump_assist_reset_stats(void);

/* Serialize deterministic internal JumpAssist state for determinism hashing.
 * Returns 0 when both jump buffer and coyote time are disabled or buffer is too small. */
size_t kirby_jump_assist_get_state_blob(uint8_t *buf, size_t cap);

#ifdef __cplusplus
}
#endif

#endif /* KIRBY_JUMP_ASSIST_H */
