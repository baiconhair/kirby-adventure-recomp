#ifndef KIRBY_ENV_EFFECTS_H
#define KIRBY_ENV_EFFECTS_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Bitmask of ROM-driven environmental effects active on the last rendered frame. */
enum {
    KIRBY_ENV_FX_NONE          = 0,
    KIRBY_ENV_FX_WIND_CURRENT  = 1u << 0, /* Air wind ($7F00 0x01..0x0C) / underwater currents (0x31..0x3C) */
    KIRBY_ENV_FX_WATER_CAUSTIC = 1u << 1, /* Underwater rising bubbles & surface caustics (col & 0x80) */
    KIRBY_ENV_FX_SNOWFALL      = 1u << 2, /* Outdoor snowfall (cset == 0x0C) */
    KIRBY_ENV_FX_ICE_AURORA    = 1u << 3, /* Ice crystal sparkles & aurora shimmer (cset == 0x0D / $058F / pal 0x0D) */
    KIRBY_ENV_FX_STARFIELD     = 1u << 4  /* Night / space / Fountain of Dreams starfield twinkle */
};

void kirby_env_effects_init(void);
void kirby_env_effects_set_enabled(int enabled);
int  kirby_env_effects_is_enabled(void);

/* Post-render pass drawing optional ROM-driven 8-bit environmental effects.
 * Zero-cost fast-path when disabled; strictly respects HUD split, 4:3/16:9/21:9
 * world-anchored clipping, and sprite/outline clarity. */
void kirby_env_effects_render(uint32_t *framebuf, int out_w, int out_h, int native_x0);

/* Diagnostics / unit-test inspection helpers for the last rendered frame. */
int      kirby_env_effects_rendered_pixels(void);
unsigned kirby_env_effects_active_mask(void);

#ifdef __cplusplus
}
#endif

#endif /* KIRBY_ENV_EFFECTS_H */
