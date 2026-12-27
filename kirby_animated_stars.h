#ifndef KIRBY_ANIMATED_STARS_H
#define KIRBY_ANIMATED_STARS_H

#include <stdint.h>

void kirby_animated_stars_init(void);
void kirby_animated_stars_set_enabled(int enabled);
int  kirby_animated_stars_is_enabled(void);

/* Post-render pass that animates the gravity-current star columns in
 * Rainbow Resort (World 7, Stage 5, room 0x00A5), scrolling them continuously
 * in the direction of each column's current (up for prop 0x03, down for 0x09)
 * while respecting sprite occlusion and HUD/margin boundaries. */
void kirby_animated_stars_render(uint32_t *framebuf, int out_w, int out_h, int native_x0);

/* Number of star-column pixels redrawn in the most recent frame (for tests/diagnostics). */
int  kirby_animated_stars_rendered_pixels(void);

#endif /* KIRBY_ANIMATED_STARS_H */
