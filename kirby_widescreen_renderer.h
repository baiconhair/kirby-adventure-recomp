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

#endif /* KIRBY_WIDESCREEN_RENDERER_H */
