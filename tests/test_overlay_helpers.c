/*
 * test_overlay_helpers.c — standalone unit tests for overlay_menu text clipping/
 * wrapping, disabled-reason gating, deferred slider persistence, session reset,
 * and config_load() missing-file snapshot initialization.
 *
 * Zero libSDL2 / ROM dependency.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <sys/stat.h>
#include <SDL.h>

#include "config.h"
#include "controller.h"
#include "game_extras.h"
#include "keybinds.h"
#include "nes_runtime.h"
#include "nes_video.h"

#define CHECK(cond) do { \
    if (!(cond)) { \
        fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
        exit(1); \
    } \
} while (0)

/* ---- Minimal stubs for overlay_menu.c ---- */
static uint8_t s_stub_font8[96][8];
static void init_stub_font8(void) {
    for (int i = 0; i < 96; i++) {
        /* 5px wide glyph (bits 0..4 => adv = 6) except '.' (2px => adv = 3) and ' ' (adv = 4). */
        uint8_t pat = (i + 0x20 == '.') ? 0x03u : 0x1Fu;
        if (i + 0x20 == ' ') pat = 0x00u;
        for (int gy = 0; gy < 8; gy++) s_stub_font8[i][gy] = pat;
    }
}

const uint8_t (*runner_get_font8(void))[8] { return s_stub_font8; }

static int s_apply_calls = 0;
static int s_refresh_seats_calls = 0;
void controller_refresh_seats(void) { s_refresh_seats_calls++; }
void runner_set_aspect_mode(int mode) { (void)mode; }
void runner_set_crt_aspect(int enabled) { (void)enabled; }
void runner_set_overscan_crop(int enabled) { (void)enabled; }
void runner_set_palette(int kind) { (void)kind; }
void runner_set_pillarbox_border(int style) { (void)style; }
void runner_set_border_intensity(int pct) { (void)pct; }
void runner_set_window_scale(int scale) { (void)scale; }
void runner_set_fullscreen(int mode) { (void)mode; }
void runner_toggle_fullscreen_hotkey(void) {}
void runner_set_integer_scale(int enabled) { (void)enabled; }
void runner_set_linear_filter(int linear) { (void)linear; }
void runner_savestate_slot_path(int slot, char *out, size_t out_len) {
    snprintf(out, out_len, "/tmp/nesrecomp_test_slot_%d.sav", slot);
}
int runner_savestate_save_slot(int slot) { (void)slot; return 0; }
int runner_savestate_load_slot(int slot) { (void)slot; return 0; }

int keybinds_hotkey_format_by_key(const char *key, char *out, size_t out_len) {
    if (!key || !out || out_len == 0) return 0;
    if (strcmp(key, "pillarbox_border") == 0) {
        snprintf(out, out_len, "B");
        return 1;
    }
    out[0] = '\0';
    return 0;
}

int game_get_max_players(void) { return 1; }
const char *game_get_overlay_badge(void) { return "Rev 0"; }
const struct NesOverlayOption *game_get_overlay_options(int *out_count) {
    if (out_count) *out_count = 0;
    return NULL;
}

/* Minimal SDL2 runtime stubs so this test links without libSDL2. */
Uint64 SDL_GetTicks64(void) { return 1000u; }
int SDL_SetRenderDrawColor(SDL_Renderer *r, Uint8 a, Uint8 b, Uint8 c, Uint8 d) { (void)r;(void)a;(void)b;(void)c;(void)d; return 0; }
int SDL_RenderFillRect(SDL_Renderer *r, const SDL_Rect *rc) { (void)r;(void)rc; return 0; }
int SDL_RenderFillRects(SDL_Renderer *r, const SDL_Rect *rc, int n) { (void)r;(void)rc;(void)n; return 0; }
int SDL_RenderDrawRect(SDL_Renderer *r, const SDL_Rect *rc) { (void)r;(void)rc; return 0; }
int SDL_SetRenderDrawBlendMode(SDL_Renderer *r, SDL_BlendMode m) { (void)r;(void)m; return 0; }
SDL_bool SDL_RenderGetIntegerScale(SDL_Renderer *r) { (void)r; return SDL_FALSE; }
void SDL_RenderGetLogicalSize(SDL_Renderer *r, int *w, int *h) { (void)r; if (w) *w = 0; if (h) *h = 0; }
int SDL_GetRenderDrawBlendMode(SDL_Renderer *r, SDL_BlendMode *m) { (void)r; if (m) *m = SDL_BLENDMODE_NONE; return 0; }
int SDL_GetRenderDrawColor(SDL_Renderer *r, Uint8 *a, Uint8 *b, Uint8 *c, Uint8 *d) { (void)r;(void)a;(void)b;(void)c;(void)d; return 0; }
int SDL_RenderSetIntegerScale(SDL_Renderer *r, SDL_bool e) { (void)r;(void)e; return 0; }
int SDL_RenderSetLogicalSize(SDL_Renderer *r, int w, int h) { (void)r;(void)w;(void)h; return 0; }
int SDL_GetRendererOutputSize(SDL_Renderer *r, int *w, int *h) { (void)r; if (w) *w = 640; if (h) *h = 480; return 0; }
void SDL_RenderPresent(SDL_Renderer *r) { (void)r; }
int SDL_WaitEvent(SDL_Event *ev) { (void)ev; return 0; }
int SDL_WaitEventTimeout(SDL_Event *ev, int t) { (void)ev;(void)t; return 0; }
int SDL_PollEvent(SDL_Event *ev) { (void)ev; return 0; }
static int s_stub_mouse_x = 0, s_stub_mouse_y = 0;
Uint32 SDL_GetMouseState(int *x, int *y) {
    if (x) *x = s_stub_mouse_x;
    if (y) *y = s_stub_mouse_y;
    return 0;
}
void SDL_GetWindowSize(SDL_Window *w, int *ww, int *wh) { (void)w; if (ww) *ww = 640; if (wh) *wh = 480; }

/* Include overlay_menu.c directly to test internal helpers white-box. */
#include "nesrecomp/runner/src/overlay_menu.c"

static int s_test_gate = 0;
static int test_gate_fn(void) { return s_test_gate; }
static void test_apply_fn(int v) { (void)v; s_apply_calls++; }

static void test_missing_config_snapshot(void) {
    const char *missing = "/tmp/nesrecomp_test_nonexistent_config_12345.ini";
    const char *out_ini = "/tmp/nesrecomp_test_snapshot_out.ini";
    remove(missing);
    remove(out_ini);

    /* Loading a missing file must still initialize s_persisted_config to defaults. */
    config_load(missing);
    CHECK(g_nes_config.volume == 100);
    CHECK(g_nes_config.emissive_lights == 0);
    CHECK(g_nes_config.aspect_mode == 0);

    /* Simulate transient CLI/env overrides mutating g_nes_config. */
    g_nes_config.emissive_lights = 1;
    g_nes_config.aspect_mode = 1;

    /* Persisting a single unrelated field must NOT leak CLI/env overrides to disk. */
    CONFIG_SAVE_INT_FIELD(volume, 75, out_ini);

    config_load(out_ini);
    CHECK(g_nes_config.volume == 75);
    CHECK(g_nes_config.emissive_lights == 0);
    CHECK(g_nes_config.aspect_mode == 0);

    remove(out_ini);
}

static void test_format_clipped_px(void) {
    char out[64];

    /* max_px <= 0 must return empty string, never unclipped source. */
    format_clipped_px(out, sizeof(out), "Animated Gravity Stars (7-5)", 0, 2);
    CHECK(out[0] == '\0');
    format_clipped_px(out, sizeof(out), "Animated Gravity Stars (7-5)", -15, 2);
    CHECK(out[0] == '\0');

    /* max_px smaller than ".." returns empty string. */
    int ell_w = text_w("..", 2);
    format_clipped_px(out, sizeof(out), "Hello", ell_w - 1, 2);
    CHECK(out[0] == '\0');

    /* Exact fit does not truncate. */
    int hw = text_w("Hello", 2);
    format_clipped_px(out, sizeof(out), "Hello", hw, 2);
    CHECK(strcmp(out, "Hello") == 0);

    /* Tighter width truncates cleanly with ".." within max_px. */
    format_clipped_px(out, sizeof(out), "Animated Gravity Stars (7-5)", hw, 2);
    size_t n = strlen(out);
    CHECK(n >= 2 && out[n - 2] == '.' && out[n - 1] == '.');
    CHECK(text_w(out, 2) <= hw);

    /* Small destination buffer stays safely NUL-terminated. */
    char tiny[5];
    format_clipped_px(tiny, sizeof(tiny), "HelloWorld", 1000, 1);
    CHECK(strcmp(tiny, "Hell") == 0);
}

static void test_wrap_two_lines(void) {
    char l1[128], l2[128];

    CHECK(wrap_two_lines("Hello world", 0, 2, l1, sizeof(l1), l2, sizeof(l2)) == 0);
    CHECK(l1[0] == '\0' && l2[0] == '\0');

    /* Fits in one line. */
    CHECK(wrap_two_lines("Short help", 500, 1, l1, sizeof(l1), l2, sizeof(l2)) == 1);
    CHECK(strcmp(l1, "Short help") == 0);
    CHECK(l2[0] == '\0');

    /* Wraps cleanly at word boundary. */
    int max_px = text_w("Alpha Beta", 1);
    CHECK(wrap_two_lines("Alpha Beta Gamma", max_px, 1, l1, sizeof(l1), l2, sizeof(l2)) == 2);
    CHECK(strcmp(l1, "Alpha Beta") == 0);
    CHECK(strcmp(l2, "Gamma") == 0);

    /* Single long word without spaces clips line 1 cleanly. */
    CHECK(wrap_two_lines("Supercalifragilistic", max_px, 1, l1, sizeof(l1), l2, sizeof(l2)) == 1);
    CHECK(text_w(l1, 1) <= max_px);
    CHECK(l2[0] == '\0');

    /* Long string (>160 chars) wraps cleanly without legacy 160-byte cap. */
    char long_src[220];
    memset(long_src, 'A', 180);
    long_src[180] = ' ';
    strcpy(long_src + 181, "Tail");
    int long_max = text_w("AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA", 1);
    int lines = wrap_two_lines(long_src, long_max, 1, l1, sizeof(l1), l2, sizeof(l2));
    CHECK(lines == 1 && text_w(l1, 1) <= long_max);
}

static void test_disabled_reason_and_deferred_flush(void) {
    const char *tmp_dir = "/tmp/nesrecomp_test_overlay_data/";
    setenv("RECOMPLAUNCHER_DATA", tmp_dir, 1);
    (void)mkdir("/tmp/nesrecomp_test_overlay_data", 0755);
    remove(config_path());
    config_load(config_path());

    OverlayState st;
    memset(&st, 0, sizeof(st));
    config_set_defaults(&st.defaults);
    collect_options(&st);

    /* Verify hotkey cache populated in collect_options(). */
    int found_border_hk = 0;
    for (int i = 0; i < st.opt_count[NES_OVERLAY_TAB_VIDEO]; i++) {
        if (strcmp(st.opts[NES_OVERLAY_TAB_VIDEO][i]->key, "pillarbox_border") == 0) {
            CHECK(strcmp(st.opt_hk[NES_OVERLAY_TAB_VIDEO][i], "B") == 0);
            found_border_hk = 1;
        }
    }
    CHECK(found_border_hk);

    /* Disabled option refuses edit/reset and reports disabled_reason in C_WARN. */
    NesOverlayOption gated = {
        "expand_hud", NES_OVERLAY_TAB_GAME, "Expand HUD", "Help",
        NES_OPT_BOOL, offsetof(NesConfig, expand_hud), 0, 1, 1, NULL, NULL, NULL,
        NES_OPT_FLAG_NONE, test_apply_fn, test_gate_fn,
        "Requires Widescreen (Video > Aspect Ratio)"
    };
    s_test_gate = 0;
    s_apply_calls = 0;
    g_nes_config.expand_hud = 1;
    opt_step(&st, &gated, 1);
    CHECK(g_nes_config.expand_hud == 1);
    CHECK(s_apply_calls == 0);
    CHECK(strcmp(st.status_msg, "Requires Widescreen (Video > Aspect Ratio)") == 0);
    CHECK(st.status_col.r == C_WARN.r && st.status_col.g == C_WARN.g);

    g_nes_config.expand_hud = 0;
    st.status_msg[0] = '\0';
    opt_reset_to_default(&st, &gated);
    CHECK(g_nes_config.expand_hud == 0);
    CHECK(strcmp(st.status_msg, "Requires Widescreen (Video > Aspect Ratio)") == 0);

    /* Re-enabling gate allows editing normally. */
    s_test_gate = 1;
    opt_step(&st, &gated, 1);
    CHECK(g_nes_config.expand_hud == 1);
    CHECK(s_apply_calls == 1);

    /* Deferred slider flush skips disk write until cancel_drag(). */
    remove(config_path());
    NesOverlayOption slider = {
        "volume", NES_OVERLAY_TAB_AUDIO, "Volume", "Help",
        NES_OPT_INT, offsetof(NesConfig, volume), 0, 100, 5, NULL, NULL, "%",
        NES_OPT_FLAG_NONE, NULL, NULL, NULL
    };
    SDL_Rect track = { 100, 10, 100, 20 };
    st.dragging_opt = &slider;
    st.dragging_track = track;
    CHECK(opt_set_from_slider_x(&st, &slider, &track, 150, 0) == 1);
    CHECK(g_nes_config.volume == 50);
    CHECK(st.config_flush_pending == 1);
    CHECK(!file_exists(config_path()));
    cancel_drag(&st);
    CHECK(st.dragging_opt == NULL);
    CHECK(st.config_flush_pending == 0);
    CHECK(file_exists(config_path()));

    /* Session reset re-captures restart boot values cleanly. */
    g_nes_config.renderer = 1;
    overlay_menu_reset_session();
    collect_options(&st);
    const NesOverlayOption *rend_opt = NULL;
    for (int i = 0; i < st.opt_count[NES_OVERLAY_TAB_VIDEO]; i++) {
        if (strcmp(st.opts[NES_OVERLAY_TAB_VIDEO][i]->key, "renderer") == 0) {
            rend_opt = st.opts[NES_OVERLAY_TAB_VIDEO][i];
        }
    }
    CHECK(rend_opt != NULL);
    CHECK(opt_needs_restart(rend_opt) == 0);
    g_nes_config.renderer = 0;
    CHECK(opt_needs_restart(rend_opt) == 1);

    /* Verify mouse_to_output_px maps raw SDL_GetMouseState window coords 1:1. */
    s_stub_mouse_x = 320;
    s_stub_mouse_y = 240;
    int mx = 0, my = 0;
    mouse_to_output_px(NULL, NULL, &mx, &my);
    CHECK(mx == 320 && my == 240);

    remove(config_path());
    unsetenv("RECOMPLAUNCHER_DATA");
}

int main(void) {
    init_stub_font8();
    test_missing_config_snapshot();
    test_format_clipped_px();
    test_wrap_two_lines();
    test_disabled_reason_and_deferred_flush();
    printf("[test_overlay_helpers] All overlay & config persistence tests passed.\n");
    return 0;
}
