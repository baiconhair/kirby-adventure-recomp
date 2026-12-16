#ifndef KIRBY_WIDESCREEN_RENDERER_H
#define KIRBY_WIDESCREEN_RENDERER_H

#include <stdint.h>

/* Custom renderer hook for Kirby's Adventure widescreen (Option A).
 * Conforms to NesCustomRenderFn interface.
 */
int kirby_widescreen_render(uint32_t *out, int out_w, int out_h,
                            int native_x0, const uint32_t *native,
                            void *user);

/* Initializes the widescreen subsystem and registers the custom render hook. */
void kirby_widescreen_init(void);

/* Enable/disable mitigation for 16px horizontal scrolling seam artifacts. */
void kirby_clean_scrolling_set_enabled(int enabled);
int  kirby_clean_scrolling_is_enabled(void);

/* Enable/disable horizontal HUD border expansion into widescreen margins. */
void kirby_widescreen_set_expand_hud(int enabled);
int  kirby_widescreen_is_expand_hud(void);

/* Visual style for out-of-bounds world margins in widescreen:
 *   0 = Off (classic black margins outside world bounds)
 *   1 = Gradual fade/shadow away from playable boundary (~90% dark opacity, default)
 *   2 = Subtle vertical boundary divider + dim
 *   3 = Desaturate + tint toward sky/bg color (mist / atmospheric depth)
 *   4 = Raw 16px edge repeat (no darkening)
 */
enum {
    KIRBY_OOB_STYLE_OFF        = 0,
    KIRBY_OOB_STYLE_FADE       = 1,
    KIRBY_OOB_STYLE_BORDER     = 2,
    KIRBY_OOB_STYLE_DESAT_TINT = 3,
    KIRBY_OOB_STYLE_RAW        = 4,
    KIRBY_OOB_STYLE_COUNT      = 5
};

void        kirby_widescreen_set_oob_style(int style);
int         kirby_widescreen_get_oob_style(void);
const char *kirby_widescreen_oob_style_name(int style);
int         kirby_widescreen_parse_oob_style(const char *val, int *out_style);

/* Returns 1 if widescreen/clean-scrolling rendered a BG pixel at (fb_x, sy) on the current frame. */
int         kirby_widescreen_get_bg_pixel(int fb_x, int sy, uint32_t *out_color, int *out_opaque);

#endif /* KIRBY_WIDESCREEN_RENDERER_H */
