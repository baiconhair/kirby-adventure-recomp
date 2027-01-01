#include "kirby_android_bridge.h"
#include "config.h"
#include <jni.h>
#include <stdatomic.h>
#include <stdint.h>
#include <stdbool.h>
#include <string.h>
#include <stdio.h>
#include <stdlib.h>
#include <SDL.h>

/* Forward declarations of runner and enhancement hooks */
#if defined(__ANDROID__)
#include <android/log.h>
#include <pthread.h>
#include <unistd.h>

static int s_log_pipe[2];
static pthread_t s_log_thread;

static void *logcat_worker(void *arg) {
    (void)arg;
    ssize_t r;
    char buf[1024];
    while ((r = read(s_log_pipe[0], buf, sizeof(buf) - 1)) > 0) {
        buf[r] = '\0';
        __android_log_print(ANDROID_LOG_INFO, "KirbyRecomp", "%s", buf);
    }
    return NULL;
}

static void redirect_stdio_to_logcat(void) {
    setvbuf(stdout, 0, _IONBF, 0);
    setvbuf(stderr, 0, _IONBF, 0);
    if (pipe(s_log_pipe) == 0) {
        dup2(s_log_pipe[1], fileno(stdout));
        dup2(s_log_pipe[1], fileno(stderr));
        pthread_create(&s_log_thread, NULL, logcat_worker, NULL);
        pthread_detach(s_log_thread);
    }
}

#undef main
extern int main(int argc, char *argv[]);

__attribute__((visibility("default")))
int SDL_main(int argc, char *argv[]) {
    redirect_stdio_to_logcat();
    __android_log_print(ANDROID_LOG_INFO, "KirbyRecomp", "SDL_main entering main(argc=%d)", argc);
    for (int i = 0; i < argc; i++) {
        __android_log_print(ANDROID_LOG_INFO, "KirbyRecomp", "  argv[%d] = %s", i, argv[i]);
    }
    int res = main(argc, argv);
    __android_log_print(ANDROID_LOG_INFO, "KirbyRecomp", "main returned %d", res);
    return res;
}
#endif

extern void runner_set_linear_filter(int linear);
extern void runner_set_integer_scale(int enabled);
extern void runner_set_crt_aspect(int enabled);
extern void runner_set_overscan_crop(int enabled);
extern void runner_set_palette(int kind);
extern void runner_set_pillarbox_border(int style);
extern void runner_set_border_intensity(int pct);
extern void runner_set_aspect_mode(int mode);
extern int  runner_get_aspect_mode(void);
extern void runner_set_zoom_mode(int mode);
extern int  runner_get_zoom_mode(void);
extern void runtime_set_overclock_pct(int pct);
extern void runner_pause_audio(int pause_on);
extern void runner_savestate_slot_path(int slot, char *out, size_t out_len);
extern int  runner_savestate_save_slot(int slot);
extern int  runner_savestate_load_slot(int slot);
extern int  runner_savestate_can_undo(void);
extern int  runner_savestate_undo_load_queued(void);
extern void runner_import_srm_and_reset(const char *temp_path);
extern void runner_flush_sram(void);
extern const char *save_ram_path(void);
extern uint32_t crc32_compute(const uint8_t *buf, size_t len);

extern void kirby_wide_actors_set_enabled(int enabled);
extern int  kirby_wide_actors_is_enabled(void);
extern void kirby_sprite_interpolator_set_enabled(int enabled);
extern int  kirby_sprite_interpolator_is_enabled(void);
extern void kirby_reflections_set_enabled(int enabled);
extern int  kirby_reflections_is_enabled(void);
extern void kirby_underwater_translucency_set_enabled(int enabled);
extern int  kirby_underwater_translucency_is_enabled(void);
extern void kirby_emissive_lights_set_enabled(int enabled);
extern int  kirby_emissive_lights_is_enabled(void);
extern void kirby_env_effects_set_enabled(int enabled);
extern void kirby_env_effects_set_wind_currents(int enabled);
extern int  kirby_env_effects_get_wind_currents(void);
extern void kirby_env_effects_set_water_caustics(int enabled);
extern int  kirby_env_effects_get_water_caustics(void);
extern void kirby_env_effects_set_snowfall(int enabled);
extern int  kirby_env_effects_get_snowfall(void);
extern void kirby_env_effects_set_ice_aurora(int enabled);
extern int  kirby_env_effects_get_ice_aurora(void);
extern void kirby_env_effects_set_starfield(int enabled);
extern int  kirby_env_effects_get_starfield(void);
extern void kirby_ability_colors_set_mode(int mode);
extern int  kirby_ability_colors_get_mode(void);
extern void kirby_animated_stars_set_enabled(int enabled);
extern int  kirby_animated_stars_is_enabled(void);
extern void kirby_clean_scrolling_set_enabled(int enabled);
extern int  kirby_clean_scrolling_is_enabled(void);
extern void kirby_widescreen_set_expand_hud(int enabled);
extern int  kirby_widescreen_is_expand_hud(void);
extern void kirby_widescreen_set_oob_style(int style);
extern int  kirby_widescreen_get_oob_style(void);
extern void kirby_spatial_sfx_set_enabled(int enabled);
extern int  kirby_spatial_sfx_is_enabled(void);
extern void kirby_spatial_sfx_set_width(int width_pct);
extern int  kirby_spatial_sfx_get_width(void);
extern void kirby_jump_assist_set_jump_buffer_frames(int frames);
extern int  kirby_jump_assist_get_jump_buffer_frames(void);
extern void kirby_jump_assist_set_coyote_time_frames(int frames);
extern int  kirby_jump_assist_get_coyote_time_frames(void);
extern void kirby_jump_assist_set_hover_button_mode(int mode);
extern int  kirby_jump_assist_get_hover_button_mode(void);
extern void kirby_ability_retention_set_mode(int mode);
extern int  kirby_ability_retention_get_mode(void);

/* ---- Atomics for Lock-Free Button & Pause Sync ---- */
static atomic_uint_least8_t g_android_touch_mask = 0;
static atomic_int           g_android_start_pulse_frames = 0;
static atomic_int           g_android_menu_paused = 0;
static atomic_int           g_android_should_quit = 0;

void kirby_android_request_quit(void) {
    atomic_store(&g_android_should_quit, 1);
}

int kirby_android_should_quit(void) {
    return atomic_load(&g_android_should_quit);
}

/* ---- Command Queue for UI -> SDLThread Operations ---- */
enum AndroidCmdType {
    CMD_NONE = 0,
    CMD_SET_ASPECT,
    CMD_SET_ZOOM,
    CMD_SET_CRT_ASPECT,
    CMD_SET_OVERSCAN_CROP,
    CMD_SET_PALETTE,
    CMD_SET_PILLARBOX_BORDER,
    CMD_SET_BORDER_INTENSITY,
    CMD_SET_INTEGER_SCALE,
    CMD_SET_OVERCLOCK,
    CMD_SET_WIDE_ACTORS,
    CMD_SET_SMOOTH_SPRITES,
    CMD_SET_WATER_REFLECTIONS,
    CMD_SET_UNDERWATER_TRANSLUCENCY,
    CMD_SET_EMISSIVE_LIGHTS,
    CMD_SET_ENV_WIND_CURRENTS,
    CMD_SET_ENV_WATER_CAUSTICS,
    CMD_SET_ENV_SNOWFALL,
    CMD_SET_ENV_ICE_AURORA,
    CMD_SET_ENV_STARFIELD,
    CMD_SET_ABILITY_COLORS,
    CMD_SET_ANIMATED_STARS,
    CMD_SET_CLEAN_SCROLLING,
    CMD_SET_EXPAND_HUD,
    CMD_SET_MARGIN_STYLE,
    CMD_SET_LINEAR_FILTER,
    CMD_SET_VOLUME,
    CMD_SET_STEREO_SFX,
    CMD_SET_STEREO_SFX_WIDTH,
    CMD_SET_JUMP_BUFFER,
    CMD_SET_COYOTE_TIME,
    CMD_SET_HOVER_BUTTON,
    CMD_SET_KEEP_ABILITY_ON_HIT,
    CMD_SAVESTATE_SAVE,
    CMD_SAVESTATE_LOAD,
    CMD_SAVESTATE_UNDO,
    CMD_IMPORT_SRM,
    CMD_FLUSH_SRAM
};

typedef struct {
    int type;
    int arg1;
    char str_arg[512];
} AndroidCmd;

#define MAX_CMDS 64
static AndroidCmd g_cmd_queue[MAX_CMDS];
static int g_cmd_head = 0;
static int g_cmd_tail = 0;
static SDL_mutex *g_cmd_mutex = NULL;

static void queue_cmd(int type, int arg1, const char *str_arg) {
    if (!g_cmd_mutex) {
        g_cmd_mutex = SDL_CreateMutex();
    }
    if (g_cmd_mutex) SDL_LockMutex(g_cmd_mutex);

    int next = (g_cmd_tail + 1) % MAX_CMDS;
    if (next != g_cmd_head) {
        g_cmd_queue[g_cmd_tail].type = type;
        g_cmd_queue[g_cmd_tail].arg1 = arg1;
        if (str_arg) {
            strncpy(g_cmd_queue[g_cmd_tail].str_arg, str_arg, sizeof(g_cmd_queue[g_cmd_tail].str_arg) - 1);
            g_cmd_queue[g_cmd_tail].str_arg[sizeof(g_cmd_queue[g_cmd_tail].str_arg) - 1] = '\0';
        } else {
            g_cmd_queue[g_cmd_tail].str_arg[0] = '\0';
        }
        g_cmd_tail = next;
    }

    if (g_cmd_mutex) SDL_UnlockMutex(g_cmd_mutex);
}

static void apply_android_env_effect(int cmd_type, int enabled) {
    int en = enabled ? 1 : 0;

    if (en && !g_nes_config.env_effects) {
        /* Starting from master-off config (defaults have sub-flags=1):
         * isolate only the effect the user just turned on. */
        g_nes_config.env_wind_currents  = 0;
        g_nes_config.env_water_caustics = 0;
        g_nes_config.env_snowfall       = 0;
        g_nes_config.env_ice_aurora     = 0;
        g_nes_config.env_starfield      = 0;
        kirby_env_effects_set_wind_currents(0);
        kirby_env_effects_set_water_caustics(0);
        kirby_env_effects_set_snowfall(0);
        kirby_env_effects_set_ice_aurora(0);
        kirby_env_effects_set_starfield(0);
    }

    switch (cmd_type) {
        case CMD_SET_ENV_WIND_CURRENTS:
            g_nes_config.env_wind_currents = en;
            kirby_env_effects_set_wind_currents(en);
            break;
        case CMD_SET_ENV_WATER_CAUSTICS:
            g_nes_config.env_water_caustics = en;
            kirby_env_effects_set_water_caustics(en);
            break;
        case CMD_SET_ENV_SNOWFALL:
            g_nes_config.env_snowfall = en;
            kirby_env_effects_set_snowfall(en);
            break;
        case CMD_SET_ENV_ICE_AURORA:
            g_nes_config.env_ice_aurora = en;
            kirby_env_effects_set_ice_aurora(en);
            break;
        case CMD_SET_ENV_STARFIELD:
            g_nes_config.env_starfield = en;
            kirby_env_effects_set_starfield(en);
            break;
        default:
            return;
    }

    int any_on = g_nes_config.env_wind_currents  ||
                 g_nes_config.env_water_caustics ||
                 g_nes_config.env_snowfall       ||
                 g_nes_config.env_ice_aurora     ||
                 g_nes_config.env_starfield;

    if (en) {
        g_nes_config.env_effects = 1;
        kirby_env_effects_set_enabled(1);
    } else if (!any_on) {
        g_nes_config.env_effects = 0;
        kirby_env_effects_set_enabled(0);
    }

    config_save(config_path());
}

static void kirby_android_drain_commands(void) {
    if (!g_cmd_mutex) return;
    SDL_LockMutex(g_cmd_mutex);

    while (g_cmd_head != g_cmd_tail) {
        AndroidCmd cmd = g_cmd_queue[g_cmd_head];
        g_cmd_head = (g_cmd_head + 1) % MAX_CMDS;
        SDL_UnlockMutex(g_cmd_mutex);

        switch (cmd.type) {
            case CMD_SET_ASPECT: {
                int m = cmd.arg1;
                if (m < 0) m = 0;
                if (m > 4) m = 4;
                runner_set_aspect_mode(m);
                g_nes_config.aspect_mode = m;
                g_nes_config.widescreen = (m != 0) ? 1 : 0;
                config_save(config_path());
                break;
            }
            case CMD_SET_ZOOM: {
                int z = cmd.arg1;
                if (z < 0) z = 0;
                if (z > 2) z = 2;
                runner_set_zoom_mode(z);
                g_nes_config.zoom_mode = z;
                config_save(config_path());
                break;
            }
            case CMD_SET_CRT_ASPECT:
                runner_set_crt_aspect(cmd.arg1 ? 1 : 0);
                config_save(config_path());
                break;
            case CMD_SET_OVERSCAN_CROP:
                runner_set_overscan_crop(cmd.arg1 ? 1 : 0);
                config_save(config_path());
                break;
            case CMD_SET_PALETTE:
                runner_set_palette(cmd.arg1);
                config_save(config_path());
                break;
            case CMD_SET_PILLARBOX_BORDER:
                runner_set_pillarbox_border(cmd.arg1);
                config_save(config_path());
                break;
            case CMD_SET_BORDER_INTENSITY:
                runner_set_border_intensity(cmd.arg1);
                config_save(config_path());
                break;
            case CMD_SET_INTEGER_SCALE:
                runner_set_integer_scale(cmd.arg1 ? 1 : 0);
                config_save(config_path());
                break;
            case CMD_SET_OVERCLOCK: {
                int en = cmd.arg1 ? 1 : 0;
                int pct = g_nes_config.overclock_pct > 0 ? g_nes_config.overclock_pct : 100;
                g_nes_config.no_slowdown = en;
                if (en && g_nes_config.overclock_pct <= 0) {
                    g_nes_config.overclock_pct = 100;
                }
                runtime_set_overclock_pct(en ? pct : 0);
                config_save(config_path());
                break;
            }
            case CMD_SET_WIDE_ACTORS:
                kirby_wide_actors_set_enabled(cmd.arg1);
                g_nes_config.wide_actors = cmd.arg1 ? 1 : 0;
                config_save(config_path());
                break;
            case CMD_SET_SMOOTH_SPRITES:
                kirby_sprite_interpolator_set_enabled(cmd.arg1);
                g_nes_config.smooth_sprites = cmd.arg1 ? 1 : 0;
                config_save(config_path());
                break;
            case CMD_SET_WATER_REFLECTIONS:
                kirby_reflections_set_enabled(cmd.arg1);
                g_nes_config.reflections = cmd.arg1 ? 1 : 0;
                config_save(config_path());
                break;
            case CMD_SET_UNDERWATER_TRANSLUCENCY:
                kirby_underwater_translucency_set_enabled(cmd.arg1);
                g_nes_config.underwater_translucency = cmd.arg1 ? 1 : 0;
                config_save(config_path());
                break;
            case CMD_SET_EMISSIVE_LIGHTS:
                kirby_emissive_lights_set_enabled(cmd.arg1);
                g_nes_config.emissive_lights = cmd.arg1 ? 1 : 0;
                config_save(config_path());
                break;
            case CMD_SET_ENV_WIND_CURRENTS:
            case CMD_SET_ENV_WATER_CAUSTICS:
            case CMD_SET_ENV_SNOWFALL:
            case CMD_SET_ENV_ICE_AURORA:
            case CMD_SET_ENV_STARFIELD:
                apply_android_env_effect(cmd.type, cmd.arg1);
                break;
            case CMD_SET_ABILITY_COLORS:
                kirby_ability_colors_set_mode(cmd.arg1);
                g_nes_config.ability_colors = kirby_ability_colors_get_mode();
                config_save(config_path());
                break;
            case CMD_SET_ANIMATED_STARS:
                kirby_animated_stars_set_enabled(cmd.arg1 ? 1 : 0);
                g_nes_config.animated_stars = kirby_animated_stars_is_enabled() ? 1 : 0;
                config_save(config_path());
                break;
            case CMD_SET_CLEAN_SCROLLING:
                kirby_clean_scrolling_set_enabled(cmd.arg1);
                g_nes_config.clean_scrolling = cmd.arg1 ? 1 : 0;
                config_save(config_path());
                break;
            case CMD_SET_EXPAND_HUD:
                kirby_widescreen_set_expand_hud(cmd.arg1);
                g_nes_config.expand_hud = cmd.arg1 ? 1 : 0;
                config_save(config_path());
                break;
            case CMD_SET_MARGIN_STYLE:
                kirby_widescreen_set_oob_style(cmd.arg1);
                g_nes_config.margin_style = kirby_widescreen_get_oob_style();
                config_save(config_path());
                break;
            case CMD_SET_LINEAR_FILTER:
                runner_set_linear_filter(cmd.arg1);
                g_nes_config.linear_filter = cmd.arg1 ? 1 : 0;
                config_save(config_path());
                break;
            case CMD_SET_VOLUME: {
                int v = cmd.arg1;
                if (v < 0) v = 0;
                if (v > 100) v = 100;
                g_nes_config.volume = v;
                config_save(config_path());
                break;
            }
            case CMD_SET_STEREO_SFX:
                kirby_spatial_sfx_set_enabled(cmd.arg1);
                g_nes_config.stereo_sfx = cmd.arg1 ? 1 : 0;
                config_save(config_path());
                break;
            case CMD_SET_STEREO_SFX_WIDTH:
                kirby_spatial_sfx_set_width(cmd.arg1);
                g_nes_config.stereo_sfx_width = kirby_spatial_sfx_get_width();
                config_save(config_path());
                break;
            case CMD_SET_JUMP_BUFFER:
                kirby_jump_assist_set_jump_buffer_frames(cmd.arg1);
                g_nes_config.jump_buffer_frames = kirby_jump_assist_get_jump_buffer_frames();
                config_save(config_path());
                break;
            case CMD_SET_COYOTE_TIME:
                kirby_jump_assist_set_coyote_time_frames(cmd.arg1);
                g_nes_config.coyote_time_frames = kirby_jump_assist_get_coyote_time_frames();
                config_save(config_path());
                break;
            case CMD_SET_HOVER_BUTTON:
                kirby_jump_assist_set_hover_button_mode(cmd.arg1);
                g_nes_config.hover_button_mode = kirby_jump_assist_get_hover_button_mode();
                config_save(config_path());
                break;
            case CMD_SET_KEEP_ABILITY_ON_HIT:
                kirby_ability_retention_set_mode(cmd.arg1);
                g_nes_config.keep_ability_on_hit = kirby_ability_retention_get_mode();
                config_save(config_path());
                break;
            case CMD_SAVESTATE_SAVE:
                runner_savestate_save_slot(cmd.arg1);
                break;
            case CMD_SAVESTATE_LOAD:
                runner_savestate_load_slot(cmd.arg1);
                break;
            case CMD_SAVESTATE_UNDO:
                runner_savestate_undo_load_queued();
                break;
            case CMD_IMPORT_SRM:
                runner_import_srm_and_reset(cmd.str_arg);
                break;
            case CMD_FLUSH_SRAM:
                runner_flush_sram();
                break;
            default:
                break;
        }

        SDL_LockMutex(g_cmd_mutex);
    }

    SDL_UnlockMutex(g_cmd_mutex);
}

/* ---- Called from SDLThread in nes_vblank_callback() ---- */
void kirby_android_frame_sync(void) {
    if (atomic_load(&g_android_menu_paused)) {
        runner_pause_audio(1);
        while (atomic_load(&g_android_menu_paused)) {
            kirby_android_drain_commands();
            SDL_Delay(10);
        }
        runner_pause_audio(0);
    }
    kirby_android_drain_commands();
}

/* ---- Called from SDLThread in nes_vblank_callback() for Player 1 input ---- */
uint8_t kirby_android_read_buttons(void) {
    uint8_t mask = (uint8_t)atomic_load(&g_android_touch_mask);
    int pulse = atomic_load(&g_android_start_pulse_frames);
    if (pulse > 0) {
        mask |= 0x10; /* START bit */
        atomic_store(&g_android_start_pulse_frames, pulse - 1);
    }
    return mask;
}

/* ========================================================================= */
/*                           JNI EXPORTED METHODS                            */
/* ========================================================================= */

JNIEXPORT void JNICALL
Java_org_nesrecomp_kirby_KirbyBridge_nativeSetTouchButtons(JNIEnv *env, jclass clazz, jint mask) {
    (void)env; (void)clazz;
    atomic_store(&g_android_touch_mask, (uint8_t)(mask & 0xFF));
}

JNIEXPORT void JNICALL
Java_org_nesrecomp_kirby_KirbyBridge_nativeTriggerStartTap(JNIEnv *env, jclass clazz) {
    (void)env; (void)clazz;
    atomic_store(&g_android_start_pulse_frames, 3);
}

JNIEXPORT void JNICALL
Java_org_nesrecomp_kirby_KirbyBridge_nativeSetMenuPaused(JNIEnv *env, jclass clazz, jboolean paused) {
    (void)env; (void)clazz;
    atomic_store(&g_android_menu_paused, paused ? 1 : 0);
}

JNIEXPORT void JNICALL
Java_org_nesrecomp_kirby_KirbyBridge_nativeSetAspectMode(JNIEnv *env, jclass clazz, jint mode) {
    (void)env; (void)clazz;
    queue_cmd(CMD_SET_ASPECT, (int)mode, NULL);
}

JNIEXPORT jint JNICALL
Java_org_nesrecomp_kirby_KirbyBridge_nativeGetAspectMode(JNIEnv *env, jclass clazz) {
    (void)env; (void)clazz;
    return (jint)runner_get_aspect_mode();
}

JNIEXPORT void JNICALL
Java_org_nesrecomp_kirby_KirbyBridge_nativeSetZoomMode(JNIEnv *env, jclass clazz, jint mode) {
    (void)env; (void)clazz;
    queue_cmd(CMD_SET_ZOOM, (int)mode, NULL);
}

JNIEXPORT jint JNICALL
Java_org_nesrecomp_kirby_KirbyBridge_nativeGetZoomMode(JNIEnv *env, jclass clazz) {
    (void)env; (void)clazz;
    return (jint)runner_get_zoom_mode();
}

JNIEXPORT void JNICALL
Java_org_nesrecomp_kirby_KirbyBridge_nativeSetCrtAspect(JNIEnv *env, jclass clazz, jboolean enabled) {
    (void)env; (void)clazz;
    queue_cmd(CMD_SET_CRT_ASPECT, enabled ? 1 : 0, NULL);
}

JNIEXPORT jboolean JNICALL
Java_org_nesrecomp_kirby_KirbyBridge_nativeGetCrtAspect(JNIEnv *env, jclass clazz) {
    (void)env; (void)clazz;
    return g_nes_config.crt_aspect ? JNI_TRUE : JNI_FALSE;
}

JNIEXPORT void JNICALL
Java_org_nesrecomp_kirby_KirbyBridge_nativeSetOverscanCrop(JNIEnv *env, jclass clazz, jboolean enabled) {
    (void)env; (void)clazz;
    queue_cmd(CMD_SET_OVERSCAN_CROP, enabled ? 1 : 0, NULL);
}

JNIEXPORT jboolean JNICALL
Java_org_nesrecomp_kirby_KirbyBridge_nativeGetOverscanCrop(JNIEnv *env, jclass clazz) {
    (void)env; (void)clazz;
    return g_nes_config.overscan_crop ? JNI_TRUE : JNI_FALSE;
}

JNIEXPORT void JNICALL
Java_org_nesrecomp_kirby_KirbyBridge_nativeSetPalette(JNIEnv *env, jclass clazz, jint kind) {
    (void)env; (void)clazz;
    queue_cmd(CMD_SET_PALETTE, (int)kind, NULL);
}

JNIEXPORT jint JNICALL
Java_org_nesrecomp_kirby_KirbyBridge_nativeGetPalette(JNIEnv *env, jclass clazz) {
    (void)env; (void)clazz;
    return (jint)g_nes_config.palette;
}

JNIEXPORT void JNICALL
Java_org_nesrecomp_kirby_KirbyBridge_nativeSetPillarboxBorder(JNIEnv *env, jclass clazz, jint style) {
    (void)env; (void)clazz;
    queue_cmd(CMD_SET_PILLARBOX_BORDER, (int)style, NULL);
}

JNIEXPORT jint JNICALL
Java_org_nesrecomp_kirby_KirbyBridge_nativeGetPillarboxBorder(JNIEnv *env, jclass clazz) {
    (void)env; (void)clazz;
    return (jint)g_nes_config.pillarbox_border;
}

JNIEXPORT void JNICALL
Java_org_nesrecomp_kirby_KirbyBridge_nativeSetBorderIntensity(JNIEnv *env, jclass clazz, jint pct) {
    (void)env; (void)clazz;
    queue_cmd(CMD_SET_BORDER_INTENSITY, (int)pct, NULL);
}

JNIEXPORT jint JNICALL
Java_org_nesrecomp_kirby_KirbyBridge_nativeGetBorderIntensity(JNIEnv *env, jclass clazz) {
    (void)env; (void)clazz;
    return (jint)g_nes_config.border_intensity;
}

JNIEXPORT void JNICALL
Java_org_nesrecomp_kirby_KirbyBridge_nativeSetIntegerScale(JNIEnv *env, jclass clazz, jboolean enabled) {
    (void)env; (void)clazz;
    queue_cmd(CMD_SET_INTEGER_SCALE, enabled ? 1 : 0, NULL);
}

JNIEXPORT jboolean JNICALL
Java_org_nesrecomp_kirby_KirbyBridge_nativeGetIntegerScale(JNIEnv *env, jclass clazz) {
    (void)env; (void)clazz;
    return g_nes_config.integer_scale ? JNI_TRUE : JNI_FALSE;
}

JNIEXPORT void JNICALL
Java_org_nesrecomp_kirby_KirbyBridge_nativeSetOverclock(JNIEnv *env, jclass clazz, jboolean enabled) {
    (void)env; (void)clazz;
    queue_cmd(CMD_SET_OVERCLOCK, enabled ? 1 : 0, NULL);
}

JNIEXPORT jboolean JNICALL
Java_org_nesrecomp_kirby_KirbyBridge_nativeGetOverclock(JNIEnv *env, jclass clazz) {
    (void)env; (void)clazz;
    return g_nes_config.no_slowdown ? JNI_TRUE : JNI_FALSE;
}

JNIEXPORT void JNICALL
Java_org_nesrecomp_kirby_KirbyBridge_nativeSetWideActors(JNIEnv *env, jclass clazz, jboolean enabled) {
    (void)env; (void)clazz;
    queue_cmd(CMD_SET_WIDE_ACTORS, enabled ? 1 : 0, NULL);
}

JNIEXPORT jboolean JNICALL
Java_org_nesrecomp_kirby_KirbyBridge_nativeGetWideActors(JNIEnv *env, jclass clazz) {
    (void)env; (void)clazz;
    return kirby_wide_actors_is_enabled() ? JNI_TRUE : JNI_FALSE;
}

JNIEXPORT void JNICALL
Java_org_nesrecomp_kirby_KirbyBridge_nativeSetSmoothSprites(JNIEnv *env, jclass clazz, jboolean enabled) {
    (void)env; (void)clazz;
    queue_cmd(CMD_SET_SMOOTH_SPRITES, enabled ? 1 : 0, NULL);
}

JNIEXPORT jboolean JNICALL
Java_org_nesrecomp_kirby_KirbyBridge_nativeGetSmoothSprites(JNIEnv *env, jclass clazz) {
    (void)env; (void)clazz;
    return kirby_sprite_interpolator_is_enabled() ? JNI_TRUE : JNI_FALSE;
}

JNIEXPORT void JNICALL
Java_org_nesrecomp_kirby_KirbyBridge_nativeSetWaterReflections(JNIEnv *env, jclass clazz, jboolean enabled) {
    (void)env; (void)clazz;
    queue_cmd(CMD_SET_WATER_REFLECTIONS, enabled ? 1 : 0, NULL);
}

JNIEXPORT jboolean JNICALL
Java_org_nesrecomp_kirby_KirbyBridge_nativeGetWaterReflections(JNIEnv *env, jclass clazz) {
    (void)env; (void)clazz;
    return kirby_reflections_is_enabled() ? JNI_TRUE : JNI_FALSE;
}

JNIEXPORT void JNICALL
Java_org_nesrecomp_kirby_KirbyBridge_nativeSetUnderwaterTranslucency(JNIEnv *env, jclass clazz, jboolean enabled) {
    (void)env; (void)clazz;
    queue_cmd(CMD_SET_UNDERWATER_TRANSLUCENCY, enabled ? 1 : 0, NULL);
}

JNIEXPORT jboolean JNICALL
Java_org_nesrecomp_kirby_KirbyBridge_nativeGetUnderwaterTranslucency(JNIEnv *env, jclass clazz) {
    (void)env; (void)clazz;
    return kirby_underwater_translucency_is_enabled() ? JNI_TRUE : JNI_FALSE;
}

JNIEXPORT void JNICALL
Java_org_nesrecomp_kirby_KirbyBridge_nativeSetEmissiveLights(JNIEnv *env, jclass clazz, jboolean enabled) {
    (void)env; (void)clazz;
    queue_cmd(CMD_SET_EMISSIVE_LIGHTS, enabled ? 1 : 0, NULL);
}

JNIEXPORT jboolean JNICALL
Java_org_nesrecomp_kirby_KirbyBridge_nativeGetEmissiveLights(JNIEnv *env, jclass clazz) {
    (void)env; (void)clazz;
    return kirby_emissive_lights_is_enabled() ? JNI_TRUE : JNI_FALSE;
}

JNIEXPORT void JNICALL
Java_org_nesrecomp_kirby_KirbyBridge_nativeSetEnvWindCurrents(JNIEnv *env, jclass clazz, jboolean enabled) {
    (void)env; (void)clazz;
    queue_cmd(CMD_SET_ENV_WIND_CURRENTS, enabled ? 1 : 0, NULL);
}

JNIEXPORT jboolean JNICALL
Java_org_nesrecomp_kirby_KirbyBridge_nativeGetEnvWindCurrents(JNIEnv *env, jclass clazz) {
    (void)env; (void)clazz;
    return (g_nes_config.env_effects && kirby_env_effects_get_wind_currents()) ? JNI_TRUE : JNI_FALSE;
}

JNIEXPORT void JNICALL
Java_org_nesrecomp_kirby_KirbyBridge_nativeSetEnvWaterCaustics(JNIEnv *env, jclass clazz, jboolean enabled) {
    (void)env; (void)clazz;
    queue_cmd(CMD_SET_ENV_WATER_CAUSTICS, enabled ? 1 : 0, NULL);
}

JNIEXPORT jboolean JNICALL
Java_org_nesrecomp_kirby_KirbyBridge_nativeGetEnvWaterCaustics(JNIEnv *env, jclass clazz) {
    (void)env; (void)clazz;
    return (g_nes_config.env_effects && kirby_env_effects_get_water_caustics()) ? JNI_TRUE : JNI_FALSE;
}

JNIEXPORT void JNICALL
Java_org_nesrecomp_kirby_KirbyBridge_nativeSetEnvSnowfall(JNIEnv *env, jclass clazz, jboolean enabled) {
    (void)env; (void)clazz;
    queue_cmd(CMD_SET_ENV_SNOWFALL, enabled ? 1 : 0, NULL);
}

JNIEXPORT jboolean JNICALL
Java_org_nesrecomp_kirby_KirbyBridge_nativeGetEnvSnowfall(JNIEnv *env, jclass clazz) {
    (void)env; (void)clazz;
    return (g_nes_config.env_effects && kirby_env_effects_get_snowfall()) ? JNI_TRUE : JNI_FALSE;
}

JNIEXPORT void JNICALL
Java_org_nesrecomp_kirby_KirbyBridge_nativeSetEnvIceAurora(JNIEnv *env, jclass clazz, jboolean enabled) {
    (void)env; (void)clazz;
    queue_cmd(CMD_SET_ENV_ICE_AURORA, enabled ? 1 : 0, NULL);
}

JNIEXPORT jboolean JNICALL
Java_org_nesrecomp_kirby_KirbyBridge_nativeGetEnvIceAurora(JNIEnv *env, jclass clazz) {
    (void)env; (void)clazz;
    return (g_nes_config.env_effects && kirby_env_effects_get_ice_aurora()) ? JNI_TRUE : JNI_FALSE;
}

JNIEXPORT void JNICALL
Java_org_nesrecomp_kirby_KirbyBridge_nativeSetEnvStarfield(JNIEnv *env, jclass clazz, jboolean enabled) {
    (void)env; (void)clazz;
    queue_cmd(CMD_SET_ENV_STARFIELD, enabled ? 1 : 0, NULL);
}

JNIEXPORT jboolean JNICALL
Java_org_nesrecomp_kirby_KirbyBridge_nativeGetEnvStarfield(JNIEnv *env, jclass clazz) {
    (void)env; (void)clazz;
    return (g_nes_config.env_effects && kirby_env_effects_get_starfield()) ? JNI_TRUE : JNI_FALSE;
}

JNIEXPORT void JNICALL
Java_org_nesrecomp_kirby_KirbyBridge_nativeSetAbilityColors(JNIEnv *env, jclass clazz, jint mode) {
    (void)env; (void)clazz;
    queue_cmd(CMD_SET_ABILITY_COLORS, (int)mode, NULL);
}

JNIEXPORT jint JNICALL
Java_org_nesrecomp_kirby_KirbyBridge_nativeGetAbilityColors(JNIEnv *env, jclass clazz) {
    (void)env; (void)clazz;
    return (jint)kirby_ability_colors_get_mode();
}

JNIEXPORT void JNICALL
Java_org_nesrecomp_kirby_KirbyBridge_nativeSetAnimatedStars(JNIEnv *env, jclass clazz, jboolean enabled) {
    (void)env; (void)clazz;
    queue_cmd(CMD_SET_ANIMATED_STARS, enabled ? 1 : 0, NULL);
}

JNIEXPORT jboolean JNICALL
Java_org_nesrecomp_kirby_KirbyBridge_nativeGetAnimatedStars(JNIEnv *env, jclass clazz) {
    (void)env; (void)clazz;
    return kirby_animated_stars_is_enabled() ? JNI_TRUE : JNI_FALSE;
}

JNIEXPORT void JNICALL
Java_org_nesrecomp_kirby_KirbyBridge_nativeSetCleanScrolling(JNIEnv *env, jclass clazz, jboolean enabled) {
    (void)env; (void)clazz;
    queue_cmd(CMD_SET_CLEAN_SCROLLING, enabled ? 1 : 0, NULL);
}

JNIEXPORT jboolean JNICALL
Java_org_nesrecomp_kirby_KirbyBridge_nativeGetCleanScrolling(JNIEnv *env, jclass clazz) {
    (void)env; (void)clazz;
    return kirby_clean_scrolling_is_enabled() ? JNI_TRUE : JNI_FALSE;
}

JNIEXPORT void JNICALL
Java_org_nesrecomp_kirby_KirbyBridge_nativeSetExpandHud(JNIEnv *env, jclass clazz, jboolean enabled) {
    (void)env; (void)clazz;
    queue_cmd(CMD_SET_EXPAND_HUD, enabled ? 1 : 0, NULL);
}

JNIEXPORT jboolean JNICALL
Java_org_nesrecomp_kirby_KirbyBridge_nativeGetExpandHud(JNIEnv *env, jclass clazz) {
    (void)env; (void)clazz;
    return kirby_widescreen_is_expand_hud() ? JNI_TRUE : JNI_FALSE;
}

JNIEXPORT void JNICALL
Java_org_nesrecomp_kirby_KirbyBridge_nativeSetMarginStyle(JNIEnv *env, jclass clazz, jint style) {
    (void)env; (void)clazz;
    queue_cmd(CMD_SET_MARGIN_STYLE, (int)style, NULL);
}

JNIEXPORT jint JNICALL
Java_org_nesrecomp_kirby_KirbyBridge_nativeGetMarginStyle(JNIEnv *env, jclass clazz) {
    (void)env; (void)clazz;
    return (jint)kirby_widescreen_get_oob_style();
}

JNIEXPORT void JNICALL
Java_org_nesrecomp_kirby_KirbyBridge_nativeSetLinearFilter(JNIEnv *env, jclass clazz, jboolean enabled) {
    (void)env; (void)clazz;
    queue_cmd(CMD_SET_LINEAR_FILTER, enabled ? 1 : 0, NULL);
}

JNIEXPORT jboolean JNICALL
Java_org_nesrecomp_kirby_KirbyBridge_nativeGetLinearFilter(JNIEnv *env, jclass clazz) {
    (void)env; (void)clazz;
    return g_nes_config.linear_filter ? JNI_TRUE : JNI_FALSE;
}

JNIEXPORT void JNICALL
Java_org_nesrecomp_kirby_KirbyBridge_nativeSetVolume(JNIEnv *env, jclass clazz, jint volumePct) {
    (void)env; (void)clazz;
    queue_cmd(CMD_SET_VOLUME, (int)volumePct, NULL);
}

JNIEXPORT jint JNICALL
Java_org_nesrecomp_kirby_KirbyBridge_nativeGetVolume(JNIEnv *env, jclass clazz) {
    (void)env; (void)clazz;
    return (jint)g_nes_config.volume;
}

JNIEXPORT void JNICALL
Java_org_nesrecomp_kirby_KirbyBridge_nativeSetStereoSfx(JNIEnv *env, jclass clazz, jboolean enabled) {
    (void)env; (void)clazz;
    queue_cmd(CMD_SET_STEREO_SFX, enabled ? 1 : 0, NULL);
}

JNIEXPORT jboolean JNICALL
Java_org_nesrecomp_kirby_KirbyBridge_nativeGetStereoSfx(JNIEnv *env, jclass clazz) {
    (void)env; (void)clazz;
    return kirby_spatial_sfx_is_enabled() ? JNI_TRUE : JNI_FALSE;
}

JNIEXPORT void JNICALL
Java_org_nesrecomp_kirby_KirbyBridge_nativeSetStereoSfxWidth(JNIEnv *env, jclass clazz, jint widthPct) {
    (void)env; (void)clazz;
    queue_cmd(CMD_SET_STEREO_SFX_WIDTH, (int)widthPct, NULL);
}

JNIEXPORT jint JNICALL
Java_org_nesrecomp_kirby_KirbyBridge_nativeGetStereoSfxWidth(JNIEnv *env, jclass clazz) {
    (void)env; (void)clazz;
    return (jint)kirby_spatial_sfx_get_width();
}

JNIEXPORT void JNICALL
Java_org_nesrecomp_kirby_KirbyBridge_nativeSetJumpBuffer(JNIEnv *env, jclass clazz, jint frames) {
    (void)env; (void)clazz;
    queue_cmd(CMD_SET_JUMP_BUFFER, (int)frames, NULL);
}

JNIEXPORT jint JNICALL
Java_org_nesrecomp_kirby_KirbyBridge_nativeGetJumpBuffer(JNIEnv *env, jclass clazz) {
    (void)env; (void)clazz;
    return (jint)kirby_jump_assist_get_jump_buffer_frames();
}

JNIEXPORT void JNICALL
Java_org_nesrecomp_kirby_KirbyBridge_nativeSetCoyoteTime(JNIEnv *env, jclass clazz, jint frames) {
    (void)env; (void)clazz;
    queue_cmd(CMD_SET_COYOTE_TIME, (int)frames, NULL);
}

JNIEXPORT jint JNICALL
Java_org_nesrecomp_kirby_KirbyBridge_nativeGetCoyoteTime(JNIEnv *env, jclass clazz) {
    (void)env; (void)clazz;
    return (jint)kirby_jump_assist_get_coyote_time_frames();
}

JNIEXPORT void JNICALL
Java_org_nesrecomp_kirby_KirbyBridge_nativeSetHoverButton(JNIEnv *env, jclass clazz, jint mode) {
    (void)env; (void)clazz;
    queue_cmd(CMD_SET_HOVER_BUTTON, (int)mode, NULL);
}

JNIEXPORT jint JNICALL
Java_org_nesrecomp_kirby_KirbyBridge_nativeGetHoverButton(JNIEnv *env, jclass clazz) {
    (void)env; (void)clazz;
    return (jint)kirby_jump_assist_get_hover_button_mode();
}

JNIEXPORT void JNICALL
Java_org_nesrecomp_kirby_KirbyBridge_nativeSetKeepAbilityOnHit(JNIEnv *env, jclass clazz, jint mode) {
    (void)env; (void)clazz;
    queue_cmd(CMD_SET_KEEP_ABILITY_ON_HIT, (int)mode, NULL);
}

JNIEXPORT jint JNICALL
Java_org_nesrecomp_kirby_KirbyBridge_nativeGetKeepAbilityOnHit(JNIEnv *env, jclass clazz) {
    (void)env; (void)clazz;
    return (jint)kirby_ability_retention_get_mode();
}

JNIEXPORT jboolean JNICALL
Java_org_nesrecomp_kirby_KirbyBridge_nativeHasSavestate(JNIEnv *env, jclass clazz, jint slot) {
    (void)env; (void)clazz;
    if (slot < 1 || slot > 4) return JNI_FALSE;
    char path[1100];
    runner_savestate_slot_path((int)slot, path, sizeof(path));
    FILE *f = fopen(path, "rb");
    if (!f) return JNI_FALSE;
    if (fseek(f, 0, SEEK_END) != 0) {
        fclose(f);
        return JNI_FALSE;
    }
    long sz = ftell(f);
    fclose(f);
    return (sz > 0) ? JNI_TRUE : JNI_FALSE;
}

JNIEXPORT jboolean JNICALL
Java_org_nesrecomp_kirby_KirbyBridge_nativeSavestate(JNIEnv *env, jclass clazz, jint slot, jboolean isSave) {
    (void)env; (void)clazz;
    if (slot < 1 || slot > 4) return JNI_FALSE;
    queue_cmd(isSave ? CMD_SAVESTATE_SAVE : CMD_SAVESTATE_LOAD, (int)slot, NULL);
    return JNI_TRUE;
}

JNIEXPORT jboolean JNICALL
Java_org_nesrecomp_kirby_KirbyBridge_nativeCanUndoSavestate(JNIEnv *env, jclass clazz) {
    (void)env; (void)clazz;
    return runner_savestate_can_undo() ? JNI_TRUE : JNI_FALSE;
}

JNIEXPORT jboolean JNICALL
Java_org_nesrecomp_kirby_KirbyBridge_nativeUndoSavestate(JNIEnv *env, jclass clazz) {
    (void)env; (void)clazz;
    if (!runner_savestate_can_undo()) return JNI_FALSE;
    queue_cmd(CMD_SAVESTATE_UNDO, 0, NULL);
    return JNI_TRUE;
}

JNIEXPORT jboolean JNICALL
Java_org_nesrecomp_kirby_KirbyBridge_nativeImportSrm(JNIEnv *env, jclass clazz, jstring srmPath) {
    (void)clazz;
    if (!srmPath) return JNI_FALSE;
    const char *path = (*env)->GetStringUTFChars(env, srmPath, NULL);
    if (!path) return JNI_FALSE;
    queue_cmd(CMD_IMPORT_SRM, 0, path);
    (*env)->ReleaseStringUTFChars(env, srmPath, path);
    return JNI_TRUE;
}

JNIEXPORT void JNICALL
Java_org_nesrecomp_kirby_KirbyBridge_nativeFlushSram(JNIEnv *env, jclass clazz) {
    (void)env; (void)clazz;
    queue_cmd(CMD_FLUSH_SRAM, 0, NULL);
}

JNIEXPORT jstring JNICALL
Java_org_nesrecomp_kirby_KirbyBridge_nativeGetSramPath(JNIEnv *env, jclass clazz) {
    (void)clazz;
    const char *p = save_ram_path();
    if (!p) return NULL;
    return (*env)->NewStringUTF(env, p);
}

JNIEXPORT jboolean JNICALL
Java_org_nesrecomp_kirby_KirbyBridge_nativeVerifyRomCrc32(JNIEnv *env, jclass clazz, jstring romPath) {
    (void)clazz;
    if (!romPath) return JNI_FALSE;
    const char *path = (*env)->GetStringUTFChars(env, romPath, NULL);
    if (!path) return JNI_FALSE;

    FILE *f = fopen(path, "rb");
    if (!f) {
        (*env)->ReleaseStringUTFChars(env, romPath, path);
        return JNI_FALSE;
    }
    fseek(f, 0, SEEK_END);
    long sz = ftell(f);
    rewind(f);

    if (sz <= 16) {
        fclose(f);
        (*env)->ReleaseStringUTFChars(env, romPath, path);
        return JNI_FALSE;
    }

    uint8_t *data = (uint8_t *)malloc((size_t)sz);
    if (!data) {
        fclose(f);
        (*env)->ReleaseStringUTFChars(env, romPath, path);
        return JNI_FALSE;
    }

    size_t rd = fread(data, 1, (size_t)sz, f);
    fclose(f);

    uint32_t crc = 0;
    if (rd > 16) {
        crc = crc32_compute(data + 16, rd - 16);
    }
    free(data);
    (*env)->ReleaseStringUTFChars(env, romPath, path);

    /* Match compiled ROM revision: PRG0 (0xD7794AFC) or Rev 1 (0x5ED6F221) */
    extern uint32_t game_get_expected_crc32(void);
    return (crc == game_get_expected_crc32()) ? JNI_TRUE : JNI_FALSE;
}

JNIEXPORT void JNICALL
Java_org_nesrecomp_kirby_KirbyBridge_nativeRequestQuit(JNIEnv *env, jclass clazz) {
    (void)env; (void)clazz;
    kirby_android_request_quit();
}

