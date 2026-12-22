#ifndef KIRBY_REFLECTIONS_H
#define KIRBY_REFLECTIONS_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

void kirby_reflections_init(void);
void kirby_reflections_set_enabled(int enabled);
int  kirby_reflections_is_enabled(void);

void kirby_underwater_translucency_set_enabled(int enabled);
int  kirby_underwater_translucency_is_enabled(void);

/* Planar screen-space water reflection & submerged sprite translucency compositor. */
void kirby_reflections_render(uint32_t *framebuf, int out_w, int out_h, int native_x0);

/* Number of destination water pixels composited on the last rendered frame (diagnostics/tests). */
int  kirby_reflections_rendered_pixels(void);
int  kirby_underwater_translucency_rendered_pixels(void);

#ifdef __cplusplus
}
#endif

#endif /* KIRBY_REFLECTIONS_H */
