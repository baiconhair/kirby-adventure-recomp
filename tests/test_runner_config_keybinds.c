#define _POSIX_C_SOURCE 200809L
#include <ctype.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include <SDL.h>

#include "config.h"
#include "keybinds.h"
#include "pillarbox_border.h"

/* ---- Minimal SDL2 scancode & controller button stubs (zero libSDL2 dep) ---- */
typedef struct {
    SDL_Scancode sc;
    const char  *name;
} ScancodeEntry;

static const ScancodeEntry k_scancodes[] = {
    { SDL_SCANCODE_A,          "A" },
    { SDL_SCANCODE_B,          "B" },
    { SDL_SCANCODE_C,          "C" },
    { SDL_SCANCODE_D,          "D" },
    { SDL_SCANCODE_H,          "H" },
    { SDL_SCANCODE_I,          "I" },
    { SDL_SCANCODE_J,          "J" },
    { SDL_SCANCODE_K,          "K" },
    { SDL_SCANCODE_L,          "L" },
    { SDL_SCANCODE_M,          "M" },
    { SDL_SCANCODE_P,          "P" },
    { SDL_SCANCODE_Q,          "Q" },
    { SDL_SCANCODE_S,          "S" },
    { SDL_SCANCODE_W,          "W" },
    { SDL_SCANCODE_X,          "X" },
    { SDL_SCANCODE_Y,          "Y" },
    { SDL_SCANCODE_Z,          "Z" },
    { SDL_SCANCODE_RETURN,     "Return" },
    { SDL_SCANCODE_ESCAPE,     "Escape" },
    { SDL_SCANCODE_TAB,        "Tab" },
    { SDL_SCANCODE_SPACE,      "Space" },
    { SDL_SCANCODE_BACKSLASH,  "\\" },
    { SDL_SCANCODE_F1,         "F1" },
    { SDL_SCANCODE_F5,         "F5" },
    { SDL_SCANCODE_F12,        "F12" },
    { SDL_SCANCODE_RIGHT,      "Right" },
    { SDL_SCANCODE_LEFT,       "Left" },
    { SDL_SCANCODE_DOWN,       "Down" },
    { SDL_SCANCODE_UP,         "Up" },
    { SDL_SCANCODE_KP_MINUS,   "Keypad -" },
    { SDL_SCANCODE_KP_PLUS,    "Keypad +" },
    { SDL_SCANCODE_KP_1,       "Keypad 1" },
    { SDL_SCANCODE_KP_2,       "Keypad 2" },
    { SDL_SCANCODE_KP_3,       "Keypad 3" },
    { SDL_SCANCODE_KP_4,       "Keypad 4" },
    { SDL_SCANCODE_KP_5,       "Keypad 5" },
    { SDL_SCANCODE_KP_6,       "Keypad 6" },
    { SDL_SCANCODE_KP_7,       "Keypad 7" },
    { SDL_SCANCODE_KP_8,       "Keypad 8" },
    { SDL_SCANCODE_KP_9,       "Keypad 9" },
    { SDL_SCANCODE_KP_0,       "Keypad 0" },
    { SDL_SCANCODE_LCTRL,      "Left Ctrl" },
    { SDL_SCANCODE_LSHIFT,     "Left Shift" },
    { SDL_SCANCODE_LALT,       "Left Alt" },
};

static int stub_streq_ci(const char *a, const char *b) {
    if (!a || !b) return 0;
    while (*a && *b) {
        if (tolower((unsigned char)*a) != tolower((unsigned char)*b)) return 0;
        a++;
        b++;
    }
    return *a == '\0' && *b == '\0';
}

SDL_Scancode SDL_GetScancodeFromName(const char *name) {
    if (!name || !*name) return SDL_SCANCODE_UNKNOWN;
    for (size_t i = 0; i < sizeof(k_scancodes) / sizeof(k_scancodes[0]); i++) {
        if (stub_streq_ci(name, k_scancodes[i].name)) return k_scancodes[i].sc;
    }
    if (stub_streq_ci(name, "backslash")) return SDL_SCANCODE_BACKSLASH;
    return SDL_SCANCODE_UNKNOWN;
}

const char *SDL_GetScancodeName(SDL_Scancode scancode) {
    for (size_t i = 0; i < sizeof(k_scancodes) / sizeof(k_scancodes[0]); i++) {
        if (k_scancodes[i].sc == scancode) return k_scancodes[i].name;
    }
    return "";
}

typedef struct {
    SDL_GameControllerButton btn;
    const char              *name;
} PadBtnEntry;

static const PadBtnEntry k_pad_btns[] = {
    { SDL_CONTROLLER_BUTTON_A,             "a" },
    { SDL_CONTROLLER_BUTTON_B,             "b" },
    { SDL_CONTROLLER_BUTTON_X,             "x" },
    { SDL_CONTROLLER_BUTTON_Y,             "y" },
    { SDL_CONTROLLER_BUTTON_BACK,          "back" },
    { SDL_CONTROLLER_BUTTON_GUIDE,         "guide" },
    { SDL_CONTROLLER_BUTTON_START,         "start" },
    { SDL_CONTROLLER_BUTTON_LEFTSTICK,     "leftstick" },
    { SDL_CONTROLLER_BUTTON_RIGHTSTICK,    "rightstick" },
    { SDL_CONTROLLER_BUTTON_LEFTSHOULDER,  "leftshoulder" },
    { SDL_CONTROLLER_BUTTON_RIGHTSHOULDER, "rightshoulder" },
    { SDL_CONTROLLER_BUTTON_DPAD_UP,       "dpup" },
    { SDL_CONTROLLER_BUTTON_DPAD_DOWN,     "dpdown" },
    { SDL_CONTROLLER_BUTTON_DPAD_LEFT,     "dpleft" },
    { SDL_CONTROLLER_BUTTON_DPAD_RIGHT,    "dpright" },
};

SDL_GameControllerButton SDL_GameControllerGetButtonFromString(const char *str) {
    if (!str || !*str) return SDL_CONTROLLER_BUTTON_INVALID;
    for (size_t i = 0; i < sizeof(k_pad_btns) / sizeof(k_pad_btns[0]); i++) {
        if (stub_streq_ci(str, k_pad_btns[i].name)) return k_pad_btns[i].btn;
    }
    return SDL_CONTROLLER_BUTTON_INVALID;
}

const char *SDL_GameControllerGetStringForButton(SDL_GameControllerButton button) {
    for (size_t i = 0; i < sizeof(k_pad_btns) / sizeof(k_pad_btns[0]); i++) {
        if (k_pad_btns[i].btn == button) return k_pad_btns[i].name;
    }
    return NULL;
}

/* ---- Test harness ---- */
static int g_failures = 0;
static int g_tests_run = 0;

#define EXPECT(cond, msg) do { \
    if (!(cond)) { \
        fprintf(stderr, "FAIL [%s:%d]: %s\n", __FILE__, __LINE__, msg); \
        g_failures++; \
    } \
} while (0)

static void write_text_file(const char *path, const char *content) {
    FILE *f = fopen(path, "wb");
    EXPECT(f != NULL, "fopen for write_text_file");
    if (!f) return;
    fwrite(content, 1, strlen(content), f);
    fclose(f);
}

static char *read_text_file(const char *path) {
    FILE *f = fopen(path, "rb");
    if (!f) return NULL;
    fseek(f, 0, SEEK_END);
    long sz = ftell(f);
    fseek(f, 0, SEEK_SET);
    if (sz < 0) { fclose(f); return NULL; }
    char *buf = (char *)malloc((size_t)sz + 1);
    if (!buf) { fclose(f); return NULL; }
    size_t n = fread(buf, 1, (size_t)sz, f);
    buf[n] = '\0';
    fclose(f);
    return buf;
}

/* ---- Config tests ---- */
static void test_config_defaults_and_roundtrip(const char *tmpdir) {
    g_tests_run++;
    NesConfig d;
    memset(&d, 0xAA, sizeof(d));
    config_set_defaults(&d);

    EXPECT(d.window_scale == 3 && d.fullscreen == 0 && d.integer_scale == 1, "default display scale/fs");
    EXPECT(d.linear_filter == 0 && d.widescreen == 0 && d.aspect_mode == 0, "default filter/widescreen");
    EXPECT(d.crt_aspect == 0 && d.overscan_crop == 0 && d.palette == 0, "default crt/overscan/palette");
    EXPECT(d.pillarbox_border == 0 && d.border_intensity == 50, "default pillarbox border");
    EXPECT(d.volume == 100 && d.stereo_sfx == 0 && d.stereo_sfx_width == 75, "default audio");
    EXPECT(d.player_src[0] == 3 && d.player_src[1] == 2 && d.deadzone[0] == 30, "default input seats");
    EXPECT(d.clean_scrolling == 1 && d.expand_hud == 1 && d.margin_style == 1, "default widescreen extras");
    EXPECT(d.no_slowdown == 0 && d.overclock_pct == 100, "default overclock");
    EXPECT(d.smooth_sprites == 0 && d.wide_actors == 0 && d.reflections == 0, "default visual toggles");
    EXPECT(d.underwater_translucency == 0 && d.emissive_lights == 0, "default water/emissive");
    EXPECT(d.ability_colors == 0 && d.animated_stars == 0, "default ability colors/stars");
    EXPECT(d.jump_buffer_frames == 0 && d.coyote_time_frames == 0 && d.hover_button_mode == 0, "default jump assist");

    /* Mutate every field to non-default, save, scramble, reload, assert exact roundtrip */
    char cfg_file[512];
    snprintf(cfg_file, sizeof(cfg_file), "%s/roundtrip.ini", tmpdir);

    config_set_defaults(&g_nes_config);
    g_nes_config.window_scale = 5;
    g_nes_config.fullscreen = 2;
    g_nes_config.integer_scale = 0;
    g_nes_config.linear_filter = 1;
    g_nes_config.renderer = 1;
    g_nes_config.widescreen = 1;
    g_nes_config.aspect_mode = 2;
    g_nes_config.zoom_mode = 2;
    g_nes_config.crt_aspect = 1;
    g_nes_config.overscan_crop = 1;
    g_nes_config.palette = 2;
    g_nes_config.pillarbox_border = PILLARBOX_BORDER_BEZEL;
    g_nes_config.border_intensity = 85;
    g_nes_config.volume = 42;
    g_nes_config.stereo_sfx = 1;
    g_nes_config.stereo_sfx_width = 90;
    g_nes_config.player_src[0] = 1;
    g_nes_config.player_src[1] = 2;
    g_nes_config.deadzone[0] = 15;
    g_nes_config.deadzone[1] = 45;
    g_nes_config.skip_launcher = 1;
    g_nes_config.overlay_hint_shown = 1;
    snprintf(g_nes_config.netplay_player_name, sizeof(g_nes_config.netplay_player_name), "KirbyP1");
    snprintf(g_nes_config.netplay_lobby_url, sizeof(g_nes_config.netplay_lobby_url), "ws://example.test:9000");
    g_nes_config.hdpack_enabled = 0;
    snprintf(g_nes_config.hdpack_dir, sizeof(g_nes_config.hdpack_dir), "/opt/hdpack");
    snprintf(g_nes_config.player_gamepad_guid[0], sizeof(g_nes_config.player_gamepad_guid[0]), "03000000deadbeef");
    g_nes_config.no_slowdown = 1;
    g_nes_config.overclock_pct = 200;
    g_nes_config.smooth_sprites = 1;
    g_nes_config.wide_actors = 1;
    g_nes_config.reflections = 1;
    g_nes_config.underwater_translucency = 1;
    g_nes_config.emissive_lights = 1;
    g_nes_config.ability_colors = 2;
    g_nes_config.animated_stars = 1;
    g_nes_config.clean_scrolling = 0;
    g_nes_config.expand_hud = 0;
    g_nes_config.margin_style = 3;
    g_nes_config.jump_buffer_frames = 8;
    g_nes_config.coyote_time_frames = 7;
    g_nes_config.hover_button_mode = 2;

    config_save(cfg_file);
    config_set_defaults(&g_nes_config);
    config_load(cfg_file);

    EXPECT(g_nes_config.window_scale == 5 && g_nes_config.fullscreen == 2, "roundtrip window_scale/fullscreen");
    EXPECT(g_nes_config.integer_scale == 0 && g_nes_config.linear_filter == 1 && g_nes_config.renderer == 1, "roundtrip scaling/renderer");
    EXPECT(g_nes_config.widescreen == 1 && g_nes_config.aspect_mode == 2 && g_nes_config.zoom_mode == 2, "roundtrip aspect/zoom");
    EXPECT(g_nes_config.crt_aspect == 1 && g_nes_config.overscan_crop == 1 && g_nes_config.palette == 2, "roundtrip crt/overscan/palette");
    EXPECT(g_nes_config.pillarbox_border == PILLARBOX_BORDER_BEZEL && g_nes_config.border_intensity == 85, "roundtrip border");
    EXPECT(g_nes_config.volume == 42 && g_nes_config.stereo_sfx == 1 && g_nes_config.stereo_sfx_width == 90, "roundtrip audio");
    EXPECT(g_nes_config.player_src[0] == 1 && g_nes_config.player_src[1] == 2, "roundtrip player_src");
    EXPECT(g_nes_config.deadzone[0] == 15 && g_nes_config.deadzone[1] == 45, "roundtrip deadzone");
    EXPECT(g_nes_config.skip_launcher == 1 && g_nes_config.overlay_hint_shown == 1, "roundtrip launcher flags");
    EXPECT(strcmp(g_nes_config.netplay_player_name, "KirbyP1") == 0, "roundtrip netplay_player_name");
    EXPECT(strcmp(g_nes_config.netplay_lobby_url, "ws://example.test:9000") == 0, "roundtrip netplay_lobby_url");
    EXPECT(g_nes_config.hdpack_enabled == 0 && strcmp(g_nes_config.hdpack_dir, "/opt/hdpack") == 0, "roundtrip hdpack");
    EXPECT(strcmp(g_nes_config.player_gamepad_guid[0], "03000000deadbeef") == 0, "roundtrip Player1Device");
    EXPECT(g_nes_config.no_slowdown == 1 && g_nes_config.overclock_pct == 200, "roundtrip overclock");
    EXPECT(g_nes_config.smooth_sprites == 1 && g_nes_config.wide_actors == 1, "roundtrip smooth/wide");
    EXPECT(g_nes_config.reflections == 1 && g_nes_config.underwater_translucency == 1, "roundtrip water");
    EXPECT(g_nes_config.emissive_lights == 1 && g_nes_config.ability_colors == 2 && g_nes_config.animated_stars == 1, "roundtrip lights/colors/stars");
    EXPECT(g_nes_config.clean_scrolling == 0 && g_nes_config.expand_hud == 0 && g_nes_config.margin_style == 3, "roundtrip scroll/hud/margin");
    EXPECT(g_nes_config.jump_buffer_frames == 8 && g_nes_config.coyote_time_frames == 7 && g_nes_config.hover_button_mode == 2, "roundtrip jump assist");
    remove(cfg_file);
}

static void test_config_clamping_aliases_and_malformed(const char *tmpdir) {
    g_tests_run++;
    char cfg_file[512];
    snprintf(cfg_file, sizeof(cfg_file), "%s/clamps.ini", tmpdir);

    /* Out-of-range bounds, aliases, malformed lines, comments, P2 legacy keyboard migration */
    write_text_file(cfg_file,
        "# leading comment\n"
        "; semicolon comment\n"
        "garbage_line_without_equals\n"
        "   \n"
        "[Display]\n"
        "WindowScale = 999\n"
        "Fullscreen = -4\n"
        "AspectMode = 99\n"
        "ZoomMode = -2\n"
        "Palette = 2C02\n"
        "PillarboxBorder = gradient\n"
        "BorderIntensity = 250\n"
        "BorderIntensity = invalid_nan\n"
        "[Audio]\n"
        "Volume = -10\n"
        "StereoSfxWidth = 500\n"
        "[Input]\n"
        "Player1Source = 99\n"
        "Player2Source = 1\n"
        "Player1Deadzone = 999\n"
        "[Enhancements]\n"
        "OverclockPercent = 999\n"
        "WaterReflections = 1\n"
        "WaterTransparency = 1\n"
        "KirbyAbilityColors = expanded\n"
        "MarginStyle = mist\n"
        "jump_buffer = true\n"
        "coyote_time = 99\n"
        "hover_button = a+up\n"
        "UnknownFutureKey = 42\n");

    config_load(cfg_file);
    EXPECT(g_nes_config.window_scale == 8, "WindowScale clamped high to 8");
    EXPECT(g_nes_config.fullscreen == 0, "Fullscreen clamped low to 0");
    EXPECT(g_nes_config.aspect_mode == 4, "AspectMode clamped high to 4");
    EXPECT(g_nes_config.zoom_mode == 0, "ZoomMode clamped low to 0");
    EXPECT(g_nes_config.palette == 1, "Palette '2C02' case-insensitive -> 1");
    EXPECT(g_nes_config.pillarbox_border == PILLARBOX_BORDER_GRADIENT, "PillarboxBorder 'gradient'");
    EXPECT(g_nes_config.border_intensity == 100, "BorderIntensity clamped 250->100 and invalid token keeps 100");
    EXPECT(g_nes_config.volume == 0, "Volume clamped low to 0");
    EXPECT(g_nes_config.stereo_sfx_width == 100, "StereoSfxWidth clamped high to 100");
    EXPECT(g_nes_config.player_src[0] == 3, "Player1Source clamped high to 3");
    EXPECT(g_nes_config.player_src[1] == 0, "Legacy Player2Source=1 (keyboard) migrated to 0");
    EXPECT(g_nes_config.deadzone[0] == 100, "Player1Deadzone clamped high to 100");
    EXPECT(g_nes_config.overclock_pct == 400, "OverclockPercent clamped high to 400");
    EXPECT(g_nes_config.reflections == 1 && g_nes_config.underwater_translucency == 1, "legacy water aliases parsed");
    EXPECT(g_nes_config.ability_colors == 2, "KirbyAbilityColors 'expanded' -> 2");
    EXPECT(g_nes_config.margin_style == 3, "MarginStyle 'mist' -> 3");
    EXPECT(g_nes_config.jump_buffer_frames == 6, "jump_buffer 'true' -> default 6");
    EXPECT(g_nes_config.coyote_time_frames == 15, "coyote_time 99 clamped to 15");
    EXPECT(g_nes_config.hover_button_mode == 1, "hover_button 'a+up' -> 1 (both)");

    /* Empty file & missing file -> pure defaults */
    char empty_file[512], missing_file[512];
    snprintf(empty_file, sizeof(empty_file), "%s/empty.ini", tmpdir);
    snprintf(missing_file, sizeof(missing_file), "%s/does_not_exist.ini", tmpdir);
    write_text_file(empty_file, "");
    config_load(empty_file);
    EXPECT(g_nes_config.volume == 100 && g_nes_config.window_scale == 3 && g_nes_config.emissive_lights == 0,
           "empty INI yields built-in defaults");

    g_nes_config.volume = 12;
    remove(missing_file);
    config_load(missing_file);
    EXPECT(g_nes_config.volume == 100, "missing INI resets to built-in defaults");

    /* Persisted snapshot isolation + CONFIG_SAVE_INT_FIELD */
    char snap_file[512];
    snprintf(snap_file, sizeof(snap_file), "%s/snapshot.ini", tmpdir);
    g_nes_config.emissive_lights = 1; /* Simulate CLI override not in persisted snapshot */
    CONFIG_SAVE_INT_FIELD(volume, 65, snap_file);
    config_load(snap_file);
    EXPECT(g_nes_config.volume == 65, "CONFIG_SAVE_INT_FIELD persisted volume=65");
    EXPECT(g_nes_config.emissive_lights == 0, "persisted snapshot did not leak CLI-only emissive_lights=1");

    /* RECOMPLAUNCHER_DATA controls nesrecomp_exe_dir() and config_path() */
    setenv("RECOMPLAUNCHER_DATA", tmpdir, 1);
    char exe_dir[512];
    nesrecomp_exe_dir(exe_dir, sizeof(exe_dir));
    char expected_dir[520];
    snprintf(expected_dir, sizeof(expected_dir), "%s/", tmpdir);
    EXPECT(strcmp(exe_dir, expected_dir) == 0, "nesrecomp_exe_dir honors RECOMPLAUNCHER_DATA");
    char expected_cfg[540];
    snprintf(expected_cfg, sizeof(expected_cfg), "%s/config.ini", tmpdir);
    EXPECT(strcmp(config_path(), expected_cfg) == 0, "config_path points to RECOMPLAUNCHER_DATA/config.ini");
    unsetenv("RECOMPLAUNCHER_DATA");

    remove(cfg_file);
    remove(empty_file);
    remove(snap_file);
}

/* ---- Keybinds tests ---- */
static void test_keybinds_defaults_autogen_and_read(const char *tmpdir) {
    g_tests_run++;
    char dir1[512], ini1[540], fake_exe[540];
    snprintf(dir1, sizeof(dir1), "%s/kb_default", tmpdir);
    mkdir(dir1, 0755);
    snprintf(ini1, sizeof(ini1), "%s/keybinds.ini", dir1);
    snprintf(fake_exe, sizeof(fake_exe), "%s/kirby_recomp", dir1);
    remove(ini1);
    unsetenv("RECOMPLAUNCHER_DATA");

    keybinds_init(fake_exe);
    const KeyBinds *kb = keybinds_get();
    EXPECT(kb->p1.a == SDL_SCANCODE_Z && kb->p1.b == SDL_SCANCODE_X, "default P1 A/B");
    EXPECT(kb->p1.select == SDL_SCANCODE_BACKSLASH && kb->p1.start == SDL_SCANCODE_RETURN, "default P1 Select/Start");
    EXPECT(kb->p1.up == SDL_SCANCODE_UP && kb->p1.down == SDL_SCANCODE_DOWN &&
           kb->p1.left == SDL_SCANCODE_LEFT && kb->p1.right == SDL_SCANCODE_RIGHT, "default P1 D-pad");
    EXPECT(keybinds_zapper_mouse() == 1 && keybinds_zapper_crosshair() == 1, "default zapper on");
    EXPECT(keybinds_camera_key(NES_CAMERA_RESET) == SDL_SCANCODE_KP_5, "default camera reset KP_5");
    EXPECT(keybinds_camera_action_for_scancode(SDL_SCANCODE_KP_0) == NES_CAMERA_TOGGLE, "camera lookup KP_0");
    EXPECT(keybinds_camera_action_for_scancode(SDL_SCANCODE_UNKNOWN) == -1, "unknown scancode -> -1");

    const GamepadBinds *pad1 = keybinds_get_pad(1);
    EXPECT(pad1->deadzone == 16000 && pad1->analog_dpad == 1, "default pad1 deadzone/analog");
    EXPECT(pad1->btn_mask[0] == ((1u << SDL_CONTROLLER_BUTTON_A) | (1u << SDL_CONTROLLER_BUTTON_B)),
           "default pad1 A mask = a|b");
    EXPECT(pad1->btn_mask[1] == ((1u << SDL_CONTROLLER_BUTTON_X) | (1u << SDL_CONTROLLER_BUTTON_Y)),
           "default pad1 B mask = x|y");

    /* Auto-generated keybinds.ini must exist on disk */
    char *gen = read_text_file(ini1);
    EXPECT(gen != NULL && strstr(gen, "[player1]") != NULL && strstr(gen, "[gamepad1]") != NULL,
           "keybinds_init auto-generated keybinds.ini");
    free(gen);

    /* Verify keybinds_read_player() bitmask mapping */
    uint8_t keys[SDL_NUM_SCANCODES];
    memset(keys, 0, sizeof(keys));
    keys[SDL_SCANCODE_Z] = 1;
    keys[SDL_SCANCODE_RIGHT] = 1;
    keys[SDL_SCANCODE_RETURN] = 1;
    EXPECT(keybinds_read_player(keys, 1) == (0x80u | 0x10u | 0x01u), "read_player maps A+Start+Right");
    EXPECT(keybinds_read_player(keys, 2) == 0, "P2 keyboard disabled in 2-seat mode");
    EXPECT(keybinds_read_player(keys, 0) == 0 && keybinds_read_player(keys, 9) == 0, "out-of-range seat returns 0");

    remove(ini1);
    rmdir(dir1);
}

static void test_keybinds_custom_parsing_and_hotkey_backfill(const char *tmpdir) {
    g_tests_run++;
    char dir2[512], ini2[540], fake_exe[540];
    snprintf(dir2, sizeof(dir2), "%s/kb_custom", tmpdir);
    mkdir(dir2, 0755);
    snprintf(ini2, sizeof(ini2), "%s/keybinds.ini", dir2);
    snprintf(fake_exe, sizeof(fake_exe), "%s/kirby_recomp", dir2);

    /* Write custom keybinds with Tab->Backslash migration, custom pad deadzone, and partial [hotkeys] */
    write_text_file(ini2,
        "[player1]\n"
        "a = Space\n"
        "b = X\n"
        "select = Tab\n"
        "start = Return\n"
        "up = W\n"
        "down = S\n"
        "left = A\n"
        "right = D\n"
        "\n"
        "[camera]\n"
        "look_up = I\n"
        "toggle = None\n"
        "\n"
        "[zapper]\n"
        "mouse = false\n"
        "crosshair = 0\n"
        "\n"
        "[gamepad1]\n"
        "a = a, x\n"
        "b = none\n"
        "deadzone = 8000\n"
        "analog = false\n"
        "\n"
        "[hotkeys]\n"
        "# user custom comment\n"
        "margin_style = Ctrl+Shift+M\n"
        "expand_hud = none\n"
        "emissive_lights = F1\n"
        "pillarbox_border = Space\n");

    keybinds_init(fake_exe);
    const KeyBinds *kb = keybinds_get();
    EXPECT(kb->p1.a == SDL_SCANCODE_SPACE && kb->p1.up == SDL_SCANCODE_W, "custom P1 keys loaded");
    EXPECT(kb->p1.select == SDL_SCANCODE_BACKSLASH, "Tab select auto-migrated to Backslash");
    EXPECT(keybinds_is_p1_key(SDL_SCANCODE_SPACE) == 1 && keybinds_is_p1_key(SDL_SCANCODE_P) == 0, "is_p1_key accurate");
    EXPECT(keybinds_camera_key(NES_CAMERA_LOOK_UP) == SDL_SCANCODE_I, "custom camera key I");
    EXPECT(keybinds_camera_key(NES_CAMERA_TOGGLE) == SDL_SCANCODE_UNKNOWN, "camera None unbinds");
    EXPECT(keybinds_zapper_mouse() == 0 && keybinds_zapper_crosshair() == 0, "zapper false/0 parsed");

    const GamepadBinds *pad1 = keybinds_get_pad(1);
    EXPECT(pad1->btn_mask[0] == ((1u << SDL_CONTROLLER_BUTTON_A) | (1u << SDL_CONTROLLER_BUTTON_X)),
           "custom pad1 a = a, x");
    EXPECT(pad1->btn_mask[1] == 0u, "custom pad1 b = none -> 0");
    EXPECT(pad1->deadzone == 8000 && pad1->analog_dpad == 0, "custom pad1 deadzone=8000 analog=false");

    /* Register 5 hotkeys (4 present in INI, 1 missing 'ability_colors' -> must be backfilled!) */
    static const NesGameHotkeyDef defs[5] = {
        { "margin_style",     "Cycle margin",  SDL_SCANCODE_M, NES_HK_MOD_NONE },
        { "expand_hud",       "Toggle HUD",    SDL_SCANCODE_H, NES_HK_MOD_NONE },
        { "emissive_lights",  "Toggle lights", SDL_SCANCODE_L, NES_HK_MOD_NONE },
        { "pillarbox_border", "Cycle border",  SDL_SCANCODE_B, NES_HK_MOD_NONE },
        { "ability_colors",   "Cycle colors",  SDL_SCANCODE_C, NES_HK_MOD_NONE },
    };
    keybinds_register_hotkeys(defs, 5);

    /* 0: margin_style = Ctrl+Shift+M */
    NesHotkeyBinding b0 = keybinds_hotkey_get(0);
    EXPECT(b0.scancode == SDL_SCANCODE_M && b0.mods == (NES_HK_MOD_CTRL | NES_HK_MOD_SHIFT),
           "hotkey modifier combo Ctrl+Shift+M parsed");
    char fmt[64];
    EXPECT(keybinds_hotkey_format_by_key("margin_style", fmt, sizeof(fmt)) == 1 &&
           strcmp(fmt, "Ctrl+Shift+M") == 0, "hotkey format roundtrip Ctrl+Shift+M");

    uint8_t keys[SDL_NUM_SCANCODES];
    memset(keys, 0, sizeof(keys));
    keys[SDL_SCANCODE_M] = 1;
    EXPECT(keybinds_hotkey_down(0, keys, SDL_NUM_SCANCODES, KMOD_NONE) == 0, "modifier mismatch rejected");
    EXPECT(keybinds_hotkey_down(0, keys, SDL_NUM_SCANCODES, (SDL_Keymod)(KMOD_LCTRL | KMOD_LSHIFT)) == 1,
           "exact Ctrl+Shift+M triggers hotkey");

    /* 1: expand_hud = none -> disabled */
    EXPECT(keybinds_hotkey_get(1).scancode == SDL_SCANCODE_UNKNOWN, "hotkey 'none' disables");
    EXPECT(keybinds_hotkey_format_by_key("expand_hud", fmt, sizeof(fmt)) == 0, "disabled hotkey format returns 0");

    /* 2: emissive_lights = F1 (reserved) -> rejected back to default L */
    EXPECT(keybinds_hotkey_get(2).scancode == SDL_SCANCODE_L && keybinds_hotkey_get(2).mods == NES_HK_MOD_NONE,
           "reserved F1 rejected back to default L");
    EXPECT(keybinds_hotkey_format_by_key("emissive_lights", fmt, sizeof(fmt)) == 1 &&
           strcmp(fmt, "L") == 0, "default hotkey L formatted");

    /* 3: pillarbox_border = Space (collides with P1 A = Space) -> suppressed in down() and format() */
    keys[SDL_SCANCODE_SPACE] = 1;
    EXPECT(keybinds_hotkey_down(3, keys, SDL_NUM_SCANCODES, KMOD_NONE) == 0, "P1-colliding hotkey suppressed");
    EXPECT(keybinds_hotkey_format_by_key("pillarbox_border", fmt, sizeof(fmt)) == 0, "P1-colliding hotkey format returns 0");

    /* 4: ability_colors missing from INI -> defaulted to C AND backfilled on disk while preserving user comment */
    EXPECT(keybinds_hotkey_get(4).scancode == SDL_SCANCODE_C, "missing hotkey defaults to C");
    char *updated = read_text_file(ini2);
    EXPECT(updated != NULL &&
           strstr(updated, "# user custom comment") != NULL &&
           strstr(updated, "margin_style = Ctrl+Shift+M") != NULL &&
           strstr(updated, "ability_colors = C") != NULL,
           "missing hotkey backfilled into keybinds.ini preserving user edits and comments");
    free(updated);

    /* Unregistered hotkey returns 0 */
    EXPECT(keybinds_hotkey_format_by_key("nonexistent", fmt, sizeof(fmt)) == 0, "unknown hotkey format returns 0");

    remove(ini2);
    rmdir(dir2);
}

int main(void) {
    char tmpl[] = "/tmp/kirby_cfg_kb_XXXXXX";
    char *tmpdir = mkdtemp(tmpl);
    EXPECT(tmpdir != NULL, "mkdtemp succeeded");
    if (!tmpdir) return 1;

    test_config_defaults_and_roundtrip(tmpdir);
    test_config_clamping_aliases_and_malformed(tmpdir);
    test_keybinds_defaults_autogen_and_read(tmpdir);
    test_keybinds_custom_parsing_and_hotkey_backfill(tmpdir);

    rmdir(tmpdir);

    if (g_failures != 0) {
        fprintf(stderr, "test_runner_config_keybinds: %d failure(s) across %d test groups\n",
                g_failures, g_tests_run);
        return 1;
    }
    printf("PASS: test_runner_config_keybinds (%d test groups passed)\n", g_tests_run);
    return 0;
}
