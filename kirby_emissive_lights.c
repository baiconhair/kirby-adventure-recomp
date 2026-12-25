#include "kirby_emissive_lights.h"
#include "kirby_widescreen_renderer.h"
#include "kirby_room_state.h"
#include "nes_runtime.h"
#include "nes_video.h"
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define EMISSIVE_MAX_LIGHTS     16
#define EMISSIVE_MAX_RADIUS     40
#define EMISSIVE_KIRBY_SLOT     1
#define EMISSIVE_TOTAL_SLOTS    18

/* Copy Ability IDs in RAM $05E3 (0xFF = Normal / None). */
#define ABILITY_FIRE            0x00
#define ABILITY_SPARK           0x01
#define ABILITY_FIREBALL        0x04
#define ABILITY_LASER           0x05
#define ABILITY_BEAM            0x0F
#define ABILITY_CRASH           0x13
#define ABILITY_LIGHT           0x14
#define ABILITY_UFO             0x17
#define ABILITY_STAR_ROD        0x18

/* Entity class IDs in SRAM $6128 + slot (0x00..0x6F; bit 7 set = inactive).
 * Verified from live gameplay LightDump traces. */
#define ENT_CLASS_KIRBY_FX      0x02  /* sub0=0x01 frame=0x56/0x57: Spark arcs (frame=0x0A is dust) */
#define ENT_CLASS_KIRBY_PROJ    0x03  /* sub0=0x03 Beam/UFO laser, 0x05 Fire, 0x0A Spit Star, 0x19 UFO charge (0x02 is Air Puff) */
#define ENT_CLASS_ABILITY_STAR  0x05  /* sub0=0x01: Dropped bouncing Ability Star (sub0=0x00 is normal item) */
#define ENT_CLASS_WARP_STAR     0x06  /* sub0=0x00 frame=0x10/0x12: idle Warp Star; sub0=0x02 frame=0x24: Star Rod piece; sub0=0x07: burst */
#define ENT_CLASS_BOSS_FX       0x0D  /* sub0=0x0C frame=0x04: boss defeat explosions */
#define ENT_CLASS_COOL_SPOOK    0x37  /* Cool Spook (Light ability enemy) */
#define ENT_CLASS_KRACKO        0x3D  /* Kracko (sub0=0x7F: lightning beam segments) */
#define ENT_CLASS_NIGHTMARE_ORB 0x3F  /* Nightmare Orb (s==boss_slot: body; s!=boss_slot: cosmic shots) */
#define ENT_CLASS_SHINE_BRIGHT  0x45  /* Mr. Shine (frame<0x20) & Mr. Bright (frame>=0x20) */
#define ENT_CLASS_NIGHTMARE_WIZ 0x4E  /* Nightmare Wizard body */
#define ENT_CLASS_ENEMY_BEAM    0x50  /* Waddle Doo beam orbs */
#define ENT_CLASS_ENEMY_LASER   0x51  /* Laser Ball laser shot */
#define ENT_CLASS_ENEMY_SPARK   0x52  /* Sparky electric sparks */
#define ENT_CLASS_ENEMY_FIREB   0x54  /* Hot Head launched fireball */
#define ENT_CLASS_ENEMY_FIRE    0x56  /* Hot Head flame stream */
#define ENT_CLASS_SB_PROJ       0x5C  /* Mr. Shine & Mr. Bright attacks (sunbeam, floor flame, fireball, crescent, stars) */
#define ENT_CLASS_HMOLE_MISSILE 0x5D  /* Heavy Mole missiles (sub0=0x02: active rocket exhaust) */
#define ENT_CLASS_NM_STARS      0x60  /* Nightmare Wizard star volleys & floor burst stars */
#define ENT_CLASS_NM_SPIRAL     0x61  /* Nightmare Wizard spiral/vortex wave */
#define ENT_CLASS_NM_VORTEX     0x62  /* Nightmare Wizard swooping/exposed vortex core */
#define ENT_CLASS_DEDEDE_STARS  0x64  /* King Dedede hammer/slam stars (sub0=0x09) */

typedef struct {
    int16_t  wx;
    int16_t  wy;
    uint8_t  radius;
    uint8_t  r;
    uint8_t  g;
    uint8_t  b;
    uint8_t  intensity;  /* 0..255 base intensity before env_scale */
    uint8_t  priority;
} EmissiveLight;

static int s_enabled = 0;
static int s_dump_enabled = -1;
static int s_pixels_lit_this_frame = 0;
static int s_sources_this_frame = 0;

/* Change-tracking state for NESRECOMP_LIGHT_DUMP=1 so even 1-frame projectiles
 * are logged without spamming unchanged slots every frame. */
static uint8_t s_dump_last_cls[EMISSIVE_TOTAL_SLOTS];
static uint8_t s_dump_last_sub0[EMISSIVE_TOTAL_SLOTS];

/* Precomputed fixed-point Q8.8 reciprocal of R^2 for R in [1..EMISSIVE_MAX_RADIUS]. */
static uint16_t s_inv_r2_lut[EMISSIVE_MAX_RADIUS + 1];
static int      s_luts_init = 0;

/* 4x4 Bayer ordered dither matrix (values 0..15), anchored in world coordinates
 * so dithering moves with the world rather than creating a screen-door artifact. */
static const uint8_t s_bayer4[4][4] = {
    {  0,  8,  2, 10 },
    { 12,  4, 14,  6 },
    {  3, 11,  1,  9 },
    { 15,  7, 13,  5 }
};

static void ensure_luts(void) {
    if (s_luts_init) return;
    s_inv_r2_lut[0] = 0;
    for (int r = 1; r <= EMISSIVE_MAX_RADIUS; r++) {
        int v = (256 * 256) / (r * r);
        if (v > 65535) v = 65535;
        s_inv_r2_lut[r] = (uint16_t)v;
    }
    s_luts_init = 1;
}

static inline int dump_enabled(void) {
    if (s_dump_enabled < 0) {
        const char *e = getenv("NESRECOMP_LIGHT_DUMP");
        s_dump_enabled = (e && *e && e[0] != '0') ? 1 : 0;
    }
    return s_dump_enabled;
}

void kirby_emissive_lights_init(void) {
    ensure_luts();
    s_pixels_lit_this_frame = 0;
    s_sources_this_frame = 0;
    memset(s_dump_last_cls, 0xFF, sizeof(s_dump_last_cls));
    memset(s_dump_last_sub0, 0xFF, sizeof(s_dump_last_sub0));
}

void kirby_emissive_lights_set_enabled(int enabled) {
    s_enabled = enabled ? 1 : 0;
}

int kirby_emissive_lights_is_enabled(void) {
    return s_enabled;
}

int kirby_emissive_lights_rendered_pixels(void) {
    return s_pixels_lit_this_frame;
}

int kirby_emissive_lights_active_sources(void) {
    return s_sources_this_frame;
}

static inline uint32_t rgb_luma(uint32_t rgb) {
    uint32_t r = (rgb >> 16) & 0xFFu;
    uint32_t g = (rgb >> 8)  & 0xFFu;
    uint32_t b =  rgb        & 0xFFu;
    return (r * 77u + g * 150u + b * 29u) >> 8;
}

static inline uint32_t rgb_max_chan(uint32_t rgb) {
    uint32_t r = (rgb >> 16) & 0xFFu;
    uint32_t g = (rgb >> 8)  & 0xFFu;
    uint32_t b =  rgb        & 0xFFu;
    uint32_t m = (r > g) ? r : g;
    return (m > b) ? m : b;
}

/* Returns 1 when a drawn BG tile pixel (non-sky/backdrop) exists at (fb_x, y),
 * and writes the pre-sprite BG color to *out_bg_color when available.
 * Note: ppu_renderer's bg_opq_snap / bg_col_snap are already in framebuffer X
 * coordinates (0..out_w-1), NOT native-relative coordinates (fb_x - native_x0). */
static inline int sample_bg_pixel_info(int fb_x, int y,
                                       const uint8_t *bg_opq_snap,
                                       const uint32_t *bg_col_snap, int bg_snap_w,
                                       const uint32_t *framebuf, int out_w,
                                       uint32_t bg_universal,
                                       uint32_t *out_bg_color, int *out_has_bg_color) {
    uint32_t c;
    int opq;
    if (kirby_widescreen_get_bg_pixel(fb_x, y, &c, &opq)) {
        *out_bg_color = c;
        *out_has_bg_color = 1;
        return opq;
    }
    if (bg_opq_snap && fb_x >= 0 && fb_x < bg_snap_w) {
        size_t off = (size_t)y * (size_t)bg_snap_w + (size_t)fb_x;
        if (bg_col_snap) {
            *out_bg_color = bg_col_snap[off];
            *out_has_bg_color = 1;
        } else {
            *out_bg_color = bg_universal;
            *out_has_bg_color = 0;
        }
        return (bg_opq_snap[off] != 0) ? 1 : 0;
    }
    *out_bg_color = bg_universal;
    *out_has_bg_color = 0;
    return (framebuf[(size_t)y * (size_t)out_w + (size_t)fb_x] != bg_universal) ? 1 : 0;
}

static inline int pal_max_nes_row(int start, int count) {
    /* Returns highest NES brightness row (0..3) among non-black entries, or -1 if all black. */
    int max_row = -1;
    for (int i = 0; i < count; i++) {
        uint8_t idx = g_ppu_pal[start + i] & 0x3F;
        if ((idx & 0x0F) >= 0x0E || idx == 0x0D) continue; /* NES black entries */
        int row = (idx >> 4) & 3;
        if (row > max_row) max_row = row;
    }
    return max_row;
}

/* Computes ambient modulation scale (0..256) from active playfield BG palettes
 * g_ppu_pal[0..11] (excluding BG palette 3 at $3F0C..$3F0F, which is the HUD palette).
 * Sets *out_dark_room = 1 when playfield BG palettes are dark/black (unlit dark room
 * awaiting Light — e.g. 0F 0F 0F 13 / 0F 0F 0F 13 / 0F 0F 0F 0F) while Kirby's
 * sprite palette ($3F11..$3F13) and HUD palette ($3F0D..$3F0F) are at normal brightness
 * -> Torch mode.
 * Returns 0 during screen fades (door transitions) and full-screen blackouts. */
static int compute_env_scale(int *out_dark_room) {
    *out_dark_room = 0;

    /* Suppress lighting during palette fades (e.g. entering/exiting doors):
     * Kirby's Adventure fades all 32 palette entries together by -0x10 per step,
     * so both the HUD ($3F0D..$3F0F, normally containing $37/$30) and Kirby's
     * sprite palette ($3F11..$3F13, normally containing $3x) drop below row 3
     * simultaneously, whereas real dark rooms keep both HUD and Kirby at full
     * brightness. */
    int hud_row  = pal_max_nes_row(13, 3);
    int spr0_row = pal_max_nes_row(17, 3);
    if (hud_row < 3 && spr0_row < 3) {
        return 0;
    }

    uint32_t fg_luma_sum = 0;
    uint32_t max_pf_luma = 0;
    int fg_count = 0;
    int black_pf_count = 0;

    uint32_t bg0_rgb = g_nes_palette[g_ppu_pal[0] & 0x3F];
    uint32_t bg0_luma = rgb_luma(bg0_rgb);
    uint32_t bg0_max = rgb_max_chan(bg0_rgb);

    /* Playfield uses BG sub-palettes 0, 1, 2 (indices 1..11, skipping backdrop mirrors 4, 8).
     * Sub-palette 3 (12..15) is the HUD palette and stays bright even in dark rooms. */
    for (int i = 1; i < 12; i++) {
        if ((i & 3) == 0) continue;
        uint32_t c = g_nes_palette[g_ppu_pal[i] & 0x3F];
        uint32_t mc = rgb_max_chan(c);
        uint32_t lu = rgb_luma(c);
        if (mc < 16u) {
            black_pf_count++;
        }
        if (lu > max_pf_luma) max_pf_luma = lu;
        fg_luma_sum += lu;
        fg_count++;
    }

    uint32_t max_spr0_chan = 0;
    for (int i = 17; i < 20; i++) {
        uint32_t mc = rgb_max_chan(g_nes_palette[g_ppu_pal[i] & 0x3F]);
        if (mc > max_spr0_chan) max_spr0_chan = mc;
    }

    if (bg0_max < 16u && black_pf_count == 9) {
        if (max_spr0_chan >= 32u) {
            *out_dark_room = 1;
            return 256; /* Pitch-black dark room -> Torch mode */
        }
        return 0; /* Full screen blackout / fade-out */
    }

    /* Dark rooms like room $00EA use black for most playfield colors (7/9 = 0x0F)
     * plus a single dark-purple silhouette color (0x13, luma ~38) for doors/edges. */
    if (bg0_max < 16u && black_pf_count >= 6 && max_pf_luma < 72u && max_spr0_chan >= 32u) {
        *out_dark_room = 1;
        return 256; /* Unlit dark room -> Torch mode */
    }

    uint32_t avg_fg_luma = (fg_count > 0) ? (fg_luma_sum / (uint32_t)fg_count) : bg0_luma;
    /* Weight universal backdrop higher so dark caves/night skies read clearly as dark. */
    int scene_luma = (int)((bg0_luma * 5u + avg_fg_luma * 3u) >> 3);

    if (scene_luma <= 48)  return 256; /* 100% in caves / night / dark boss arenas */
    if (scene_luma >= 150) return 96;  /* ~37% in bright daytime stages */

    /* Linear interpolation from 256 at luma=48 down to 96 at luma=150. */
    int t = scene_luma - 48; /* 0..102 */
    return 256 - ((t * 160) / 102);
}

static inline int slot_is_visible(int slot) {
    if (g_sram[(0x6128 - 0x6000) + slot] & 0x80) return 0; /* inactive */
    if (g_sram[(0x62FC - 0x6000) + slot] & 0x80) return 0; /* culled / hidden */
    if (g_sram[(0x62C6 - 0x6000) + slot] == 0xFF) return 0; /* no sprite frame */
    return 1;
}

static inline int16_t slot_world_x(int slot) {
    return (int16_t)(g_sram[(0x6074 - 0x6000) + slot] |
                     (g_sram[(0x6086 - 0x6000) + slot] << 8));
}

static inline int16_t slot_world_y(int slot) {
    return (int16_t)(g_sram[(0x6098 - 0x6000) + slot] |
                     (g_sram[(0x60AA - 0x6000) + slot] << 8));
}

static void push_light(EmissiveLight *lights, int *count,
                       int16_t wx, int16_t wy, uint8_t radius,
                       uint8_t r, uint8_t g, uint8_t b,
                       uint8_t intensity, uint8_t priority) {
    if (radius == 0 || intensity == 0) return;
    if (radius > EMISSIVE_MAX_RADIUS) radius = EMISSIVE_MAX_RADIUS;

    int idx = *count;
    if (idx < EMISSIVE_MAX_LIGHTS) {
        (*count)++;
    } else {
        int worst = 0;
        for (int i = 1; i < EMISSIVE_MAX_LIGHTS; i++) {
            if (lights[i].priority < lights[worst].priority) worst = i;
        }
        if (priority <= lights[worst].priority) return;
        idx = worst;
    }

    lights[idx].wx = wx;
    lights[idx].wy = wy;
    lights[idx].radius = radius;
    lights[idx].r = r;
    lights[idx].g = g;
    lights[idx].b = b;
    lights[idx].intensity = intensity;
    lights[idx].priority = priority;
}

/* Triangular pulse helper returning [-amp .. +amp] over a 16-frame period. */
static inline int pulse_tri16(uint64_t frame, int amp) {
    int phase = (int)(frame & 15u);
    int tri = (phase < 8) ? phase : (15 - phase); /* 0..7 */
    return ((tri * 2 - 7) * amp) / 7;
}

static void collect_kirby_light(EmissiveLight *lights, int *count) {
    if (!slot_is_visible(EMISSIVE_KIRBY_SLOT)) return;

    int16_t kx = slot_world_x(EMISSIVE_KIRBY_SLOT);
    int16_t ky = slot_world_y(EMISSIVE_KIRBY_SLOT);

    /* Invincibility Candy ($05FB bit 6): NES-pastel rainbow lift on nearby surfaces. */
    if (g_ram[0x05FB] & 0x40) {
        static const uint8_t k_candy_rgb[4][3] = {
            { 0xFF, 0xF0, 0xB8 }, /* warm cream-gold */
            { 0xC0, 0xF2, 0xFF }, /* pale ice-cyan */
            { 0xFF, 0xC8, 0xE8 }, /* soft rose */
            { 0xFF, 0xD8, 0xA8 }  /* warm peach */
        };
        int ci = (int)((g_frame_count >> 2) & 3u);
        int inten = 112 + pulse_tri16(g_frame_count, 10);
        if (inten > 255) inten = 255;
        push_light(lights, count, kx, ky, 26,
                   k_candy_rgb[ci][0], k_candy_rgb[ci][1], k_candy_rgb[ci][2],
                   (uint8_t)inten, 250);
        return;
    }

    uint8_t ability = g_ram[0x05E3];
    if (ability == 0xFF) return; /* Normal Kirby has no passive aura */

    int is_attack  = (g_ram[0x05E1] == 0x0A);
    int underwater = (g_ram[0x05F7] != 0);

    /* NES-harmonic desaturated tints: brighten terrain naturally without neon cast.
     * Passive aura is intentionally subtle (small radius, low intensity);
     * attacks expand and brighten smoothly. */
    uint8_t r = 0, g = 0, b = 0;
    uint8_t rad = 0;
    int inten = 0;

    switch (ability) {
        case ABILITY_FIRE:
            if (underwater) return;
            r = 0xFF; g = 0xD4; b = 0x9C;
            rad   = is_attack ? 26 : 15;
            inten = is_attack ? (100 + pulse_tri16(g_frame_count, 8)) : 36;
            break;
        case ABILITY_FIREBALL:
            if (underwater) return;
            r = 0xFF; g = 0xC4; b = 0x90;
            rad   = is_attack ? 28 : 15;
            inten = is_attack ? (108 + pulse_tri16(g_frame_count, 10)) : 36;
            break;
        case ABILITY_SPARK:
            r = 0xBC; g = 0xEC; b = 0xFF;
            rad   = is_attack ? 28 : 15;
            inten = is_attack ? (104 + (((g_frame_count & 2u) != 0) ? 10 : -8)) : 34;
            break;
        case ABILITY_BEAM:
            r = 0xFF; g = 0xF0; b = 0xB8;
            rad   = is_attack ? 24 : 14;
            inten = is_attack ? 96 : 30;
            break;
        case ABILITY_LASER:
            r = 0xC8; g = 0xF0; b = 0xFF;
            rad   = is_attack ? 22 : 14;
            inten = is_attack ? 92 : 30;
            break;
        case ABILITY_LIGHT:
            r = 0xFF; g = 0xF8; b = 0xDC;
            rad   = is_attack ? 32 : 17;
            inten = is_attack ? 124 : 42;
            break;
        case ABILITY_CRASH:
            r = 0xFF; g = 0xDC; b = 0xA8;
            rad   = is_attack ? 36 : 15;
            inten = is_attack ? 136 : 36;
            break;
        case ABILITY_UFO:
            r = 0xC4; g = 0xF2; b = 0xFF;
            rad   = is_attack ? 26 : 17;
            inten = is_attack ? 104 : 42;
            break;
        case ABILITY_STAR_ROD:
            r = 0xFF; g = 0xF2; b = 0xBC;
            rad   = is_attack ? 30 : 18;
            inten = is_attack ? (116 + pulse_tri16(g_frame_count, 8)) : 46;
            break;
        default:
            return;
    }

    if (inten < 0) inten = 0;
    if (inten > 255) inten = 255;
    push_light(lights, count, kx, ky, rad, r, g, b, (uint8_t)inten,
               is_attack ? 220 : 140);
}

static void collect_entity_lights(EmissiveLight *lights, int *count) {
    const int do_dump = dump_enabled();
    uint8_t kirby_ab = g_ram[0x05E3];
    int boss_slot = (int)(g_ram[0x059A] & 0x7Fu);

    for (int s = 2; s < EMISSIVE_TOTAL_SLOTS; s++) {
        if (!slot_is_visible(s)) {
            if (do_dump) {
                s_dump_last_cls[s] = 0xFF;
                s_dump_last_sub0[s] = 0xFF;
            }
            continue;
        }

        uint8_t cls   = g_sram[(0x6128 - 0x6000) + s];
        uint8_t sub0  = g_sram[(0x61CA - 0x6000) + s];
        uint8_t frame = g_sram[(0x62C6 - 0x6000) + s];

        if (do_dump && (cls != s_dump_last_cls[s] || sub0 != s_dump_last_sub0[s])) {
            s_dump_last_cls[s] = cls;
            s_dump_last_sub0[s] = sub0;
            fprintf(stderr,
                    "[LightDump f=%llu] slot=%d cls=0x%02X sub0=0x%02X frame=0x%02X wx=%d wy=%d ab=0x%02X boss=%d\n",
                    (unsigned long long)g_frame_count, s, cls, sub0, frame,
                    (int)slot_world_x(s), (int)slot_world_y(s), kirby_ab, boss_slot);
        }

        if (s <= 8) {
            /* Player projectile & effect slots (2..8), strict whitelist by (cls, sub0, frame). */
            if (cls == ENT_CLASS_KIRBY_PROJ) {
                if ((sub0 == 0x0A || sub0 == 0x00) && frame >= 0x10 && frame <= 0x13) {
                    /* Spit star / Star Rod ground shot (sub0 can tick down to 0x00 while still flying;
                     * excludes sub0=0x02 Air Puff and frame=0x2F Freeze ice block). */
                    int is_rod = (kirby_ab == ABILITY_STAR_ROD);
                    push_light(lights, count, slot_world_x(s), slot_world_y(s),
                               is_rod ? 22 : 20,
                               0xFF, is_rod ? 0xF2 : 0xEE, is_rod ? 0xBC : 0xB4,
                               is_rod ? 104 : 94, is_rod ? 185 : 175);
                } else if (sub0 == 0x01 && frame >= 0x10 && frame <= 0x13 && kirby_ab == ABILITY_STAR_ROD) {
                    /* Star Rod flight-mode star shot (Nightmare Orb shooter battle) */
                    push_light(lights, count, slot_world_x(s), slot_world_y(s), 20,
                               0xFF, 0xF2, 0xBC, 102, 185);
                } else if (sub0 == 0x05) {
                    /* Fire breath flames */
                    push_light(lights, count, slot_world_x(s), slot_world_y(s), 18,
                               0xFF, 0xD0, 0x98, 96, 180);
                } else if (sub0 == 0x03) {
                    /* Beam whip segments (frame 0x2D/0x2E) or UFO/Laser shot (frame 0x20..0x29/0x2C) */
                    if (kirby_ab == ABILITY_UFO || kirby_ab == ABILITY_LASER) {
                        push_light(lights, count, slot_world_x(s), slot_world_y(s), 18,
                                   0xC4, 0xF2, 0xFF, 96, 175);
                    } else {
                        push_light(lights, count, slot_world_x(s), slot_world_y(s), 16,
                                   0xFF, 0xF0, 0xB8, 86, 170);
                    }
                } else if (sub0 == 0x19) {
                    /* UFO charged shot */
                    push_light(lights, count, slot_world_x(s), slot_world_y(s), 22,
                               0xC4, 0xF2, 0xFF, 108, 185);
                }
            } else if (cls == ENT_CLASS_KIRBY_FX) {
                /* Spark electric arcs (frame 0x56/0x57) or Fireball dash trail (frame 0x06) */
                if (sub0 == 0x01 && (frame == 0x56 || frame == 0x57)) {
                    push_light(lights, count, slot_world_x(s), slot_world_y(s), 16,
                               0xBC, 0xEC, 0xFF, 92, 175);
                } else if (sub0 == 0x01 && frame == 0x06 && kirby_ab == ABILITY_FIREBALL) {
                    push_light(lights, count, slot_world_x(s), slot_world_y(s), 16,
                               0xFF, 0xC4, 0x90, 92, 175);
                }
            }
        } else {
            /* World / item / enemy projectile slots (9..17). */
            if (cls == ENT_CLASS_ABILITY_STAR && sub0 == 0x01) {
                /* Dropped bouncing Ability Star */
                int inten = 92 + pulse_tri16(g_frame_count + (uint64_t)s * 3u, 8);
                push_light(lights, count, slot_world_x(s), slot_world_y(s), 20,
                           0xFF, 0xEE, 0xB4, (uint8_t)inten, 180);
            } else if (cls == ENT_CLASS_WARP_STAR &&
                       ((sub0 <= 0x02 && (frame == 0x10 || frame == 0x12)) ||
                        (sub0 == 0x02 && frame >= 0x20 && frame <= 0x2F) ||
                        sub0 == 0x07)) {
                /* Idle/Fountain Warp Star, Star Rod victory piece, or Warp Star takeoff burst stars */
                int inten = 104 + pulse_tri16(g_frame_count, 10);
                push_light(lights, count, slot_world_x(s), slot_world_y(s),
                           (sub0 == 0x07) ? 16 : 26,
                           0xFF, 0xF0, 0xB8, (uint8_t)inten, 195);
            } else if (cls == ENT_CLASS_BOSS_FX && sub0 == 0x0C) {
                /* Boss defeat explosion bursts */
                push_light(lights, count, slot_world_x(s), slot_world_y(s), 22,
                           0xFF, 0xDC, 0xA4, 96, 165);
            } else if (cls == ENT_CLASS_COOL_SPOOK && sub0 > 0) {
                /* Cool Spook (Light enemy): casts warm lantern glow (and torchlight in dark rooms) */
                int inten = 74 + pulse_tri16(g_frame_count + (uint64_t)s * 5u, 8);
                push_light(lights, count, slot_world_x(s), slot_world_y(s), 22,
                           0xFF, 0xF8, 0xDC, (uint8_t)inten, 165);
            } else if (cls == ENT_CLASS_KRACKO && sub0 == 0x7F) {
                /* Kracko lightning beam segments sweeping below the boss */
                int inten = 104 + (((g_frame_count & 2u) != 0) ? 10 : -8);
                push_light(lights, count, slot_world_x(s), slot_world_y(s), 22,
                           0xBC, 0xEC, 0xFF, (uint8_t)inten, 185);
            } else if (cls == ENT_CLASS_NIGHTMARE_ORB) {
                /* Nightmare Orb body (s == boss_slot) & cosmic star/vortex projectiles (s != boss_slot) */
                if (s == boss_slot) {
                    if (sub0 > 0) {
                        int inten = 96 + pulse_tri16(g_frame_count, 10);
                        push_light(lights, count, slot_world_x(s), slot_world_y(s), 30,
                                   0xD8, 0xB8, 0xFF, (uint8_t)inten, 190);
                    }
                } else if (sub0 >= 0x02) {
                    push_light(lights, count, slot_world_x(s), slot_world_y(s), 20,
                               0xD0, 0xB8, 0xFF, 96, 175);
                } else if (sub0 == 0x01 || frame <= 0x06) {
                    push_light(lights, count, slot_world_x(s), slot_world_y(s), 16,
                               0xFF, 0xE8, 0xB0, 84, 160);
                }
            } else if (cls == ENT_CLASS_NIGHTMARE_WIZ && sub0 > 0) {
                /* Nightmare Wizard body: subtle eerie lavender glow */
                int inten = 72 + pulse_tri16(g_frame_count, 8);
                push_light(lights, count, slot_world_x(s), slot_world_y(s), 26,
                           0xC8, 0xB4, 0xFF, (uint8_t)inten, 170);
            } else if (cls == ENT_CLASS_NM_STARS && (sub0 > 0 || (frame >= 0x1E && frame <= 0x21))) {
                /* Nightmare Wizard star volleys (sub0=0x05..0x00) & floor burst stars (sub0=0x09) */
                if (sub0 == 0x09) {
                    push_light(lights, count, slot_world_x(s), slot_world_y(s), 18,
                               0xFF, 0xDC, 0xB0, 92, 165);
                } else {
                    push_light(lights, count, slot_world_x(s), slot_world_y(s), 16,
                               0xD8, 0xC4, 0xFF, 86, 160);
                }
            } else if (cls == ENT_CLASS_NM_SPIRAL) {
                /* Nightmare Wizard spiral/vortex wave */
                push_light(lights, count, slot_world_x(s), slot_world_y(s), 22,
                           0xC8, 0xD8, 0xFF, 98, 175);
            } else if (cls == ENT_CLASS_NM_VORTEX && sub0 > 0) {
                /* Nightmare Wizard swooping/exposed vortex core */
                push_light(lights, count, slot_world_x(s), slot_world_y(s), 28,
                           0xD4, 0xB8, 0xFF, 104, 185);
            } else if (cls == ENT_CLASS_SHINE_BRIGHT && sub0 > 0) {
                /* Mr. Bright (Sun: frame >= 0x20) & Mr. Shine (Moon: frame < 0x20) */
                int is_sun = (frame >= 0x20);
                int inten = (is_sun ? 92 : 76) + pulse_tri16(g_frame_count + (uint64_t)s * 4u, 8);
                if (is_sun) {
                    push_light(lights, count, slot_world_x(s), slot_world_y(s), 28,
                               0xFF, 0xE0, 0x98, (uint8_t)inten, 185);
                } else {
                    push_light(lights, count, slot_world_x(s), slot_world_y(s), 24,
                               0xB8, 0xE0, 0xFF, (uint8_t)inten, 180);
                }
            } else if (cls == ENT_CLASS_SB_PROJ) {
                /* Mr. Shine & Mr. Bright projectiles */
                if (sub0 == 0x01 && frame == 0x5D) {
                    /* Sunbeam descending */
                    push_light(lights, count, slot_world_x(s), slot_world_y(s), 20,
                               0xFF, 0xE8, 0xA0, 104, 175);
                } else if (sub0 == 0x05 && frame == 0x5E) {
                    /* Sunbeam floor flame impact */
                    push_light(lights, count, slot_world_x(s), slot_world_y(s), 22,
                               0xFF, 0xC8, 0x88, 104, 175);
                } else if (sub0 == 0x02 && frame == 0x55) {
                    /* Mr. Bright fireball shot */
                    push_light(lights, count, slot_world_x(s), slot_world_y(s), 18,
                               0xFF, 0xCC, 0x8C, 92, 160);
                } else if (sub0 == 0x02 && frame == 0x57) {
                    /* Mr. Shine lunar crescent cutter */
                    push_light(lights, count, slot_world_x(s), slot_world_y(s), 18,
                               0xC0, 0xE8, 0xFF, 90, 160);
                } else if (sub0 == 0x02 && frame == 0x5F) {
                    /* Falling moon stars */
                    push_light(lights, count, slot_world_x(s), slot_world_y(s), 16,
                               0xC8, 0xE8, 0xFF, 84, 155);
                } else if ((sub0 == 0x02 || sub0 == 0x00) && frame <= 0x02) {
                    /* Ground impact stars */
                    push_light(lights, count, slot_world_x(s), slot_world_y(s), 14,
                               0xFF, 0xEC, 0xB0, 76, 145);
                }
            } else if (cls == ENT_CLASS_HMOLE_MISSILE && sub0 == 0x02) {
                /* Heavy Mole missile rocket exhaust */
                push_light(lights, count, slot_world_x(s), slot_world_y(s), 15,
                           0xFF, 0xCC, 0x8C, 72, 130);
            } else if (cls == ENT_CLASS_DEDEDE_STARS &&
                       (sub0 == 0x09 || (sub0 <= 0x01 && frame <= 0x02))) {
                /* King Dedede hammer/landing impact stars */
                push_light(lights, count, slot_world_x(s), slot_world_y(s), 14,
                           0xFF, 0xEC, 0xB0, 76, 145);
            } else if (cls == ENT_CLASS_ENEMY_BEAM && sub0 == 0x01) {
                push_light(lights, count, slot_world_x(s), slot_world_y(s), 14,
                           0xFF, 0xEE, 0xB4, 72, 120);
            } else if (cls == ENT_CLASS_ENEMY_LASER && sub0 == 0x01) {
                push_light(lights, count, slot_world_x(s), slot_world_y(s), 16,
                           0xC4, 0xF2, 0xFF, 80, 125);
            } else if (cls == ENT_CLASS_ENEMY_SPARK && sub0 == 0x02) {
                push_light(lights, count, slot_world_x(s), slot_world_y(s), 14,
                           0xBC, 0xEC, 0xFF, 72, 120);
            } else if ((cls == ENT_CLASS_ENEMY_FIRE && sub0 == 0x02) ||
                       (cls == ENT_CLASS_ENEMY_FIREB && sub0 == 0x00)) {
                push_light(lights, count, slot_world_x(s), slot_world_y(s), 16,
                           0xFF, 0xD0, 0x98, 78, 125);
            }
        }
    }
}

/* Attenuates light weight outside playable room bounds according to MarginStyle. */
static inline int oob_attenuate_weight(int weight, int wx, int total_world_width, int oob_style) {
    if (wx >= 0 && wx < total_world_width) return weight;
    if (oob_style == KIRBY_OOB_STYLE_OFF) return 0;
    if (oob_style == KIRBY_OOB_STYLE_RAW || oob_style == KIRBY_OOB_STYLE_DESAT_TINT) return weight;

    int dist = (wx < 0) ? (-wx) : (wx - total_world_width + 1);
    if (oob_style == KIRBY_OOB_STYLE_FADE) {
        if (dist >= 16) return weight >> 3;
        int scale = 256 - ((dist * 224) >> 4);
        return (weight * scale) >> 8;
    }
    /* KIRBY_OOB_STYLE_BORDER */
    return (weight * 192) >> 8;
}

void kirby_emissive_lights_render(uint32_t *framebuf, int out_w, int out_h, int native_x0) {
    s_pixels_lit_this_frame = 0;
    s_sources_this_frame = 0;

    extern int g_render_irq_scanline;
    extern int g_render_irq_fired;
    extern uint8_t g_render_irq_ppumask_before;

    /* Cheap early-outs before inspecting palette or entities. */
    if (!s_enabled || !framebuf || out_w <= 0 || out_h != 240) return;
    if (out_w > NES_MAX_RENDER_WIDTH) return;
    uint8_t ppumask = g_render_irq_fired ? g_render_irq_ppumask_before : g_ppumask;
    if (!(ppumask & 0x10)) return;
    if (!kirby_is_in_active_room()) return;
    if (g_ram[0x05FB] & 0x80) return; /* door transition / cutscene / frozen */

    /* Palette-based ambient modulation + Torch mode detection for unlit dark rooms. */
    int dark_room = 0;
    int env_scale = compute_env_scale(&dark_room);
    if (env_scale <= 0) return;

    ensure_luts();

    EmissiveLight lights[EMISSIVE_MAX_LIGHTS];
    int num_lights = 0;
    collect_kirby_light(lights, &num_lights);
    collect_entity_lights(lights, &num_lights);
    if (num_lights == 0) return;

    s_sources_this_frame = num_lights;

    uint8_t num_screens = g_sram[0x67EE - 0x6000];
    int total_world_width = (int)num_screens * 256;
    if (total_world_width <= 0) return;

    /* Entity coordinates ($6074/$6086) are always anchored to room camera $DD/$DE
     * (never $EB/$EC, which scrolls independently for parallax BG layers). */
    int cam_x = (int)(int16_t)(g_ram[0xDD] | (g_ram[0xDE] << 8)) + (int8_t)g_ram[0x01A3];
    int cam_y = (int)(int16_t)(g_ram[0xE0] | (g_ram[0xE1] << 8)) + (int8_t)g_ram[0x01A4];

    int hud_split_y = (g_render_irq_fired && g_render_irq_scanline >= 0)
        ? (g_render_irq_scanline + 1) : 184;
    if (hud_split_y > out_h) hud_split_y = out_h;
    if (hud_split_y <= 0) return;

    uint8_t irq_mode = g_ram[0x0180];
    int is_parallax_irq = (num_screens == 1 && (irq_mode == 2 || irq_mode == 3 || irq_mode == 5));

    int oob_style = kirby_widescreen_get_oob_style();
    int clip_left = 0;
    int clip_right = out_w;
    if (out_w <= 256 && !(ppumask & 0x04)) {
        clip_left = 8;
    } else if (!is_parallax_irq && oob_style == KIRBY_OOB_STYLE_OFF) {
        int room_left_fb  = native_x0 - cam_x;
        int room_right_fb = native_x0 + (total_world_width - cam_x);
        if (room_left_fb > clip_left) clip_left = room_left_fb;
        if (room_right_fb < clip_right) clip_right = room_right_fb;
    }
    if (clip_left >= clip_right) return;

    int bg_opq_w = 0, bg_col_w = 0;
    const uint8_t  *bg_opq_snap = ppu_renderer_get_bg_opaque_snapshot(&bg_opq_w);
    const uint32_t *bg_col_snap = ppu_renderer_get_bg_color_snapshot(&bg_col_w);
    if (bg_col_w != bg_opq_w) bg_col_snap = NULL;
    uint32_t bg_universal = g_nes_palette[g_ppu_pal[0] & 0x3F];
    /* Pure-black night/space/cave backdrop (not a pre-Light dark room): allow a
     * gentle outer dithered halo in open dark sky so mid-air stars & bosses glow
     * subtly instead of vanishing in empty space, while keeping daytime skies clean. */
    int black_sky = (!dark_room && rgb_max_chan(bg_universal) < 16u) ? 1 : 0;

    int lit_pixels = 0;

    for (int i = 0; i < num_lights; i++) {
        const EmissiveLight *lt = &lights[i];
        int eff_intensity = ((int)lt->intensity * env_scale) >> 8;
        int rad = (int)lt->radius;
        if (dark_room) {
            /* Torch mode: reveal nearby dark-room terrain silhouettes (~40% passive,
             * ~60% during attacks/projectiles) while keeping the rest of the room
             * pitch-dark so Light remains rewarding. */
            if (eff_intensity < 64) {
                /* Passive luminous ability lantern glow */
                eff_intensity = 76 + (eff_intensity >> 1); /* ~92..106 */
            } else {
                /* Active attack / projectile flare */
                eff_intensity = 104 + (eff_intensity >> 1); /* ~136..170 */
                if (eff_intensity > 172) eff_intensity = 172;
            }
            if (rad < 28) rad = 28;
            else if (rad + 6 <= EMISSIVE_MAX_RADIUS) rad += 6;
        }
        if (eff_intensity <= 4) continue;

        if (rad > EMISSIVE_MAX_RADIUS) rad = EMISSIVE_MAX_RADIUS;
        int r2  = rad * rad;
        int inv_r2 = (int)s_inv_r2_lut[rad];

        int cx_fb = native_x0 + ((int)lt->wx - cam_x);
        int cy_fb = (int)lt->wy - cam_y;

        int x0 = cx_fb - rad;
        int x1 = cx_fb + rad;
        int y0 = cy_fb - rad;
        int y1 = cy_fb + rad;

        if (x0 < clip_left) x0 = clip_left;
        if (x1 >= clip_right) x1 = clip_right - 1;
        if (y0 < 0) y0 = 0;
        if (y1 >= hud_split_y) y1 = hud_split_y - 1;
        if (x0 > x1 || y0 > y1) continue;

        int base_wx = cam_x - native_x0;
        int lr_base = (int)lt->r;
        int lg_base = (int)lt->g;
        int lb_base = (int)lt->b;

        for (int py = y0; py <= y1; py++) {
            int dy = py - cy_fb;
            int dy2 = dy * dy;
            int wy = py + cam_y;
            const uint8_t *bayer_row = s_bayer4[wy & 3];
            uint32_t *row_ptr = framebuf + (size_t)py * (size_t)out_w;

            for (int px = x0; px <= x1; px++) {
                int dx = px - cx_fb;
                int d2 = dx * dx + dy2;
                if (d2 >= r2) continue;

                /* 1) Prefer drawn BG surfaces (terrain, walls, platforms, caves),
                 *    never empty daytime sky. In pure-black night/space arenas,
                 *    allow a soft outer halo (d2 >= 36) over black sky pixels so
                 *    mid-air stars/bosses remain readable without tinting core outlines. */
                uint32_t bg_c = bg_universal;
                int has_bg_c = 0;
                int is_bg_opq = sample_bg_pixel_info(px, py, bg_opq_snap, bg_col_snap, bg_opq_w,
                                                     framebuf, out_w, bg_universal,
                                                     &bg_c, &has_bg_c);
                int sky_glow = 0;
                if (!is_bg_opq) {
                    if (!black_sky || d2 < 36) continue;
                    sky_glow = 1;
                }

                uint32_t dst = row_ptr[px];
                uint32_t dr = (dst >> 16) & 0xFFu;
                uint32_t dg = (dst >> 8)  & 0xFFu;
                uint32_t db =  dst        & 0xFFu;

                /* 2) Dark rooms (Torch mode): reveal unoccluded BG terrain pixels
                 *    (both black #000000 and faint dark-purple $13) by matching dst == bg_c,
                 *    skipping sprites (Kirby, enemies) so they stay 100% crisp.
                 *    Black-sky outer glow: only affect pure black empty sky pixels.
                 *    Normal rooms: preserve crisp 8-bit black pixel-art outlines (#000000). */
                uint32_t max_c = (dr > dg) ? dr : dg;
                if (db > max_c) max_c = db;
                if (dark_room) {
                    if (has_bg_c) {
                        if (dst != bg_c) continue; /* sprite pixel on top -> leave untouched */
                    } else if (max_c >= 16u) {
                        continue;
                    }
                    /* Keep emitter's own inner core clean if it overlaps black terrain */
                    if (max_c < 16u && d2 < 25) continue;
                } else if (sky_glow) {
                    if (max_c >= 16u) continue;
                } else {
                    if (max_c < 16u) continue;
                }

                int norm_d2 = (d2 * inv_r2) >> 8;
                if (norm_d2 >= 255) continue;
                int inv = 255 - norm_d2;
                int falloff = (inv * inv) >> 8; /* 0..255 */

                /* 3) 4-band quantized radial rings with world-space Bayer 4x4 dither. */
                int scaled = falloff * 4;
                int band = scaled >> 8;        /* 0..3 */
                int frac = (scaled >> 4) & 15; /* 0..15 */
                int wx = base_wx + px;
                if (frac > (int)bayer_row[wx & 3]) {
                    band++;
                }
                if (band == 0) continue;

                int weight = (band * eff_intensity) >> 2;
                if (sky_glow) {
                    /* Keep empty night-sky glow soft (~34%) so it reads as subtle
                     * starlight rather than a bright spotlight disk. */
                    weight = (weight * 88) >> 8;
                    if (weight <= 0) continue;
                }
                if (!is_parallax_irq && (wx < 0 || wx >= total_world_width)) {
                    weight = oob_attenuate_weight(weight, wx, total_world_width, oob_style);
                    if (weight <= 0) continue;
                }

                /* 4) Subtle NES-pastel Screen-blend on colored surface pixels only. */
                uint32_t lr = (uint32_t)((lr_base * weight) >> 8);
                uint32_t lg = (uint32_t)((lg_base * weight) >> 8);
                uint32_t lb = (uint32_t)((lb_base * weight) >> 8);

                uint32_t or_ = dr + (((255u - dr) * lr) >> 8);
                uint32_t og  = dg + (((255u - dg) * lg) >> 8);
                uint32_t ob  = db + (((255u - db) * lb) >> 8);

                row_ptr[px] = 0xFF000000u | (or_ << 16) | (og << 8) | ob;
                lit_pixels++;
            }
        }
    }

    s_pixels_lit_this_frame = lit_pixels;
}
