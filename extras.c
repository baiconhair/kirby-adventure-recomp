/*
 * extras.c — Kirby's Adventure (USA) runner hooks
 * Implements game_extras.h for NESRecomp runner.
 */
#include "game_extras.h"
#include "nes_runtime.h"
#include "config.h"
#include "apu.h"
#include <SDL.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* Forward declarations of generated recompiled vectors */
void func_RESET(void);
void func_NMI(void);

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
    return 0xD7794AFCu;
}

const char *game_get_name(void) {
    return "Kirby's Adventure (USA)";
}

#include "kirby_column_oracle.h"
#include "kirby_widescreen_renderer.h"
#include "nes_video.h"

static int s_test_column_oracle = 0;

void game_on_init(void) {
    kirby_widescreen_init();
    const char *ws_env = getenv("NESRECOMP_WIDESCREEN");
    if (ws_env && *ws_env && strcmp(ws_env, "0") != 0) {
        nes_video_set_aspect_mode(NES_ASPECT_16_9);
    }
}

void game_on_frame(uint64_t frame_count) {
    (void)frame_count;
}

extern void runner_screenshot(const char *path);
static int s_widescreen_shots = 0;

void game_post_nmi(uint64_t frame_count) {
    if (s_test_column_oracle) {
        kirby_column_oracle_check_frame(frame_count);
    }
    if (s_widescreen_shots) {
        if (frame_count == 1500 || frame_count == 2500 || frame_count == 3500 ||
            frame_count == 4500 || frame_count == 5600) {
            char shot_path[256];
            snprintf(shot_path, sizeof(shot_path), "docs/kirby_widescreen/screenshots/frame_%04llu.png",
                     (unsigned long long)frame_count);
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
        g_nes_config.no_slowdown = (pct > 0) ? 1 : 0;
        g_nes_config.overclock_pct = pct;
        runtime_set_overclock_pct(g_nes_config.no_slowdown ? g_nes_config.overclock_pct : 0);
        return 1;
    }
    if (strcmp(key, "--widescreen") == 0) {
        NesAspectMode mode = NES_ASPECT_16_9;
        if (val && nes_video_aspect_from_name(val, &mode)) {
            nes_video_set_aspect_mode(mode);
        } else {
            nes_video_set_aspect_mode(NES_ASPECT_16_9);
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
    if (strcmp(key, "--test-column-oracle") == 0) {
        s_test_column_oracle = 1;
        static int oracle_reg = 0;
        if (!oracle_reg) {
            atexit(kirby_column_oracle_summary);
            oracle_reg = 1;
        }
        return 1;
    }
    if (strcmp(key, "--widescreen-shots") == 0) {
        s_widescreen_shots = 1;
        return 1;
    }
    return 0;
}

const char *game_arg_usage(void) {
    return "  --widescreen [mode]       Enable widescreen mode (16:9, 21:9, fit; default 16:9)\n"
           "  --widescreen-shots        Capture milestone widescreen screenshots\n"
           "  --overclock <pct>         Set CPU overclock percentage (0 disables, default 100)\n"
           "  --lag-report <path>       Output JSON lag-frame report to path or '-' for stdout\n"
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
    (void)framebuf;
}

void game_fill_frame_record(void *record) {
    (void)record;
}

int game_handle_debug_cmd(const char *cmd, int id, const char *json) {
    (void)cmd;
    (void)id;
    (void)json;
    return 0;
}
