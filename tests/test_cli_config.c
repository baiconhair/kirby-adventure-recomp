/*
 * test_cli_config.c — comprehensive standalone unit tests for CLI flag parsing,
 * environment variable overrides, config.ini interactions, hotkey registration
 * & edge-triggered cycling, and overlay option validation in extras.c.
 *
 * Links real config.c, nes_video.c, pillarbox_border.c, color_lut.c, crc32.c,
 * kirby_widescreen_renderer.c, kirby_jump_assist.c, and kirby_ability_colors.c
 * with minimal SDL2 / runner / auxiliary subsystem stubs.
 *
 * Zero libSDL2 / ROM dependency.
 */
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

#include <SDL.h>

#include "config.h"
#include "nes_runtime.h"
#include "nes_video.h"
#include "pillarbox_border.h"
#include "color_lut.h"
#include "keybinds.h"
#include "overlay_menu.h"
#include "mod_savestate.h"
#include "kirby_widescreen_renderer.h"
#include "kirby_jump_assist.h"
#include "kirby_ability_colors.h"
#include "kirby_ability_retention.h"

/* ---- Core runtime globals required by linked modules ---- */
CPU6502State g_cpu;
uint8_t  g_ram[0x0800];
uint8_t  g_sram[0x2000];
uint8_t  g_chr_ram[0x2000];
uint8_t  g_ppu_oam[0x100];
uint8_t  g_ppu_pal[0x20];
uint8_t  g_ppu_nt[0x1000];
uint8_t  g_ppuctrl = 0;
uint8_t  g_ppumask = 0x1E;
uint8_t  g_ppuscroll_x = 0;
uint8_t  g_ppuscroll_y = 0;
uint64_t g_frame_count = 1;
int      g_render_width = 256;
int      g_widescreen_left = 0;
int      g_widescreen_right = 0;
int      g_force_full_render = 0;
int      g_ws_oam_sidecar = 0;
int16_t  g_oam_x16[64];
int      g_mmc3_win_bank8k[4] = { 0x21, 0x14, 0x3E, 0x3F };
uint16_t g_rts_target = 0;
uint16_t g_rti_target = 0;
uint16_t g_rti_source = 0;
int      g_rti_bank = -1;
int      g_render_irq_fired = 0;
int      g_render_irq_scanline = -1;
uint8_t  g_render_irq_ppuctrl_before = 0;
uint8_t  g_render_irq_ppumask_before = 0x1E;
uint8_t  g_render_irq_scrolly_before = 0;

const uint32_t g_nes_palette[64] = {
    0xFF545454u, 0xFF001E74u, 0xFF081090u, 0xFF300088u,
    0xFF440064u, 0xFF5C0030u, 0xFF540400u, 0xFF3C1800u,
    0xFF202A00u, 0xFF083A00u, 0xFF004000u, 0xFF003C00u,
    0xFF00323Cu, 0xFF000000u, 0xFF000000u, 0xFF000000u,
    0xFF989698u, 0xFF084CC4u, 0xFF3032ECu, 0xFF5C1EE4u,
    0xFF8814B0u, 0xFFA01464u, 0xFF982220u, 0xFF783C00u,
    0xFF545A00u, 0xFF287200u, 0xFF087C00u, 0xFF007628u,
    0xFF006678u, 0xFF000000u, 0xFF000000u, 0xFF000000u,
    0xFFECEEECu, 0xFF4C9AECu, 0xFF787CECu, 0xFFB062ECu,
    0xFFE454ECu, 0xFFEC58B4u, 0xFFEC6A64u, 0xFFD48820u,
    0xFFA0AA00u, 0xFF74C400u, 0xFF4CD020u, 0xFF38CC6Cu,
    0xFF38B4CCu, 0xFF3C3C3Cu, 0xFF000000u, 0xFF000000u,
    0xFFECEEECu, 0xFFA8CCECu, 0xFFBCBCECu, 0xFFD4B2ECu,
    0xFFECAEECu, 0xFFECAED4u, 0xFFECB4B0u, 0xFFE4C490u,
    0xFFCCD278u, 0xFFB4DE78u, 0xFFA8E290u, 0xFF98E2B4u,
    0xFFA0D6E4u, 0xFFA0A2A0u, 0xFF000000u, 0xFF000000u,
};

/* ---- Mock state for runner & auxiliary Kirby modules ---- */
static int s_stub_reflections = 0;
static int s_stub_underwater = 0;
static int s_stub_emissive = 0;
static int s_stub_animated_stars = 0;
static int s_stub_smooth_sprites = 0;
static int s_stub_wide_actors = 0;
static int s_stub_stereo_sfx = 0;
static int s_stub_stereo_sfx_width = 75;
static int s_stub_fast_apu = 0;
static int s_stub_overclock_pct = 0;
static int s_stub_pillarbox_active = 0;
static char s_last_toast[128] = "";
static int  s_toast_count = 0;

static const NesGameHotkeyDef *s_registered_hotkeys = NULL;
static int s_registered_hotkey_count = 0;
static Uint8 s_mock_keys[SDL_NUM_SCANCODES];
static SDL_Keymod s_mock_mods = KMOD_NONE;

/* Auxiliary Kirby module stubs */
void kirby_reflections_init(void) {}
void kirby_reflections_set_enabled(int enabled) { s_stub_reflections = enabled ? 1 : 0; }
int  kirby_reflections_is_enabled(void) { return s_stub_reflections; }
void kirby_underwater_translucency_set_enabled(int enabled) { s_stub_underwater = enabled ? 1 : 0; }
int  kirby_underwater_translucency_is_enabled(void) { return s_stub_underwater; }
void kirby_reflections_render(uint32_t *out, int w, int h, int x0) { (void)out; (void)w; (void)h; (void)x0; }

void kirby_emissive_lights_init(void) {}
void kirby_emissive_lights_set_enabled(int enabled) { s_stub_emissive = enabled ? 1 : 0; }
int  kirby_emissive_lights_is_enabled(void) { return s_stub_emissive; }
void kirby_emissive_lights_render(uint32_t *out, int w, int h, int x0) { (void)out; (void)w; (void)h; (void)x0; }

void kirby_animated_stars_init(void) {}
void kirby_animated_stars_set_enabled(int enabled) { s_stub_animated_stars = enabled ? 1 : 0; }
int  kirby_animated_stars_is_enabled(void) { return s_stub_animated_stars; }
void kirby_animated_stars_render(uint32_t *out, int w, int h, int x0) { (void)out; (void)w; (void)h; (void)x0; }

void kirby_sprite_interpolator_init(void) {}
void kirby_sprite_interpolator_set_enabled(int enabled) { s_stub_smooth_sprites = enabled ? 1 : 0; }
int  kirby_sprite_interpolator_is_enabled(void) { return s_stub_smooth_sprites; }
void kirby_sprite_interpolator_update(uint64_t f) { (void)f; }
float kirby_sprite_interpolator_get_alpha(int s, int x, int y, void *u) { (void)s; (void)x; (void)y; (void)u; return -1.0f; }
void kirby_sprite_interpolator_render_ghosts(uint32_t *out, int w, int h, int x0) { (void)out; (void)w; (void)h; (void)x0; }

void kirby_wide_actors_init(void) {}
void kirby_wide_actors_set_enabled(int enabled) { s_stub_wide_actors = enabled ? 1 : 0; }
int  kirby_wide_actors_is_enabled(void) { return s_stub_wide_actors; }
void kirby_wide_actors_update(uint64_t f) { (void)f; }
size_t kirby_wide_actors_get_state_blob(uint8_t *buf, size_t cap) { (void)buf; (void)cap; return 0; }
void kirby_wide_actors_report_telemetry(void) {}

void kirby_spatial_sfx_reset(void) {}
void kirby_spatial_sfx_set_enabled(int enabled) { s_stub_stereo_sfx = enabled ? 1 : 0; }
void kirby_spatial_sfx_set_width(int width) { s_stub_stereo_sfx_width = width; }

int  kirby_decode_world_column_row(int c, int r, uint8_t t[24], uint8_t p[24]) { (void)c; (void)r; (void)t; (void)p; return 0; }
void kirby_column_oracle_check_frame(uint64_t f) { (void)f; }
void kirby_column_oracle_summary(void) {}

/* Runner / PPU / APU / SDL stubs */
void func_RESET(void) {}
void func_NMI(void) {}
int  mapper_get_mirroring(void) { return 3; }
int  mapper_get_type(void) { return 4; }
const uint8_t *mapper_get_fixed_bank(void) { return NULL; }
int  nes_dispatch_call(uint16_t addr, int bank) { (void)addr; (void)bank; return 1; }
int  ppu_renderer_set_custom_render(NesCustomRenderFn fn, void *u) { (void)fn; (void)u; return 1; }
const uint8_t *ppu_renderer_get_pre_irq_chr(void) { return g_chr_ram; }
int  ppu_renderer_get_sprite_palette_override(int i, int p, uint32_t a[3]) { (void)i; (void)p; (void)a; return 0; }
int  ppu_renderer_get_scanline_scroll(int sy, PpuScanlineScroll *o) { (void)sy; (void)o; return 0; }
const uint8_t  *ppu_renderer_get_bg_opaque_snapshot(int *out_w) { if (out_w) *out_w = 0; return NULL; }
const uint32_t *ppu_renderer_get_bg_color_snapshot(int *out_w) { if (out_w) *out_w = 0; return NULL; }
void ppu_renderer_set_sprite_palette_hook(PpuSpritePaletteFn fn, void *u) { (void)fn; (void)u; }
void runtime_set_oam_dma_hook(NesOamDmaFn fn, void *u) { (void)fn; (void)u; }
void runtime_set_session_reset_hook(NesSessionResetFn fn, void *u) { (void)fn; (void)u; }
int  nes_mod_register_savestate_hook(const char *id, NESModSavestateGet g, NESModSavestateSet s) { (void)id; (void)g; (void)s; return 1; }
void runtime_set_overclock_pct(int pct) { s_stub_overclock_pct = pct; }
int  runtime_get_overclock_pct(void) { return s_stub_overclock_pct; }
uint64_t runtime_get_overclock_used(void) { return 0; }
void apu_set_fast_mode(bool enabled) { s_stub_fast_apu = enabled ? 1 : 0; }
uint64_t apu_get_samples_pushed(void) { return 0; }
size_t savestate_serialize_ex(uint8_t *buf, size_t cap, size_t *need) { (void)buf; (void)cap; if (need) *need = 0; return 0; }
void runner_screenshot(const char *path) { (void)path; }

void runner_set_pillarbox_border(int style) {
    if (style < 0 || style >= PILLARBOX_BORDER_COUNT) style = PILLARBOX_BORDER_OFF;
    g_nes_config.pillarbox_border = style;
}

void runner_set_border_intensity(int pct) {
    g_nes_config.border_intensity = pillarbox_border_clamp_intensity(pct);
}

int runner_pillarbox_active(void) {
    return s_stub_pillarbox_active;
}

void runner_osd_toast(const char *msg, uint32_t ms) {
    (void)ms;
    s_toast_count++;
    snprintf(s_last_toast, sizeof(s_last_toast), "%s", msg ? msg : "");
}

void keybinds_register_hotkeys(const NesGameHotkeyDef *defs, int count) {
    s_registered_hotkeys = defs;
    s_registered_hotkey_count = count;
}

int keybinds_hotkey_down(int index, const uint8_t *keys, int numkeys, SDL_Keymod sdl_mods) {
    (void)sdl_mods;
    if (!s_registered_hotkeys || index < 0 || index >= s_registered_hotkey_count) return 0;
    SDL_Scancode sc = s_registered_hotkeys[index].default_sc;
    if ((int)sc < 0 || (int)sc >= numkeys) return 0;
    return keys[sc] ? 1 : 0;
}

const Uint8 *SDL_GetKeyboardState(int *numkeys) {
    if (numkeys) *numkeys = SDL_NUM_SCANCODES;
    return s_mock_keys;
}

SDL_Keymod SDL_GetModState(void) {
    return s_mock_mods;
}

/* Include extras.c directly (white-box) so each test case can cleanly reset
 * static s_cli_*_set latches without modifying extras.c. */
#include "extras.c"

/* ---- Test harness ---- */
static int s_checks = 0;
static int s_fails = 0;

#define CHECK(cond, msg) do { \
    s_checks++; \
    if (!(cond)) { \
        fprintf(stderr, "FAIL [%s:%d]: %s\n", __FILE__, __LINE__, (msg)); \
        s_fails++; \
    } \
} while (0)

static const char *TEST_DATA_DIR = "/tmp/kirby_test_cli_config_data";

static void clear_all_env_vars(void) {
    static const char *const k_vars[] = {
        "NESRECOMP_WATER_REFLECTIONS", "NESRECOMP_REFLECTIONS",
        "NESRECOMP_UNDERWATER_TRANSLUCENCY", "NESRECOMP_WATER_TRANSPARENCY",
        "NESRECOMP_EMISSIVE_LIGHTS", "NESRECOMP_ABILITY_COLORS",
        "NESRECOMP_ANIMATED_STARS", "NESRECOMP_SMOOTH_SPRITES",
        "NESRECOMP_WIDE_ACTORS", "NESRECOMP_CLEAN_SCROLLING",
        "NESRECOMP_EXPAND_HUD", "NESRECOMP_MARGIN_STYLE",
        "NESRECOMP_STEREO_SFX", "NESRECOMP_JUMP_BUFFER",
        "NESRECOMP_COYOTE_TIME", "NESRECOMP_HOVER_BUTTON",
        "NESRECOMP_KEEP_ABILITY_ON_HIT",
        "NESRECOMP_CRT_ASPECT", "NESRECOMP_OVERSCAN_CROP",
        "NESRECOMP_PALETTE", "NESRECOMP_PILLARBOX_BORDER",
        "NESRECOMP_BORDER_INTENSITY", "NESRECOMP_WIDESCREEN",
    };
    for (size_t i = 0; i < sizeof(k_vars) / sizeof(k_vars[0]); i++) {
        unsetenv(k_vars[i]);
    }
}

static void reset_all(void) {
    clear_all_env_vars();
    (void)mkdir(TEST_DATA_DIR, 0755);
    setenv("RECOMPLAUNCHER_DATA", TEST_DATA_DIR, 1);
    remove(config_path());

    /* Reset static CLI latches in extras.c */
    s_cli_reflections_set = 0;
    s_cli_underwater_translucency_set = 0;
    s_cli_emissive_lights_set = 0;
    s_cli_ability_colors_set = 0;
    s_cli_animated_stars_set = 0;
    s_cli_smooth_sprites_set = 0;
    s_cli_widescreen_set = 0;
    s_cli_crt_aspect_set = 0;
    s_cli_overscan_crop_set = 0;
    s_cli_palette_set = 0;
    s_cli_pillarbox_border_set = 0;
    s_cli_border_intensity_set = 0;
    s_cli_wide_actors_set = 0;
    s_cli_clean_scrolling_set = 0;
    s_cli_expand_hud_set = 0;
    s_cli_margin_style_set = 0;
    s_cli_stereo_sfx_set = 0;
    s_cli_stereo_sfx_width_set = 0;
    s_cli_jump_buffer_set = 0;
    s_cli_coyote_time_set = 0;
    s_cli_hover_button_set = 0;
    s_cli_keep_ability_set = 0;

    memset(s_prev_hotkey_down, 0, sizeof(s_prev_hotkey_down));
    memset(s_mock_keys, 0, sizeof(s_mock_keys));
    s_mock_mods = KMOD_NONE;
    s_registered_hotkeys = NULL;
    s_registered_hotkey_count = 0;
    s_last_toast[0] = '\0';
    s_toast_count = 0;
    s_stub_pillarbox_active = 0;

    s_stub_reflections = 0;
    s_stub_underwater = 0;
    s_stub_emissive = 0;
    s_stub_animated_stars = 0;
    s_stub_smooth_sprites = 0;
    s_stub_wide_actors = 0;
    s_stub_stereo_sfx = 0;
    s_stub_stereo_sfx_width = 75;
    s_stub_fast_apu = 0;
    s_stub_overclock_pct = 0;

    /* Reset real config & video & subsystem defaults */
    config_load(config_path()); /* missing file => clean defaults */
    nes_video_set_zoom_mode(NES_ZOOM_100);
    nes_video_set_aspect_mode(NES_ASPECT_STOCK);
    kirby_clean_scrolling_set_enabled(1);
    kirby_widescreen_set_expand_hud(1);
    kirby_widescreen_set_oob_style(KIRBY_OOB_STYLE_FADE);
    kirby_ability_colors_set_mode(KIRBY_ABILITY_COLORS_OFF);
    kirby_ability_retention_init();
    kirby_ability_retention_set_mode(KIRBY_ABILITY_RETENTION_OFF);
    kirby_jump_assist_init();
}

static void write_test_config(const char *contents) {
    FILE *f = fopen(config_path(), "w");
    CHECK(f != NULL, "create temp config.ini");
    if (f) {
        fputs(contents, f);
        fclose(f);
    }
}

/* 1. Built-in defaults with no CLI, no env, no config.ini */
static void test_defaults(void) {
    reset_all();
    game_on_init();

    CHECK(g_nes_config.widescreen == 0, "default widescreen == 0");
    CHECK(g_nes_config.aspect_mode == NES_ASPECT_STOCK, "default aspect_mode == STOCK");
    CHECK(g_render_width == 256, "default g_render_width == 256");
    CHECK(g_nes_config.crt_aspect == 0, "default crt_aspect == 0");
    CHECK(g_nes_config.overscan_crop == 0, "default overscan_crop == 0");
    CHECK(g_nes_config.palette == NES_PALETTE_RAW, "default palette == raw");
    CHECK(g_nes_config.pillarbox_border == PILLARBOX_BORDER_OFF, "default pillarbox_border == off");
    CHECK(g_nes_config.border_intensity == 50, "default border_intensity == 50");
    CHECK(g_nes_config.clean_scrolling == 1 && kirby_clean_scrolling_is_enabled() == 1, "default clean_scrolling == 1");
    CHECK(g_nes_config.expand_hud == 1 && kirby_widescreen_is_expand_hud() == 1, "default expand_hud == 1");
    CHECK(g_nes_config.margin_style == KIRBY_OOB_STYLE_FADE && kirby_widescreen_get_oob_style() == KIRBY_OOB_STYLE_FADE,
          "default margin_style == fade");
    CHECK(g_nes_config.ability_colors == KIRBY_ABILITY_COLORS_OFF && kirby_ability_colors_get_mode() == KIRBY_ABILITY_COLORS_OFF,
          "default ability_colors == off");
    CHECK(g_nes_config.emissive_lights == 0 && s_stub_emissive == 0, "default emissive_lights == 0");
    CHECK(g_nes_config.animated_stars == 0 && s_stub_animated_stars == 0, "default animated_stars == 0");
    CHECK(g_nes_config.reflections == 0 && s_stub_reflections == 0, "default reflections == 0");
    CHECK(g_nes_config.underwater_translucency == 0 && s_stub_underwater == 0, "default underwater_translucency == 0");
    CHECK(g_nes_config.smooth_sprites == 0 && s_stub_smooth_sprites == 0, "default smooth_sprites == 0");
    CHECK(g_nes_config.wide_actors == 0 && s_stub_wide_actors == 0, "default wide_actors == 0");
    CHECK(g_nes_config.stereo_sfx == 0 && s_stub_stereo_sfx == 0, "default stereo_sfx == 0");
    CHECK(g_nes_config.stereo_sfx_width == 75 && s_stub_stereo_sfx_width == 75, "default stereo_sfx_width == 75");
    CHECK(g_nes_config.jump_buffer_frames == 0 && kirby_jump_assist_get_jump_buffer_frames() == 0, "default jump_buffer == 0");
    CHECK(g_nes_config.coyote_time_frames == 0 && kirby_jump_assist_get_coyote_time_frames() == 0, "default coyote_time == 0");
    CHECK(g_nes_config.hover_button_mode == KIRBY_HOVER_BUTTON_UP && kirby_jump_assist_get_hover_button_mode() == KIRBY_HOVER_BUTTON_UP,
          "default hover_button == up");
}

/* 2. --crt-aspect + --widescreen order invariance & aspect modes */
static void test_crt_aspect_widescreen_order_invariance(void) {
    /* Order A: --crt-aspect 1 THEN --widescreen 16:9 */
    reset_all();
    CHECK(game_handle_arg("--crt-aspect", "1") == 1, "--crt-aspect 1 accepted");
    CHECK(game_handle_arg("--widescreen", "16:9") == 1, "--widescreen 16:9 accepted");
    game_on_init();
    int w_a = g_render_width;
    int crt_a = g_nes_config.crt_aspect;
    int asp_a = g_nes_config.aspect_mode;

    /* Order B: --widescreen 16:9 THEN --crt-aspect 1 */
    reset_all();
    CHECK(game_handle_arg("--widescreen", "16:9") == 1, "--widescreen 16:9 accepted (B)");
    CHECK(game_handle_arg("--crt-aspect", "1") == 1, "--crt-aspect 1 accepted (B)");
    game_on_init();
    CHECK(w_a == 342 && g_render_width == w_a, "--crt-aspect + --widescreen 16:9 order-invariant (342px)");
    CHECK(g_nes_config.crt_aspect == crt_a && g_nes_config.aspect_mode == asp_a,
          "--crt-aspect + --widescreen 16:9 config identical in both orders");

    /* Order A/B for 21:9 + --crt-aspect (bare flag => 1) */
    reset_all();
    game_handle_arg("--crt-aspect", NULL);
    game_handle_arg("--widescreen", "21:9");
    int w21_a = g_render_width;
    reset_all();
    game_handle_arg("--widescreen", "21:9");
    game_handle_arg("--crt-aspect", NULL);
    CHECK(w21_a == 448 && g_render_width == w21_a, "--crt-aspect + --widescreen 21:9 order-invariant (448px)");

    /* Order A/B for --no-crt-aspect + --widescreen 16:9 (starting from config CrtAspect=1) */
    reset_all();
    g_nes_config.crt_aspect = 1;
    game_handle_arg("--no-crt-aspect", NULL);
    game_handle_arg("--widescreen", "16:9");
    int wno_a = g_render_width;

    reset_all();
    g_nes_config.crt_aspect = 1;
    game_handle_arg("--widescreen", "16:9");
    game_handle_arg("--no-crt-aspect", NULL);
    CHECK(wno_a == 426 && g_render_width == wno_a && g_nes_config.crt_aspect == 0,
          "--no-crt-aspect + --widescreen 16:9 order-invariant (426px)");

    /* Widescreen value variants: bare, stock/4:3/off/0, 32:9, fit, invalid fallback */
    reset_all();
    CHECK(game_handle_arg("--widescreen", NULL) == 1 && g_nes_config.aspect_mode == NES_ASPECT_16_9 && g_render_width == 426,
          "bare --widescreen defaults to 16:9 (426px)");
    CHECK(game_handle_arg("--widescreen", "32:9") == 1 && g_nes_config.aspect_mode == NES_ASPECT_32_9 && g_render_width == 854,
          "--widescreen 32:9 -> 854px");
    CHECK(game_handle_arg("--widescreen", "stock") == 1 && g_nes_config.aspect_mode == NES_ASPECT_STOCK &&
          g_nes_config.widescreen == 0 && g_render_width == 256,
          "--widescreen stock -> 256px, widescreen=0");
    CHECK(game_handle_arg("--widescreen", "4:3") == 1 && g_nes_config.aspect_mode == NES_ASPECT_STOCK,
          "--widescreen 4:3 -> STOCK");
    CHECK(game_handle_arg("--widescreen", "fit") == 1 && g_nes_config.aspect_mode == NES_ASPECT_FIT && g_nes_config.widescreen == 1,
          "--widescreen fit -> FIT");
    CHECK(game_handle_arg("--widescreen", "bogus") == 1 && g_nes_config.aspect_mode == NES_ASPECT_16_9,
          "--widescreen invalid falls back to 16:9");
}

/* 3. CLI flag parsing: valid values, aliases, = syntax, --no-*, invalid values */
static void test_cli_flags_and_validation(void) {
    reset_all();

    /* --ability-colors */
    CHECK(game_handle_arg("--ability-colors", NULL) == 1 && kirby_ability_colors_get_mode() == KIRBY_ABILITY_COLORS_NES,
          "bare --ability-colors -> NES");
    CHECK(game_handle_arg("--ability-colors", "rgb") == 1 && kirby_ability_colors_get_mode() == KIRBY_ABILITY_COLORS_RGB &&
          g_nes_config.ability_colors == KIRBY_ABILITY_COLORS_RGB, "--ability-colors rgb");
    CHECK(game_handle_arg("--ability-colors", "expanded") == 1 && kirby_ability_colors_get_mode() == KIRBY_ABILITY_COLORS_RGB,
          "--ability-colors expanded");
    CHECK(game_handle_arg("--ability-colors", "vanilla") == 1 && kirby_ability_colors_get_mode() == KIRBY_ABILITY_COLORS_OFF,
          "--ability-colors vanilla -> off");
    CHECK(game_handle_arg("--ability-colors", "invalid-mode") == 0 && kirby_ability_colors_get_mode() == KIRBY_ABILITY_COLORS_OFF,
          "--ability-colors invalid returns 0 and leaves mode unchanged");
    CHECK(game_handle_arg("--ability-colors", "2") == 1 && kirby_ability_colors_get_mode() == KIRBY_ABILITY_COLORS_RGB,
          "--ability-colors 2 -> RGB");
    CHECK(game_handle_arg("--no-ability-colors", NULL) == 1 && kirby_ability_colors_get_mode() == KIRBY_ABILITY_COLORS_OFF,
          "--no-ability-colors -> OFF");

    /* --hover-button */
    CHECK(game_handle_arg("--hover-button", NULL) == 1 && kirby_jump_assist_get_hover_button_mode() == KIRBY_HOVER_BUTTON_BOTH,
          "bare --hover-button -> BOTH");
    CHECK(game_handle_arg("--hover-button", "jump") == 1 && kirby_jump_assist_get_hover_button_mode() == KIRBY_HOVER_BUTTON_JUMP,
          "--hover-button jump");
    CHECK(game_handle_arg("--hover-button=both", NULL) == 1 && kirby_jump_assist_get_hover_button_mode() == KIRBY_HOVER_BUTTON_BOTH,
          "--hover-button=both");
    CHECK(game_handle_arg("--hover-button=a-only", NULL) == 1 && kirby_jump_assist_get_hover_button_mode() == KIRBY_HOVER_BUTTON_JUMP,
          "--hover-button=a-only");
    CHECK(game_handle_arg("--hover-button", "invalid") == 1 && kirby_jump_assist_get_hover_button_mode() == KIRBY_HOVER_BUTTON_UP,
          "--hover-button invalid falls back to UP");
    CHECK(game_handle_arg("--hover-button", "2") == 1 && kirby_jump_assist_get_hover_button_mode() == KIRBY_HOVER_BUTTON_JUMP,
          "--hover-button 2 -> JUMP");
    CHECK(game_handle_arg("--no-hover-button", NULL) == 1 && kirby_jump_assist_get_hover_button_mode() == KIRBY_HOVER_BUTTON_UP,
          "--no-hover-button -> UP");

    /* --jump-buffer & --coyote-time */
    CHECK(game_handle_arg("--jump-buffer", NULL) == 1 && kirby_jump_assist_get_jump_buffer_frames() == 6,
          "bare --jump-buffer -> 6");
    CHECK(game_handle_arg("--jump-buffer=12", NULL) == 1 && kirby_jump_assist_get_jump_buffer_frames() == 12,
          "--jump-buffer=12");
    CHECK(game_handle_arg("--jump-buffer", "99") == 1 && kirby_jump_assist_get_jump_buffer_frames() == 15,
          "--jump-buffer clamps >15 to 15");
    CHECK(game_handle_arg("--jump-buffer", "-4") == 1 && kirby_jump_assist_get_jump_buffer_frames() == 0,
          "--jump-buffer clamps <0 to 0");
    CHECK(game_handle_arg("--jump-buffer", "on") == 1 && kirby_jump_assist_get_jump_buffer_frames() == 6,
          "--jump-buffer on -> 6");
    CHECK(game_handle_arg("--no-jump-buffer", NULL) == 1 && kirby_jump_assist_get_jump_buffer_frames() == 0,
          "--no-jump-buffer -> 0");

    CHECK(game_handle_arg("--coyote-time", NULL) == 1 && kirby_jump_assist_get_coyote_time_frames() == 6,
          "bare --coyote-time -> 6");
    CHECK(game_handle_arg("--coyote-time=9", NULL) == 1 && kirby_jump_assist_get_coyote_time_frames() == 9,
          "--coyote-time=9");
    CHECK(game_handle_arg("--coyote-time", "off") == 1 && kirby_jump_assist_get_coyote_time_frames() == 0,
          "--coyote-time off -> 0");
    CHECK(game_handle_arg("--coyote-time", "true") == 1 && kirby_jump_assist_get_coyote_time_frames() == 6,
          "--coyote-time true -> 6");
    CHECK(game_handle_arg("--no-coyote-time", NULL) == 1 && kirby_jump_assist_get_coyote_time_frames() == 0,
          "--no-coyote-time -> 0");

    /* --margin-style */
    CHECK(game_handle_arg("--margin-style", "mist") == 1 && kirby_widescreen_get_oob_style() == KIRBY_OOB_STYLE_DESAT_TINT &&
          g_nes_config.margin_style == KIRBY_OOB_STYLE_DESAT_TINT, "--margin-style mist");
    CHECK(game_handle_arg("--margin-style", "border") == 1 && kirby_widescreen_get_oob_style() == KIRBY_OOB_STYLE_BORDER,
          "--margin-style border");
    CHECK(game_handle_arg("--margin-style", "4") == 1 && kirby_widescreen_get_oob_style() == KIRBY_OOB_STYLE_RAW,
          "--margin-style 4 -> raw");
    CHECK(game_handle_arg("--margin-style", NULL) == 0 && kirby_widescreen_get_oob_style() == KIRBY_OOB_STYLE_RAW,
          "--margin-style NULL returns 0 and leaves style unchanged");
    CHECK(game_handle_arg("--margin-style", "invalid") == 0 && kirby_widescreen_get_oob_style() == KIRBY_OOB_STYLE_RAW,
          "--margin-style invalid returns 0 and leaves style unchanged");

    /* --expand-hud, --clean-scrolling, --emissive-lights, --animated-stars */
    CHECK(game_handle_arg("--expand-hud", "0") == 1 && kirby_widescreen_is_expand_hud() == 0 && g_nes_config.expand_hud == 0,
          "--expand-hud 0");
    CHECK(game_handle_arg("--expand-hud", "true") == 1 && kirby_widescreen_is_expand_hud() == 1 && g_nes_config.expand_hud == 1,
          "--expand-hud true");
    CHECK(game_handle_arg("--expand-hud", "false") == 1 && kirby_widescreen_is_expand_hud() == 0, "--expand-hud false");
    CHECK(game_handle_arg("--expand-hud", NULL) == 1 && kirby_widescreen_is_expand_hud() == 1, "bare --expand-hud -> 1");

    CHECK(game_handle_arg("--clean-scrolling", "0") == 1 && kirby_clean_scrolling_is_enabled() == 0, "--clean-scrolling 0");
    CHECK(game_handle_arg("--clean-scrolling", "on") == 1 && kirby_clean_scrolling_is_enabled() == 1, "--clean-scrolling on");

    CHECK(game_handle_arg("--emissive-lights", NULL) == 1 && s_stub_emissive == 1 && g_nes_config.emissive_lights == 1,
          "bare --emissive-lights -> 1");
    CHECK(game_handle_arg("--no-emissive-lights", NULL) == 1 && s_stub_emissive == 0 && g_nes_config.emissive_lights == 0,
          "--no-emissive-lights -> 0");
    CHECK(game_handle_arg("--emissive-lights", "yes") == 1 && s_stub_emissive == 1, "--emissive-lights yes -> 1");
    CHECK(game_handle_arg("--emissive-lights", "off") == 1 && s_stub_emissive == 0, "--emissive-lights off -> 0");

    CHECK(game_handle_arg("--animated-stars", NULL) == 1 && s_stub_animated_stars == 1 && g_nes_config.animated_stars == 1,
          "bare --animated-stars -> 1");
    CHECK(game_handle_arg("--no-animated-stars", NULL) == 1 && s_stub_animated_stars == 0 && g_nes_config.animated_stars == 0,
          "--no-animated-stars -> 0");

    /* Reflections, translucency, smooth sprites, wide actors, stereo SFX, overscan, palette, border, overclock */
    CHECK(game_handle_arg("--reflections", "1") == 1 && s_stub_reflections == 1, "--reflections 1");
    CHECK(game_handle_arg("--no-water-reflections", NULL) == 1 && s_stub_reflections == 0, "--no-water-reflections");
    CHECK(game_handle_arg("--water-transparency", "1") == 1 && s_stub_underwater == 1, "--water-transparency 1");
    CHECK(game_handle_arg("--no-underwater-translucency", NULL) == 1 && s_stub_underwater == 0, "--no-underwater-translucency");
    CHECK(game_handle_arg("--smooth-sprites", NULL) == 1 && s_stub_smooth_sprites == 1, "--smooth-sprites");
    CHECK(game_handle_arg("--smooth-sprites", "0") == 1 && s_stub_smooth_sprites == 0, "--smooth-sprites 0");
    CHECK(game_handle_arg("--wide-actors", NULL) == 1 && s_stub_wide_actors == 1, "--wide-actors");
    CHECK(game_handle_arg("--wide-actors", "0") == 1 && s_stub_wide_actors == 0, "--wide-actors 0");
    CHECK(game_handle_arg("--fast-apu", "1") == 1 && s_stub_fast_apu == 1, "--fast-apu 1");
    CHECK(game_handle_arg("--fast-apu", "0") == 1 && s_stub_fast_apu == 0, "--fast-apu 0");
    CHECK(game_handle_arg("--stereo-sfx", "1") == 1 && s_stub_stereo_sfx == 1, "--stereo-sfx 1");
    CHECK(game_handle_arg("--no-stereo-sfx", NULL) == 1 && s_stub_stereo_sfx == 0, "--no-stereo-sfx");
    CHECK(game_handle_arg("--stereo-sfx-width", NULL) == 0, "--stereo-sfx-width NULL returns 0");
    CHECK(game_handle_arg("--stereo-sfx-width", "150") == 1 && s_stub_stereo_sfx_width == 100, "--stereo-sfx-width clamps 100");
    CHECK(game_handle_arg("--stereo-sfx-width", "-5") == 1 && s_stub_stereo_sfx_width == 0, "--stereo-sfx-width clamps 0");
    CHECK(game_handle_arg("--overscan-crop", "1") == 1 && g_nes_config.overscan_crop == 1, "--overscan-crop 1");
    CHECK(game_handle_arg("--no-overscan-crop", NULL) == 1 && g_nes_config.overscan_crop == 0, "--no-overscan-crop");

    CHECK(game_handle_arg("--palette", NULL) == 0, "--palette NULL returns 0");
    CHECK(game_handle_arg("--palette", "fbx") == 1 && g_nes_config.palette == NES_PALETTE_FBX, "--palette fbx");
    CHECK(game_handle_arg("--palette", "invalid") == 1 && g_nes_config.palette == NES_PALETTE_FBX,
          "--palette invalid preserves prior palette");

    CHECK(game_handle_arg("--pillarbox-border", NULL) == 0, "--pillarbox-border NULL returns 0");
    CHECK(game_handle_arg("--pillarbox-border", "bezel") == 1 && g_nes_config.pillarbox_border == PILLARBOX_BORDER_BEZEL,
          "--pillarbox-border bezel");
    CHECK(game_handle_arg("--pillarbox-border", "invalid") == 1 && g_nes_config.pillarbox_border == PILLARBOX_BORDER_BEZEL,
          "--pillarbox-border invalid preserves prior border");

    CHECK(game_handle_arg("--border-intensity", NULL) == 0, "--border-intensity NULL returns 0");
    CHECK(game_handle_arg("--border-intensity=80", NULL) == 1 && g_nes_config.border_intensity == 80, "--border-intensity=80");
    CHECK(game_handle_arg("--border-intensity", "200") == 1 && g_nes_config.border_intensity == 100, "--border-intensity clamps 100");
    CHECK(game_handle_arg("--border-intensity", "abc") == 1 && g_nes_config.border_intensity == 100,
          "--border-intensity invalid preserves prior intensity");

    CHECK(game_handle_arg("--overclock", NULL) == 0, "--overclock NULL returns 0");
    CHECK(game_handle_arg("--overclock", "150") == 1 && g_nes_config.no_slowdown == 1 && s_stub_overclock_pct == 150,
          "--overclock 150");
    CHECK(game_handle_arg("--overclock", "0") == 1 && g_nes_config.no_slowdown == 0 && s_stub_overclock_pct == 0,
          "--overclock 0 disables");

    CHECK(game_handle_arg("--keep-ability-on-hit=modern", NULL) == 1 &&
          kirby_ability_retention_get_mode() == KIRBY_ABILITY_RETENTION_MODERN &&
          g_nes_config.keep_ability_on_hit == KIRBY_ABILITY_RETENTION_MODERN,
          "--keep-ability-on-hit=modern");
    CHECK(game_handle_arg("--keep-ability-on-hit", "always") == 1 &&
          kirby_ability_retention_get_mode() == KIRBY_ABILITY_RETENTION_ALWAYS &&
          g_nes_config.keep_ability_on_hit == KIRBY_ABILITY_RETENTION_ALWAYS,
          "--keep-ability-on-hit always");
    CHECK(game_handle_arg("--keep-ability-on-hit", "invalid") == 1 &&
          kirby_ability_retention_get_mode() == KIRBY_ABILITY_RETENTION_ALWAYS,
          "--keep-ability-on-hit invalid preserves prior mode");
    CHECK(game_handle_arg("--no-keep-ability-on-hit", NULL) == 1 &&
          kirby_ability_retention_get_mode() == KIRBY_ABILITY_RETENTION_OFF &&
          g_nes_config.keep_ability_on_hit == KIRBY_ABILITY_RETENTION_OFF,
          "--no-keep-ability-on-hit");

    CHECK(game_handle_arg("--unknown-option", "123") == 0, "unknown flag returns 0");
}

/* 4. Precedence: CLI > Env > config.ini > Defaults, plus invalid env handling */
static void test_config_env_cli_precedence(void) {
    /* 4a. config.ini values (including legacy/alias keys in [Enhancements]) */
    reset_all();
    write_test_config(
        "[Display]\n"
        "CrtAspect = 1\n"
        "OverscanCrop = 1\n"
        "Palette = 2c02\n"
        "PillarboxBorder = blur\n"
        "BorderIntensity = 35\n"
        "AspectMode = 2\n"
        "[Enhancements]\n"
        "SmoothSprites = 1\n"
        "WideActors = 1\n"
        "CleanScrolling = 0\n"
        "ExpandHud = 0\n"
        "MarginStyle = border\n"
        "WaterReflections = 1\n"
        "WaterTransparency = 1\n"
        "EmissiveLights = 1\n"
        "KirbyAbilityColors = nes\n"
        "AnimatedStars = 1\n"
        "FastApu = 1\n"
        "JumpBuffer = on\n"
        "CoyoteTime = 4\n"
        "HoverButton = both\n"
    );
    config_load(config_path());
    game_on_init();

    CHECK(g_nes_config.crt_aspect == 1, "config CrtAspect=1");
    CHECK(g_nes_config.overscan_crop == 1, "config OverscanCrop=1");
    CHECK(g_nes_config.palette == NES_PALETTE_2C02, "config Palette=2c02");
    CHECK(g_nes_config.pillarbox_border == PILLARBOX_BORDER_BLUR, "config PillarboxBorder=blur");
    CHECK(g_nes_config.border_intensity == 35, "config BorderIntensity=35");
    CHECK(g_nes_config.aspect_mode == NES_ASPECT_21_9 && g_nes_config.widescreen == 1 && g_render_width == 448,
          "config AspectMode=2 + CrtAspect=1 -> 21:9 448px");
    CHECK(s_stub_smooth_sprites == 1 && s_stub_wide_actors == 1, "config SmoothSprites/WideActors");
    CHECK(kirby_clean_scrolling_is_enabled() == 0, "config CleanScrolling=0");
    CHECK(kirby_widescreen_is_expand_hud() == 0, "config ExpandHud=0");
    CHECK(kirby_widescreen_get_oob_style() == KIRBY_OOB_STYLE_BORDER, "config MarginStyle=border");
    CHECK(s_stub_reflections == 1 && s_stub_underwater == 1, "config WaterReflections/WaterTransparency aliases");
    CHECK(s_stub_emissive == 1 && s_stub_animated_stars == 1 && s_stub_fast_apu == 1,
          "config EmissiveLights/AnimatedStars/FastApu");
    CHECK(kirby_ability_colors_get_mode() == KIRBY_ABILITY_COLORS_NES, "config KirbyAbilityColors=nes alias");
    CHECK(kirby_jump_assist_get_jump_buffer_frames() == 6, "config JumpBuffer=on -> 6");
    CHECK(kirby_jump_assist_get_coyote_time_frames() == 4, "config CoyoteTime=4");
    CHECK(kirby_jump_assist_get_hover_button_mode() == KIRBY_HOVER_BUTTON_BOTH, "config HoverButton=both");

    /* 4b. Env vars override config.ini, and invalid env vars keep config.ini */
    reset_all();
    write_test_config(
        "[Display]\n"
        "Palette = 2c02\n"
        "PillarboxBorder = blur\n"
        "BorderIntensity = 35\n"
        "[Enhancements]\n"
        "AbilityColors = nes\n"
        "HoverButton = both\n"
        "MarginStyle = border\n"
        "ExpandHud = 0\n"
        "EmissiveLights = 0\n"
        "AnimatedStars = 0\n"
        "JumpBuffer = 2\n"
        "CoyoteTime = 2\n"
    );
    config_load(config_path());

    setenv("NESRECOMP_ABILITY_COLORS", "rgb", 1);
    setenv("NESRECOMP_HOVER_BUTTON", "jump", 1);
    setenv("NESRECOMP_MARGIN_STYLE", "mist", 1);
    setenv("NESRECOMP_EXPAND_HUD", "1", 1);
    setenv("NESRECOMP_EMISSIVE_LIGHTS", "1", 1);
    setenv("NESRECOMP_ANIMATED_STARS", "1", 1);
    setenv("NESRECOMP_JUMP_BUFFER", "10", 1);
    setenv("NESRECOMP_COYOTE_TIME", "8", 1);
    setenv("NESRECOMP_WIDESCREEN", "1", 1);
    setenv("NESRECOMP_STEREO_SFX", "1", 1);
    /* Invalid env vars must preserve config.ini values */
    setenv("NESRECOMP_PALETTE", "not_a_palette", 1);
    setenv("NESRECOMP_PILLARBOX_BORDER", "not_a_border", 1);
    setenv("NESRECOMP_BORDER_INTENSITY", "NaN", 1);
    game_on_init();

    CHECK(kirby_ability_colors_get_mode() == KIRBY_ABILITY_COLORS_RGB, "env overrides AbilityColors -> rgb");
    CHECK(kirby_jump_assist_get_hover_button_mode() == KIRBY_HOVER_BUTTON_JUMP, "env overrides HoverButton -> jump");
    CHECK(kirby_widescreen_get_oob_style() == KIRBY_OOB_STYLE_DESAT_TINT, "env overrides MarginStyle -> mist");
    CHECK(kirby_widescreen_is_expand_hud() == 1, "env overrides ExpandHud -> 1");
    CHECK(s_stub_emissive == 1 && s_stub_animated_stars == 1, "env overrides EmissiveLights/AnimatedStars");
    CHECK(kirby_jump_assist_get_jump_buffer_frames() == 10, "env overrides JumpBuffer -> 10");
    CHECK(kirby_jump_assist_get_coyote_time_frames() == 8, "env overrides CoyoteTime -> 8");
    CHECK(g_nes_config.aspect_mode == NES_ASPECT_16_9 && g_render_width == 426, "env NESRECOMP_WIDESCREEN=1 -> 16:9");
    CHECK(s_stub_stereo_sfx == 1, "env NESRECOMP_STEREO_SFX=1");
    CHECK(g_nes_config.palette == NES_PALETTE_2C02, "invalid NESRECOMP_PALETTE keeps config 2c02");
    CHECK(g_nes_config.pillarbox_border == PILLARBOX_BORDER_BLUR, "invalid NESRECOMP_PILLARBOX_BORDER keeps config blur");
    CHECK(g_nes_config.border_intensity == 35, "invalid NESRECOMP_BORDER_INTENSITY keeps config 35");

    /* 4c. CLI overrides BOTH env vars and config.ini */
    reset_all();
    write_test_config(
        "[Enhancements]\n"
        "AbilityColors = nes\n"
        "HoverButton = both\n"
        "MarginStyle = border\n"
        "ExpandHud = 1\n"
        "EmissiveLights = 1\n"
        "AnimatedStars = 1\n"
        "JumpBuffer = 6\n"
        "CoyoteTime = 6\n"
    );
    config_load(config_path());
    setenv("NESRECOMP_ABILITY_COLORS", "rgb", 1);
    setenv("NESRECOMP_HOVER_BUTTON", "jump", 1);
    setenv("NESRECOMP_MARGIN_STYLE", "mist", 1);
    setenv("NESRECOMP_EXPAND_HUD", "1", 1);
    setenv("NESRECOMP_EMISSIVE_LIGHTS", "1", 1);
    setenv("NESRECOMP_ANIMATED_STARS", "1", 1);
    setenv("NESRECOMP_JUMP_BUFFER", "12", 1);
    setenv("NESRECOMP_COYOTE_TIME", "12", 1);

    game_handle_arg("--no-ability-colors", NULL);
    game_handle_arg("--no-hover-button", NULL);
    game_handle_arg("--margin-style", "off");
    game_handle_arg("--expand-hud", "0");
    game_handle_arg("--no-emissive-lights", NULL);
    game_handle_arg("--no-animated-stars", NULL);
    game_handle_arg("--no-jump-buffer", NULL);
    game_handle_arg("--no-coyote-time", NULL);
    game_on_init();

    CHECK(kirby_ability_colors_get_mode() == KIRBY_ABILITY_COLORS_OFF, "CLI overrides env+config AbilityColors");
    CHECK(kirby_jump_assist_get_hover_button_mode() == KIRBY_HOVER_BUTTON_UP, "CLI overrides env+config HoverButton");
    CHECK(kirby_widescreen_get_oob_style() == KIRBY_OOB_STYLE_OFF, "CLI overrides env+config MarginStyle");
    CHECK(kirby_widescreen_is_expand_hud() == 0, "CLI overrides env+config ExpandHud");
    CHECK(s_stub_emissive == 0 && s_stub_animated_stars == 0, "CLI overrides env+config EmissiveLights/AnimatedStars");
    CHECK(kirby_jump_assist_get_jump_buffer_frames() == 0 && kirby_jump_assist_get_coyote_time_frames() == 0,
          "CLI overrides env+config JumpBuffer/CoyoteTime");
}

/* 5. Hotkey registration, edge-triggered cycling, widescreen gating, overlay resync */
static void test_hotkeys_and_overlay_options(void) {
    reset_all();
    game_on_init();

    /* Verify all 5 hotkeys registered with expected keys & scancodes */
    CHECK(s_registered_hotkey_count == KIRBY_HK_COUNT && s_registered_hotkey_count == 5,
          "5 Kirby hotkeys registered on init");
    CHECK(strcmp(s_registered_hotkeys[KIRBY_HK_MARGIN_STYLE].key, "margin_style") == 0 &&
          s_registered_hotkeys[KIRBY_HK_MARGIN_STYLE].default_sc == SDL_SCANCODE_M, "hotkey M = margin_style");
    CHECK(strcmp(s_registered_hotkeys[KIRBY_HK_EXPAND_HUD].key, "expand_hud") == 0 &&
          s_registered_hotkeys[KIRBY_HK_EXPAND_HUD].default_sc == SDL_SCANCODE_H, "hotkey H = expand_hud");
    CHECK(strcmp(s_registered_hotkeys[KIRBY_HK_EMISSIVE_LIGHTS].key, "emissive_lights") == 0 &&
          s_registered_hotkeys[KIRBY_HK_EMISSIVE_LIGHTS].default_sc == SDL_SCANCODE_L, "hotkey L = emissive_lights");
    CHECK(strcmp(s_registered_hotkeys[KIRBY_HK_PILLARBOX_BORDER].key, "pillarbox_border") == 0 &&
          s_registered_hotkeys[KIRBY_HK_PILLARBOX_BORDER].default_sc == SDL_SCANCODE_B, "hotkey B = pillarbox_border");
    CHECK(strcmp(s_registered_hotkeys[KIRBY_HK_ABILITY_COLORS].key, "ability_colors") == 0 &&
          s_registered_hotkeys[KIRBY_HK_ABILITY_COLORS].default_sc == SDL_SCANCODE_C, "hotkey C = ability_colors");

    /* Non-widescreen (g_render_width == 256): M and H show 'needs Widescreen' and do not mutate */
    g_render_width = 256;
    s_mock_keys[SDL_SCANCODE_M] = 1;
    game_on_frame(1);
    CHECK(kirby_widescreen_get_oob_style() == KIRBY_OOB_STYLE_FADE, "M blocked in 4:3 (keeps FADE)");
    CHECK(strstr(s_last_toast, "needs Widescreen") != NULL, "M in 4:3 toasts 'needs Widescreen'");
    s_mock_keys[SDL_SCANCODE_M] = 0;
    game_on_frame(2);

    s_mock_keys[SDL_SCANCODE_H] = 1;
    game_on_frame(3);
    CHECK(kirby_widescreen_is_expand_hud() == 1, "H blocked in 4:3 (keeps expand_hud=1)");
    CHECK(strstr(s_last_toast, "needs Widescreen") != NULL, "H in 4:3 toasts 'needs Widescreen'");
    s_mock_keys[SDL_SCANCODE_H] = 0;
    game_on_frame(4);

    /* Widescreen (g_render_width == 426): M cycles styles on rising edge only */
    g_render_width = 426;
    s_mock_keys[SDL_SCANCODE_M] = 1;
    game_on_frame(5);
    CHECK(kirby_widescreen_get_oob_style() == KIRBY_OOB_STYLE_BORDER, "M rising edge cycles FADE -> BORDER");
    /* Holding M on frame 6 must NOT cycle again */
    game_on_frame(6);
    CHECK(kirby_widescreen_get_oob_style() == KIRBY_OOB_STYLE_BORDER, "holding M does not repeat-trigger");
    s_mock_keys[SDL_SCANCODE_M] = 0;
    game_on_frame(7);

    /* H toggles expand_hud in widescreen */
    s_mock_keys[SDL_SCANCODE_H] = 1;
    game_on_frame(8);
    CHECK(kirby_widescreen_is_expand_hud() == 0 && strcmp(s_last_toast, "Expand HUD: OFF") == 0,
          "H toggles expand_hud OFF in widescreen");
    s_mock_keys[SDL_SCANCODE_H] = 0;
    game_on_frame(9);

    /* L toggles emissive_lights regardless of aspect */
    g_render_width = 256;
    s_mock_keys[SDL_SCANCODE_L] = 1;
    game_on_frame(10);
    CHECK(s_stub_emissive == 1 && strcmp(s_last_toast, "Emissive Lights: ON") == 0, "L toggles emissive ON");
    s_mock_keys[SDL_SCANCODE_L] = 0;
    game_on_frame(11);

    /* B cycles pillarbox_border with/without '(no bars)' indicator */
    s_stub_pillarbox_active = 0;
    s_mock_keys[SDL_SCANCODE_B] = 1;
    game_on_frame(12);
    CHECK(g_nes_config.pillarbox_border == PILLARBOX_BORDER_BLUR && strstr(s_last_toast, "(no bars)") != NULL,
          "B cycles OFF -> BLUR with '(no bars)' when no pillarbox active");
    s_mock_keys[SDL_SCANCODE_B] = 0;
    game_on_frame(13);

    s_stub_pillarbox_active = 1;
    s_mock_keys[SDL_SCANCODE_B] = 1;
    game_on_frame(14);
    CHECK(g_nes_config.pillarbox_border == PILLARBOX_BORDER_GRADIENT && strstr(s_last_toast, "(no bars)") == NULL,
          "B cycles BLUR -> GRADIENT without '(no bars)' when pillarbox active");
    s_mock_keys[SDL_SCANCODE_B] = 0;
    game_on_frame(15);

    /* C cycles ability_colors 0 -> 1 -> 2 -> 0 */
    for (int expected = 1; expected <= 3; expected++) {
        s_mock_keys[SDL_SCANCODE_C] = 1;
        game_on_frame((uint64_t)(16 + expected * 2));
        CHECK(kirby_ability_colors_get_mode() == (expected % 3), "C cycles ability_colors mod 3");
        s_mock_keys[SDL_SCANCODE_C] = 0;
        game_on_frame((uint64_t)(17 + expected * 2));
    }

    /* Overlay close resync prevents spurious trigger for a key already held when overlay closes */
    s_mock_keys[SDL_SCANCODE_L] = 1;
    game_on_overlay_closed();
    int before_emissive = s_stub_emissive;
    game_on_frame(30);
    CHECK(s_stub_emissive == before_emissive, "game_on_overlay_closed suppresses held hotkey on resume");
    s_mock_keys[SDL_SCANCODE_L] = 0;
    game_on_frame(31);

    /* Validate overlay options metadata table */
    int opt_count = 0;
    const NesOverlayOption *opts = game_get_overlay_options(&opt_count);
    CHECK(opts != NULL && opt_count == 23, "game_get_overlay_options returns 23 options (incl. KeepAbilityOnHit)");
    CHECK(game_get_max_players() == 1, "game_get_max_players == 1");
    CHECK(game_get_expected_crc32() == 0xD7794AFCu, "game_get_expected_crc32 matches USA PRG0");
    CHECK(game_arg_usage() != NULL && strstr(game_arg_usage(), "--widescreen") != NULL, "game_arg_usage non-empty");

    int found_expand_hud = 0, found_margin_style = 0, found_no_slowdown = 0;
    for (int i = 0; i < opt_count; i++) {
        const NesOverlayOption *o = &opts[i];
        CHECK(o->key != NULL && o->label != NULL && o->help != NULL, "overlay option has key/label/help");
        CHECK(o->field_offset + sizeof(int) <= sizeof(NesConfig), "overlay option offset inside NesConfig");
        CHECK(o->min_val <= o->max_val && o->step > 0, "overlay option range/step valid");
        CHECK(o->on_apply != NULL, "overlay option has on_apply callback");
        if (o->type == NES_OPT_ENUM) {
            CHECK(o->choices != NULL, "NES_OPT_ENUM has choices array");
            for (int c = 0; c <= o->max_val - o->min_val; c++) {
                CHECK(o->choices[c] != NULL && o->choices[c][0] != '\0', "NES_OPT_ENUM choice label non-empty");
            }
        }
        if (o->is_enabled != NULL) {
            CHECK(o->disabled_reason != NULL && o->disabled_reason[0] != '\0',
                  "gated overlay option provides disabled_reason");
        }
        if (strcmp(o->key, "expand_hud") == 0) {
            found_expand_hud = 1;
            g_render_width = 256;
            CHECK(o->is_enabled != NULL && o->is_enabled() == 0, "expand_hud gated OFF at 256px");
            g_render_width = 426;
            CHECK(o->is_enabled() == 1, "expand_hud gated ON at 426px");
        }
        if (strcmp(o->key, "margin_style") == 0) {
            found_margin_style = 1;
            g_render_width = 256;
            CHECK(o->is_enabled != NULL && o->is_enabled() == 0, "margin_style gated OFF at 256px");
            g_render_width = 426;
            CHECK(o->is_enabled() == 1, "margin_style gated ON at 426px");
        }
        if (strcmp(o->key, "no_slowdown") == 0) {
            found_no_slowdown = 1;
            g_nes_config.overclock_pct = 0;
            o->on_apply(1);
            CHECK(s_stub_overclock_pct == 100, "no_slowdown on_apply falls back to 100% when overclock_pct==0");
            g_nes_config.overclock_pct = 200;
            o->on_apply(1);
            CHECK(s_stub_overclock_pct == 200, "no_slowdown on_apply uses configured overclock_pct");
            o->on_apply(0);
            CHECK(s_stub_overclock_pct == 0, "no_slowdown on_apply(0) disables overclock");
        }
    }
    CHECK(found_expand_hud && found_margin_style && found_no_slowdown,
          "expected expand_hud, margin_style, and no_slowdown options found");

    /* Clean up temp file & env */
    remove(config_path());
    clear_all_env_vars();
    unsetenv("RECOMPLAUNCHER_DATA");
}

int main(void) {
    test_defaults();
    test_crt_aspect_widescreen_order_invariance();
    test_cli_flags_and_validation();
    test_config_env_cli_precedence();
    test_hotkeys_and_overlay_options();

    if (s_fails == 0) {
        printf("[test_cli_config] PASS (%d/%d checks)\n", s_checks, s_checks);
        return 0;
    }
    fprintf(stderr, "[test_cli_config] FAIL (%d failed of %d checks)\n", s_fails, s_checks);
    return 1;
}
