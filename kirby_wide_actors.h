#ifndef KIRBY_WIDE_ACTORS_H
#define KIRBY_WIDE_ACTORS_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

extern int g_wide_actors_enabled;
extern int16_t g_ws_shadow_0300_x16[64];

void kirby_wide_actors_init(void);
void kirby_wide_actors_set_enabled(int enabled);
int  kirby_wide_actors_is_enabled(void);
int  kirby_wide_actors_is_suspended_for_demo(void);
int  kirby_wide_actors_get_pad_px(void);

/* Called each frame to handle wide actor spawning and slot maintenance */
void kirby_wide_actors_update(uint64_t frame_count);

/* Hook for actor culling routine (func_D9B9).
 * Returns 1 if handled (custom culling applied), 0 to run original 6502 code. */
int  kirby_wide_actors_handle_culling(void);

/* Hook for room enemy-table init (func_E684 / label_E6AE) before the 12-row room-init loop */
void kirby_wide_actors_on_room_load(void);

/* Hook for room-init actor scanning loop (func_E8D8 / func_E8DC at label_E93F) */
void kirby_wide_actors_hook_room_init(void);

/* Hook for continuous camera streaming 2nd pass (func_E945 / func_E978) */
void kirby_wide_actors_stream_wide_edge(int scrolling_right);

/* Hook for native spawn filter at func_E9BB */
int kirby_wide_actors_allow_native_spawn(void);

/* Hook right after $EA56 in func_E9BB when a slot is actually committed ($0576 + Y = entity_id) */
void kirby_wide_actors_on_native_spawn_committed(uint8_t entity_id);

/* Report telemetry on OAM margin actor sprites and frames */
void kirby_wide_actors_report_telemetry(void);

/* Serialize deterministic internal WideActors state for determinism hashing.
 * Returns 0 when WideActors is disabled or buffer is too small. */
size_t kirby_wide_actors_get_state_blob(uint8_t *buf, size_t cap);

#ifdef __cplusplus
}
#endif

#endif /* KIRBY_WIDE_ACTORS_H */
