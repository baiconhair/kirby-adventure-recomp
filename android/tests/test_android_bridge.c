/*
 * test_android_bridge.c — standalone host unit test for kirby_android_bridge.c
 * covering all v0.6.0 JNI getters/setters, clamping, command queue draining,
 * config.ini roundtrip persistence, overclock state bugfix, touch/START pulse,
 * and savestate undo gating.
 *
 * Build & run from repo root (zero Android SDK/JDK or libSDL2 link dependency):
 *   gcc -O2 -std=c11 -D_GNU_SOURCE -Wall -Wextra -fsanitize=address,undefined \
 *       -Iandroid/tests/stubs -Iandroid/app/src/main/jni \
 *       -Inesrecomp/runner/include -Inesrecomp/runner/src \
 *       -Inesrecomp/runner/external/SDL2/include \
 *       android/tests/test_android_bridge.c \
 *       android/app/src/main/jni/kirby_android_bridge.c \
 *       nesrecomp/runner/src/config.c \
 *       nesrecomp/runner/src/pillarbox_border.c \
 *       -lm -o /tmp/test_android_bridge && /tmp/test_android_bridge
 */
#define _POSIX_C_SOURCE 200809L
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <unistd.h>
#include <jni.h>
#include <SDL.h>

#include "kirby_android_bridge.h"
#include "config.h"
#include "pillarbox_border.h"

#define CHECK(cond) do { \
    if (!(cond)) { \
        fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
        exit(1); \
    } \
} while (0)

/* ---- Minimal SDL mutex / delay stubs (single-threaded test harness) ---- */
static int s_dummy_mutex_obj = 1;
SDL_mutex *SDL_CreateMutex(void) { return (SDL_mutex *)&s_dummy_mutex_obj; }
int SDL_LockMutex(SDL_mutex *m) { (void)m; return 0; }
int SDL_UnlockMutex(SDL_mutex *m) { (void)m; return 0; }
void SDL_Delay(Uint32 ms) { (void)ms; }

/* ---- Stub runner & Kirby enhancement hooks ---- */
static int s_aspect_mode = 0;
static int s_zoom_mode = 0;
static int s_overclock_applied = -1;
static int s_wide_actors = 0;
static int s_smooth_sprites = 0;
static int s_reflections = 0;
static int s_underwater_translucency = 0;
static int s_emissive_lights = 0;
static int s_env_effects = 0;
static int s_env_wind_currents = 1;
static int s_env_water_caustics = 1;
static int s_env_snowfall = 1;
static int s_env_ice_aurora = 1;
static int s_env_starfield = 1;
static int s_ability_colors = 0;
static int s_animated_stars = 0;
static int s_clean_scrolling = 1;
static int s_expand_hud = 1;
static int s_oob_style = 1;
static int s_stereo_sfx = 0;
static int s_stereo_sfx_width = 75;
static int s_jump_buffer = 0;
static int s_coyote_time = 0;
static int s_hover_button = 0;
static int s_keep_ability = 0;
static int s_last_saved_slot = 0;
static int s_last_loaded_slot = 0;
static int s_can_undo = 0;
static int s_undo_calls = 0;
static int s_flush_calls = 0;
static char s_imported_srm[256] = "";
static char s_test_dir[256] = "";

void runner_set_linear_filter(int linear) { g_nes_config.linear_filter = linear ? 1 : 0; }
void runner_set_integer_scale(int enabled) { g_nes_config.integer_scale = enabled ? 1 : 0; }
void runner_set_crt_aspect(int enabled) { g_nes_config.crt_aspect = enabled ? 1 : 0; }
void runner_set_overscan_crop(int enabled) { g_nes_config.overscan_crop = enabled ? 1 : 0; }
void runner_set_palette(int kind) {
    if (kind < 0 || kind > 2) kind = 0;
    g_nes_config.palette = kind;
}
void runner_set_pillarbox_border(int style) {
    if (style < 0 || style >= PILLARBOX_BORDER_COUNT) style = PILLARBOX_BORDER_OFF;
    g_nes_config.pillarbox_border = style;
}
void runner_set_border_intensity(int pct) {
    g_nes_config.border_intensity = pillarbox_border_clamp_intensity(pct);
}
void runner_set_aspect_mode(int mode) { s_aspect_mode = mode; }
int  runner_get_aspect_mode(void) { return s_aspect_mode; }
void runner_set_zoom_mode(int mode) { s_zoom_mode = mode; }
int  runner_get_zoom_mode(void) { return s_zoom_mode; }
void runtime_set_overclock_pct(int pct) { s_overclock_applied = pct; }
void runner_pause_audio(int pause_on) { (void)pause_on; }
void runner_savestate_slot_path(int slot, char *out, size_t out_len) {
    snprintf(out, out_len, "%s/slot_%d.sav", s_test_dir, slot);
}
int  runner_savestate_save_slot(int slot) { s_last_saved_slot = slot; return 0; }
int  runner_savestate_load_slot(int slot) { s_last_loaded_slot = slot; s_can_undo = 1; return 0; }
int  runner_savestate_can_undo(void) { return s_can_undo; }
int  runner_savestate_undo_load_queued(void) { s_undo_calls++; s_can_undo = 0; return 1; }
void runner_import_srm_and_reset(const char *temp_path) {
    snprintf(s_imported_srm, sizeof(s_imported_srm), "%s", temp_path ? temp_path : "");
}
void runner_flush_sram(void) { s_flush_calls++; }
const char *save_ram_path(void) { return "/tmp/kirby_test.srm"; }
uint32_t crc32_compute(const uint8_t *buf, size_t len) { (void)buf; (void)len; return 0xD7794AFCu; }
uint32_t game_get_expected_crc32(void) { return 0xD7794AFCu; }

void kirby_wide_actors_set_enabled(int enabled) { s_wide_actors = enabled ? 1 : 0; }
int  kirby_wide_actors_is_enabled(void) { return s_wide_actors; }
void kirby_sprite_interpolator_set_enabled(int enabled) { s_smooth_sprites = enabled ? 1 : 0; }
int  kirby_sprite_interpolator_is_enabled(void) { return s_smooth_sprites; }
void kirby_reflections_set_enabled(int enabled) { s_reflections = enabled ? 1 : 0; }
int  kirby_reflections_is_enabled(void) { return s_reflections; }
void kirby_underwater_translucency_set_enabled(int enabled) { s_underwater_translucency = enabled ? 1 : 0; }
int  kirby_underwater_translucency_is_enabled(void) { return s_underwater_translucency; }
void kirby_emissive_lights_set_enabled(int enabled) { s_emissive_lights = enabled ? 1 : 0; }
int  kirby_emissive_lights_is_enabled(void) { return s_emissive_lights; }
void kirby_env_effects_set_enabled(int enabled) { s_env_effects = enabled ? 1 : 0; }
void kirby_env_effects_set_wind_currents(int enabled) { s_env_wind_currents = enabled ? 1 : 0; }
int  kirby_env_effects_get_wind_currents(void) { return s_env_wind_currents; }
void kirby_env_effects_set_water_caustics(int enabled) { s_env_water_caustics = enabled ? 1 : 0; }
int  kirby_env_effects_get_water_caustics(void) { return s_env_water_caustics; }
void kirby_env_effects_set_snowfall(int enabled) { s_env_snowfall = enabled ? 1 : 0; }
int  kirby_env_effects_get_snowfall(void) { return s_env_snowfall; }
void kirby_env_effects_set_ice_aurora(int enabled) { s_env_ice_aurora = enabled ? 1 : 0; }
int  kirby_env_effects_get_ice_aurora(void) { return s_env_ice_aurora; }
void kirby_env_effects_set_starfield(int enabled) { s_env_starfield = enabled ? 1 : 0; }
int  kirby_env_effects_get_starfield(void) { return s_env_starfield; }
void kirby_ability_colors_set_mode(int mode) {
    if (mode < 0 || mode > 2) mode = 0;
    s_ability_colors = mode;
}
int  kirby_ability_colors_get_mode(void) { return s_ability_colors; }
void kirby_animated_stars_set_enabled(int enabled) { s_animated_stars = enabled ? 1 : 0; }
int  kirby_animated_stars_is_enabled(void) { return s_animated_stars; }
void kirby_clean_scrolling_set_enabled(int enabled) { s_clean_scrolling = enabled ? 1 : 0; }
int  kirby_clean_scrolling_is_enabled(void) { return s_clean_scrolling; }
void kirby_widescreen_set_expand_hud(int enabled) { s_expand_hud = enabled ? 1 : 0; }
int  kirby_widescreen_is_expand_hud(void) { return s_expand_hud; }
void kirby_widescreen_set_oob_style(int style) {
    if (style < 0) style = 0;
    if (style > 4) style = 4;
    s_oob_style = style;
}
int  kirby_widescreen_get_oob_style(void) { return s_oob_style; }
void kirby_spatial_sfx_set_enabled(int enabled) { s_stereo_sfx = enabled ? 1 : 0; }
int  kirby_spatial_sfx_is_enabled(void) { return s_stereo_sfx; }
void kirby_spatial_sfx_set_width(int width_pct) {
    if (width_pct < 0) width_pct = 0;
    if (width_pct > 100) width_pct = 100;
    s_stereo_sfx_width = width_pct;
}
int  kirby_spatial_sfx_get_width(void) { return s_stereo_sfx_width; }
void kirby_jump_assist_set_jump_buffer_frames(int frames) {
    if (frames < 0) frames = 0;
    if (frames > 15) frames = 15;
    s_jump_buffer = frames;
}
int  kirby_jump_assist_get_jump_buffer_frames(void) { return s_jump_buffer; }
void kirby_jump_assist_set_coyote_time_frames(int frames) {
    if (frames < 0) frames = 0;
    if (frames > 15) frames = 15;
    s_coyote_time = frames;
}
int  kirby_jump_assist_get_coyote_time_frames(void) { return s_coyote_time; }
void kirby_jump_assist_set_hover_button_mode(int mode) {
    if (mode < 0 || mode > 2) mode = 0;
    s_hover_button = mode;
}
int  kirby_jump_assist_get_hover_button_mode(void) { return s_hover_button; }
void kirby_ability_retention_set_mode(int mode) {
    if (mode < 0 || mode > 2) mode = 0;
    s_keep_ability = mode;
}
int  kirby_ability_retention_get_mode(void) { return s_keep_ability; }

/* ---- Forward declarations of JNI exports under test ---- */
extern void     kirby_android_request_quit(void);
extern int      kirby_android_should_quit(void);
extern void     Java_org_nesrecomp_kirby_KirbyBridge_nativeSetTouchButtons(JNIEnv *, jclass, jint);
extern void     Java_org_nesrecomp_kirby_KirbyBridge_nativeTriggerStartTap(JNIEnv *, jclass);
extern void     Java_org_nesrecomp_kirby_KirbyBridge_nativeSetAspectMode(JNIEnv *, jclass, jint);
extern jint     Java_org_nesrecomp_kirby_KirbyBridge_nativeGetAspectMode(JNIEnv *, jclass);
extern void     Java_org_nesrecomp_kirby_KirbyBridge_nativeSetZoomMode(JNIEnv *, jclass, jint);
extern jint     Java_org_nesrecomp_kirby_KirbyBridge_nativeGetZoomMode(JNIEnv *, jclass);
extern void     Java_org_nesrecomp_kirby_KirbyBridge_nativeSetCrtAspect(JNIEnv *, jclass, jboolean);
extern jboolean Java_org_nesrecomp_kirby_KirbyBridge_nativeGetCrtAspect(JNIEnv *, jclass);
extern void     Java_org_nesrecomp_kirby_KirbyBridge_nativeSetOverscanCrop(JNIEnv *, jclass, jboolean);
extern jboolean Java_org_nesrecomp_kirby_KirbyBridge_nativeGetOverscanCrop(JNIEnv *, jclass);
extern void     Java_org_nesrecomp_kirby_KirbyBridge_nativeSetPalette(JNIEnv *, jclass, jint);
extern jint     Java_org_nesrecomp_kirby_KirbyBridge_nativeGetPalette(JNIEnv *, jclass);
extern void     Java_org_nesrecomp_kirby_KirbyBridge_nativeSetPillarboxBorder(JNIEnv *, jclass, jint);
extern jint     Java_org_nesrecomp_kirby_KirbyBridge_nativeGetPillarboxBorder(JNIEnv *, jclass);
extern void     Java_org_nesrecomp_kirby_KirbyBridge_nativeSetBorderIntensity(JNIEnv *, jclass, jint);
extern jint     Java_org_nesrecomp_kirby_KirbyBridge_nativeGetBorderIntensity(JNIEnv *, jclass);
extern void     Java_org_nesrecomp_kirby_KirbyBridge_nativeSetIntegerScale(JNIEnv *, jclass, jboolean);
extern jboolean Java_org_nesrecomp_kirby_KirbyBridge_nativeGetIntegerScale(JNIEnv *, jclass);
extern void     Java_org_nesrecomp_kirby_KirbyBridge_nativeSetOverclock(JNIEnv *, jclass, jboolean);
extern jboolean Java_org_nesrecomp_kirby_KirbyBridge_nativeGetOverclock(JNIEnv *, jclass);
extern void     Java_org_nesrecomp_kirby_KirbyBridge_nativeSetWideActors(JNIEnv *, jclass, jboolean);
extern jboolean Java_org_nesrecomp_kirby_KirbyBridge_nativeGetWideActors(JNIEnv *, jclass);
extern void     Java_org_nesrecomp_kirby_KirbyBridge_nativeSetSmoothSprites(JNIEnv *, jclass, jboolean);
extern jboolean Java_org_nesrecomp_kirby_KirbyBridge_nativeGetSmoothSprites(JNIEnv *, jclass);
extern void     Java_org_nesrecomp_kirby_KirbyBridge_nativeSetWaterReflections(JNIEnv *, jclass, jboolean);
extern jboolean Java_org_nesrecomp_kirby_KirbyBridge_nativeGetWaterReflections(JNIEnv *, jclass);
extern void     Java_org_nesrecomp_kirby_KirbyBridge_nativeSetUnderwaterTranslucency(JNIEnv *, jclass, jboolean);
extern jboolean Java_org_nesrecomp_kirby_KirbyBridge_nativeGetUnderwaterTranslucency(JNIEnv *, jclass);
extern void     Java_org_nesrecomp_kirby_KirbyBridge_nativeSetEmissiveLights(JNIEnv *, jclass, jboolean);
extern jboolean Java_org_nesrecomp_kirby_KirbyBridge_nativeGetEmissiveLights(JNIEnv *, jclass);
extern void     Java_org_nesrecomp_kirby_KirbyBridge_nativeSetEnvWindCurrents(JNIEnv *, jclass, jboolean);
extern jboolean Java_org_nesrecomp_kirby_KirbyBridge_nativeGetEnvWindCurrents(JNIEnv *, jclass);
extern void     Java_org_nesrecomp_kirby_KirbyBridge_nativeSetEnvWaterCaustics(JNIEnv *, jclass, jboolean);
extern jboolean Java_org_nesrecomp_kirby_KirbyBridge_nativeGetEnvWaterCaustics(JNIEnv *, jclass);
extern void     Java_org_nesrecomp_kirby_KirbyBridge_nativeSetEnvSnowfall(JNIEnv *, jclass, jboolean);
extern jboolean Java_org_nesrecomp_kirby_KirbyBridge_nativeGetEnvSnowfall(JNIEnv *, jclass);
extern void     Java_org_nesrecomp_kirby_KirbyBridge_nativeSetEnvIceAurora(JNIEnv *, jclass, jboolean);
extern jboolean Java_org_nesrecomp_kirby_KirbyBridge_nativeGetEnvIceAurora(JNIEnv *, jclass);
extern void     Java_org_nesrecomp_kirby_KirbyBridge_nativeSetEnvStarfield(JNIEnv *, jclass, jboolean);
extern jboolean Java_org_nesrecomp_kirby_KirbyBridge_nativeGetEnvStarfield(JNIEnv *, jclass);
extern void     Java_org_nesrecomp_kirby_KirbyBridge_nativeSetAbilityColors(JNIEnv *, jclass, jint);
extern jint     Java_org_nesrecomp_kirby_KirbyBridge_nativeGetAbilityColors(JNIEnv *, jclass);
extern void     Java_org_nesrecomp_kirby_KirbyBridge_nativeSetAnimatedStars(JNIEnv *, jclass, jboolean);
extern jboolean Java_org_nesrecomp_kirby_KirbyBridge_nativeGetAnimatedStars(JNIEnv *, jclass);
extern void     Java_org_nesrecomp_kirby_KirbyBridge_nativeSetCleanScrolling(JNIEnv *, jclass, jboolean);
extern jboolean Java_org_nesrecomp_kirby_KirbyBridge_nativeGetCleanScrolling(JNIEnv *, jclass);
extern void     Java_org_nesrecomp_kirby_KirbyBridge_nativeSetExpandHud(JNIEnv *, jclass, jboolean);
extern jboolean Java_org_nesrecomp_kirby_KirbyBridge_nativeGetExpandHud(JNIEnv *, jclass);
extern void     Java_org_nesrecomp_kirby_KirbyBridge_nativeSetMarginStyle(JNIEnv *, jclass, jint);
extern jint     Java_org_nesrecomp_kirby_KirbyBridge_nativeGetMarginStyle(JNIEnv *, jclass);
extern void     Java_org_nesrecomp_kirby_KirbyBridge_nativeSetLinearFilter(JNIEnv *, jclass, jboolean);
extern jboolean Java_org_nesrecomp_kirby_KirbyBridge_nativeGetLinearFilter(JNIEnv *, jclass);
extern void     Java_org_nesrecomp_kirby_KirbyBridge_nativeSetVolume(JNIEnv *, jclass, jint);
extern jint     Java_org_nesrecomp_kirby_KirbyBridge_nativeGetVolume(JNIEnv *, jclass);
extern void     Java_org_nesrecomp_kirby_KirbyBridge_nativeSetStereoSfx(JNIEnv *, jclass, jboolean);
extern jboolean Java_org_nesrecomp_kirby_KirbyBridge_nativeGetStereoSfx(JNIEnv *, jclass);
extern void     Java_org_nesrecomp_kirby_KirbyBridge_nativeSetStereoSfxWidth(JNIEnv *, jclass, jint);
extern jint     Java_org_nesrecomp_kirby_KirbyBridge_nativeGetStereoSfxWidth(JNIEnv *, jclass);
extern void     Java_org_nesrecomp_kirby_KirbyBridge_nativeSetJumpBuffer(JNIEnv *, jclass, jint);
extern jint     Java_org_nesrecomp_kirby_KirbyBridge_nativeGetJumpBuffer(JNIEnv *, jclass);
extern void     Java_org_nesrecomp_kirby_KirbyBridge_nativeSetCoyoteTime(JNIEnv *, jclass, jint);
extern jint     Java_org_nesrecomp_kirby_KirbyBridge_nativeGetCoyoteTime(JNIEnv *, jclass);
extern void     Java_org_nesrecomp_kirby_KirbyBridge_nativeSetHoverButton(JNIEnv *, jclass, jint);
extern jint     Java_org_nesrecomp_kirby_KirbyBridge_nativeGetHoverButton(JNIEnv *, jclass);
extern void     Java_org_nesrecomp_kirby_KirbyBridge_nativeSetKeepAbilityOnHit(JNIEnv *, jclass, jint);
extern jint     Java_org_nesrecomp_kirby_KirbyBridge_nativeGetKeepAbilityOnHit(JNIEnv *, jclass);
extern jboolean Java_org_nesrecomp_kirby_KirbyBridge_nativeSavestate(JNIEnv *, jclass, jint, jboolean);
extern jboolean Java_org_nesrecomp_kirby_KirbyBridge_nativeCanUndoSavestate(JNIEnv *, jclass);
extern jboolean Java_org_nesrecomp_kirby_KirbyBridge_nativeUndoSavestate(JNIEnv *, jclass);
extern void     Java_org_nesrecomp_kirby_KirbyBridge_nativeRequestQuit(JNIEnv *, jclass);

static void test_overclock_default_and_toggle(void) {
    config_set_defaults(&g_nes_config);
    /* Desktop default has no_slowdown=0, overclock_pct=100; getter must be FALSE. */
    CHECK(g_nes_config.no_slowdown == 0);
    CHECK(g_nes_config.overclock_pct == 100);
    CHECK(Java_org_nesrecomp_kirby_KirbyBridge_nativeGetOverclock(NULL, NULL) == JNI_FALSE);

    Java_org_nesrecomp_kirby_KirbyBridge_nativeSetOverclock(NULL, NULL, JNI_TRUE);
    kirby_android_frame_sync();
    CHECK(Java_org_nesrecomp_kirby_KirbyBridge_nativeGetOverclock(NULL, NULL) == JNI_TRUE);
    CHECK(s_overclock_applied == 100);

    Java_org_nesrecomp_kirby_KirbyBridge_nativeSetOverclock(NULL, NULL, JNI_FALSE);
    kirby_android_frame_sync();
    CHECK(Java_org_nesrecomp_kirby_KirbyBridge_nativeGetOverclock(NULL, NULL) == JNI_FALSE);
    CHECK(s_overclock_applied == 0);
    CHECK(g_nes_config.overclock_pct == 100); /* preserves configured pct like desktop */
}

static void test_env_effects_masterless_android_flow(void) {
    config_set_defaults(&g_nes_config);
    s_env_effects = 0;
    s_env_wind_currents = 1;
    s_env_water_caustics = 1;
    s_env_snowfall = 1;
    s_env_ice_aurora = 1;
    s_env_starfield = 1;

    /* With master OFF (default config.ini), all 5 getters must report FALSE. */
    CHECK(Java_org_nesrecomp_kirby_KirbyBridge_nativeGetEnvWindCurrents(NULL, NULL) == JNI_FALSE);
    CHECK(Java_org_nesrecomp_kirby_KirbyBridge_nativeGetEnvWaterCaustics(NULL, NULL) == JNI_FALSE);
    CHECK(Java_org_nesrecomp_kirby_KirbyBridge_nativeGetEnvSnowfall(NULL, NULL) == JNI_FALSE);
    CHECK(Java_org_nesrecomp_kirby_KirbyBridge_nativeGetEnvIceAurora(NULL, NULL) == JNI_FALSE);
    CHECK(Java_org_nesrecomp_kirby_KirbyBridge_nativeGetEnvStarfield(NULL, NULL) == JNI_FALSE);

    /* Turning an already-off effect OFF while master is OFF must not flip master ON. */
    Java_org_nesrecomp_kirby_KirbyBridge_nativeSetEnvSnowfall(NULL, NULL, JNI_FALSE);
    kirby_android_frame_sync();
    CHECK(g_nes_config.env_effects == 0);
    CHECK(s_env_effects == 0);
    CHECK(Java_org_nesrecomp_kirby_KirbyBridge_nativeGetEnvWindCurrents(NULL, NULL) == JNI_FALSE);
    CHECK(Java_org_nesrecomp_kirby_KirbyBridge_nativeGetEnvSnowfall(NULL, NULL) == JNI_FALSE);

    /* Turning only Wind ON from master-off must isolate Wind and clear the other 4. */
    Java_org_nesrecomp_kirby_KirbyBridge_nativeSetEnvWindCurrents(NULL, NULL, JNI_TRUE);
    kirby_android_frame_sync();
    CHECK(g_nes_config.env_effects == 1);
    CHECK(s_env_effects == 1);
    CHECK(Java_org_nesrecomp_kirby_KirbyBridge_nativeGetEnvWindCurrents(NULL, NULL) == JNI_TRUE);
    CHECK(Java_org_nesrecomp_kirby_KirbyBridge_nativeGetEnvWaterCaustics(NULL, NULL) == JNI_FALSE);
    CHECK(Java_org_nesrecomp_kirby_KirbyBridge_nativeGetEnvSnowfall(NULL, NULL) == JNI_FALSE);
    CHECK(Java_org_nesrecomp_kirby_KirbyBridge_nativeGetEnvIceAurora(NULL, NULL) == JNI_FALSE);
    CHECK(Java_org_nesrecomp_kirby_KirbyBridge_nativeGetEnvStarfield(NULL, NULL) == JNI_FALSE);

    /* Turning Snowfall ON while master is ON keeps Wind enabled. */
    Java_org_nesrecomp_kirby_KirbyBridge_nativeSetEnvSnowfall(NULL, NULL, JNI_TRUE);
    kirby_android_frame_sync();
    CHECK(g_nes_config.env_effects == 1);
    CHECK(Java_org_nesrecomp_kirby_KirbyBridge_nativeGetEnvWindCurrents(NULL, NULL) == JNI_TRUE);
    CHECK(Java_org_nesrecomp_kirby_KirbyBridge_nativeGetEnvSnowfall(NULL, NULL) == JNI_TRUE);

    /* Turning Wind OFF leaves Snowfall and master ON. */
    Java_org_nesrecomp_kirby_KirbyBridge_nativeSetEnvWindCurrents(NULL, NULL, JNI_FALSE);
    kirby_android_frame_sync();
    CHECK(g_nes_config.env_effects == 1);
    CHECK(Java_org_nesrecomp_kirby_KirbyBridge_nativeGetEnvWindCurrents(NULL, NULL) == JNI_FALSE);
    CHECK(Java_org_nesrecomp_kirby_KirbyBridge_nativeGetEnvSnowfall(NULL, NULL) == JNI_TRUE);

    /* Turning the last active effect OFF turns master back OFF. */
    Java_org_nesrecomp_kirby_KirbyBridge_nativeSetEnvSnowfall(NULL, NULL, JNI_FALSE);
    kirby_android_frame_sync();
    CHECK(g_nes_config.env_effects == 0);
    CHECK(s_env_effects == 0);
    CHECK(Java_org_nesrecomp_kirby_KirbyBridge_nativeGetEnvSnowfall(NULL, NULL) == JNI_FALSE);
}

static void test_v060_settings_and_config_roundtrip(void) {
    config_set_defaults(&g_nes_config);
    s_env_effects = 0;
    s_env_wind_currents = 1;
    s_env_water_caustics = 1;
    s_env_snowfall = 1;
    s_env_ice_aurora = 1;
    s_env_starfield = 1;

    /* Enqueue 31 commands in one batch to exercise MAX_CMDS=64 queue capacity */
    Java_org_nesrecomp_kirby_KirbyBridge_nativeSetAspectMode(NULL, NULL, 2); /* 21:9 */
    Java_org_nesrecomp_kirby_KirbyBridge_nativeSetZoomMode(NULL, NULL, 2);   /* 125% */
    Java_org_nesrecomp_kirby_KirbyBridge_nativeSetCrtAspect(NULL, NULL, JNI_TRUE);
    Java_org_nesrecomp_kirby_KirbyBridge_nativeSetOverscanCrop(NULL, NULL, JNI_TRUE);
    Java_org_nesrecomp_kirby_KirbyBridge_nativeSetPalette(NULL, NULL, 2);    /* FBX */
    Java_org_nesrecomp_kirby_KirbyBridge_nativeSetPillarboxBorder(NULL, NULL, 3); /* Bezel */
    Java_org_nesrecomp_kirby_KirbyBridge_nativeSetBorderIntensity(NULL, NULL, 75);
    Java_org_nesrecomp_kirby_KirbyBridge_nativeSetIntegerScale(NULL, NULL, JNI_FALSE);
    Java_org_nesrecomp_kirby_KirbyBridge_nativeSetOverclock(NULL, NULL, JNI_TRUE);
    Java_org_nesrecomp_kirby_KirbyBridge_nativeSetWideActors(NULL, NULL, JNI_TRUE);
    Java_org_nesrecomp_kirby_KirbyBridge_nativeSetSmoothSprites(NULL, NULL, JNI_TRUE);
    Java_org_nesrecomp_kirby_KirbyBridge_nativeSetWaterReflections(NULL, NULL, JNI_TRUE);
    Java_org_nesrecomp_kirby_KirbyBridge_nativeSetUnderwaterTranslucency(NULL, NULL, JNI_TRUE);
    Java_org_nesrecomp_kirby_KirbyBridge_nativeSetEmissiveLights(NULL, NULL, JNI_TRUE);
    Java_org_nesrecomp_kirby_KirbyBridge_nativeSetEnvWindCurrents(NULL, NULL, JNI_TRUE);
    Java_org_nesrecomp_kirby_KirbyBridge_nativeSetEnvWaterCaustics(NULL, NULL, JNI_TRUE);
    Java_org_nesrecomp_kirby_KirbyBridge_nativeSetEnvSnowfall(NULL, NULL, JNI_TRUE);
    Java_org_nesrecomp_kirby_KirbyBridge_nativeSetEnvIceAurora(NULL, NULL, JNI_TRUE);
    Java_org_nesrecomp_kirby_KirbyBridge_nativeSetEnvStarfield(NULL, NULL, JNI_TRUE);
    Java_org_nesrecomp_kirby_KirbyBridge_nativeSetAbilityColors(NULL, NULL, 2); /* RGB */
    Java_org_nesrecomp_kirby_KirbyBridge_nativeSetAnimatedStars(NULL, NULL, JNI_TRUE);
    Java_org_nesrecomp_kirby_KirbyBridge_nativeSetCleanScrolling(NULL, NULL, JNI_FALSE);
    Java_org_nesrecomp_kirby_KirbyBridge_nativeSetExpandHud(NULL, NULL, JNI_FALSE);
    Java_org_nesrecomp_kirby_KirbyBridge_nativeSetMarginStyle(NULL, NULL, 3); /* Mist */
    Java_org_nesrecomp_kirby_KirbyBridge_nativeSetLinearFilter(NULL, NULL, JNI_TRUE);
    Java_org_nesrecomp_kirby_KirbyBridge_nativeSetVolume(NULL, NULL, 50);
    Java_org_nesrecomp_kirby_KirbyBridge_nativeSetStereoSfx(NULL, NULL, JNI_TRUE);
    Java_org_nesrecomp_kirby_KirbyBridge_nativeSetStereoSfxWidth(NULL, NULL, 100);
    Java_org_nesrecomp_kirby_KirbyBridge_nativeSetJumpBuffer(NULL, NULL, 6);
    Java_org_nesrecomp_kirby_KirbyBridge_nativeSetCoyoteTime(NULL, NULL, 4);
    Java_org_nesrecomp_kirby_KirbyBridge_nativeSetHoverButton(NULL, NULL, 2); /* Jump Only */
    Java_org_nesrecomp_kirby_KirbyBridge_nativeSetKeepAbilityOnHit(NULL, NULL, 1); /* Modern */

    kirby_android_frame_sync();

    /* Verify live JNI getters */
    CHECK(Java_org_nesrecomp_kirby_KirbyBridge_nativeGetAspectMode(NULL, NULL) == 2);
    CHECK(Java_org_nesrecomp_kirby_KirbyBridge_nativeGetZoomMode(NULL, NULL) == 2);
    CHECK(Java_org_nesrecomp_kirby_KirbyBridge_nativeGetCrtAspect(NULL, NULL) == JNI_TRUE);
    CHECK(Java_org_nesrecomp_kirby_KirbyBridge_nativeGetOverscanCrop(NULL, NULL) == JNI_TRUE);
    CHECK(Java_org_nesrecomp_kirby_KirbyBridge_nativeGetPalette(NULL, NULL) == 2);
    CHECK(Java_org_nesrecomp_kirby_KirbyBridge_nativeGetPillarboxBorder(NULL, NULL) == 3);
    CHECK(Java_org_nesrecomp_kirby_KirbyBridge_nativeGetBorderIntensity(NULL, NULL) == 75);
    CHECK(Java_org_nesrecomp_kirby_KirbyBridge_nativeGetIntegerScale(NULL, NULL) == JNI_FALSE);
    CHECK(Java_org_nesrecomp_kirby_KirbyBridge_nativeGetOverclock(NULL, NULL) == JNI_TRUE);
    CHECK(Java_org_nesrecomp_kirby_KirbyBridge_nativeGetWideActors(NULL, NULL) == JNI_TRUE);
    CHECK(Java_org_nesrecomp_kirby_KirbyBridge_nativeGetSmoothSprites(NULL, NULL) == JNI_TRUE);
    CHECK(Java_org_nesrecomp_kirby_KirbyBridge_nativeGetWaterReflections(NULL, NULL) == JNI_TRUE);
    CHECK(Java_org_nesrecomp_kirby_KirbyBridge_nativeGetUnderwaterTranslucency(NULL, NULL) == JNI_TRUE);
    CHECK(Java_org_nesrecomp_kirby_KirbyBridge_nativeGetEmissiveLights(NULL, NULL) == JNI_TRUE);
    CHECK(Java_org_nesrecomp_kirby_KirbyBridge_nativeGetEnvWindCurrents(NULL, NULL) == JNI_TRUE);
    CHECK(Java_org_nesrecomp_kirby_KirbyBridge_nativeGetEnvWaterCaustics(NULL, NULL) == JNI_TRUE);
    CHECK(Java_org_nesrecomp_kirby_KirbyBridge_nativeGetEnvSnowfall(NULL, NULL) == JNI_TRUE);
    CHECK(Java_org_nesrecomp_kirby_KirbyBridge_nativeGetEnvIceAurora(NULL, NULL) == JNI_TRUE);
    CHECK(Java_org_nesrecomp_kirby_KirbyBridge_nativeGetEnvStarfield(NULL, NULL) == JNI_TRUE);
    CHECK(Java_org_nesrecomp_kirby_KirbyBridge_nativeGetAbilityColors(NULL, NULL) == 2);
    CHECK(Java_org_nesrecomp_kirby_KirbyBridge_nativeGetAnimatedStars(NULL, NULL) == JNI_TRUE);
    CHECK(Java_org_nesrecomp_kirby_KirbyBridge_nativeGetCleanScrolling(NULL, NULL) == JNI_FALSE);
    CHECK(Java_org_nesrecomp_kirby_KirbyBridge_nativeGetExpandHud(NULL, NULL) == JNI_FALSE);
    CHECK(Java_org_nesrecomp_kirby_KirbyBridge_nativeGetMarginStyle(NULL, NULL) == 3);
    CHECK(Java_org_nesrecomp_kirby_KirbyBridge_nativeGetLinearFilter(NULL, NULL) == JNI_TRUE);
    CHECK(Java_org_nesrecomp_kirby_KirbyBridge_nativeGetVolume(NULL, NULL) == 50);
    CHECK(Java_org_nesrecomp_kirby_KirbyBridge_nativeGetStereoSfx(NULL, NULL) == JNI_TRUE);
    CHECK(Java_org_nesrecomp_kirby_KirbyBridge_nativeGetStereoSfxWidth(NULL, NULL) == 100);
    CHECK(Java_org_nesrecomp_kirby_KirbyBridge_nativeGetJumpBuffer(NULL, NULL) == 6);
    CHECK(Java_org_nesrecomp_kirby_KirbyBridge_nativeGetCoyoteTime(NULL, NULL) == 4);
    CHECK(Java_org_nesrecomp_kirby_KirbyBridge_nativeGetHoverButton(NULL, NULL) == 2);
    CHECK(Java_org_nesrecomp_kirby_KirbyBridge_nativeGetKeepAbilityOnHit(NULL, NULL) == 1);

    /* Reload config.ini from disk into a fresh default struct and verify every field persisted */
    config_set_defaults(&g_nes_config);
    config_load(config_path());

    CHECK(g_nes_config.aspect_mode == 2);
    CHECK(g_nes_config.widescreen == 1);
    CHECK(g_nes_config.zoom_mode == 2);
    CHECK(g_nes_config.crt_aspect == 1);
    CHECK(g_nes_config.overscan_crop == 1);
    CHECK(g_nes_config.palette == 2);
    CHECK(g_nes_config.pillarbox_border == 3);
    CHECK(g_nes_config.border_intensity == 75);
    CHECK(g_nes_config.integer_scale == 0);
    CHECK(g_nes_config.no_slowdown == 1);
    CHECK(g_nes_config.wide_actors == 1);
    CHECK(g_nes_config.smooth_sprites == 1);
    CHECK(g_nes_config.reflections == 1);
    CHECK(g_nes_config.underwater_translucency == 1);
    CHECK(g_nes_config.emissive_lights == 1);
    CHECK(g_nes_config.env_effects == 1);
    CHECK(g_nes_config.env_wind_currents == 1);
    CHECK(g_nes_config.env_water_caustics == 1);
    CHECK(g_nes_config.env_snowfall == 1);
    CHECK(g_nes_config.env_ice_aurora == 1);
    CHECK(g_nes_config.env_starfield == 1);
    CHECK(g_nes_config.ability_colors == 2);
    CHECK(g_nes_config.animated_stars == 1);
    CHECK(g_nes_config.clean_scrolling == 0);
    CHECK(g_nes_config.expand_hud == 0);
    CHECK(g_nes_config.margin_style == 3);
    CHECK(g_nes_config.linear_filter == 1);
    CHECK(g_nes_config.volume == 50);
    CHECK(g_nes_config.stereo_sfx == 1);
    CHECK(g_nes_config.stereo_sfx_width == 100);
    CHECK(g_nes_config.jump_buffer_frames == 6);
    CHECK(g_nes_config.coyote_time_frames == 4);
    CHECK(g_nes_config.hover_button_mode == 2);
    CHECK(g_nes_config.keep_ability_on_hit == 1);
}

static void test_clamping_and_input_and_savestate(void) {
    /* Out-of-range clamping */
    Java_org_nesrecomp_kirby_KirbyBridge_nativeSetAspectMode(NULL, NULL, 99);
    Java_org_nesrecomp_kirby_KirbyBridge_nativeSetZoomMode(NULL, NULL, -5);
    Java_org_nesrecomp_kirby_KirbyBridge_nativeSetPalette(NULL, NULL, 99);
    Java_org_nesrecomp_kirby_KirbyBridge_nativeSetPillarboxBorder(NULL, NULL, 99);
    Java_org_nesrecomp_kirby_KirbyBridge_nativeSetBorderIntensity(NULL, NULL, 150);
    Java_org_nesrecomp_kirby_KirbyBridge_nativeSetVolume(NULL, NULL, -20);
    Java_org_nesrecomp_kirby_KirbyBridge_nativeSetAbilityColors(NULL, NULL, 99);
    kirby_android_frame_sync();

    CHECK(g_nes_config.aspect_mode == 4);
    CHECK(g_nes_config.widescreen == 1);
    CHECK(g_nes_config.zoom_mode == 0);
    CHECK(g_nes_config.palette == 0);
    CHECK(g_nes_config.pillarbox_border == 0);
    CHECK(g_nes_config.border_intensity == 100);
    CHECK(g_nes_config.volume == 0);
    CHECK(g_nes_config.ability_colors == 0);

    /* Touch mask + 3-frame START pulse */
    Java_org_nesrecomp_kirby_KirbyBridge_nativeSetTouchButtons(NULL, NULL, 0x81);
    Java_org_nesrecomp_kirby_KirbyBridge_nativeTriggerStartTap(NULL, NULL);
    CHECK(kirby_android_read_buttons() == 0x91);
    CHECK(kirby_android_read_buttons() == 0x91);
    CHECK(kirby_android_read_buttons() == 0x91);
    CHECK(kirby_android_read_buttons() == 0x81);

    /* Savestate save/load/undo */
    CHECK(Java_org_nesrecomp_kirby_KirbyBridge_nativeSavestate(NULL, NULL, 0, JNI_TRUE) == JNI_FALSE);
    CHECK(Java_org_nesrecomp_kirby_KirbyBridge_nativeSavestate(NULL, NULL, 2, JNI_TRUE) == JNI_TRUE);
    CHECK(Java_org_nesrecomp_kirby_KirbyBridge_nativeSavestate(NULL, NULL, 2, JNI_FALSE) == JNI_TRUE);
    kirby_android_frame_sync();
    CHECK(s_last_saved_slot == 2);
    CHECK(s_last_loaded_slot == 2);
    CHECK(Java_org_nesrecomp_kirby_KirbyBridge_nativeCanUndoSavestate(NULL, NULL) == JNI_TRUE);
    CHECK(Java_org_nesrecomp_kirby_KirbyBridge_nativeUndoSavestate(NULL, NULL) == JNI_TRUE);
    kirby_android_frame_sync();
    CHECK(s_undo_calls == 1);
    CHECK(Java_org_nesrecomp_kirby_KirbyBridge_nativeCanUndoSavestate(NULL, NULL) == JNI_FALSE);

    /* Quit flag */
    CHECK(kirby_android_should_quit() == 0);
    Java_org_nesrecomp_kirby_KirbyBridge_nativeRequestQuit(NULL, NULL);
    CHECK(kirby_android_should_quit() == 1);
}

int main(void) {
    char tmpl[] = "/tmp/kirby_android_bridge_test_XXXXXX";
    char *dir = mkdtemp(tmpl);
    CHECK(dir != NULL);
    snprintf(s_test_dir, sizeof(s_test_dir), "%s", dir);
    setenv("RECOMPLAUNCHER_DATA", s_test_dir, 1);

    test_overclock_default_and_toggle();
    test_env_effects_masterless_android_flow();
    test_v060_settings_and_config_roundtrip();
    test_clamping_and_input_and_savestate();

    /* Clean up temporary config.ini & dir */
    char cfg[300];
    snprintf(cfg, sizeof(cfg), "%s/config.ini", s_test_dir);
    unlink(cfg);
    rmdir(s_test_dir);

    printf("ALL ANDROID BRIDGE TESTS PASSED\n");
    return 0;
}
