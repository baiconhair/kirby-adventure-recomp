#include "crc32.h"
/*
 * extras.c — Kirby's Adventure (USA) runner hooks
 * Implements game_extras.h for NESRecomp runner.
 */
#include "game_extras.h"
#include "nes_runtime.h"
#include "nes_video.h"
#include "pillarbox_border.h"
#include "color_lut.h"
#include "mapper.h"
#include "config.h"
#include "overlay_menu.h"
#include "apu.h"
#include "savestate.h"
#include "keybinds.h"
#include "kirby_spatial_sfx.h"
#include "kirby_jump_assist.h"
#include "kirby_ability_retention.h"
#include "kirby_room_state.h"
#include <SDL.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifdef _WIN32
#  define strcasecmp _stricmp
#endif

/* Forward declarations of generated recompiled vectors */
void func_RESET(void);
void func_NMI(void);
uint8_t runtime_get_ppu_fine_x(void);
uint16_t runtime_get_ppu_t(void);

const char *g_rom_path_for_extras = NULL;
int         g_watchdog_triggered  = 0;
uint32_t    g_watchdog_frame      = 0;
const char *g_watchdog_stack_dump = "";

/* ---- Lag-frame reporter state ---- */
static int      s_lag_report_enabled = 0;
static char     s_lag_report_path[512] = "";
static uint64_t s_lag_total_frames = 0;
static uint64_t s_lag_frames_total = 0;
static uint64_t s_lag_isolated_frames = 0;
static uint64_t s_lag_isolated_runs = 0;
static uint64_t s_lag_long_run_frames = 0;
static uint64_t s_lag_long_runs = 0;
static uint32_t s_current_lag_streak = 0;

#define MAX_TRACKED_ISOLATED 512
static uint64_t s_isolated_lag_frame_numbers[MAX_TRACKED_ISOLATED];
static size_t   s_isolated_lag_frame_count = 0;

static void lag_report_finish(void) {
    if (!s_lag_report_enabled) return;
    s_lag_report_enabled = 0; /* run only once */

    if (s_current_lag_streak > 0) {
        if (s_current_lag_streak <= 3) {
            s_lag_isolated_frames += s_current_lag_streak;
            s_lag_isolated_runs++;
            for (uint32_t i = s_current_lag_streak; i > 0; i--) {
                if (s_isolated_lag_frame_count < MAX_TRACKED_ISOLATED) {
                    s_isolated_lag_frame_numbers[s_isolated_lag_frame_count++] = s_lag_total_frames - i;
                }
            }
        } else {
            s_lag_long_run_frames += s_current_lag_streak;
            s_lag_long_runs++;
        }
        s_current_lag_streak = 0;
    }

    FILE *out = stdout;
    int is_file = (s_lag_report_path[0] && strcmp(s_lag_report_path, "-") != 0 && strcmp(s_lag_report_path, "stdout") != 0);
    if (is_file) {
        out = fopen(s_lag_report_path, "w");
        if (!out) {
            fprintf(stderr, "[LagReport] Cannot open %s for writing\n", s_lag_report_path);
            out = stdout;
        }
    }

    fprintf(out, "{\n");
    fprintf(out, "  \"total_frames\": %llu,\n", (unsigned long long)s_lag_total_frames);
    fprintf(out, "  \"lag_frames_total\": %llu,\n", (unsigned long long)s_lag_frames_total);
    fprintf(out, "  \"isolated_lag_frames\": %llu,\n", (unsigned long long)s_lag_isolated_frames);
    fprintf(out, "  \"isolated_runs\": %llu,\n", (unsigned long long)s_lag_isolated_runs);
    fprintf(out, "  \"long_run_lag_frames\": %llu,\n", (unsigned long long)s_lag_long_run_frames);
    fprintf(out, "  \"long_runs\": %llu,\n", (unsigned long long)s_lag_long_runs);
    fprintf(out, "  \"overclock_used_cycles\": %llu,\n", (unsigned long long)runtime_get_overclock_used());
    fprintf(out, "  \"overclock_pct\": %d,\n", runtime_get_overclock_pct());
    fprintf(out, "  \"apu_samples_pushed\": %llu,\n", (unsigned long long)apu_get_samples_pushed());
    fprintf(out, "  \"isolated_lag_frame_numbers\": [");
    for (size_t i = 0; i < s_isolated_lag_frame_count; i++) {
        fprintf(out, "%s%llu", i > 0 ? ", " : "", (unsigned long long)s_isolated_lag_frame_numbers[i]);
    }
    fprintf(out, "]\n");
    fprintf(out, "}\n");

    if (is_file && out != stdout) fclose(out);
}

uint32_t game_get_expected_crc32(void) {
    /* CRC32 of PRG + CHR data (16-byte iNES header excluded) */
#ifdef KIRBY_ROM_REV1
    return 0x5ED6F221u;
#else
    return 0xD7794AFCu;
#endif
}

const char *game_get_name(void) {
#ifdef KIRBY_ROM_REV1
    return "Kirby's Adventure (USA) (Rev 1)";
#else
    return "Kirby's Adventure (USA)";
#endif
}

#include "kirby_column_oracle.h"
#include "kirby_widescreen_renderer.h"
#include "kirby_sprite_interpolator.h"
#include "kirby_reflections.h"
#include "kirby_emissive_lights.h"
#include "kirby_env_effects.h"
#include "kirby_ability_colors.h"
#include "kirby_animated_stars.h"
#include "kirby_wide_actors.h"
#include "nes_video.h"

#if !defined(NESRECOMP_HEADLESS) || !NESRECOMP_HEADLESS
enum {
    KIRBY_HK_MARGIN_STYLE = 0,
    KIRBY_HK_EXPAND_HUD,
    KIRBY_HK_EMISSIVE_LIGHTS,
    KIRBY_HK_PILLARBOX_BORDER,
    KIRBY_HK_ABILITY_COLORS,
    KIRBY_HK_COUNT
};

static const NesGameHotkeyDef s_kirby_hotkeys[KIRBY_HK_COUNT] = {
    { "margin_style",     "Cycle widescreen out-of-bounds margin style", SDL_SCANCODE_M, NES_HK_MOD_NONE },
    { "expand_hud",       "Toggle widescreen lateral HUD expansion",     SDL_SCANCODE_H, NES_HK_MOD_NONE },
    { "emissive_lights",  "Toggle diegetic 8-bit emissive lighting",     SDL_SCANCODE_L, NES_HK_MOD_NONE },
    { "pillarbox_border", "Cycle procedural pillarbox border style",     SDL_SCANCODE_B, NES_HK_MOD_NONE },
    { "ability_colors",   "Cycle Kirby copy ability color mode",         SDL_SCANCODE_C, NES_HK_MOD_NONE },
};
static Uint8 s_prev_hotkey_down[KIRBY_HK_COUNT] = {0};

static const char *kirby_margin_toast_label(int style) {
    switch (style) {
    case KIRBY_OOB_STYLE_OFF:        return "Off";
    case KIRBY_OOB_STYLE_FADE:       return "Fade";
    case KIRBY_OOB_STYLE_BORDER:     return "Border";
    case KIRBY_OOB_STYLE_DESAT_TINT: return "Mist";
    case KIRBY_OOB_STYLE_RAW:        return "Raw";
    default:                         return "Unknown";
    }
}

static const char *kirby_border_toast_label(int style) {
    switch (style) {
    case PILLARBOX_BORDER_OFF:      return "Off";
    case PILLARBOX_BORDER_BLUR:     return "Blur";
    case PILLARBOX_BORDER_GRADIENT: return "Color Match";
    case PILLARBOX_BORDER_BEZEL:    return "Bezel";
    default:                        return "Unknown";
    }
}
#endif

static int s_test_column_oracle = 0;
static int s_test_determinism = 0;
static uint32_t s_sim_state_crc = 0x811C9DC5u;
static uint32_t s_last_sim_crc = 0;
static uint64_t s_sim_checked_frames = 0;
static uint64_t s_sim_serialize_errors = 0;
static size_t   s_sim_last_image_bytes = 0;
static uint8_t  s_det_ss_buf[32768];
static uint8_t  s_det_sub_buf[4096];

static void determinism_check_frame(uint64_t frame_count) {
    (void)frame_count;
    if (!s_test_determinism) return;

    size_t need = 0;
    size_t ss_len = savestate_serialize_ex(s_det_ss_buf, sizeof(s_det_ss_buf), &need);
    if (ss_len == 0) {
        s_sim_serialize_errors++;
        return;
    }
    s_sim_last_image_bytes = ss_len;

    uint32_t frame_state_crc = crc32_compute(s_det_ss_buf, ss_len);

    size_t wa_len = kirby_wide_actors_get_state_blob(s_det_sub_buf, sizeof(s_det_sub_buf));
    if (wa_len > 0) {
        uint32_t pair[2] = { frame_state_crc, crc32_compute(s_det_sub_buf, wa_len) };
        frame_state_crc = crc32_compute((const uint8_t *)pair, sizeof(pair));
    }

    size_t ja_len = kirby_jump_assist_get_state_blob(s_det_sub_buf, sizeof(s_det_sub_buf));
    if (ja_len > 0) {
        uint32_t pair[2] = { frame_state_crc, crc32_compute(s_det_sub_buf, ja_len) };
        frame_state_crc = crc32_compute((const uint8_t *)pair, sizeof(pair));
    }

    size_t ar_len = kirby_ability_retention_get_state_blob(s_det_sub_buf, sizeof(s_det_sub_buf));
    if (ar_len > 0) {
        uint32_t pair[2] = { frame_state_crc, crc32_compute(s_det_sub_buf, ar_len) };
        frame_state_crc = crc32_compute((const uint8_t *)pair, sizeof(pair));
    }

    s_last_sim_crc = frame_state_crc;
    uint32_t acc_pair[2] = { s_sim_state_crc, frame_state_crc };
    s_sim_state_crc = crc32_compute((const uint8_t *)acc_pair, sizeof(acc_pair));
    s_sim_checked_frames++;
}

static void determinism_summary(void) {
    if (!s_test_determinism || (s_sim_checked_frames == 0 && s_sim_serialize_errors == 0)) return;
    printf("\n=== SIMULATION DETERMINISM SUMMARY ===\n");
    printf("Tested Frames:         %llu\n", (unsigned long long)s_sim_checked_frames);
    printf("State Snapshot Bytes:  %zu\n", s_sim_last_image_bytes);
    printf("State Snapshot Errors: %llu\n", (unsigned long long)s_sim_serialize_errors);
    printf("Final Frame State CRC: %08X\n", s_last_sim_crc);
    printf("Cumulative State CRC:  %08X\n", s_sim_state_crc);
    printf("WideActors:            %s\n", kirby_wide_actors_is_enabled() ? "ENABLED" : "DISABLED");
    kirby_wide_actors_report_telemetry();
    printf("======================================\n\n");
}

static int parse_bool_str(const char *v, int default_val) {
    if (!v || !*v) return default_val;
    if (strcasecmp(v, "true") == 0 || strcasecmp(v, "yes") == 0 ||
        strcasecmp(v, "on") == 0 || strcmp(v, "1") == 0) {
        return 1;
    }
    if (strcasecmp(v, "false") == 0 || strcasecmp(v, "no") == 0 ||
        strcasecmp(v, "off") == 0 || strcmp(v, "0") == 0) {
        return 0;
    }
    return atoi(v) ? 1 : 0;
}

static int parse_frames_str(const char *v, int default_enabled_frames) {
    if (!v || !*v) return default_enabled_frames;
    if (strcasecmp(v, "true") == 0 || strcasecmp(v, "yes") == 0 ||
        strcasecmp(v, "on") == 0) {
        return default_enabled_frames;
    }
    if (strcasecmp(v, "false") == 0 || strcasecmp(v, "no") == 0 ||
        strcasecmp(v, "off") == 0) {
        return 0;
    }
    int n = atoi(v);
    if (n < 0) n = 0;
    if (n > 15) n = 15;
    return n;
}

static void read_config_enhancements(int *smooth_out, int *wide_actors_out, int *clean_scrolling_out,
                                     int *expand_hud_out, int *margin_style_out, int *reflections_out,
                                     int *underwater_translucency_out, int *emissive_lights_out,
                                     int *env_effects_out,
                                     int *ability_colors_out, int *animated_stars_out,
                                     int *jump_buffer_out, int *coyote_time_out, int *hover_button_out,
                                     int *keep_ability_out) {
    const char *path = config_path();
    FILE *f = path ? fopen(path, "r") : NULL;
    if (!f && !getenv("RECOMPLAUNCHER_DATA")) f = fopen("config.ini", "r");
    if (!f) return;
    char line[256];
    int in_enhancements = 0;
    while (fgets(line, sizeof(line), f)) {
        char *p = line;
        while (*p == ' ' || *p == '\t') p++;
        if (*p == '#' || *p == ';' || *p == '\0' || *p == '\r' || *p == '\n') continue;
        if (*p == '[') {
            in_enhancements = (strncmp(p, "[Enhancements]", 14) == 0 || strncmp(p, "[Audio]", 7) == 0);
            continue;
        }
        if (in_enhancements) {
            char *eq = strchr(p, '=');
            if (eq) {
                *eq = '\0';
                char *k = p;
                char *v = eq + 1;
                while (*v == ' ' || *v == '\t') v++;
                size_t klen = strlen(k);
                while (klen > 0 && (k[klen - 1] == ' ' || k[klen - 1] == '\t')) k[--klen] = '\0';
                size_t vlen = strlen(v);
                while (vlen > 0 && (v[vlen - 1] == ' ' || v[vlen - 1] == '\t' || v[vlen - 1] == '\r' || v[vlen - 1] == '\n')) v[--vlen] = '\0';
                int val = parse_bool_str(v, 0);
                if (strcmp(k, "SmoothSprites") == 0 && smooth_out) {
                    *smooth_out = val;
                } else if (strcmp(k, "WideActors") == 0 && wide_actors_out) {
                    *wide_actors_out = val;
                } else if (strcmp(k, "CleanScrolling") == 0 && clean_scrolling_out) {
                    *clean_scrolling_out = val;
                } else if (strcmp(k, "ExpandHud") == 0 && expand_hud_out) {
                    *expand_hud_out = val;
                } else if (strcmp(k, "MarginStyle") == 0 && margin_style_out) {
                    int parsed = 0;
                    if (kirby_widescreen_parse_oob_style(v, &parsed)) {
                        *margin_style_out = parsed;
                    }
                } else if ((strcmp(k, "WaterReflections") == 0 || strcmp(k, "Reflections") == 0) && reflections_out) {
                    *reflections_out = val;
                } else if ((strcmp(k, "UnderwaterTranslucency") == 0 || strcmp(k, "WaterTransparency") == 0) && underwater_translucency_out) {
                    *underwater_translucency_out = val;
                } else if (strcmp(k, "EmissiveLights") == 0 && emissive_lights_out) {
                    *emissive_lights_out = val;
                } else if ((strcasecmp(k, "EnvEffects") == 0 || strcasecmp(k, "EnvironmentalEffects") == 0) && env_effects_out) {
                    *env_effects_out = val;
                } else if ((strcasecmp(k, "AbilityColors") == 0 || strcasecmp(k, "KirbyAbilityColors") == 0) && ability_colors_out) {
                    int parsed = 0;
                    if (kirby_ability_colors_parse_mode(v, &parsed)) {
                        *ability_colors_out = parsed;
                    }
                } else if (strcmp(k, "AnimatedStars") == 0 && animated_stars_out) {
                    *animated_stars_out = val;
                } else if (strcmp(k, "FastApu") == 0) {
                    apu_set_fast_mode(val != 0);
                } else if ((strcasecmp(k, "JumpBuffer") == 0 || strcasecmp(k, "jump_buffer") == 0) && jump_buffer_out) {
                    *jump_buffer_out = parse_frames_str(v, 6);
                } else if ((strcasecmp(k, "CoyoteTime") == 0 || strcasecmp(k, "coyote_time") == 0) && coyote_time_out) {
                    *coyote_time_out = parse_frames_str(v, 6);
                } else if ((strcasecmp(k, "HoverButton") == 0 || strcasecmp(k, "hover_button") == 0) && hover_button_out) {
                    *hover_button_out = kirby_jump_assist_parse_hover_button_mode(v, *hover_button_out);
                } else if ((strcasecmp(k, "KeepAbilityOnHit") == 0 || strcasecmp(k, "keep_ability_on_hit") == 0) && keep_ability_out) {
                    int parsed = 0;
                    if (kirby_ability_retention_parse_mode(v, &parsed)) {
                        *keep_ability_out = parsed;
                    }
                }
            }
        }
    }
    fclose(f);
}

static int s_cli_reflections_set = 0;
static int s_cli_underwater_translucency_set = 0;
static int s_cli_emissive_lights_set = 0;
static int s_cli_env_effects_set = 0;
static int s_cli_env_wind_currents_set = 0;
static int s_cli_env_water_caustics_set = 0;
static int s_cli_env_snowfall_set = 0;
static int s_cli_env_ice_aurora_set = 0;
static int s_cli_env_starfield_set = 0;
static int s_cli_ability_colors_set = 0;
static int s_cli_animated_stars_set = 0;
static int s_cli_smooth_sprites_set = 0;
static int s_cli_widescreen_set = 0;
static int s_cli_crt_aspect_set = 0;
static int s_cli_overscan_crop_set = 0;
static int s_cli_palette_set = 0;
static int s_cli_pillarbox_border_set = 0;
static int s_cli_border_intensity_set = 0;
static int s_cli_wide_actors_set = 0;
static int s_cli_clean_scrolling_set = 0;
static int s_cli_expand_hud_set = 0;
static int s_cli_margin_style_set = 0;
static int s_cli_stereo_sfx_set = 0;
static int s_cli_stereo_sfx_width_set = 0;
static int s_cli_jump_buffer_set = 0;
static int s_cli_coyote_time_set = 0;
static int s_cli_hover_button_set = 0;
static int s_cli_keep_ability_set = 0;

static void on_kirby_session_reset(void *user) {
    (void)user;
    kirby_ability_colors_reset_masks();
    kirby_spatial_sfx_reset();
    kirby_sprite_interpolator_init();
    kirby_env_effects_init();
    kirby_reflections_init();
    kirby_emissive_lights_init();
    kirby_animated_stars_init();
    kirby_ability_retention_reset_state();
}

void game_on_init(void) {
    kirby_reflections_init();
    kirby_emissive_lights_init();
    kirby_env_effects_init();
    kirby_ability_colors_init();
    kirby_animated_stars_init();
    kirby_widescreen_init();
    kirby_sprite_interpolator_init();
    kirby_wide_actors_init();
    kirby_spatial_sfx_reset();
    kirby_jump_assist_init();
    kirby_ability_retention_init();
    runtime_set_session_reset_hook(on_kirby_session_reset, NULL);

    int cfg_smooth = g_nes_config.smooth_sprites;
    int cfg_wide_actors = g_nes_config.wide_actors;
    int cfg_clean_scrolling = g_nes_config.clean_scrolling;
    int cfg_expand_hud = g_nes_config.expand_hud;
    int cfg_margin_style = g_nes_config.margin_style;
    int cfg_reflections = g_nes_config.reflections;
    int cfg_underwater_translucency = g_nes_config.underwater_translucency;
    int cfg_emissive_lights = g_nes_config.emissive_lights;
    int cfg_env_effects = g_nes_config.env_effects;
    int cfg_ability_colors = g_nes_config.ability_colors;
    int cfg_animated_stars = g_nes_config.animated_stars;
    int cfg_jump_buffer = g_nes_config.jump_buffer_frames;
    int cfg_coyote_time = g_nes_config.coyote_time_frames;
    int cfg_hover_button = g_nes_config.hover_button_mode;
    int cfg_keep_ability = g_nes_config.keep_ability_on_hit;
    read_config_enhancements(&cfg_smooth, &cfg_wide_actors, &cfg_clean_scrolling,
                             &cfg_expand_hud, &cfg_margin_style, &cfg_reflections,
                             &cfg_underwater_translucency, &cfg_emissive_lights,
                             &cfg_env_effects,
                             &cfg_ability_colors, &cfg_animated_stars,
                             &cfg_jump_buffer, &cfg_coyote_time, &cfg_hover_button,
                             &cfg_keep_ability);

    if (!s_cli_reflections_set) {
        const char *refl_env = getenv("NESRECOMP_WATER_REFLECTIONS");
        if (!refl_env || !*refl_env) {
            refl_env = getenv("NESRECOMP_REFLECTIONS");
        }
        int v = (refl_env && *refl_env) ? parse_bool_str(refl_env, cfg_reflections) : cfg_reflections;
        kirby_reflections_set_enabled(v);
        g_nes_config.reflections = v ? 1 : 0;
    }

    if (!s_cli_underwater_translucency_set) {
        const char *ut_env = getenv("NESRECOMP_UNDERWATER_TRANSLUCENCY");
        if (!ut_env || !*ut_env) {
            ut_env = getenv("NESRECOMP_WATER_TRANSPARENCY");
        }
        int v = (ut_env && *ut_env) ? parse_bool_str(ut_env, cfg_underwater_translucency) : cfg_underwater_translucency;
        kirby_underwater_translucency_set_enabled(v);
        g_nes_config.underwater_translucency = v ? 1 : 0;
    }

    if (!s_cli_emissive_lights_set) {
        const char *el_env = getenv("NESRECOMP_EMISSIVE_LIGHTS");
        int v = (el_env && *el_env) ? parse_bool_str(el_env, cfg_emissive_lights) : cfg_emissive_lights;
        kirby_emissive_lights_set_enabled(v);
        g_nes_config.emissive_lights = v ? 1 : 0;
    }

    if (!s_cli_env_effects_set) {
        const char *ee_env = getenv("NESRECOMP_ENV_EFFECTS");
        int v = (ee_env && *ee_env) ? parse_bool_str(ee_env, cfg_env_effects) : cfg_env_effects;
        kirby_env_effects_set_enabled(v);
        g_nes_config.env_effects = v ? 1 : 0;
    }
    if (!s_cli_env_wind_currents_set) {
        const char *e = getenv("NESRECOMP_ENV_WIND_CURRENTS");
        int v = (e && *e) ? parse_bool_str(e, g_nes_config.env_wind_currents) : g_nes_config.env_wind_currents;
        kirby_env_effects_set_wind_currents(v);
        g_nes_config.env_wind_currents = v ? 1 : 0;
    }
    if (!s_cli_env_water_caustics_set) {
        const char *e = getenv("NESRECOMP_ENV_WATER_CAUSTICS");
        int v = (e && *e) ? parse_bool_str(e, g_nes_config.env_water_caustics) : g_nes_config.env_water_caustics;
        kirby_env_effects_set_water_caustics(v);
        g_nes_config.env_water_caustics = v ? 1 : 0;
    }
    if (!s_cli_env_snowfall_set) {
        const char *e = getenv("NESRECOMP_ENV_SNOWFALL");
        int v = (e && *e) ? parse_bool_str(e, g_nes_config.env_snowfall) : g_nes_config.env_snowfall;
        kirby_env_effects_set_snowfall(v);
        g_nes_config.env_snowfall = v ? 1 : 0;
    }
    if (!s_cli_env_ice_aurora_set) {
        const char *e = getenv("NESRECOMP_ENV_ICE_AURORA");
        int v = (e && *e) ? parse_bool_str(e, g_nes_config.env_ice_aurora) : g_nes_config.env_ice_aurora;
        kirby_env_effects_set_ice_aurora(v);
        g_nes_config.env_ice_aurora = v ? 1 : 0;
    }
    if (!s_cli_env_starfield_set) {
        const char *e = getenv("NESRECOMP_ENV_STARFIELD");
        int v = (e && *e) ? parse_bool_str(e, g_nes_config.env_starfield) : g_nes_config.env_starfield;
        kirby_env_effects_set_starfield(v);
        g_nes_config.env_starfield = v ? 1 : 0;
    }

    if (!s_cli_ability_colors_set) {
        const char *ac_env = getenv("NESRECOMP_ABILITY_COLORS");
        int v = cfg_ability_colors;
        if (ac_env && *ac_env) {
            int parsed = v;
            if (kirby_ability_colors_parse_mode(ac_env, &parsed)) v = parsed;
        }
        kirby_ability_colors_set_mode(v);
        g_nes_config.ability_colors = kirby_ability_colors_get_mode();
    }

    if (!s_cli_animated_stars_set) {
        const char *as_env = getenv("NESRECOMP_ANIMATED_STARS");
        int v = (as_env && *as_env) ? parse_bool_str(as_env, cfg_animated_stars) : cfg_animated_stars;
        kirby_animated_stars_set_enabled(v);
        g_nes_config.animated_stars = v ? 1 : 0;
    }

    if (!s_cli_smooth_sprites_set) {
        const char *smooth_env = getenv("NESRECOMP_SMOOTH_SPRITES");
        int v = (smooth_env && *smooth_env) ? parse_bool_str(smooth_env, cfg_smooth) : cfg_smooth;
        kirby_sprite_interpolator_set_enabled(v);
        g_nes_config.smooth_sprites = v ? 1 : 0;
    }

    if (!s_cli_wide_actors_set) {
        const char *wa_env = getenv("NESRECOMP_WIDE_ACTORS");
        int v = (wa_env && *wa_env) ? parse_bool_str(wa_env, cfg_wide_actors) : cfg_wide_actors;
        kirby_wide_actors_set_enabled(v);
        g_nes_config.wide_actors = v ? 1 : 0;
    }

    if (!s_cli_clean_scrolling_set) {
        const char *cs_env = getenv("NESRECOMP_CLEAN_SCROLLING");
        int v = (cs_env && *cs_env) ? parse_bool_str(cs_env, cfg_clean_scrolling) : cfg_clean_scrolling;
        kirby_clean_scrolling_set_enabled(v);
        g_nes_config.clean_scrolling = v ? 1 : 0;
    }

    if (!s_cli_expand_hud_set) {
        const char *eh_env = getenv("NESRECOMP_EXPAND_HUD");
        int v = (eh_env && *eh_env) ? parse_bool_str(eh_env, cfg_expand_hud) : cfg_expand_hud;
        kirby_widescreen_set_expand_hud(v);
        g_nes_config.expand_hud = v ? 1 : 0;
    }

    if (!s_cli_margin_style_set) {
        const char *ms_env = getenv("NESRECOMP_MARGIN_STYLE");
        int style = cfg_margin_style;
        if (ms_env && *ms_env) {
            kirby_widescreen_parse_oob_style(ms_env, &style);
        }
        kirby_widescreen_set_oob_style(style);
        g_nes_config.margin_style = kirby_widescreen_get_oob_style();
    }

    nes_video_set_zoom_mode((NesZoomMode)g_nes_config.zoom_mode);

    if (!s_cli_stereo_sfx_set) {
        const char *ssfx_env = getenv("NESRECOMP_STEREO_SFX");
        int v = (ssfx_env && *ssfx_env) ? parse_bool_str(ssfx_env, g_nes_config.stereo_sfx)
                                         : g_nes_config.stereo_sfx;
        kirby_spatial_sfx_set_enabled(v);
        g_nes_config.stereo_sfx = v ? 1 : 0;
    }

    if (!s_cli_stereo_sfx_width_set) {
        kirby_spatial_sfx_set_width(g_nes_config.stereo_sfx_width);
    }

    if (!s_cli_jump_buffer_set) {
        const char *jb_env = getenv("NESRECOMP_JUMP_BUFFER");
        int jb = (jb_env && *jb_env) ? parse_frames_str(jb_env, 6) : cfg_jump_buffer;
        kirby_jump_assist_set_jump_buffer_frames(jb);
        g_nes_config.jump_buffer_frames = kirby_jump_assist_get_jump_buffer_frames();
    }

    if (!s_cli_coyote_time_set) {
        const char *ct_env = getenv("NESRECOMP_COYOTE_TIME");
        int ct = (ct_env && *ct_env) ? parse_frames_str(ct_env, 6) : cfg_coyote_time;
        kirby_jump_assist_set_coyote_time_frames(ct);
        g_nes_config.coyote_time_frames = kirby_jump_assist_get_coyote_time_frames();
    }

    if (!s_cli_hover_button_set) {
        const char *hb_env = getenv("NESRECOMP_HOVER_BUTTON");
        int hb = (hb_env && *hb_env)
            ? kirby_jump_assist_parse_hover_button_mode(hb_env, cfg_hover_button)
            : cfg_hover_button;
        kirby_jump_assist_set_hover_button_mode(hb);
        g_nes_config.hover_button_mode = kirby_jump_assist_get_hover_button_mode();
    }

    if (!s_cli_keep_ability_set) {
        const char *ka_env = getenv("NESRECOMP_KEEP_ABILITY_ON_HIT");
        int ka = cfg_keep_ability;
        if (ka_env && *ka_env) {
            int parsed = 0;
            if (kirby_ability_retention_parse_mode(ka_env, &parsed)) {
                ka = parsed;
            }
        }
        kirby_ability_retention_set_mode(ka);
        g_nes_config.keep_ability_on_hit = kirby_ability_retention_get_mode();
    }

    if (!s_cli_crt_aspect_set) {
        const char *crt_env = getenv("NESRECOMP_CRT_ASPECT");
        if (crt_env && *crt_env) {
            g_nes_config.crt_aspect = parse_bool_str(crt_env, g_nes_config.crt_aspect) ? 1 : 0;
        }
    }

    if (!s_cli_overscan_crop_set) {
        const char *ov_env = getenv("NESRECOMP_OVERSCAN_CROP");
        if (ov_env && *ov_env) {
            g_nes_config.overscan_crop = parse_bool_str(ov_env, g_nes_config.overscan_crop) ? 1 : 0;
        }
    }

    if (!s_cli_palette_set) {
        const char *pal_env = getenv("NESRECOMP_PALETTE");
        if (pal_env && *pal_env) {
            NesPaletteKind k = NES_PALETTE_RAW;
            if (nes_palette_kind_from_name(pal_env, &k)) {
                g_nes_config.palette = (int)k;
            } else {
                fprintf(stderr, "[Video] Unknown NESRECOMP_PALETTE='%s' (raw|2c02|fbx); keeping %s\n",
                        pal_env, nes_palette_kind_name((NesPaletteKind)g_nes_config.palette));
            }
        }
    }

    if (!s_cli_pillarbox_border_set) {
        const char *b_env = getenv("NESRECOMP_PILLARBOX_BORDER");
        if (b_env && *b_env) {
            int parsed = 0;
            if (pillarbox_border_from_name(b_env, &parsed)) {
                runner_set_pillarbox_border(parsed);
            } else {
                fprintf(stderr, "[Video] Unknown NESRECOMP_PILLARBOX_BORDER='%s' (off|blur|gradient|bezel); keeping %s\n",
                        b_env, pillarbox_border_name(g_nes_config.pillarbox_border));
            }
        }
    }

    if (!s_cli_border_intensity_set) {
        const char *bi_env = getenv("NESRECOMP_BORDER_INTENSITY");
        if (bi_env && *bi_env) {
            char *end = NULL;
            long v = strtol(bi_env, &end, 10);
            if (end != bi_env && *end == '\0') {
                runner_set_border_intensity((int)v);
            } else {
                fprintf(stderr, "[Video] Invalid NESRECOMP_BORDER_INTENSITY='%s'; keeping %d\n",
                        bi_env, g_nes_config.border_intensity);
            }
        }
    }

    if (!s_cli_widescreen_set) {
        const char *ws_env = getenv("NESRECOMP_WIDESCREEN");
        NesAspectMode mode;
        if (ws_env && *ws_env && strcmp(ws_env, "0") != 0) {
            mode = NES_ASPECT_16_9;
        } else {
            mode = (NesAspectMode)g_nes_config.aspect_mode;
            if (mode == NES_ASPECT_STOCK && g_nes_config.widescreen) {
                mode = NES_ASPECT_16_9;
            }
        }
        nes_video_set_aspect_mode(mode);
        g_nes_config.aspect_mode = (int)mode;
        g_nes_config.widescreen = (mode != NES_ASPECT_STOCK) ? 1 : 0;
    } else {
        /* Re-apply CLI aspect mode after env/config crt_aspect and zoom_mode are finalized. */
        nes_video_set_aspect_mode(nes_video_aspect_mode());
    }

#if !defined(NESRECOMP_HEADLESS) || !NESRECOMP_HEADLESS
    keybinds_register_hotkeys(s_kirby_hotkeys, KIRBY_HK_COUNT);
    memset(s_prev_hotkey_down, 0, sizeof(s_prev_hotkey_down));
#endif

    fprintf(stderr,
            "[Kirby] ROM=%s (bodyCRC=0x%08X) | Aspect=%d CRT=%d Crop=%d Pal=%s Border=%s | "
            "WideActors=%d Smooth=%d Refl=%d Trans=%d Emissive=%d Ability=%d Stars=%d | "
            "JB=%d CT=%d Hover=%d NoSlow=%d\n",
#ifdef KIRBY_ROM_REV1
            "Rev 1",
#else
            "Rev 0",
#endif
            (unsigned)game_get_expected_crc32(),
            g_nes_config.aspect_mode,
            g_nes_config.crt_aspect,
            g_nes_config.overscan_crop,
            nes_palette_kind_name((NesPaletteKind)g_nes_config.palette),
            pillarbox_border_name(g_nes_config.pillarbox_border),
            g_nes_config.wide_actors,
            g_nes_config.smooth_sprites,
            g_nes_config.reflections,
            g_nes_config.underwater_translucency,
            g_nes_config.emissive_lights,
            g_nes_config.ability_colors,
            g_nes_config.animated_stars,
            g_nes_config.jump_buffer_frames,
            g_nes_config.coyote_time_frames,
            g_nes_config.hover_button_mode,
            g_nes_config.no_slowdown);
}

int game_compose_zoom_frame(const uint32_t *src, uint32_t *dst, int width, int *out_present_h) {
    if (!src || !dst || !out_present_h || width <= 0) return 0;
    int vis_h = nes_video_visible_height();
    static float s_smooth_crop_y = 0.0f;
    static int s_in_zoom_stage = 0;
    static uint16_t s_last_room_id = 0xFFFF;

    if (vis_h >= 240 || vis_h <= 48) {
        s_in_zoom_stage = 0;
        return 0;
    }

    /* Gating conditions: strictly in-stage / hub gameplay (World 1 hub is room 0x0000),
     * plus centered vertical zoom during minigame gameplay (no 48px stage HUD). */
    if (!kirby_is_in_active_room()) {
        s_in_zoom_stage = 0;
        if (kirby_is_subgame_gameplay()) {
            int center_y = kirby_is_crane_fever() ? 132 : 112;
            int crop_y = center_y - vis_h / 2;
            int max_crop = 240 - vis_h;
            if (crop_y < 0) crop_y = 0;
            if (crop_y > max_crop) crop_y = max_crop;
            memcpy(dst, src + (size_t)crop_y * width, (size_t)width * vis_h * sizeof(uint32_t));
            *out_present_h = vis_h;
            return 1;
        }
        return 0;
    }
    uint16_t room_id = kirby_current_room_id();

    /* Determine Kirby's screen Y position from OAM slots 0..3 */
    int kirby_active = 0;
    int ky_min = 999, ky_max = -999;
    for (int s = 0; s < 4; s++) {
        uint8_t y = g_ppu_oam[s * 4 + 0];
        if (y < 0xEF) {
            int sy = (int)y + 1;
            if (!kirby_active) {
                kirby_active = 1;
                ky_min = sy;
                ky_max = sy + 16;
            } else if (abs(sy - ky_min) <= 32) {
                if (sy < ky_min) ky_min = sy;
                if (sy + 16 > ky_max) ky_max = sy + 16;
            }
        }
    }
    int kirby_y = kirby_active ? (ky_min + ky_max) / 2 : 120;

    extern int g_render_irq_scanline;
    extern int g_render_irq_fired;
    int hud_split_y = (g_render_irq_fired && g_render_irq_scanline >= 0) ? (g_render_irq_scanline + 1) : 184;
    if (hud_split_y < 160 || hud_split_y > 192) hud_split_y = 184;

    int play_vis_h = vis_h - 48;
    int max_crop = hud_split_y - play_vis_h;
    if (max_crop < 0) max_crop = 0;

    int target_crop_y = max_crop;
    if (kirby_active) {
        if (kirby_y - target_crop_y < 44) {
            target_crop_y = kirby_y - 44;
            if (target_crop_y < 0) target_crop_y = 0;
            if (target_crop_y > max_crop) target_crop_y = max_crop;
        }
    }

    if (!s_in_zoom_stage || room_id != s_last_room_id) {
        s_smooth_crop_y = (float)target_crop_y;
        s_in_zoom_stage = 1;
        s_last_room_id = room_id;
    } else {
        s_smooth_crop_y += ((float)target_crop_y - s_smooth_crop_y) * 0.25f;
    }

    int crop_y = (int)(s_smooth_crop_y + 0.5f);
    if (crop_y < 0) crop_y = 0;
    if (crop_y > max_crop) crop_y = max_crop;

    /* Copy cropped playfield to top (vis_h - 48 rows) */
    memcpy(dst, src + (size_t)crop_y * width, (size_t)width * play_vis_h * sizeof(uint32_t));

    /* Copy HUD (48 rows: hud_split_y .. hud_split_y + 47) to bottom */
    memcpy(dst + (size_t)play_vis_h * width, src + (size_t)hud_split_y * width, (size_t)width * 48 * sizeof(uint32_t));

    *out_present_h = vis_h;
    return 1;
}

void game_on_frame(uint64_t frame_count) {
    (void)frame_count;
#if !defined(NESRECOMP_HEADLESS) || !NESRECOMP_HEADLESS
    int numkeys = 0;
    const Uint8 *keys = SDL_GetKeyboardState(&numkeys);
    SDL_Keymod mods = SDL_GetModState();

    Uint8 cur_margin = (Uint8)keybinds_hotkey_down(KIRBY_HK_MARGIN_STYLE, keys, numkeys, mods);
    Uint8 cur_hud    = (Uint8)keybinds_hotkey_down(KIRBY_HK_EXPAND_HUD, keys, numkeys, mods);
    Uint8 cur_lights = (Uint8)keybinds_hotkey_down(KIRBY_HK_EMISSIVE_LIGHTS, keys, numkeys, mods);
    Uint8 cur_border  = (Uint8)keybinds_hotkey_down(KIRBY_HK_PILLARBOX_BORDER, keys, numkeys, mods);
    Uint8 cur_abcolor = (Uint8)keybinds_hotkey_down(KIRBY_HK_ABILITY_COLORS, keys, numkeys, mods);

    const int ws_active = (g_render_width > 256);

    if (cur_margin && !s_prev_hotkey_down[KIRBY_HK_MARGIN_STYLE]) {
        if (!ws_active) {
            runner_osd_toast("Margin: needs Widescreen", 3000);
            fprintf(stderr, "[KirbyWS] Out-of-bounds margin style requires widescreen\n");
        } else {
            int next = (kirby_widescreen_get_oob_style() + 1) % KIRBY_OOB_STYLE_COUNT;
            kirby_widescreen_set_oob_style(next);
            g_nes_config.margin_style = next;
            CONFIG_SAVE_INT_FIELD(margin_style, next, config_path());
            char toast[64];
            snprintf(toast, sizeof(toast), "Margin: %s", kirby_margin_toast_label(next));
            runner_osd_toast(toast, 3000);
            fprintf(stderr, "[KirbyWS] Out-of-bounds margin style: %d (%s)\n",
                    next, kirby_widescreen_oob_style_name(next));
        }
    }
    if (cur_hud && !s_prev_hotkey_down[KIRBY_HK_EXPAND_HUD]) {
        if (!ws_active) {
            runner_osd_toast("Expand HUD: needs Widescreen", 3000);
            fprintf(stderr, "[KirbyWS] HUD lateral expansion requires widescreen\n");
        } else {
            int next = !kirby_widescreen_is_expand_hud();
            kirby_widescreen_set_expand_hud(next);
            g_nes_config.expand_hud = next;
            CONFIG_SAVE_INT_FIELD(expand_hud, next, config_path());
            runner_osd_toast(next ? "Expand HUD: ON" : "Expand HUD: OFF", 3000);
            fprintf(stderr, "[KirbyWS] HUD lateral expansion: %s\n", next ? "ON" : "OFF (black)");
        }
    }
    if (cur_lights && !s_prev_hotkey_down[KIRBY_HK_EMISSIVE_LIGHTS]) {
        int next = !kirby_emissive_lights_is_enabled();
        kirby_emissive_lights_set_enabled(next);
        g_nes_config.emissive_lights = next;
        CONFIG_SAVE_INT_FIELD(emissive_lights, next, config_path());
        runner_osd_toast(next ? "Emissive Lights: ON" : "Emissive Lights: OFF", 3000);
        fprintf(stderr, "[EmissiveLights] %s\n", next ? "ON" : "OFF");
    }
    if (cur_border && !s_prev_hotkey_down[KIRBY_HK_PILLARBOX_BORDER]) {
        int next = (g_nes_config.pillarbox_border + 1) % PILLARBOX_BORDER_COUNT;
        runner_set_pillarbox_border(next);
        CONFIG_SAVE_INT_FIELD(pillarbox_border, next, config_path());
        char toast[64];
        if (next != PILLARBOX_BORDER_OFF && !runner_pillarbox_active()) {
            snprintf(toast, sizeof(toast), "Border: %s (no bars)", kirby_border_toast_label(next));
        } else {
            snprintf(toast, sizeof(toast), "Border: %s", kirby_border_toast_label(next));
        }
        runner_osd_toast(toast, 3000);
        fprintf(stderr, "[Video] Pillarbox border style: %d (%s)\n",
                next, pillarbox_border_name(next));
    }
    if (cur_abcolor && !s_prev_hotkey_down[KIRBY_HK_ABILITY_COLORS]) {
        int next = (kirby_ability_colors_get_mode() + 1) % KIRBY_ABILITY_COLORS_COUNT;
        kirby_ability_colors_set_mode(next);
        g_nes_config.ability_colors = next;
        CONFIG_SAVE_INT_FIELD(ability_colors, next, config_path());
        char toast[64];
        snprintf(toast, sizeof(toast), "Ability Colors: %s", kirby_ability_colors_mode_label(next));
        runner_osd_toast(toast, 3000);
        fprintf(stderr, "[AbilityColors] %s (%d)\n",
                kirby_ability_colors_mode_name(next), next);
    }

    s_prev_hotkey_down[KIRBY_HK_MARGIN_STYLE]     = cur_margin;
    s_prev_hotkey_down[KIRBY_HK_EXPAND_HUD]       = cur_hud;
    s_prev_hotkey_down[KIRBY_HK_EMISSIVE_LIGHTS]  = cur_lights;
    s_prev_hotkey_down[KIRBY_HK_PILLARBOX_BORDER] = cur_border;
    s_prev_hotkey_down[KIRBY_HK_ABILITY_COLORS]   = cur_abcolor;
#endif
}

void game_on_overlay_closed(void) {
#if !defined(NESRECOMP_HEADLESS) || !NESRECOMP_HEADLESS
    int numkeys = 0;
    const Uint8 *keys = SDL_GetKeyboardState(&numkeys);
    SDL_Keymod mods = SDL_GetModState();
    s_prev_hotkey_down[KIRBY_HK_MARGIN_STYLE]     = (Uint8)keybinds_hotkey_down(KIRBY_HK_MARGIN_STYLE, keys, numkeys, mods);
    s_prev_hotkey_down[KIRBY_HK_EXPAND_HUD]       = (Uint8)keybinds_hotkey_down(KIRBY_HK_EXPAND_HUD, keys, numkeys, mods);
    s_prev_hotkey_down[KIRBY_HK_EMISSIVE_LIGHTS]  = (Uint8)keybinds_hotkey_down(KIRBY_HK_EMISSIVE_LIGHTS, keys, numkeys, mods);
    s_prev_hotkey_down[KIRBY_HK_PILLARBOX_BORDER] = (Uint8)keybinds_hotkey_down(KIRBY_HK_PILLARBOX_BORDER, keys, numkeys, mods);
    s_prev_hotkey_down[KIRBY_HK_ABILITY_COLORS]   = (Uint8)keybinds_hotkey_down(KIRBY_HK_ABILITY_COLORS, keys, numkeys, mods);
#endif
}

extern void runner_screenshot(const char *path);
static int s_widescreen_shots = 0;

void game_post_nmi(uint64_t frame_count) {
    kirby_ability_retention_on_frame();
    kirby_sprite_interpolator_update(frame_count);
    kirby_wide_actors_update(frame_count);
    determinism_check_frame(frame_count);
    if (s_test_column_oracle) {
        kirby_column_oracle_check_frame(frame_count);
    }
    if (s_widescreen_shots) {
        if (frame_count == 2736 || frame_count == 2766) {
            char shot_path[256];
            const char *mode_sfx = (g_render_width > 256) ? "169" : "43";
            const char *smooth_sfx = kirby_sprite_interpolator_is_enabled() ? "smooth" : "snap";
            const char *type = (frame_count == 2736) ? "border_left" : "border_right";
            snprintf(shot_path, sizeof(shot_path),
                     "docs/kirby_widescreen/screenshots/frame_%04llu_%s_%s_%s.png",
                     (unsigned long long)frame_count, type, smooth_sfx, mode_sfx);
            runner_screenshot(shot_path);
        }
        if (frame_count == 2590 || frame_count == 2595 || frame_count == 2600) {
            char shot_path[256];
            const char *mode_sfx = (g_render_width > 256) ? "169" : "43";
            const char *smooth_sfx = kirby_sprite_interpolator_is_enabled() ? "smooth" : "snap";
            snprintf(shot_path, sizeof(shot_path),
                     "docs/kirby_widescreen/screenshots/frame_%04llu_spawn_%s_%s.png",
                     (unsigned long long)frame_count, smooth_sfx, mode_sfx);
            runner_screenshot(shot_path);
        }

        /* Capture frames 700 (level edge), 1500, 2500, 3008 (transition), 3500, 4500, 5600 */
        if (frame_count == 700 || frame_count == 1500 || frame_count == 2500 ||
            frame_count == 3008 || frame_count == 3500 || frame_count == 4500 ||
            frame_count == 5600) {
            char shot_path[256];
            const char *mode_sfx = (g_render_width > 256) ? "169" : "43";
            const char *desc = (frame_count == 700) ? "edge" :
                               (frame_count == 3008) ? "trans" : "game";
            snprintf(shot_path, sizeof(shot_path),
                     "docs/kirby_widescreen/screenshots/frame_%04llu_%s_%s.png",
                     (unsigned long long)frame_count, desc, mode_sfx);
            runner_screenshot(shot_path);

            if (g_render_width > 256 && (frame_count == 1500 || frame_count == 2500 ||
                frame_count == 3500 || frame_count == 4500 || frame_count == 5600)) {
                char legacy_path[256];
                snprintf(legacy_path, sizeof(legacy_path),
                         "docs/kirby_widescreen/screenshots/frame_%04llu.png",
                         (unsigned long long)frame_count);
                runner_screenshot(legacy_path);
            }
        }

        if (g_render_width > 256 && (frame_count == 1845 || frame_count == 2210 || frame_count == 2340 || frame_count == 2590 || frame_count == 2736)) {
            char shot_path[256];
            snprintf(shot_path, sizeof(shot_path),
                     "docs/kirby_widescreen/screenshots/frame_%04llu_wa%d_169.png",
                     (unsigned long long)frame_count, kirby_wide_actors_is_enabled() ? 1 : 0);
            runner_screenshot(shot_path);
        }
    }
    if (!s_lag_report_enabled) return;
    s_lag_total_frames = frame_count + 1;
    /* Kirby frame counter at $39: NMI increments it ($C37C INC $39).
     * If the main loop completed in time, it wrote 0 to $39 ($C06E),
     * so post-NMI $39 is 1. If logic lagged, $39 is >= 2. */
    uint8_t flag39 = g_ram[0x39];
    if (flag39 >= 2) {
        s_lag_frames_total++;
        s_current_lag_streak++;
    } else {
        if (s_current_lag_streak > 0) {
            if (s_current_lag_streak <= 3) {
                s_lag_isolated_frames += s_current_lag_streak;
                s_lag_isolated_runs++;
                for (uint32_t i = s_current_lag_streak; i > 0; i--) {
                    if (s_isolated_lag_frame_count < MAX_TRACKED_ISOLATED) {
                        s_isolated_lag_frame_numbers[s_isolated_lag_frame_count++] = frame_count - i;
                    }
                }
            } else {
                s_lag_long_run_frames += s_current_lag_streak;
                s_lag_long_runs++;
            }
            s_current_lag_streak = 0;
        }
    }
}

int game_handle_arg(const char *key, const char *val) {
    if (strcmp(key, "--overclock") == 0) {
        if (!val) return 0;
        int pct = atoi(val);
        if (pct < 0) pct = 0;
        g_nes_config.no_slowdown = (pct > 0) ? 1 : 0;
        g_nes_config.overclock_pct = pct;
        runtime_set_overclock_pct(g_nes_config.no_slowdown ? g_nes_config.overclock_pct : 0);
        return 1;
    }
    if (strcmp(key, "--widescreen") == 0) {
        NesAspectMode mode = NES_ASPECT_16_9;
        if (!val || !nes_video_aspect_from_name(val, &mode)) {
            mode = NES_ASPECT_16_9;
        }
        nes_video_set_aspect_mode(mode);
        g_nes_config.aspect_mode = (int)mode;
        g_nes_config.widescreen = (mode != NES_ASPECT_STOCK) ? 1 : 0;
        s_cli_widescreen_set = 1;
        return 1;
    }
    if (strcmp(key, "--crt-aspect") == 0) {
        int en = val ? parse_bool_str(val, 1) : 1;
        g_nes_config.crt_aspect = en ? 1 : 0;
        s_cli_crt_aspect_set = 1;
        if (s_cli_widescreen_set) {
            nes_video_set_aspect_mode(nes_video_aspect_mode());
        }
        return 1;
    }
    if (strcmp(key, "--no-crt-aspect") == 0) {
        g_nes_config.crt_aspect = 0;
        s_cli_crt_aspect_set = 1;
        if (s_cli_widescreen_set) {
            nes_video_set_aspect_mode(nes_video_aspect_mode());
        }
        return 1;
    }
    if (strcmp(key, "--overscan-crop") == 0) {
        int en = val ? parse_bool_str(val, 1) : 1;
        g_nes_config.overscan_crop = en ? 1 : 0;
        s_cli_overscan_crop_set = 1;
        return 1;
    }
    if (strcmp(key, "--no-overscan-crop") == 0) {
        g_nes_config.overscan_crop = 0;
        s_cli_overscan_crop_set = 1;
        return 1;
    }
    if (strcmp(key, "--palette") == 0) {
        if (!val) return 0;
        NesPaletteKind k = NES_PALETTE_RAW;
        if (nes_palette_kind_from_name(val, &k)) {
            g_nes_config.palette = (int)k;
            s_cli_palette_set = 1;
        } else {
            fprintf(stderr, "[Video] Unknown --palette '%s' (expected raw, 2c02, or fbx)\n", val);
        }
        return 1;
    }
    if (strcmp(key, "--pillarbox-border") == 0) {
        int style = PILLARBOX_BORDER_OFF;
        if (!val || !pillarbox_border_from_name(val, &style)) {
            fprintf(stderr, "[Video] Unknown --pillarbox-border '%s' (expected off, blur, gradient, or bezel)\n",
                    val ? val : "");
            return val ? 1 : 0;
        }
        runner_set_pillarbox_border(style);
        s_cli_pillarbox_border_set = 1;
        return 1;
    }
    if (strncmp(key, "--border-intensity=", 19) == 0) {
        const char *vstr = key + 19;
        char *end = NULL;
        long v = strtol(vstr, &end, 10);
        if (end != vstr && *end == '\0') {
            runner_set_border_intensity((int)v);
            s_cli_border_intensity_set = 1;
        } else {
            fprintf(stderr, "[Video] Invalid --border-intensity '%s' (expected 0-100)\n", vstr);
        }
        return 1;
    }
    if (strcmp(key, "--border-intensity") == 0) {
        if (!val) return 0;
        char *end = NULL;
        long v = strtol(val, &end, 10);
        if (end != val && *end == '\0') {
            runner_set_border_intensity((int)v);
            s_cli_border_intensity_set = 1;
        } else {
            fprintf(stderr, "[Video] Invalid --border-intensity '%s' (expected 0-100)\n", val);
        }
        return 1;
    }
    if (strcmp(key, "--lag-report") == 0) {
        if (!val) return 0;
        s_lag_report_enabled = 1;
        snprintf(s_lag_report_path, sizeof(s_lag_report_path), "%s", val);
        static int registered = 0;
        if (!registered) {
            atexit(lag_report_finish);
            registered = 1;
        }
        return 1;
    }
    if (strcmp(key, "--test-determinism") == 0) {
        s_test_determinism = 1;
        static int det_reg = 0;
        if (!det_reg) {
            atexit(determinism_summary);
            det_reg = 1;
        }
        return 1;
    }
    if (strcmp(key, "--test-column-oracle") == 0) {
        s_test_column_oracle = 1;
        g_force_full_render = 1;
        static int oracle_reg = 0;
        if (!oracle_reg) {
            atexit(kirby_column_oracle_summary);
            oracle_reg = 1;
        }
        return 1;
    }
    if (strcmp(key, "--widescreen-shots") == 0) {
        s_widescreen_shots = 1;
        g_force_full_render = 1;
        return 1;
    }
    if (strcmp(key, "--smooth-sprites") == 0) {
        int en = val ? parse_bool_str(val, 1) : 1;
        kirby_sprite_interpolator_set_enabled(en);
        g_nes_config.smooth_sprites = en ? 1 : 0;
        s_cli_smooth_sprites_set = 1;
        return 1;
    }
    if (strcmp(key, "--water-reflections") == 0 || strcmp(key, "--reflections") == 0) {
        int en = val ? parse_bool_str(val, 1) : 1;
        kirby_reflections_set_enabled(en);
        g_nes_config.reflections = en ? 1 : 0;
        s_cli_reflections_set = 1;
        return 1;
    }
    if (strcmp(key, "--no-water-reflections") == 0 || strcmp(key, "--no-reflections") == 0) {
        kirby_reflections_set_enabled(0);
        g_nes_config.reflections = 0;
        s_cli_reflections_set = 1;
        return 1;
    }
    if (strcmp(key, "--underwater-translucency") == 0 || strcmp(key, "--water-transparency") == 0) {
        int en = val ? parse_bool_str(val, 1) : 1;
        kirby_underwater_translucency_set_enabled(en);
        g_nes_config.underwater_translucency = en ? 1 : 0;
        s_cli_underwater_translucency_set = 1;
        return 1;
    }
    if (strcmp(key, "--no-underwater-translucency") == 0 || strcmp(key, "--no-water-transparency") == 0) {
        kirby_underwater_translucency_set_enabled(0);
        g_nes_config.underwater_translucency = 0;
        s_cli_underwater_translucency_set = 1;
        return 1;
    }
    if (strcmp(key, "--emissive-lights") == 0) {
        int en = val ? parse_bool_str(val, 1) : 1;
        kirby_emissive_lights_set_enabled(en);
        g_nes_config.emissive_lights = en ? 1 : 0;
        s_cli_emissive_lights_set = 1;
        return 1;
    }
    if (strcmp(key, "--no-emissive-lights") == 0) {
        kirby_emissive_lights_set_enabled(0);
        g_nes_config.emissive_lights = 0;
        s_cli_emissive_lights_set = 1;
        return 1;
    }
    if (strcmp(key, "--env-effects") == 0) {
        int en = val ? parse_bool_str(val, 1) : 1;
        kirby_env_effects_set_enabled(en);
        g_nes_config.env_effects = en ? 1 : 0;
        s_cli_env_effects_set = 1;
        return 1;
    }
    if (strcmp(key, "--no-env-effects") == 0) {
        kirby_env_effects_set_enabled(0);
        g_nes_config.env_effects = 0;
        s_cli_env_effects_set = 1;
        return 1;
    }
    if (strcmp(key, "--env-wind-currents") == 0) {
        int en = val ? parse_bool_str(val, 1) : 1;
        kirby_env_effects_set_wind_currents(en);
        g_nes_config.env_wind_currents = en ? 1 : 0;
        s_cli_env_wind_currents_set = 1;
        return 1;
    }
    if (strcmp(key, "--no-env-wind-currents") == 0) {
        kirby_env_effects_set_wind_currents(0);
        g_nes_config.env_wind_currents = 0;
        s_cli_env_wind_currents_set = 1;
        return 1;
    }
    if (strcmp(key, "--env-water-caustics") == 0) {
        int en = val ? parse_bool_str(val, 1) : 1;
        kirby_env_effects_set_water_caustics(en);
        g_nes_config.env_water_caustics = en ? 1 : 0;
        s_cli_env_water_caustics_set = 1;
        return 1;
    }
    if (strcmp(key, "--no-env-water-caustics") == 0) {
        kirby_env_effects_set_water_caustics(0);
        g_nes_config.env_water_caustics = 0;
        s_cli_env_water_caustics_set = 1;
        return 1;
    }
    if (strcmp(key, "--env-snowfall") == 0) {
        int en = val ? parse_bool_str(val, 1) : 1;
        kirby_env_effects_set_snowfall(en);
        g_nes_config.env_snowfall = en ? 1 : 0;
        s_cli_env_snowfall_set = 1;
        return 1;
    }
    if (strcmp(key, "--no-env-snowfall") == 0) {
        kirby_env_effects_set_snowfall(0);
        g_nes_config.env_snowfall = 0;
        s_cli_env_snowfall_set = 1;
        return 1;
    }
    if (strcmp(key, "--env-ice-aurora") == 0) {
        int en = val ? parse_bool_str(val, 1) : 1;
        kirby_env_effects_set_ice_aurora(en);
        g_nes_config.env_ice_aurora = en ? 1 : 0;
        s_cli_env_ice_aurora_set = 1;
        return 1;
    }
    if (strcmp(key, "--no-env-ice-aurora") == 0) {
        kirby_env_effects_set_ice_aurora(0);
        g_nes_config.env_ice_aurora = 0;
        s_cli_env_ice_aurora_set = 1;
        return 1;
    }
    if (strcmp(key, "--env-starfield") == 0) {
        int en = val ? parse_bool_str(val, 1) : 1;
        kirby_env_effects_set_starfield(en);
        g_nes_config.env_starfield = en ? 1 : 0;
        s_cli_env_starfield_set = 1;
        return 1;
    }
    if (strcmp(key, "--no-env-starfield") == 0) {
        kirby_env_effects_set_starfield(0);
        g_nes_config.env_starfield = 0;
        s_cli_env_starfield_set = 1;
        return 1;
    }
    if (strcmp(key, "--animated-stars") == 0) {
        int en = val ? parse_bool_str(val, 1) : 1;
        kirby_animated_stars_set_enabled(en);
        g_nes_config.animated_stars = en ? 1 : 0;
        s_cli_animated_stars_set = 1;
        return 1;
    }
    if (strcmp(key, "--no-animated-stars") == 0) {
        kirby_animated_stars_set_enabled(0);
        g_nes_config.animated_stars = 0;
        s_cli_animated_stars_set = 1;
        return 1;
    }
    if (strcmp(key, "--ability-colors") == 0) {
        int mode = KIRBY_ABILITY_COLORS_NES;
        if (val && *val) {
            if (!kirby_ability_colors_parse_mode(val, &mode)) return 0;
        }
        kirby_ability_colors_set_mode(mode);
        g_nes_config.ability_colors = mode;
        s_cli_ability_colors_set = 1;
        return 1;
    }
    if (strcmp(key, "--no-ability-colors") == 0) {
        kirby_ability_colors_set_mode(KIRBY_ABILITY_COLORS_OFF);
        g_nes_config.ability_colors = KIRBY_ABILITY_COLORS_OFF;
        s_cli_ability_colors_set = 1;
        return 1;
    }
    if (strcmp(key, "--wide-actors") == 0) {
        int en = val ? parse_bool_str(val, 1) : 1;
        kirby_wide_actors_set_enabled(en);
        g_nes_config.wide_actors = en ? 1 : 0;
        s_cli_wide_actors_set = 1;
        return 1;
    }
    if (strcmp(key, "--clean-scrolling") == 0) {
        int en = parse_bool_str(val, 1);
        kirby_clean_scrolling_set_enabled(en);
        g_nes_config.clean_scrolling = en ? 1 : 0;
        s_cli_clean_scrolling_set = 1;
        return 1;
    }
    if (strcmp(key, "--expand-hud") == 0) {
        int en = parse_bool_str(val, 1);
        kirby_widescreen_set_expand_hud(en);
        g_nes_config.expand_hud = en;
        s_cli_expand_hud_set = 1;
        return 1;
    }
    if (strcmp(key, "--margin-style") == 0) {
        int style = KIRBY_OOB_STYLE_FADE;
        if (!val || !kirby_widescreen_parse_oob_style(val, &style)) return 0;
        kirby_widescreen_set_oob_style(style);
        g_nes_config.margin_style = style;
        s_cli_margin_style_set = 1;
        return 1;
    }
    if (strcmp(key, "--fast-apu") == 0) {
        int en = val ? parse_bool_str(val, 1) : 1;
        apu_set_fast_mode(en != 0);
        return 1;
    }
    if (strcmp(key, "--stereo-sfx") == 0) {
        int en = val ? parse_bool_str(val, 1) : 1;
        kirby_spatial_sfx_set_enabled(en);
        g_nes_config.stereo_sfx = en ? 1 : 0;
        s_cli_stereo_sfx_set = 1;
        return 1;
    }
    if (strcmp(key, "--no-stereo-sfx") == 0) {
        kirby_spatial_sfx_set_enabled(0);
        g_nes_config.stereo_sfx = 0;
        s_cli_stereo_sfx_set = 1;
        return 1;
    }
    if (strcmp(key, "--stereo-sfx-width") == 0) {
        if (!val) return 0;
        int w = atoi(val);
        if (w < 0) w = 0;
        if (w > 100) w = 100;
        kirby_spatial_sfx_set_width(w);
        g_nes_config.stereo_sfx_width = w;
        s_cli_stereo_sfx_width_set = 1;
        return 1;
    }
    if (strncmp(key, "--jump-buffer=", 14) == 0) {
        int frames = parse_frames_str(key + 14, 6);
        kirby_jump_assist_set_jump_buffer_frames(frames);
        g_nes_config.jump_buffer_frames = kirby_jump_assist_get_jump_buffer_frames();
        s_cli_jump_buffer_set = 1;
        return 1;
    }
    if (strcmp(key, "--jump-buffer") == 0) {
        int frames = val ? parse_frames_str(val, 6) : 6;
        kirby_jump_assist_set_jump_buffer_frames(frames);
        g_nes_config.jump_buffer_frames = kirby_jump_assist_get_jump_buffer_frames();
        s_cli_jump_buffer_set = 1;
        return 1;
    }
    if (strcmp(key, "--no-jump-buffer") == 0) {
        kirby_jump_assist_set_jump_buffer_frames(0);
        g_nes_config.jump_buffer_frames = 0;
        s_cli_jump_buffer_set = 1;
        return 1;
    }
    if (strncmp(key, "--coyote-time=", 14) == 0) {
        int frames = parse_frames_str(key + 14, 6);
        kirby_jump_assist_set_coyote_time_frames(frames);
        g_nes_config.coyote_time_frames = kirby_jump_assist_get_coyote_time_frames();
        s_cli_coyote_time_set = 1;
        return 1;
    }
    if (strcmp(key, "--coyote-time") == 0) {
        int frames = val ? parse_frames_str(val, 6) : 6;
        kirby_jump_assist_set_coyote_time_frames(frames);
        g_nes_config.coyote_time_frames = kirby_jump_assist_get_coyote_time_frames();
        s_cli_coyote_time_set = 1;
        return 1;
    }
    if (strcmp(key, "--no-coyote-time") == 0) {
        kirby_jump_assist_set_coyote_time_frames(0);
        g_nes_config.coyote_time_frames = 0;
        s_cli_coyote_time_set = 1;
        return 1;
    }
    if (strncmp(key, "--hover-button=", 15) == 0) {
        int mode = kirby_jump_assist_parse_hover_button_mode(key + 15, KIRBY_HOVER_BUTTON_UP);
        kirby_jump_assist_set_hover_button_mode(mode);
        g_nes_config.hover_button_mode = kirby_jump_assist_get_hover_button_mode();
        s_cli_hover_button_set = 1;
        return 1;
    }
    if (strcmp(key, "--hover-button") == 0) {
        int mode = val
            ? kirby_jump_assist_parse_hover_button_mode(val, KIRBY_HOVER_BUTTON_UP)
            : KIRBY_HOVER_BUTTON_BOTH;
        kirby_jump_assist_set_hover_button_mode(mode);
        g_nes_config.hover_button_mode = kirby_jump_assist_get_hover_button_mode();
        s_cli_hover_button_set = 1;
        return 1;
    }
    if (strcmp(key, "--no-hover-button") == 0) {
        kirby_jump_assist_set_hover_button_mode(KIRBY_HOVER_BUTTON_UP);
        g_nes_config.hover_button_mode = KIRBY_HOVER_BUTTON_UP;
        s_cli_hover_button_set = 1;
        return 1;
    }
    if (strncmp(key, "--keep-ability-on-hit=", 22) == 0) {
        int mode = KIRBY_ABILITY_RETENTION_OFF;
        if (kirby_ability_retention_parse_mode(key + 22, &mode)) {
            kirby_ability_retention_set_mode(mode);
            g_nes_config.keep_ability_on_hit = kirby_ability_retention_get_mode();
            s_cli_keep_ability_set = 1;
        }
        return 1;
    }
    if (strcmp(key, "--keep-ability-on-hit") == 0) {
        int mode = KIRBY_ABILITY_RETENTION_MODERN;
        if (val) {
            if (!kirby_ability_retention_parse_mode(val, &mode)) {
                return 1;
            }
        }
        kirby_ability_retention_set_mode(mode);
        g_nes_config.keep_ability_on_hit = kirby_ability_retention_get_mode();
        s_cli_keep_ability_set = 1;
        return 1;
    }
    if (strcmp(key, "--no-keep-ability-on-hit") == 0) {
        kirby_ability_retention_set_mode(KIRBY_ABILITY_RETENTION_OFF);
        g_nes_config.keep_ability_on_hit = KIRBY_ABILITY_RETENTION_OFF;
        s_cli_keep_ability_set = 1;
        return 1;
    }
    return 0;
}

const char *game_arg_usage(void) {
    return "  --widescreen [mode]       Enable widescreen mode (16:9, 21:9, fit; default 16:9)\n"
           "  --crt-aspect [0|1]        Apply classic 4:3 CRT TV pixel proportions in Original and Widescreen modes (default 0)\n"
           "  --no-crt-aspect           Disable 4:3 CRT aspect ratio (pixel-perfect 256x240)\n"
           "  --overscan-crop [0|1]     Crop top/bottom 8 lines for 224p overscan (default 0)\n"
           "  --no-overscan-crop        Disable 224p overscan crop (full 240p)\n"
           "  --palette <name>           NES color palette (raw, 2c02, fbx; default raw)\n"
           "  --pillarbox-border <name>  Procedural side border (off, blur, gradient, bezel; default off; hotkey B)\n"
           "  --border-intensity <0-100> Side border brightness/intensity (default 50)\n"
           "  --smooth-sprites          Enable smooth sprite visibility interpolation (dissolve)\n"
           "  --water-reflections [0|1] Enable planar water reflections (default 0)\n"
           "  --underwater-translucency [0|1] Enable submerged sprite translucency (default 0)\n"
           "  --emissive-lights [0|1]   Enable diegetic 8-bit emissive lighting (default 0; hotkey L)\n"
           "  --env-effects [0|1]       Enable subtle ROM-driven environmental effects (wind, bubbles/caustics, snow/aurora, stars; default 0)\n"
           "  --no-env-effects          Disable environmental effects\n"
           "  --env-wind-currents [0|1] / --no-env-wind-currents   Toggle wind and underwater current streaks (default 1)\n"
           "  --env-water-caustics [0|1] / --no-env-water-caustics Toggle underwater bubbles and caustics (default 1)\n"
           "  --env-snowfall [0|1] / --no-env-snowfall             Toggle outdoor winter snowfall (default 1)\n"
           "  --env-ice-aurora [0|1] / --no-env-ice-aurora         Toggle ice cavern aurora and sparkles (default 1)\n"
           "  --env-starfield [0|1] / --no-env-starfield           Toggle night and Fountain starfield twinkle (default 1)\n"
           "  --ability-colors <mode>   Recolor Kirby per Copy Ability (off, nes, rgb; default off; hotkey C)\n"
           "  --no-ability-colors       Disable Kirby Copy Ability recoloring (stock NES)\n"
           "  --animated-stars [0|1]    Animate gravity-current star columns in World 7-5 (default 0)\n"
           "  --wide-actors [0|1]       Enable expanded actor spawning/culling in widescreen (enemy spawning paused in title demo)\n"
           "  --clean-scrolling [0|1]   Mitigate horizontal scrolling seam artifacts (default 1)\n"
           "  --expand-hud [0|1]        Extend HUD border into widescreen margins (default 1)\n"
           "  --margin-style <mode>     Out-of-bounds margin fill (off|fade|border|mist|raw or 0..4)\n"
           "  --fast-apu [0|1]          Enable sample-rate batching for APU audio synthesis\n"
           "  --stereo-sfx [0|1]        Enable directional stereo panning for SFX (default 0)\n"
           "  --stereo-sfx-width <pct>  Set stereo SFX separation width 0..100 (default 75)\n"
           "  --jump-buffer [frames]    Enable jump buffer window 0..15 (default 6 if omitted; 0 off)\n"
           "  --no-jump-buffer          Disable jump buffer\n"
           "  --coyote-time [frames]    Enable coyote time window 0..15 (default 6 if omitted; 0 off)\n"
           "  --no-coyote-time          Disable coyote time\n"
           "  --hover-button <mode>     Hover/fly button: up (stock NES), both (A in mid-air + Up), jump (A only)\n"
           "  --no-hover-button         Reset hover/fly button to stock NES (up)\n"
           "  --keep-ability-on-hit <m> Keep copy ability on damage: off (stock NES), modern (chance), always (never lose)\n"
           "  --no-keep-ability-on-hit  Reset keep ability on hit to stock NES (off)\n"
           "  --widescreen-shots        Capture milestone widescreen screenshots\n"
           "  --overclock <pct>         Set CPU overclock percentage (0 disables, default 100)\n"
           "  --lag-report <path>       Output JSON lag-frame report to path or '-' for stdout\n"
           "  --test-determinism        Verify simulation RAM and PPU state determinism\n"
           "  --test-column-oracle      Run column equivalence oracle against PPU nametables\n";
}

int game_dispatch_override(uint16_t addr) {
    (void)addr;
    return 0;
}

uint8_t game_ram_read_hook(uint16_t pc, uint16_t addr, uint8_t val) {
    (void)pc;
    (void)addr;
    return val;
}

void game_run_nmi(void) {
    func_NMI();
}

void game_run_main(void) {
    func_RESET();
}

void game_post_render(uint32_t *framebuf) {
    if (kirby_animated_stars_is_enabled()) {
        kirby_animated_stars_render(framebuf, g_render_width, 240, g_widescreen_left);
    }
    if (kirby_env_effects_is_enabled()) {
        kirby_env_effects_render(framebuf, g_render_width, 240, g_widescreen_left);
    }
    if (kirby_reflections_is_enabled() || kirby_underwater_translucency_is_enabled()) {
        kirby_reflections_render(framebuf, g_render_width, 240, g_widescreen_left);
    }
    if (kirby_emissive_lights_is_enabled()) {
        kirby_emissive_lights_render(framebuf, g_render_width, 240, g_widescreen_left);
    }
    if (g_render_width <= 256 && kirby_sprite_interpolator_is_enabled()) {
        kirby_sprite_interpolator_render_ghosts(framebuf, 256, 240, 0);
    }
}

void game_fill_frame_record(void *record) {
    (void)record;
}

void kirby_sync_interp_pc_hook_gate(void) {
    g_game_interp_pc_hook_enabled =
        (kirby_jump_assist_needs_interp_hook() ||
         kirby_ability_retention_needs_interp_hook()) ? 1 : 0;
}

int game_on_interp_pc(uint16_t *ipc_inout) {
    if (kirby_ability_retention_on_interp_pc(ipc_inout)) return 1;
    return kirby_jump_assist_on_interp_pc(ipc_inout);
}

int game_handle_debug_cmd(const char *cmd, int id, const char *json) {
    (void)cmd;
    (void)id;
    (void)json;
    return 0;
}

#if !defined(__ANDROID__) && (!defined(NESRECOMP_HEADLESS) || !NESRECOMP_HEADLESS)
static const char *const s_kirby_ability_choices[] = { "Off", "NES", "RGB" };
static const char *const s_kirby_margin_choices[]  = { "Off", "Fade", "Border", "Mist", "Raw" };
static const char *const s_kirby_hover_choices[]        = { "Up", "Both", "Jump" };
static const char *const s_kirby_keep_ability_choices[] = { "Off", "Modern", "Always" };

static void overlay_apply_no_slowdown(int enabled) {
    int pct = g_nes_config.overclock_pct > 0 ? g_nes_config.overclock_pct : 100;
    runtime_set_overclock_pct(enabled ? pct : 0);
}

static int overlay_widescreen_enabled(void) {
    return g_render_width > 256;
}

static int overlay_env_effects_enabled(void) {
    return g_nes_config.env_effects != 0;
}

int game_get_max_players(void) {
    return 1;
}

const char *game_get_overlay_badge(void) {
#ifdef KIRBY_ROM_REV1
    return "Rev 1";
#else
    return "Rev 0";
#endif
}

static const NesOverlayOption s_kirby_overlay_options[] = {
    /* Audio */
    { "stereo_sfx", NES_OVERLAY_TAB_AUDIO, "Directional Stereo SFX",
      "Pan sound effects horizontally based on on-screen position.",
      NES_OPT_BOOL, offsetof(NesConfig, stereo_sfx), 0, 1, 1, NULL, NULL, NULL,
      NES_OPT_FLAG_NONE, kirby_spatial_sfx_set_enabled, NULL, NULL },
    { "stereo_sfx_width", NES_OVERLAY_TAB_AUDIO, "Stereo Width",
      "Stereo separation intensity for directional SFX.",
      NES_OPT_INT, offsetof(NesConfig, stereo_sfx_width), 0, 100, 5, NULL, NULL, "%",
      NES_OPT_FLAG_NONE, kirby_spatial_sfx_set_width, NULL, NULL },

    /* Game enhancements */
    { "no_slowdown", NES_OVERLAY_TAB_GAME, "No Slowdown",
      "Grant +100% CPU cycles per frame to reduce NES lag.",
      NES_OPT_BOOL, offsetof(NesConfig, no_slowdown), 0, 1, 1, NULL, NULL, NULL,
      NES_OPT_FLAG_NONE, overlay_apply_no_slowdown, NULL, NULL },
    { "smooth_sprites", NES_OVERLAY_TAB_GAME, "Smooth Sprites",
      "Smoothly fades characters and objects in and out when appearing or leaving the screen edges.",
      NES_OPT_BOOL, offsetof(NesConfig, smooth_sprites), 0, 1, 1, NULL, NULL, NULL,
      NES_OPT_FLAG_NONE, kirby_sprite_interpolator_set_enabled, NULL, NULL },
    { "wide_actors", NES_OVERLAY_TAB_GAME, "Wide Actors",
      "Extend enemy and projectile simulation in widescreen margins.",
      NES_OPT_BOOL, offsetof(NesConfig, wide_actors), 0, 1, 1, NULL, NULL, NULL,
      NES_OPT_FLAG_NONE, kirby_wide_actors_set_enabled, NULL, NULL },
    { "reflections", NES_OVERLAY_TAB_GAME, "Water Reflections",
      "Render subtle dynamic reflections on water surfaces.",
      NES_OPT_BOOL, offsetof(NesConfig, reflections), 0, 1, 1, NULL, NULL, NULL,
      NES_OPT_FLAG_NONE, kirby_reflections_set_enabled, NULL, NULL },
    { "underwater_translucency", NES_OVERLAY_TAB_GAME, "Underwater Translucency",
      "Blend sprites beneath translucent water tiles.",
      NES_OPT_BOOL, offsetof(NesConfig, underwater_translucency), 0, 1, 1, NULL, NULL, NULL,
      NES_OPT_FLAG_NONE, kirby_underwater_translucency_set_enabled, NULL, NULL },
    { "emissive_lights", NES_OVERLAY_TAB_GAME, "Emissive Lights",
      "Subtle 8-bit glow around stars, fire, and lamps.",
      NES_OPT_BOOL, offsetof(NesConfig, emissive_lights), 0, 1, 1, NULL, NULL, NULL,
      NES_OPT_FLAG_NONE, kirby_emissive_lights_set_enabled, NULL, NULL },
    { "env_effects", NES_OVERLAY_TAB_GAME, "Environmental Effects",
      "Master toggle for subtle ROM-driven 8-bit environmental effects.",
      NES_OPT_BOOL, offsetof(NesConfig, env_effects), 0, 1, 1, NULL, NULL, NULL,
      NES_OPT_FLAG_NONE, kirby_env_effects_set_enabled, NULL, NULL },
    { "env_wind_currents", NES_OVERLAY_TAB_GAME, "Wind & Currents",
      "Directional air streaks and underwater currents driven by stage physics.",
      NES_OPT_BOOL, offsetof(NesConfig, env_wind_currents), 0, 1, 1, NULL, NULL, NULL,
      NES_OPT_FLAG_SUB, kirby_env_effects_set_wind_currents, overlay_env_effects_enabled,
      "Requires Environmental Effects" },
    { "env_water_caustics", NES_OVERLAY_TAB_GAME, "Underwater Bubbles & Caustics",
      "Rising micro-bubbles and soft light caustics inside submerged water.",
      NES_OPT_BOOL, offsetof(NesConfig, env_water_caustics), 0, 1, 1, NULL, NULL, NULL,
      NES_OPT_FLAG_SUB, kirby_env_effects_set_water_caustics, overlay_env_effects_enabled,
      "Requires Environmental Effects" },
    { "env_snowfall", NES_OVERLAY_TAB_GAME, "Outdoor Snowfall",
      "Gentle pixel snowfall over transparent sky in outdoor winter stages.",
      NES_OPT_BOOL, offsetof(NesConfig, env_snowfall), 0, 1, 1, NULL, NULL, NULL,
      NES_OPT_FLAG_SUB, kirby_env_effects_set_snowfall, overlay_env_effects_enabled,
      "Requires Environmental Effects" },
    { "env_ice_aurora", NES_OVERLAY_TAB_GAME, "Ice Aurora & Shimmer",
      "Upper-sky aurora shimmer and crystal glints in ice caverns.",
      NES_OPT_BOOL, offsetof(NesConfig, env_ice_aurora), 0, 1, 1, NULL, NULL, NULL,
      NES_OPT_FLAG_SUB, kirby_env_effects_set_ice_aurora, overlay_env_effects_enabled,
      "Requires Environmental Effects" },
    { "env_starfield", NES_OVERLAY_TAB_GAME, "Starfield Twinkle",
      "Parallax twinkling stars in night, space, and Fountain of Dreams skies.",
      NES_OPT_BOOL, offsetof(NesConfig, env_starfield), 0, 1, 1, NULL, NULL, NULL,
      NES_OPT_FLAG_SUB, kirby_env_effects_set_starfield, overlay_env_effects_enabled,
      "Requires Environmental Effects" },
    { "ability_colors", NES_OVERLAY_TAB_GAME, "Ability Colors",
      "Tint Kirby based on active copy ability (Off/NES/RGB).",
      NES_OPT_ENUM, offsetof(NesConfig, ability_colors), 0, 2, 1, s_kirby_ability_choices, NULL, NULL,
      NES_OPT_FLAG_NONE, kirby_ability_colors_set_mode, NULL, NULL },
    { "animated_stars", NES_OVERLAY_TAB_GAME, "Animated Gravity Stars (7-5)",
      "Animates gravity-current star columns in Rainbow Resort Stage 5 (3D Classics inspired).",
      NES_OPT_BOOL, offsetof(NesConfig, animated_stars), 0, 1, 1, NULL, NULL, NULL,
      NES_OPT_FLAG_NONE, kirby_animated_stars_set_enabled, NULL, NULL },
    { "clean_scrolling", NES_OVERLAY_TAB_GAME, "Clean Scrolling",
      "Hide NES scrolling seam artifacts at screen edges.",
      NES_OPT_BOOL, offsetof(NesConfig, clean_scrolling), 0, 1, 1, NULL, NULL, NULL,
      NES_OPT_FLAG_NONE, kirby_clean_scrolling_set_enabled, NULL, NULL },
    { "expand_hud", NES_OVERLAY_TAB_GAME, "Expand HUD",
      "Extend HUD background into widescreen side margins.",
      NES_OPT_BOOL, offsetof(NesConfig, expand_hud), 0, 1, 1, NULL, NULL, NULL,
      NES_OPT_FLAG_NONE, kirby_widescreen_set_expand_hud, overlay_widescreen_enabled,
      "Requires Widescreen (Video > Aspect Ratio)" },
    { "margin_style", NES_OVERLAY_TAB_GAME, "Margin Style",
      "Visual treatment for out-of-bounds widescreen columns.",
      NES_OPT_ENUM, offsetof(NesConfig, margin_style), 0, 4, 1, s_kirby_margin_choices, NULL, NULL,
      NES_OPT_FLAG_NONE, kirby_widescreen_set_oob_style, overlay_widescreen_enabled,
      "Requires Widescreen (Video > Aspect Ratio)" },
    { "jump_buffer_frames", NES_OVERLAY_TAB_GAME, "Jump Buffer (Frames)",
      "Remembers an A press before landing (0 = off / original NES, 6 recommended).",
      NES_OPT_INT, offsetof(NesConfig, jump_buffer_frames), 0, 15, 1, NULL, NULL, "f",
      NES_OPT_FLAG_NONE, kirby_jump_assist_set_jump_buffer_frames, NULL, NULL },
    { "coyote_time_frames", NES_OVERLAY_TAB_GAME, "Coyote Time (Frames)",
      "Grace window to jump after stepping off a ledge (0 = off / original NES, 6 recommended).",
      NES_OPT_INT, offsetof(NesConfig, coyote_time_frames), 0, 15, 1, NULL, NULL, "f",
      NES_OPT_FLAG_NONE, kirby_jump_assist_set_coyote_time_frames, NULL, NULL },
    { "hover_button_mode", NES_OVERLAY_TAB_GAME, "Hover Button",
      "Controls used to puff up and hover (Up / Both / Jump).",
      NES_OPT_ENUM, offsetof(NesConfig, hover_button_mode), 0, 2, 1, s_kirby_hover_choices, NULL, NULL,
      NES_OPT_FLAG_NONE, kirby_jump_assist_set_hover_button_mode, NULL, NULL },
    { "keep_ability_on_hit", NES_OVERLAY_TAB_GAME, "Keep Ability on Hit",
      "Prevent always losing copy abilities on damage (Off / Modern chance / Always).",
      NES_OPT_ENUM, offsetof(NesConfig, keep_ability_on_hit), 0, 2, 1, s_kirby_keep_ability_choices, NULL, NULL,
      NES_OPT_FLAG_NONE, kirby_ability_retention_set_mode, NULL, NULL },
};

const struct NesOverlayOption *game_get_overlay_options(int *out_count) {
    if (out_count) {
        *out_count = (int)(sizeof(s_kirby_overlay_options) / sizeof(s_kirby_overlay_options[0]));
    }
    return s_kirby_overlay_options;
}
#endif
