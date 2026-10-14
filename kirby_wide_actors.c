#include "kirby_wide_actors.h"
#include "nes_runtime.h"
#include "nes_video.h"
#include <stdio.h>
#include <string.h>

int g_wide_actors_enabled = 0;
int16_t g_ws_shadow_0300_x16[64];

void kirby_wide_actors_init(void) {
}

void kirby_wide_actors_set_enabled(int enabled) {
    g_wide_actors_enabled = enabled ? 1 : 0;
    if (g_wide_actors_enabled) {
        g_ws_oam_sidecar = 1;
    }
}

int kirby_wide_actors_is_enabled(void) {
    return g_wide_actors_enabled;
}

int kirby_wide_actors_get_pad_px(void) {
    if (!g_wide_actors_enabled || g_render_width <= 256) {
        return 0;
    }
    int margin = (g_render_width - 256) / 2;
    /* Round up to nearest multiple of 16 for clean block/tile alignment */
    return ((margin + 15) / 16) * 16;
}

void kirby_wide_actors_update(uint64_t frame_count) {
    (void)frame_count;
    if (!g_wide_actors_enabled) return;
}

int kirby_wide_actors_handle_culling(void) {
    if (!g_wide_actors_enabled) return 0;
    return 0;
}
