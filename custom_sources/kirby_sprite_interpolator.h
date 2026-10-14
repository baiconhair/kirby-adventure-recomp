#ifndef KIRBY_SPRITE_INTERPOLATOR_H
#define KIRBY_SPRITE_INTERPOLATOR_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Initializes the sprite interpolator and registers hooks with ppu_renderer. */
void kirby_sprite_interpolator_init(void);

/* Enable / disable smooth sprite visibility interpolation. */
void kirby_sprite_interpolator_set_enabled(int enabled);
int  kirby_sprite_interpolator_is_enabled(void);

/* Per-frame update called post-NMI before rendering:
 * tracks active slots in $614C + X, increments spawn ages,
 * checks despawn coordinates against 16 px border threshold,
 * and maintains the lingering ghost cache.
 */
void kirby_sprite_interpolator_update(uint64_t frame_count);

/* In-OAM alpha callback hook installed via ppu_renderer_set_sprite_alpha_hook.
 * Returns ease-out opacity in [0.0f .. 1.0f] for active enemy sprites.
 */
float kirby_sprite_interpolator_get_alpha(int oam_slot, int x, int y, void *user);

/* Renders lingering decaying edge-despawn ghost sprites onto the widescreen
 * (or native) framebuffer during the wide compositing pass.
 */
void kirby_sprite_interpolator_render_ghosts(uint32_t *out, int out_w, int out_h, int native_x0);

#ifdef __cplusplus
}
#endif

#endif /* KIRBY_SPRITE_INTERPOLATOR_H */
