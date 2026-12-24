#ifndef KIRBY_EMISSIVE_LIGHTS_H
#define KIRBY_EMISSIVE_LIGHTS_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

void kirby_emissive_lights_init(void);
void kirby_emissive_lights_set_enabled(int enabled);
int  kirby_emissive_lights_is_enabled(void);

/* Post-render diegetic 8-bit emissive lighting compositor (quantized + Bayer 4x4). */
void kirby_emissive_lights_render(uint32_t *framebuf, int out_w, int out_h, int native_x0);

/* Diagnostics: number of pixels lit and active light sources on the last rendered frame. */
int  kirby_emissive_lights_rendered_pixels(void);
int  kirby_emissive_lights_active_sources(void);

#ifdef __cplusplus
}
#endif

#endif /* KIRBY_EMISSIVE_LIGHTS_H */
