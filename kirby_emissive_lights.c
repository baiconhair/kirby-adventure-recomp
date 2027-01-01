#include "kirby_emissive_lights.h"
#include "kirby_widescreen_renderer.h"
#include "kirby_room_state.h"
#include "nes_runtime.h"
#include "nes_video.h"
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define EMISSIVE_MAX_LIGHTS          16
#define EMISSIVE_MAX_RADIUS          40
#define EMISSIVE_KIRBY_SLOT          1
#define EMISSIVE_TOTAL_SLOTS         18
#define EMISSIVE_MAX_AFTERGLOWS      16
#define EMISSIVE_FADE_ATTACK_FRAMES  12
#define EMISSIVE_FADE_FLASH_FRAMES   18
#define EMISSIVE_FADE_BURST_FRAMES   12
#define EMISSIVE_FADE_PROJ_FRAMES     8

/* Copy Ability IDs in RAM $05E3 (0xFF = Normal / None). */
#define ABILITY_FIRE            0x00
#define ABILITY_SPARK           0x01
#define ABILITY_FIREBALL        0x04
#define ABILITY_LASER           0x05
#define ABILITY_MIKE            0x06
#define ABILITY_ICE             0x0C
#define ABILITY_FREEZE          0x0D
#define ABILITY_BEAM            0x0F
#define ABILITY_CRASH           0x13
#define ABILITY_LIGHT           0x14
#define ABILITY_UFO             0x17
#define ABILITY_STAR_ROD        0x18

/* Entity class IDs in SRAM $6128 + slot (0x00..0x6F; bit 7 set = inactive).
 * Verified against generated/ and ROM 8K bank 0x39 elemental descriptors. */
#define ENT_CLASS_KIRBY_FX      0x02  /* sub0=0x01 frame=0x56/0x57: Spark arcs; frame=0x06/0x07: Fireball trail; frame=0x5A: enemy death pop; sub0=0x00 frame=0x11: Kirby death stars */
#define ENT_CLASS_KIRBY_PROJ    0x03  /* sub0=0x03 Beam/UFO laser, 0x05 Fire, 0x0A Spit Star, 0x19 UFO charge (0x02 is Air Puff) */
#define ENT_CLASS_GOAL_FX       0x04  /* sub0=0x04 frame=0x52/0x53: Goal Game launch stars */
#define ENT_CLASS_ITEM          0x05  /* sub0=0x01 frame!=0x01: Ability Star (frame=0x01 is 1-UP); sub0=0x02 frame=0x03: Invincibility Candy */
#define ENT_CLASS_WARP_STAR     0x06  /* sub0=0x00..0x02: idle Warp Star/Star Rod; sub0=0x03: mounted/empty Warp Star or post-crash Kirby (disambiguated via $62FC/$62EA:$62D8); sub0=0x07: takeoff/crash burst */
#define ENT_CLASS_MINI_FX       0x08  /* sub0=0x00/0x01: boss / mini-boss hit & defeat sparks */
#define ENT_CLASS_CANNON        0x0B  /* Cannon / Fuse (active when timer $61EE+s > 0 or Kirby inside via draw_fn $DDAA) */
#define ENT_CLASS_BOSS_FX       0x0D  /* sub0=0x0A/0x0B: cross-fire explosions (Bomber/Crash/Cannon); sub0=0x0C: boss defeat bursts */
#define ENT_CLASS_WADDLE_DOO    0x0F  /* Waddle Doo (Beam ability enemy) */
#define ENT_CLASS_SPARKY        0x11  /* Sparky (Spark ability enemy) */
#define ENT_CLASS_LASER_BALL    0x16  /* Laser Ball (Laser ability enemy) */
#define ENT_CLASS_FLAMER        0x17  /* Flamer (Fireball ability enemy) */
#define ENT_CLASS_UFO           0x28  /* UFO (UFO ability enemy) */
#define ENT_CLASS_HOT_HEAD      0x29  /* Hot Head (Fire ability enemy) */
#define ENT_CLASS_COOL_SPOOK    0x37  /* Cool Spook (Light ability enemy) */
#define ENT_CLASS_PENGY         0x3A  /* Pengy (Ice ability enemy) */
#define ENT_CLASS_CHILLY        0x3B  /* Chilly (Freeze ability enemy) */
#define ENT_CLASS_KRACKO        0x3D  /* Kracko (sub0=0x7F: lightning beam segments) */
#define ENT_CLASS_KRACKO_JR     0x3E  /* Kracko Jr. (boss phase 1, electric cloud/attack) */
#define ENT_CLASS_NIGHTMARE_ORB 0x3F  /* Nightmare Orb (s==boss_slot: body; s!=boss_slot: cosmic shots) */
#define ENT_CLASS_SHINE_BRIGHT  0x45  /* Mr. Shine (frame<0x20) & Mr. Bright (frame>=0x20) */
#define ENT_CLASS_MR_FROSTY     0x48  /* Mr. Frosty (Freeze mini-boss) */
#define ENT_CLASS_FIRE_LION     0x4D  /* Fire Lion (Fireball mini-boss, elem=1 Fire) */
#define ENT_CLASS_NIGHTMARE_WIZ 0x4E  /* Nightmare Wizard body */
#define ENT_CLASS_ENEMY_BEAM    0x50  /* Waddle Doo beam orbs */
/* Note: 0x51 is Shotzo's non-emissive iron cannonball (8K b24 $A592, desc $8BDC elem=0). */
#define ENT_CLASS_ENEMY_SPARK   0x52  /* Sparky electric sparks */
#define ENT_CLASS_ENEMY_LASER   0x53  /* Laser Ball horizontal laser beam (8K b24 $AEA1, desc $8C84 16x2) */
#define ENT_CLASS_ENEMY_FIREB   0x54  /* Hot Head launched fireball / Flamer fiery dash trail */
#define ENT_CLASS_ENEMY_FIRE    0x56  /* Hot Head flame stream */
#define ENT_CLASS_PAINT_DRAW    0x5B  /* Paint Roller drawings ($6224+s: 5=Crash bomb, 6=Spark cloud, 8=Electric lightning) */
#define ENT_CLASS_SB_PROJ       0x5C  /* Mr. Shine & Mr. Bright attacks (sunbeam, floor flame, fireball, crescent, stars) */
#define ENT_CLASS_HMOLE_MISSILE 0x5D  /* Heavy Mole missiles (sub0=0x02: active rocket exhaust) */
#define ENT_CLASS_ICE_CUBE      0x5E  /* Mr. Frosty thrown ice cube (8K b25 $BB43) */
#define ENT_CLASS_BONKERS_BOMB  0x5F  /* Bonkers thrown coconut bomb (8K b28 $B640) */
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
    uint8_t  intensity;    /* 0..255 base intensity before env_scale */
    uint8_t  priority;
    uint8_t  fade_target;  /* 0=normal live light, 1=decay to 0, 2=decay to passive */
    uint8_t  target_rad;   /* passive radius when fade_target == 2 */
    uint8_t  target_inten; /* passive intensity when fade_target == 2 */
    uint16_t fade_ease;    /* Q8 (0..256) remaining ease factor */
} EmissiveLight;

typedef struct {
    uint8_t  active;
    uint8_t  fading;
    uint8_t  ability;
    uint8_t  r;
    uint8_t  g;
    uint8_t  b;
    uint8_t  peak_rad;
    uint8_t  peak_inten;
    uint8_t  duration;
    uint8_t  remaining;
    int16_t  last_wx;
    int16_t  last_wy;
} KirbyAttackFadeState;

typedef struct {
    uint8_t  active;
    uint8_t  cls;
    uint8_t  sub0;
    uint8_t  r;
    uint8_t  g;
    uint8_t  b;
    uint8_t  radius;
    uint8_t  intensity;
    uint8_t  duration;
    int16_t  wx;
    int16_t  wy;
} TrackedEmitterState;

typedef struct {
    uint8_t  active;
    uint8_t  r;
    uint8_t  g;
    uint8_t  b;
    uint8_t  start_rad;
    uint8_t  start_inten;
    uint8_t  duration;
    uint8_t  remaining;
    int16_t  wx;
    int16_t  wy;
} AfterglowEntry;

#define EMISSIVE_MAX_GOAL_DOORS 4

typedef struct {
    int16_t wx;
    int16_t wy;
} GoalDoorPos;

static uint16_t    s_goal_cache_room_id = 0xFFFF;
static uint8_t     s_goal_cache_bg_mode = 0xFF;
static uint8_t     s_goal_cache_ns = 0;
static uint8_t     s_goal_cache_ts = 0;
static uint32_t    s_goal_cache_sig = 0;
static int         s_goal_cache_count = 0;
static GoalDoorPos s_goal_cache_pos[EMISSIVE_MAX_GOAL_DOORS];

static int s_enabled = 0;
static int s_dump_enabled = -1;
static int s_pixels_lit_this_frame = 0;
static int s_sources_this_frame = 0;

/* Temporal decay state (attack fade & projectile/explosion afterglows). */
static int                  s_temporal_valid = 0;
static uint64_t             s_last_frame_count = 0;
static uint16_t             s_last_room_id = 0xFFFF;
static KirbyAttackFadeState s_kirby_fade;
static TrackedEmitterState  s_tracked[EMISSIVE_TOTAL_SLOTS];
static AfterglowEntry       s_afterglows[EMISSIVE_MAX_AFTERGLOWS];

static void reset_temporal_state(void) {
    s_temporal_valid = 0;
    s_last_frame_count = 0;
    s_last_room_id = 0xFFFF;
    memset(&s_kirby_fade, 0, sizeof(s_kirby_fade));
    memset(s_tracked, 0, sizeof(s_tracked));
    memset(s_afterglows, 0, sizeof(s_afterglows));
}

/* Quadratic ease-out factor in Q8 [0..256]: ((remaining / duration)^2) * 256. */
static inline uint16_t fade_ease_q8(uint8_t remaining, uint8_t duration) {
    if (remaining == 0 || duration == 0) return 0;
    if (remaining >= duration) return 256;
    uint32_t q = ((uint32_t)remaining << 8) / (uint32_t)duration;
    return (uint16_t)((q * q) >> 8);
}

/* Change-tracking state for NESRECOMP_LIGHT_DUMP=1 so even 1-frame projectiles
 * are logged without spamming unchanged slots every frame. */
static uint8_t s_dump_last_cls[EMISSIVE_TOTAL_SLOTS];
static uint8_t s_dump_last_sub0[EMISSIVE_TOTAL_SLOTS];

/* Precomputed LUTs initialized once on startup:
 * - s_inv_r2_lut[r]:  Q8.8 reciprocal of r^2 for r in [1..EMISSIVE_MAX_RADIUS]
 * - s_d2_max_lut[r]:  exact max d^2 where norm_d2 = (d^2 * inv_r2) >> 8 < 224
 *                     (for norm_d2 >= 224, band==0 and frac==0 => never lights)
 * - s_isqrt_lut[d2]:  floor(sqrt(d2)) for exact circle-span row clipping
 * - s_falloff_q_lut[n]: (band << 4) | frac for norm_d2 in [0..223] */
static uint16_t s_inv_r2_lut[EMISSIVE_MAX_RADIUS + 1];
static uint16_t s_d2_max_lut[EMISSIVE_MAX_RADIUS + 1];
static uint8_t  s_isqrt_lut[EMISSIVE_MAX_RADIUS * EMISSIVE_MAX_RADIUS + 1];
static uint8_t  s_falloff_q_lut[224];
static int      s_luts_init = 0;

/* Inverted 4x4 Bayer ordered dither matrix (15 - bayer4[y][x]), anchored in
 * world coordinates so dithering moves with the world. Allows branchless dither:
 *   band = (s_falloff_q_lut[norm_d2] + s_bayer4_inv[wy & 3][wx & 3]) >> 4
 * which is bit-exact with `band + (frac > bayer4[wy & 3][wx & 3] ? 1 : 0)`. */
static const uint8_t s_bayer4_inv[4][4] = {
    { 15,  7, 13,  5 },
    {  3, 11,  1,  9 },
    { 12,  4, 14,  6 },
    {  0,  8,  2, 10 }
};

static void ensure_luts(void) {
    if (s_luts_init) return;
    s_inv_r2_lut[0] = 0;
    s_d2_max_lut[0] = 0;
    for (int r = 1; r <= EMISSIVE_MAX_RADIUS; r++) {
        int v = (256 * 256) / (r * r);
        if (v > 65535) v = 65535;
        s_inv_r2_lut[r] = (uint16_t)v;

        int d2_lim = r * r - 1;
        int d2_band = 57343 / v; /* max d2 where ((d2 * v) >> 8) <= 223 */
        if (d2_band < d2_lim) d2_lim = d2_band;
        s_d2_max_lut[r] = (uint16_t)d2_lim;
    }

    int root = 0;
    for (int d2 = 0; d2 <= EMISSIVE_MAX_RADIUS * EMISSIVE_MAX_RADIUS; d2++) {
        while ((root + 1) * (root + 1) <= d2) root++;
        s_isqrt_lut[d2] = (uint8_t)root;
    }

    for (int n = 0; n < 224; n++) {
        int inv = 255 - n;
        int falloff = (inv * inv) >> 8; /* 4..254 */
        s_falloff_q_lut[n] = (uint8_t)(falloff >> 2); /* (band << 4) | frac */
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
    s_goal_cache_room_id = 0xFFFF;
    s_goal_cache_bg_mode = 0xFF;
    s_goal_cache_ns = 0;
    s_goal_cache_ts = 0;
    s_goal_cache_sig = 0;
    s_goal_cache_count = 0;
    reset_temporal_state();
}

void kirby_emissive_lights_set_enabled(int enabled) {
    s_enabled = enabled ? 1 : 0;
    if (!s_enabled) {
        reset_temporal_state();
    }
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

static inline uint32_t screen_blend_rgb(uint32_t dst, uint32_t lr, uint32_t lg, uint32_t lb) {
    uint32_t dr = (dst >> 16) & 0xFFu;
    uint32_t dg = (dst >> 8)  & 0xFFu;
    uint32_t db =  dst        & 0xFFu;

    uint32_t or_ = dr + (((255u - dr) * lr) >> 8);
    uint32_t og  = dg + (((255u - dg) * lg) >> 8);
    uint32_t ob  = db + (((255u - db) * lb) >> 8);

    return 0xFF000000u | (or_ << 16) | (og << 8) | ob;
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
     * brightness. Monochrome 7-6 rooms (0x009A..0x00A2) and Final Credits
     * (0x0011) set HUD to 0x20/0x10/0x00 (max row 2), so allow row 2 there. */
    uint16_t room_id = kirby_current_room_id();
    int min_hud_row = ((room_id >= 0x009Au && room_id <= 0x00A2u) || room_id == 0x0011u) ? 2 : 3;
    int hud_row  = pal_max_nes_row(13, 3);
    int spr0_row = pal_max_nes_row(17, 3);
    if (hud_row < min_hud_row && spr0_row < 3) {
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
    if (scene_luma >= 150) return 120; /* ~47% in bright daytime stages */

    /* Linear interpolation from 256 at luma=48 down to 120 at luma=150. */
    int t = scene_luma - 48; /* 0..102 */
    return 256 - ((t * 136) / 102);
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

static void push_light_ex(EmissiveLight *lights, int *count,
                          int16_t wx, int16_t wy, uint8_t radius,
                          uint8_t r, uint8_t g, uint8_t b,
                          uint8_t intensity, uint8_t priority,
                          uint8_t fade_target, uint8_t target_rad,
                          uint8_t target_inten, uint16_t fade_ease) {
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
    lights[idx].fade_target = fade_target;
    lights[idx].target_rad = target_rad;
    lights[idx].target_inten = target_inten;
    lights[idx].fade_ease = fade_ease;
}

static void push_light(EmissiveLight *lights, int *count,
                       int16_t wx, int16_t wy, uint8_t radius,
                       uint8_t r, uint8_t g, uint8_t b,
                       uint8_t intensity, uint8_t priority) {
    push_light_ex(lights, count, wx, wy, radius, r, g, b, intensity, priority,
                  0, 0, 0, 0);
}

static void spawn_afterglow(const TrackedEmitterState *src) {
    if (!src || !src->active || src->radius == 0 || src->intensity == 0 || src->duration == 0) {
        return;
    }

    /* Deduplicate nearby matching-color afterglows so rapid trails don't crowd the pool. */
    for (int i = 0; i < EMISSIVE_MAX_AFTERGLOWS; i++) {
        AfterglowEntry *ag = &s_afterglows[i];
        if (!ag->active) continue;
        if (ag->r == src->r && ag->g == src->g && ag->b == src->b) {
            int dx = (int)ag->wx - (int)src->wx;
            int dy = (int)ag->wy - (int)src->wy;
            if (dx >= -6 && dx <= 6 && dy >= -6 && dy <= 6) {
                uint32_t cur_eff = ((uint32_t)ag->start_inten *
                                    (uint32_t)fade_ease_q8(ag->remaining, ag->duration)) >> 8;
                if ((uint32_t)src->intensity >= cur_eff) {
                    ag->wx = src->wx;
                    ag->wy = src->wy;
                    ag->start_rad = src->radius;
                    ag->start_inten = src->intensity;
                    ag->duration = src->duration;
                    ag->remaining = src->duration;
                }
                return;
            }
        }
    }

    int idx = -1;
    uint32_t worst_eff = 0xFFFFFFFFu;
    for (int i = 0; i < EMISSIVE_MAX_AFTERGLOWS; i++) {
        if (!s_afterglows[i].active) {
            idx = i;
            break;
        }
        uint32_t eff = ((uint32_t)s_afterglows[i].start_inten *
                        (uint32_t)fade_ease_q8(s_afterglows[i].remaining, s_afterglows[i].duration)) >> 8;
        if (eff < worst_eff) {
            worst_eff = eff;
            idx = i;
        }
    }

    if (idx < 0) return;
    if (s_afterglows[idx].active && (uint32_t)src->intensity <= worst_eff) return;

    AfterglowEntry *dst = &s_afterglows[idx];
    dst->active = 1;
    dst->r = src->r;
    dst->g = src->g;
    dst->b = src->b;
    dst->start_rad = src->radius;
    dst->start_inten = src->intensity;
    dst->duration = src->duration;
    dst->remaining = src->duration;
    dst->wx = src->wx;
    dst->wy = src->wy;
}

static void push_tracked_light(int slot, uint8_t cls, uint8_t sub0, uint8_t duration,
                               uint8_t *seen_this_frame, int advance,
                               EmissiveLight *lights, int *count,
                               int16_t wx, int16_t wy, uint8_t radius,
                               uint8_t r, uint8_t g, uint8_t b,
                               uint8_t intensity, uint8_t priority) {
    if (slot >= 0 && slot < EMISSIVE_TOTAL_SLOTS) {
        TrackedEmitterState *tr = &s_tracked[slot];
        if (advance && tr->active &&
            (tr->cls != cls || tr->sub0 != sub0 ||
             tr->r != r || tr->g != g || tr->b != b)) {
            spawn_afterglow(tr);
        }
        tr->active = 1;
        tr->cls = cls;
        tr->sub0 = sub0;
        tr->r = r;
        tr->g = g;
        tr->b = b;
        tr->radius = radius;
        tr->intensity = intensity;
        tr->duration = duration;
        tr->wx = wx;
        tr->wy = wy;
        seen_this_frame[slot] = 1;
    }
    push_light(lights, count, wx, wy, radius, r, g, b, intensity, priority);
}

static inline void apply_torch_curve(int *rad, int *eff_intensity) {
    if (*eff_intensity < 80) {
        /* Passive luminous ability lantern glow */
        *eff_intensity = 76 + (*eff_intensity >> 1); /* ~102..112 */
    } else {
        /* Active attack / projectile flare */
        *eff_intensity = 104 + (*eff_intensity >> 1); /* ~148..184 */
        if (*eff_intensity > 184) *eff_intensity = 184;
    }
    if (*rad < 28) *rad = 28;
    else if (*rad + 6 <= EMISSIVE_MAX_RADIUS) *rad += 6;
}

/* Triangular pulse helper returning [-amp .. +amp] over a 16-frame period. */
static inline int pulse_tri16(uint64_t frame, int amp) {
    int phase = (int)(frame & 15u);
    int tri = (phase < 8) ? phase : (15 - phase); /* 0..7 */
    return ((tri * 2 - 7) * amp) / 7;
}

/* Shared NES-pastel rainbow cycle used by Invincibility Candy ($05FB bit 6)
 * and the Invincibility Candy item pickup (cls 0x05 sub0=0x02 frame=0x03). */
static inline void candy_rainbow_rgb(uint64_t frame, uint8_t *r, uint8_t *g, uint8_t *b) {
    static const uint8_t k_candy_rgb[4][3] = {
        { 0xFF, 0xF0, 0xB8 }, /* warm cream-gold */
        { 0xC0, 0xF2, 0xFF }, /* pale ice-cyan */
        { 0xFF, 0xC8, 0xE8 }, /* soft rose */
        { 0xFF, 0xD8, 0xA8 }  /* warm peach */
    };
    int ci = (int)((frame >> 2) & 3u);
    *r = k_candy_rgb[ci][0];
    *g = k_candy_rgb[ci][1];
    *b = k_candy_rgb[ci][2];
}

/* Metasprite table pointers (VM opcode 0x1A: SRAM $62FC 8K bank, $62EA:$62D8 ptr)
 * used by cls=0x06 sub0=0x03 in ROM bank 0x23. */
#define WARP_STAR_SPR_BANK_MOUNTED 0x37u
#define WARP_STAR_SPR_PTR_MOUNTED  0x841Au /* Kirby riding the Warp Star */
#define WARP_STAR_SPR_BANK_EMPTY   0x1Cu
#define WARP_STAR_SPR_PTR_EMPTY1   0x9CCBu /* Warp Star morphing/flying off alone (frame 0x11) */
#define WARP_STAR_SPR_PTR_EMPTY2   0x94C2u /* Empty Warp Star zipping away (frame 0x0A) */
#define WARP_STAR_SPR_BANK_TUMBLE  0x1Cu
#define WARP_STAR_SPR_PTR_TUMBLE   0x8D9Au /* Kirby tumbling alone after Warp Star crash */
#define WARP_STAR_SPR_BANK_LAND    0x1Au
#define WARP_STAR_SPR_PTR_LAND     0x8000u /* Kirby landing/posing alone after tumble */

static inline int is_dry_only_ability(uint8_t ability) {
    return (ability == ABILITY_FIRE || ability == ABILITY_FIREBALL || ability == ABILITY_MIKE);
}

static inline int is_flash_ability(uint8_t ability) {
    return (ability == ABILITY_CRASH || ability == ABILITY_MIKE || ability == ABILITY_LIGHT);
}

/* NES-harmonic desaturated tints: brighten terrain naturally without neon cast.
 * Passive aura is subtle but perceptible even in daytime stages;
 * attacks expand and brighten prominently. */
static int ability_light_params(uint8_t ability, int is_attack, int underwater,
                                uint8_t *out_r, uint8_t *out_g, uint8_t *out_b,
                                uint8_t *out_rad, int *out_inten) {
    uint8_t r = 0, g = 0, b = 0, rad = 0;
    int inten = 0;

    switch (ability) {
        case ABILITY_FIRE:
            if (underwater) return 0;
            r = 0xFF; g = 0xD4; b = 0x9C;
            rad   = is_attack ? 28 : 19;
            inten = is_attack ? (136 + pulse_tri16(g_frame_count, 10)) : 58;
            break;
        case ABILITY_FIREBALL:
            if (underwater) return 0;
            r = 0xFF; g = 0xC4; b = 0x90;
            rad   = is_attack ? 30 : 19;
            inten = is_attack ? (148 + pulse_tri16(g_frame_count, 12)) : 58;
            break;
        case ABILITY_SPARK:
            r = 0xBC; g = 0xEC; b = 0xFF;
            rad   = is_attack ? 30 : 19;
            inten = is_attack ? (144 + (((g_frame_count & 2u) != 0) ? 14 : -10)) : 56;
            break;
        case ABILITY_BEAM:
            r = 0xFF; g = 0xF0; b = 0xB8;
            rad   = is_attack ? 26 : 18;
            inten = is_attack ? 126 : 52;
            break;
        case ABILITY_LASER:
            r = 0xC8; g = 0xF0; b = 0xFF;
            rad   = is_attack ? 24 : 18;
            inten = is_attack ? 122 : 52;
            break;
        case ABILITY_ICE:
            r = 0xB8; g = 0xEE; b = 0xFF;
            rad   = is_attack ? 28 : 16;
            inten = is_attack ? (128 + pulse_tri16(g_frame_count, 8)) : 44;
            break;
        case ABILITY_FREEZE:
            r = 0xC0; g = 0xF2; b = 0xFF;
            rad   = is_attack ? 30 : 16;
            inten = is_attack ? (136 + pulse_tri16(g_frame_count, 10)) : 44;
            break;
        case ABILITY_MIKE:
            if (underwater || !is_attack) return 0;
            r = 0xFF; g = 0xEC; b = 0xB0;
            rad   = 40;
            inten = 168 + pulse_tri16(g_frame_count, 12);
            break;
        case ABILITY_LIGHT:
            r = 0xFF; g = 0xF8; b = 0xDC;
            rad   = is_attack ? 40 : 21;
            inten = is_attack ? 196 : 68;
            break;
        case ABILITY_CRASH:
            r = 0xFF; g = 0xDC; b = 0xA8;
            rad   = is_attack ? 40 : 19;
            inten = is_attack ? 204 : 58;
            break;
        case ABILITY_UFO:
            r = 0xC4; g = 0xF2; b = 0xFF;
            rad   = is_attack ? 28 : 21;
            inten = is_attack ? 140 : 66;
            break;
        case ABILITY_STAR_ROD:
            r = 0xFF; g = 0xF2; b = 0xBC;
            rad   = is_attack ? 32 : 22;
            inten = is_attack ? (156 + pulse_tri16(g_frame_count, 10)) : 72;
            break;
        default:
            return 0;
    }

    if (inten < 0) inten = 0;
    if (inten > 255) inten = 255;
    *out_r = r;
    *out_g = g;
    *out_b = b;
    *out_rad = rad;
    *out_inten = inten;
    return 1;
}

static int kirby_has_elemental_damage(uint8_t *r, uint8_t *g, uint8_t *b, int *inten) {
    if (g_ram[0x05F9] == 0) return 0;
    uint8_t k_task = g_sram[(0x614C - 0x6000) + EMISSIVE_KIRBY_SLOT];
    if (k_task >= 32u || g_sram[(0x63C0 - 0x6000) + k_task] != 0x14u) return 0;
    uint16_t k_ip = (uint16_t)g_sram[(0x6380 - 0x6000) + k_task] |
                    ((uint16_t)g_sram[(0x63A0 - 0x6000) + k_task] << 8);
    if (k_ip >= 0xA34Au && k_ip < 0xA42Au) {
        *r = 0xFF; *g = 0xC4; *b = 0x8C;
        *inten = 136 + pulse_tri16(g_frame_count, 12);
        return 1;
    }
    if (k_ip >= 0xA42Au && k_ip < 0xA459u) {
        *r = 0xBC; *g = 0xEC; *b = 0xFF;
        *inten = 136 + (((g_frame_count & 2u) != 0) ? 14 : -10);
        return 1;
    }
    return 0;
}

static void push_kirby_aura_at(EmissiveLight *lights, int *count,
                               int16_t kx, int16_t ky, int allow_active_states) {
    /* Invincibility Candy ($05FB bit 6): NES-pastel rainbow lift on nearby surfaces. */
    if (g_ram[0x05FB] & 0x40) {
        uint8_t cr, cg, cb;
        candy_rainbow_rgb(g_frame_count, &cr, &cg, &cb);
        int inten = 152 + pulse_tri16(g_frame_count, 14);
        if (inten > 255) inten = 255;
        push_light(lights, count, kx, ky, 30, cr, cg, cb, (uint8_t)inten, 250);
        return;
    }

    /* Elemental damage states (bank 0x14 $A1C8 task coroutine in SRAM $6380/$63A0/$63C0
     * indexed by Kirby's task slot in SRAM $614D):
     * - $A34A..$A429: Kirby on fire (burning hop loop)
     * - $A42A..$A458: Kirby electrocuted (electric shock)
     * Checked before Copy Ability because elemental hits strip Kirby's ability ($05E3=0xFF). */
    if (allow_active_states) {
        uint8_t er, eg, eb;
        int einten = 0;
        if (kirby_has_elemental_damage(&er, &eg, &eb, &einten)) {
            if (einten > 255) einten = 255;
            push_light(lights, count, kx, ky, 26, er, eg, eb, (uint8_t)einten, 230);
            return;
        }
    }

    uint8_t ability = g_ram[0x05E3];
    if (ability == 0xFF) return; /* Normal Kirby has no passive aura */

    int underwater = (g_ram[0x05F7] != 0);
    /* $05E1 == 0x0C is active Copy Ability attack (0x0A is Air Puff / Spit Star);
     * underwater ($05F7 != 0) B spits water using 0x0C rather than firing luminous abilities. */
    int is_attack = (allow_active_states && g_ram[0x05E1] == 0x0C && !underwater);

    uint8_t r = 0, g = 0, b = 0, rad = 0;
    int inten = 0;
    if (!ability_light_params(ability, is_attack, underwater, &r, &g, &b, &rad, &inten)) {
        return;
    }
    push_light(lights, count, kx, ky, rad, r, g, b, (uint8_t)inten,
               is_attack ? 220 : 140);
}

static void collect_kirby_light(EmissiveLight *lights, int *count,
                                int advance, uint64_t df, int mounted_warp_star) {
    if (mounted_warp_star) {
        memset(&s_kirby_fade, 0, sizeof(s_kirby_fade));
        if (!slot_is_visible(EMISSIVE_KIRBY_SLOT)) return;
    }

    int visible = slot_is_visible(EMISSIVE_KIRBY_SLOT);
    int16_t kx = visible ? slot_world_x(EMISSIVE_KIRBY_SLOT) : s_kirby_fade.last_wx;
    int16_t ky = visible ? slot_world_y(EMISSIVE_KIRBY_SLOT) : s_kirby_fade.last_wy;

    /* Higher-priority active states (Invincibility Candy / elemental damage) override attack fade. */
    if (visible && (g_ram[0x05FB] & 0x40)) {
        memset(&s_kirby_fade, 0, sizeof(s_kirby_fade));
        push_kirby_aura_at(lights, count, kx, ky, 1);
        return;
    }
    if (visible) {
        uint8_t er, eg, eb;
        int einten = 0;
        if (kirby_has_elemental_damage(&er, &eg, &eb, &einten)) {
            memset(&s_kirby_fade, 0, sizeof(s_kirby_fade));
            if (einten > 255) einten = 255;
            push_light(lights, count, kx, ky, 26, er, eg, eb, (uint8_t)einten, 230);
            return;
        }
    }

    uint8_t ability = g_ram[0x05E3];
    int underwater = (g_ram[0x05F7] != 0);
    int is_attack = (visible && g_ram[0x05E1] == 0x0C && !underwater);

    if (is_attack) {
        uint8_t r = 0, g = 0, b = 0, rad = 0;
        int inten = 0;
        if (ability_light_params(ability, 1, underwater, &r, &g, &b, &rad, &inten)) {
            uint8_t dur = is_flash_ability(ability)
                ? EMISSIVE_FADE_FLASH_FRAMES
                : EMISSIVE_FADE_ATTACK_FRAMES;
            s_kirby_fade.active = 1;
            s_kirby_fade.fading = 0;
            s_kirby_fade.ability = ability;
            s_kirby_fade.r = r;
            s_kirby_fade.g = g;
            s_kirby_fade.b = b;
            s_kirby_fade.peak_rad = rad;
            s_kirby_fade.peak_inten = (uint8_t)inten;
            s_kirby_fade.duration = dur;
            s_kirby_fade.remaining = dur;
            s_kirby_fade.last_wx = kx;
            s_kirby_fade.last_wy = ky;
            push_light(lights, count, kx, ky, rad, r, g, b, (uint8_t)inten, 220);
            return;
        }
    }

    /* Continue / start smooth decay when an attack ended. */
    if (s_kirby_fade.active) {
        /* Switching to a different Copy Ability cancels the previous color immediately;
         * losing/consuming the ability (0xFF, e.g. Crash/Mike/Light) keeps fading to 0. */
        if (ability != 0xFF && ability != s_kirby_fade.ability) {
            memset(&s_kirby_fade, 0, sizeof(s_kirby_fade));
        } else if (!s_kirby_fade.fading && !advance) {
            /* Do not start a new fade transition on repeated renders within the same frame. */
        } else {
            if (!s_kirby_fade.fading) {
                s_kirby_fade.fading = 1;
                s_kirby_fade.remaining = s_kirby_fade.duration;
            }
            if (advance) {
                if (df >= s_kirby_fade.remaining) {
                    s_kirby_fade.remaining = 0;
                } else {
                    s_kirby_fade.remaining = (uint8_t)(s_kirby_fade.remaining - df);
                }
            }
            if (s_kirby_fade.remaining == 0) {
                memset(&s_kirby_fade, 0, sizeof(s_kirby_fade));
            } else {
                uint16_t ease = fade_ease_q8(s_kirby_fade.remaining, s_kirby_fade.duration);
                if (ease == 0) {
                    memset(&s_kirby_fade, 0, sizeof(s_kirby_fade));
                } else {
                    if (visible) {
                        s_kirby_fade.last_wx = kx;
                        s_kirby_fade.last_wy = ky;
                    }
                    uint8_t pr = 0, pg = 0, pb = 0, prad = 0;
                    int pinten = 0;
                    int has_passive = (visible &&
                                       ability == s_kirby_fade.ability &&
                                       !(underwater && is_dry_only_ability(ability)) &&
                                       ability_light_params(ability, 0, underwater,
                                                            &pr, &pg, &pb, &prad, &pinten));
                    if (has_passive) {
                        push_light_ex(lights, count,
                                      s_kirby_fade.last_wx, s_kirby_fade.last_wy,
                                      s_kirby_fade.peak_rad,
                                      s_kirby_fade.r, s_kirby_fade.g, s_kirby_fade.b,
                                      s_kirby_fade.peak_inten, 190,
                                      2, prad, (uint8_t)pinten, ease);
                    } else {
                        push_light_ex(lights, count,
                                      s_kirby_fade.last_wx, s_kirby_fade.last_wy,
                                      s_kirby_fade.peak_rad,
                                      s_kirby_fade.r, s_kirby_fade.g, s_kirby_fade.b,
                                      s_kirby_fade.peak_inten, 190,
                                      1, 0, 0, ease);
                    }
                    return;
                }
            }
        }
    }

    if (!visible) return;
    push_kirby_aura_at(lights, count, kx, ky, 1);
}

static void collect_entity_lights(EmissiveLight *lights, int *count,
                                  int advance, uint64_t df, int *out_mounted_warp_star) {
    const int do_dump = dump_enabled();
    uint8_t kirby_ab = g_ram[0x05E3];
    int boss_slot = (int)(g_ram[0x059A] & 0x7Fu);
    uint8_t seen_this_frame[EMISSIVE_TOTAL_SLOTS];
    memset(seen_this_frame, 0, sizeof(seen_this_frame));
    if (out_mounted_warp_star) *out_mounted_warp_star = 0;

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
                    push_tracked_light(s, cls, sub0, EMISSIVE_FADE_PROJ_FRAMES,
                                       seen_this_frame, advance, lights, count,
                                       slot_world_x(s), slot_world_y(s),
                                       is_rod ? 24 : 22,
                                       0xFF, is_rod ? 0xF2 : 0xEE, is_rod ? 0xBC : 0xB4,
                                       is_rod ? 132 : 114, is_rod ? 185 : 175);
                } else if (sub0 == 0x01 && frame >= 0x10 && frame <= 0x13 && kirby_ab == ABILITY_STAR_ROD) {
                    /* Star Rod flight-mode star shot (Nightmare Orb shooter battle) */
                    push_tracked_light(s, cls, sub0, EMISSIVE_FADE_PROJ_FRAMES,
                                       seen_this_frame, advance, lights, count,
                                       slot_world_x(s), slot_world_y(s), 22,
                                       0xFF, 0xF2, 0xBC, 128, 185);
                } else if (sub0 == 0x05) {
                    /* Fire breath flames */
                    push_tracked_light(s, cls, sub0, EMISSIVE_FADE_PROJ_FRAMES,
                                       seen_this_frame, advance, lights, count,
                                       slot_world_x(s), slot_world_y(s), 20,
                                       0xFF, 0xD0, 0x98, 120, 180);
                } else if (sub0 == 0x03) {
                    /* Beam whip segments (frame 0x2D/0x2E) or UFO/Laser shot (frame 0x20..0x29/0x2C) */
                    if (kirby_ab == ABILITY_UFO || kirby_ab == ABILITY_LASER) {
                        push_tracked_light(s, cls, sub0, EMISSIVE_FADE_PROJ_FRAMES,
                                           seen_this_frame, advance, lights, count,
                                           slot_world_x(s), slot_world_y(s), 20,
                                           0xC4, 0xF2, 0xFF, 118, 175);
                    } else {
                        push_tracked_light(s, cls, sub0, EMISSIVE_FADE_PROJ_FRAMES,
                                           seen_this_frame, advance, lights, count,
                                           slot_world_x(s), slot_world_y(s), 18,
                                           0xFF, 0xF0, 0xB8, 104, 170);
                    }
                } else if (sub0 == 0x19) {
                    /* UFO charged shot */
                    push_tracked_light(s, cls, sub0, EMISSIVE_FADE_PROJ_FRAMES,
                                       seen_this_frame, advance, lights, count,
                                       slot_world_x(s), slot_world_y(s), 26,
                                       0xC4, 0xF2, 0xFF, 144, 185);
                }
            } else if (cls == ENT_CLASS_KIRBY_FX) {
                /* Spark electric arcs (frame 0x56/0x57), Fireball dash trail (frame 0x06/0x07),
                 * enemy defeat star pop (frame 0x5A), or Kirby death burst stars (sub0=0x00 frame=0x11). */
                if (sub0 == 0x01 && (frame == 0x56 || frame == 0x57)) {
                    push_tracked_light(s, cls, sub0, EMISSIVE_FADE_PROJ_FRAMES,
                                       seen_this_frame, advance, lights, count,
                                       slot_world_x(s), slot_world_y(s), 18,
                                       0xBC, 0xEC, 0xFF, 112, 175);
                } else if (sub0 == 0x01 && (frame == 0x06 || frame == 0x07) && kirby_ab == ABILITY_FIREBALL) {
                    push_tracked_light(s, cls, sub0, EMISSIVE_FADE_PROJ_FRAMES,
                                       seen_this_frame, advance, lights, count,
                                       slot_world_x(s), slot_world_y(s), 18,
                                       0xFF, 0xC4, 0x90, 112, 175);
                } else if (frame == 0x5A) {
                    push_tracked_light(s, cls, sub0, EMISSIVE_FADE_PROJ_FRAMES,
                                       seen_this_frame, advance, lights, count,
                                       slot_world_x(s), slot_world_y(s), 20,
                                       0xFF, 0xF0, 0xB4, 112, 175);
                } else if (sub0 == 0x00 && frame == 0x11) {
                    push_tracked_light(s, cls, sub0, EMISSIVE_FADE_PROJ_FRAMES,
                                       seen_this_frame, advance, lights, count,
                                       slot_world_x(s), slot_world_y(s), 18,
                                       0xFF, 0xEE, 0xB4, 104, 160);
                }
            } else if (cls == ENT_CLASS_GOAL_FX) {
                if (sub0 == 0x04 && (frame == 0x52 || frame == 0x53)) {
                    push_tracked_light(s, cls, sub0, EMISSIVE_FADE_PROJ_FRAMES,
                                       seen_this_frame, advance, lights, count,
                                       slot_world_x(s), slot_world_y(s), 20,
                                       0xFF, 0xF0, 0xB8, 112, 170);
                }
            }
        } else {
            /* World / item / enemy projectile slots (9..17). */
            switch (cls) {
                case ENT_CLASS_KIRBY_FX:
                    if (sub0 == 0x00 && frame == 0x11) {
                        /* Kirby death 8-star burst (spawns across slots 2..17) */
                        push_tracked_light(s, cls, sub0, EMISSIVE_FADE_PROJ_FRAMES,
                                           seen_this_frame, advance, lights, count,
                                           slot_world_x(s), slot_world_y(s), 18,
                                           0xFF, 0xEE, 0xB4, 104, 160);
                    }
                    break;
                case ENT_CLASS_GOAL_FX:
                    if (sub0 == 0x04 && (frame == 0x52 || frame == 0x53)) {
                        /* Goal Game launch stars */
                        push_tracked_light(s, cls, sub0, EMISSIVE_FADE_PROJ_FRAMES,
                                           seen_this_frame, advance, lights, count,
                                           slot_world_x(s), slot_world_y(s), 20,
                                           0xFF, 0xF0, 0xB8, 112, 170);
                    }
                    break;
                case ENT_CLASS_ITEM:
                    if (sub0 == 0x01 && frame != 0x01) {
                        /* Dropped bouncing Ability Star (excludes 1-UP: sub0=0x01, frame=0x01) */
                        int inten = 112 + pulse_tri16(g_frame_count + (uint64_t)s * 3u, 10);
                        push_light(lights, count, slot_world_x(s), slot_world_y(s), 22,
                                   0xFF, 0xEE, 0xB4, (uint8_t)inten, 180);
                    } else if (sub0 == 0x02 && frame == 0x03) {
                        /* Invincibility Candy pickup (8K b19 $B813, sets $05FB |= 0x40 on touch) */
                        uint8_t cr, cg, cb;
                        candy_rainbow_rgb(g_frame_count + (uint64_t)s * 2u, &cr, &cg, &cb);
                        int inten = 132 + pulse_tri16(g_frame_count + (uint64_t)s * 3u, 12);
                        push_light(lights, count, slot_world_x(s), slot_world_y(s), 26,
                                   cr, cg, cb, (uint8_t)inten, 185);
                    }
                    break;
                case ENT_CLASS_WARP_STAR:
                    if (sub0 == 0x03) {
                        /* Bank 0x23 keeps cls=0x06 sub0=0x03 alive across multiple visual phases,
                         * switching the metasprite table via VM opcode 0x1A ($62FC bank, $62EA:$62D8 ptr). */
                        uint8_t  spr_bank = g_sram[(0x62FC - 0x6000) + s];
                        uint16_t spr_ptr  = (uint16_t)g_sram[(0x62D8 - 0x6000) + s] |
                                            ((uint16_t)g_sram[(0x62EA - 0x6000) + s] << 8);
                        if (spr_bank == WARP_STAR_SPR_BANK_MOUNTED &&
                            spr_ptr  == WARP_STAR_SPR_PTR_MOUNTED) {
                            /* Mounted Warp Star in flight (Kirby + Warp Star) */
                            if (out_mounted_warp_star) *out_mounted_warp_star = 1;
                            int inten = 156 + pulse_tri16(g_frame_count, 14);
                            push_light(lights, count, slot_world_x(s), slot_world_y(s), 36,
                                       0xFF, 0xF0, 0xB8, (uint8_t)inten, 210);
                        } else if (spr_bank == WARP_STAR_SPR_BANK_EMPTY &&
                                   (spr_ptr == WARP_STAR_SPR_PTR_EMPTY1 ||
                                    spr_ptr == WARP_STAR_SPR_PTR_EMPTY2)) {
                            /* Empty Warp Star flying off on its own (matches idle Warp Star glow) */
                            int inten = 136 + pulse_tri16(g_frame_count, 12);
                            push_light(lights, count, slot_world_x(s), slot_world_y(s), 30,
                                       0xFF, 0xF0, 0xB8, (uint8_t)inten, 195);
                        } else if (((spr_bank == WARP_STAR_SPR_BANK_TUMBLE &&
                                     spr_ptr  == WARP_STAR_SPR_PTR_TUMBLE) ||
                                    (spr_bank == WARP_STAR_SPR_BANK_LAND &&
                                     spr_ptr  == WARP_STAR_SPR_PTR_LAND)) &&
                                   !slot_is_visible(EMISSIVE_KIRBY_SLOT)) {
                            /* Post-crash Kirby tumbling/landing alone: forward passive aura / Candy */
                            push_kirby_aura_at(lights, count, slot_world_x(s), slot_world_y(s), 0);
                        }
                    } else if ((sub0 <= 0x02 && (frame == 0x10 || frame == 0x12)) ||
                               (sub0 == 0x02 && frame >= 0x20 && frame <= 0x2F) ||
                               sub0 == 0x07) {
                        /* Idle/Fountain Warp Star, Star Rod victory piece, or Warp Star takeoff burst stars */
                        int inten = 136 + pulse_tri16(g_frame_count, 12);
                        push_light(lights, count, slot_world_x(s), slot_world_y(s),
                                   (sub0 == 0x07) ? 18 : 30,
                                   0xFF, 0xF0, 0xB8, (uint8_t)inten, 195);
                    }
                    break;
                case ENT_CLASS_MINI_FX:
                    if (sub0 <= 0x01) {
                        /* Boss / mini-boss hit & defeat sparks */
                        push_light(lights, count, slot_world_x(s), slot_world_y(s), 18,
                                   0xFF, 0xE4, 0xA8, 104, 160);
                    }
                    break;
                case ENT_CLASS_CANNON:
                    {
                        /* Burning fuse ($61EE+s > 0) or Kirby loaded inside (draw_fn == $DDAA) */
                        uint8_t fuse_timer = g_sram[(0x61EE - 0x6000) + s];
                        int kirby_inside = (g_sram[(0x6182 - 0x6000) + s] == 0xAAu &&
                                            g_sram[(0x6194 - 0x6000) + s] == 0xDDu);
                        if (fuse_timer > 0 || kirby_inside) {
                            int inten = 116 + (((g_frame_count & 2u) != 0) ? 14 : -10);
                            push_light(lights, count, slot_world_x(s), slot_world_y(s), 24,
                                       0xFF, 0xD4, 0x94, (uint8_t)inten, 165);
                        }
                    }
                    break;
                case ENT_CLASS_BOSS_FX:
                    if (sub0 == 0x0A || sub0 == 0x0B) {
                        /* Cross-fire explosions (func_81A9_b17: 64x40 + 40x64 elem=1 Fire) */
                        push_tracked_light(s, cls, sub0, EMISSIVE_FADE_FLASH_FRAMES,
                                           seen_this_frame, advance, lights, count,
                                           slot_world_x(s), slot_world_y(s), 30,
                                           0xFF, 0xCC, 0x90, 140, 170);
                    } else if (sub0 == 0x0C) {
                        /* Boss defeat explosion bursts */
                        push_tracked_light(s, cls, sub0, EMISSIVE_FADE_BURST_FRAMES,
                                           seen_this_frame, advance, lights, count,
                                           slot_world_x(s), slot_world_y(s), 26,
                                           0xFF, 0xDC, 0xA4, 128, 165);
                    }
                    break;
                case ENT_CLASS_WADDLE_DOO:
                    if (sub0 > 0) {
                        /* Waddle Doo: subtle golden glow, boosted while its 0x50 beam is active nearby */
                        int16_t wx = slot_world_x(s), wy = slot_world_y(s);
                        int attacking = 0;
                        for (int k = 9; k < EMISSIVE_TOTAL_SLOTS; k++) {
                            if (k != s && slot_is_visible(k) &&
                                g_sram[(0x6128 - 0x6000) + k] == ENT_CLASS_ENEMY_BEAM) {
                                int dx = (int)slot_world_x(k) - (int)wx;
                                int dy = (int)slot_world_y(k) - (int)wy;
                                if (dx >= -48 && dx <= 48 && dy >= -48 && dy <= 48) {
                                    attacking = 1;
                                    break;
                                }
                            }
                        }
                        if (attacking) {
                            push_light(lights, count, wx, wy, 22,
                                       0xFF, 0xF0, 0xB8, 104, 135);
                        } else {
                            push_light(lights, count, wx, wy, 16,
                                       0xFF, 0xF0, 0xB8, 48, 105);
                        }
                    }
                    break;
                case ENT_CLASS_SPARKY:
                    if (sub0 > 0) {
                        /* Sparky: subtle passive electric glow, boosted while its 0x52 sparks are active nearby */
                        int16_t sx = slot_world_x(s), sy = slot_world_y(s);
                        int attacking = 0;
                        for (int k = 9; k < EMISSIVE_TOTAL_SLOTS; k++) {
                            if (k != s && slot_is_visible(k) &&
                                g_sram[(0x6128 - 0x6000) + k] == ENT_CLASS_ENEMY_SPARK) {
                                int dx = (int)slot_world_x(k) - (int)sx;
                                int dy = (int)slot_world_y(k) - (int)sy;
                                if (dx >= -40 && dx <= 40 && dy >= -40 && dy <= 40) {
                                    attacking = 1;
                                    break;
                                }
                            }
                        }
                        if (attacking) {
                            int inten = 120 + (((g_frame_count & 2u) != 0) ? 12 : -8);
                            push_light(lights, count, sx, sy, 24,
                                       0xBC, 0xEC, 0xFF, (uint8_t)inten, 145);
                        } else {
                            push_light(lights, count, sx, sy, 18,
                                       0xBC, 0xEC, 0xFF, 56, 110);
                        }
                    }
                    break;
                case ENT_CLASS_LASER_BALL:
                    if (sub0 > 0) {
                        /* Laser Ball: pulsing sci-fi cyan eye */
                        int inten = 64 + pulse_tri16(g_frame_count + (uint64_t)s * 4u, 8);
                        push_light(lights, count, slot_world_x(s), slot_world_y(s), 18,
                                   0xC4, 0xF2, 0xFF, (uint8_t)inten, 115);
                    }
                    break;
                case ENT_CLASS_FLAMER:
                    if (sub0 > 0) {
                        /* Flamer: subtle passive ember glow, boosted while its 0x54/0x0C fire dash trail is active nearby */
                        int16_t fx = slot_world_x(s), fy = slot_world_y(s);
                        int attacking = 0;
                        for (int k = 9; k < EMISSIVE_TOTAL_SLOTS; k++) {
                            if (k != s && slot_is_visible(k) &&
                                g_sram[(0x6128 - 0x6000) + k] == ENT_CLASS_ENEMY_FIREB &&
                                g_sram[(0x61CA - 0x6000) + k] == 0x0C) {
                                int dx = (int)slot_world_x(k) - (int)fx;
                                int dy = (int)slot_world_y(k) - (int)fy;
                                if (dx >= -48 && dx <= 48 && dy >= -32 && dy <= 32) {
                                    attacking = 1;
                                    break;
                                }
                            }
                        }
                        if (attacking) {
                            int inten = 120 + pulse_tri16(g_frame_count + (uint64_t)s * 3u, 10);
                            push_light(lights, count, fx, fy, 24,
                                       0xFF, 0xC4, 0x90, (uint8_t)inten, 145);
                        } else {
                            push_light(lights, count, fx, fy, 18,
                                       0xFF, 0xCC, 0x94, 56, 110);
                        }
                    }
                    break;
                case ENT_CLASS_UFO:
                    if (sub0 > 0) {
                        /* UFO: pulsing cyan saucer glow */
                        int inten = 84 + pulse_tri16(g_frame_count + (uint64_t)s * 3u, 10);
                        push_light(lights, count, slot_world_x(s), slot_world_y(s), 22,
                                   0xC4, 0xF2, 0xFF, (uint8_t)inten, 130);
                    }
                    break;
                case ENT_CLASS_HOT_HEAD:
                    if (sub0 > 0) {
                        /* Hot Head: warm ember body, boosted while breathing fire (0x56) or launching fireball (0x54/0x00) */
                        int16_t hx = slot_world_x(s), hy = slot_world_y(s);
                        int attacking = 0;
                        for (int k = 9; k < EMISSIVE_TOTAL_SLOTS; k++) {
                            if (k != s && slot_is_visible(k)) {
                                uint8_t kcls = g_sram[(0x6128 - 0x6000) + k];
                                if (kcls == ENT_CLASS_ENEMY_FIRE ||
                                    (kcls == ENT_CLASS_ENEMY_FIREB && g_sram[(0x61CA - 0x6000) + k] == 0x00)) {
                                    int dx = (int)slot_world_x(k) - (int)hx;
                                    int dy = (int)slot_world_y(k) - (int)hy;
                                    if (dx >= -56 && dx <= 56 && dy >= -32 && dy <= 32) {
                                        attacking = 1;
                                        break;
                                    }
                                }
                            }
                        }
                        if (attacking) {
                            int inten = 116 + pulse_tri16(g_frame_count + (uint64_t)s * 3u, 10);
                            push_light(lights, count, hx, hy, 24,
                                       0xFF, 0xC8, 0x90, (uint8_t)inten, 145);
                        } else {
                            push_light(lights, count, hx, hy, 18,
                                       0xFF, 0xC8, 0x90, 64, 115);
                        }
                    }
                    break;
                case ENT_CLASS_COOL_SPOOK:
                    if (sub0 > 0) {
                        /* Cool Spook (Light enemy): casts warm lantern glow (and torchlight in dark rooms) */
                        int inten = 96 + pulse_tri16(g_frame_count + (uint64_t)s * 5u, 10);
                        push_light(lights, count, slot_world_x(s), slot_world_y(s), 24,
                                   0xFF, 0xF8, 0xDC, (uint8_t)inten, 165);
                    }
                    break;
                case ENT_CLASS_PENGY:
                    if (sub0 > 0) {
                        /* Pengy (Ice enemy): subtle cool frost shimmer */
                        push_light(lights, count, slot_world_x(s), slot_world_y(s), 18,
                                   0xB8, 0xEE, 0xFF, 56, 110);
                    }
                    break;
                case ENT_CLASS_CHILLY:
                    if (sub0 > 0) {
                        /* Chilly (Freeze enemy): cool frosty aura */
                        int inten = 64 + pulse_tri16(g_frame_count + (uint64_t)s * 3u, 8);
                        push_light(lights, count, slot_world_x(s), slot_world_y(s), 20,
                                   0xB8, 0xEE, 0xFF, (uint8_t)inten, 115);
                    }
                    break;
                case ENT_CLASS_KRACKO:
                    if (sub0 == 0x7F) {
                        /* Kracko lightning beam segments sweeping below the boss */
                        int inten = 140 + (((g_frame_count & 2u) != 0) ? 14 : -10);
                        push_light(lights, count, slot_world_x(s), slot_world_y(s), 26,
                                   0xBC, 0xEC, 0xFF, (uint8_t)inten, 185);
                    }
                    break;
                case ENT_CLASS_KRACKO_JR:
                    if (s == boss_slot) {
                        if (sub0 > 0) {
                            /* Kracko Jr. (boss phase 1) electric cloud body */
                            int inten = 116 + (((g_frame_count & 2u) != 0) ? 14 : -10);
                            push_light(lights, count, slot_world_x(s), slot_world_y(s), 30,
                                       0xBC, 0xEC, 0xFF, (uint8_t)inten, 180);
                        }
                    } else {
                        /* Kracko Jr. electric sub-cloud / lightning spark */
                        int inten = 96 + (((g_frame_count & 2u) != 0) ? 12 : -8);
                        push_light(lights, count, slot_world_x(s), slot_world_y(s), 22,
                                   0xBC, 0xEC, 0xFF, (uint8_t)inten, 150);
                    }
                    break;
                case ENT_CLASS_NIGHTMARE_ORB:
                    /* Nightmare Orb body (s == boss_slot) & cosmic star/vortex projectiles (s != boss_slot) */
                    if (s == boss_slot) {
                        if (sub0 > 0) {
                            int inten = 132 + pulse_tri16(g_frame_count, 12);
                            push_light(lights, count, slot_world_x(s), slot_world_y(s), 34,
                                       0xD8, 0xB8, 0xFF, (uint8_t)inten, 190);
                        }
                    } else if (sub0 >= 0x02) {
                        push_light(lights, count, slot_world_x(s), slot_world_y(s), 22,
                                   0xD0, 0xB8, 0xFF, 116, 175);
                    } else if (sub0 == 0x01 || frame <= 0x06) {
                        push_light(lights, count, slot_world_x(s), slot_world_y(s), 18,
                                   0xFF, 0xE8, 0xB0, 100, 160);
                    }
                    break;
                case ENT_CLASS_NIGHTMARE_WIZ:
                    if (sub0 > 0) {
                        /* Nightmare Wizard body: eerie lavender glow */
                        int inten = 96 + pulse_tri16(g_frame_count, 10);
                        push_light(lights, count, slot_world_x(s), slot_world_y(s), 30,
                                   0xC8, 0xB4, 0xFF, (uint8_t)inten, 170);
                    }
                    break;
                case ENT_CLASS_NM_STARS:
                    if (sub0 > 0 || (frame >= 0x1E && frame <= 0x21)) {
                        /* Nightmare Wizard star volleys (sub0=0x05..0x00) & floor burst stars (sub0=0x09) */
                        if (sub0 == 0x09) {
                            push_light(lights, count, slot_world_x(s), slot_world_y(s), 20,
                                       0xFF, 0xDC, 0xB0, 112, 165);
                        } else {
                            push_light(lights, count, slot_world_x(s), slot_world_y(s), 18,
                                       0xD8, 0xC4, 0xFF, 104, 160);
                        }
                    }
                    break;
                case ENT_CLASS_NM_SPIRAL:
                    /* Nightmare Wizard spiral/vortex wave */
                    push_light(lights, count, slot_world_x(s), slot_world_y(s), 26,
                               0xC8, 0xD8, 0xFF, 124, 175);
                    break;
                case ENT_CLASS_NM_VORTEX:
                    if (sub0 > 0) {
                        /* Nightmare Wizard swooping/exposed vortex core */
                        push_light(lights, count, slot_world_x(s), slot_world_y(s), 32,
                                   0xD4, 0xB8, 0xFF, 136, 185);
                    }
                    break;
                case ENT_CLASS_SHINE_BRIGHT:
                    if (sub0 > 0) {
                        /* Mr. Bright (Sun: frame >= 0x20) & Mr. Shine (Moon: frame < 0x20) */
                        int is_sun = (frame >= 0x20);
                        int inten = (is_sun ? 132 : 104) + pulse_tri16(g_frame_count + (uint64_t)s * 4u, 10);
                        if (is_sun) {
                            push_light(lights, count, slot_world_x(s), slot_world_y(s), 32,
                                       0xFF, 0xE0, 0x98, (uint8_t)inten, 185);
                        } else {
                            push_light(lights, count, slot_world_x(s), slot_world_y(s), 28,
                                       0xB8, 0xE0, 0xFF, (uint8_t)inten, 180);
                        }
                    }
                    break;
                case ENT_CLASS_MR_FROSTY:
                    if (sub0 > 0) {
                        /* Mr. Frosty (Freeze mini-boss): cool icy shimmer */
                        int inten = 84 + pulse_tri16(g_frame_count, 10);
                        push_light(lights, count, slot_world_x(s), slot_world_y(s), 26,
                                   0xB8, 0xEE, 0xFF, (uint8_t)inten, 155);
                    }
                    break;
                case ENT_CLASS_FIRE_LION:
                    if (sub0 > 0) {
                        /* Fire Lion (Fireball mini-boss, elem=1 Fire): blazing mane glow */
                        int inten = 132 + pulse_tri16(g_frame_count, 14);
                        push_light(lights, count, slot_world_x(s), slot_world_y(s), 32,
                                   0xFF, 0xC4, 0x8C, (uint8_t)inten, 180);
                    }
                    break;
                case ENT_CLASS_PAINT_DRAW:
                    {
                        /* Paint Roller drawings (8K b2C $A84F table indexed by $6224+s):
                         * 5=Crash bomb ($94F4), 6=Spark cloud ($950C), 8=Electric lightning ($953C). */
                        uint8_t draw_type = g_sram[(0x6224 - 0x6000) + s];
                        if (draw_type == 8u) {
                            int inten = 132 + (((g_frame_count & 2u) != 0) ? 14 : -10);
                            push_light(lights, count, slot_world_x(s), slot_world_y(s), 26,
                                       0xC0, 0xF0, 0xFF, (uint8_t)inten, 165);
                        } else if (draw_type == 6u) {
                            int inten = 108 + (((g_frame_count & 2u) != 0) ? 12 : -8);
                            push_light(lights, count, slot_world_x(s), slot_world_y(s), 22,
                                       0xBC, 0xEC, 0xFF, (uint8_t)inten, 150);
                        } else if (draw_type == 5u) {
                            int inten = 96 + pulse_tri16(g_frame_count + (uint64_t)s * 3u, 10);
                            push_light(lights, count, slot_world_x(s), slot_world_y(s), 20,
                                       0xFF, 0xD0, 0x94, (uint8_t)inten, 140);
                        }
                    }
                    break;
                case ENT_CLASS_SB_PROJ:
                    /* Mr. Shine & Mr. Bright projectiles */
                    if (sub0 == 0x01 && frame == 0x5D) {
                        /* Sunbeam descending */
                        push_light(lights, count, slot_world_x(s), slot_world_y(s), 24,
                                   0xFF, 0xE8, 0xA0, 136, 175);
                    } else if (sub0 == 0x05 && frame == 0x5E) {
                        /* Sunbeam floor flame impact */
                        push_light(lights, count, slot_world_x(s), slot_world_y(s), 26,
                                   0xFF, 0xC8, 0x88, 136, 175);
                    } else if (sub0 == 0x02 && frame == 0x55) {
                        /* Mr. Bright fireball shot */
                        push_light(lights, count, slot_world_x(s), slot_world_y(s), 20,
                                   0xFF, 0xCC, 0x8C, 114, 160);
                    } else if (sub0 == 0x02 && frame == 0x57) {
                        /* Mr. Shine lunar crescent cutter */
                        push_light(lights, count, slot_world_x(s), slot_world_y(s), 20,
                                   0xC0, 0xE8, 0xFF, 110, 160);
                    } else if (sub0 == 0x02 && frame == 0x5F) {
                        /* Falling moon stars */
                        push_light(lights, count, slot_world_x(s), slot_world_y(s), 18,
                                   0xC8, 0xE8, 0xFF, 100, 155);
                    } else if ((sub0 == 0x02 || sub0 == 0x00) && frame <= 0x02) {
                        /* Ground impact stars */
                        push_light(lights, count, slot_world_x(s), slot_world_y(s), 18,
                                   0xFF, 0xEC, 0xB0, 96, 145);
                    }
                    break;
                case ENT_CLASS_HMOLE_MISSILE:
                    if (sub0 == 0x02) {
                        /* Heavy Mole missile rocket exhaust */
                        push_light(lights, count, slot_world_x(s), slot_world_y(s), 18,
                                   0xFF, 0xCC, 0x8C, 92, 130);
                    }
                    break;
                case ENT_CLASS_ICE_CUBE:
                    /* Mr. Frosty thrown ice cube (8K b25 $BB43) */
                    push_light(lights, count, slot_world_x(s), slot_world_y(s), 18,
                               0xC4, 0xF4, 0xFF, 76, 125);
                    break;
                case ENT_CLASS_BONKERS_BOMB:
                    {
                        /* Bonkers thrown coconut bomb (8K b28 $B640): sputtering fuse ember */
                        int inten = 84 + (((g_frame_count & 2u) != 0) ? 10 : -8);
                        push_light(lights, count, slot_world_x(s), slot_world_y(s), 18,
                                   0xFF, 0xCC, 0x90, (uint8_t)inten, 125);
                    }
                    break;
                case ENT_CLASS_DEDEDE_STARS:
                    if (sub0 == 0x09 || (sub0 <= 0x01 && frame <= 0x02)) {
                        /* King Dedede hammer/landing impact stars */
                        push_light(lights, count, slot_world_x(s), slot_world_y(s), 18,
                                   0xFF, 0xEC, 0xB0, 96, 145);
                    }
                    break;
                case ENT_CLASS_ENEMY_BEAM:
                    if (sub0 == 0x01) {
                        push_light(lights, count, slot_world_x(s), slot_world_y(s), 17,
                                   0xFF, 0xEE, 0xB4, 88, 120);
                    }
                    break;
                case ENT_CLASS_ENEMY_LASER:
                    /* Laser Ball horizontal laser beam (cls 0x53, 8K b24 $AEA1, 16x2) */
                    push_light(lights, count, slot_world_x(s), slot_world_y(s), 24,
                               0xC4, 0xF2, 0xFF, 132, 140);
                    break;
                case ENT_CLASS_ENEMY_SPARK:
                    if (sub0 == 0x02) {
                        push_light(lights, count, slot_world_x(s), slot_world_y(s), 20,
                                   0xBC, 0xEC, 0xFF, 116, 135);
                    }
                    break;
                case ENT_CLASS_ENEMY_FIRE:
                    if (sub0 == 0x02) {
                        push_light(lights, count, slot_world_x(s), slot_world_y(s), 18,
                                   0xFF, 0xD0, 0x98, 100, 125);
                    }
                    break;
                case ENT_CLASS_ENEMY_FIREB:
                    if (sub0 == 0x00) {
                        /* Hot Head launched fireball */
                        push_light(lights, count, slot_world_x(s), slot_world_y(s), 18,
                                   0xFF, 0xD0, 0x98, 100, 125);
                    } else if (sub0 == 0x0C) {
                        /* Flamer fiery dash trail */
                        push_light(lights, count, slot_world_x(s), slot_world_y(s), 20,
                                   0xFF, 0xC8, 0x90, 114, 135);
                    }
                    break;
                default:
                    break;
            }
        }
    }

    if (advance) {
        for (int s = 2; s < EMISSIVE_TOTAL_SLOTS; s++) {
            if (s_tracked[s].active && !seen_this_frame[s]) {
                spawn_afterglow(&s_tracked[s]);
                s_tracked[s].active = 0;
            }
        }
    }

    /* Advance and emit lingering afterglows at low priority so they never evict live lights. */
    for (int i = 0; i < EMISSIVE_MAX_AFTERGLOWS; i++) {
        AfterglowEntry *ag = &s_afterglows[i];
        if (!ag->active) continue;
        if (advance) {
            if (df >= ag->remaining) {
                ag->active = 0;
                continue;
            }
            ag->remaining = (uint8_t)(ag->remaining - df);
        }
        uint16_t ease = fade_ease_q8(ag->remaining, ag->duration);
        if (ease == 0) {
            ag->active = 0;
            continue;
        }
        push_light_ex(lights, count, ag->wx, ag->wy, ag->start_rad,
                      ag->r, ag->g, ag->b, ag->start_inten, 95,
                      1, 0, 0, ease);
    }
}

/* Scans room metatiles once per room load for Stage Exit Goal Doors:
 * verified on live savestates (slot05 vs slot06/slot08) to be uniquely marked
 * by prop=0x21 (col=0x0C) directly below prop=0x28, with the spinning star
 * OAM centered 36 px above the prop=0x21 metatile center. */
static void collect_goal_door_lights(EmissiveLight *lights, int *count) {
    uint16_t room_id = kirby_current_room_id();
    uint8_t  bg_mode = g_ram[0x051E];
    uint8_t  num_screens = g_sram[0x67EE - 0x6000];
    uint8_t  total_screens = g_sram[0x67ED - 0x6000];
    if (num_screens == 0) return;

    uint32_t sig = 2166136261u;
    const uint8_t *map_ptr = &g_sram[0x67F6 - 0x6000];
    for (int i = 0; i < (0x68C8 - 0x67F6); i++) {
        sig ^= map_ptr[i];
        sig *= 16777619u;
    }

    if (room_id != s_goal_cache_room_id || bg_mode != s_goal_cache_bg_mode ||
        num_screens != s_goal_cache_ns || total_screens != s_goal_cache_ts ||
        sig != s_goal_cache_sig) {
        s_goal_cache_room_id = room_id;
        s_goal_cache_bg_mode = bg_mode;
        s_goal_cache_ns = num_screens;
        s_goal_cache_ts = total_screens;
        s_goal_cache_sig = sig;
        s_goal_cache_count = 0;

        int map_len = (total_screens > 0) ? (int)total_screens : (int)num_screens;
        int start_idx = (bg_mode >= 2) ? (int)num_screens : 0;
        int end_idx = start_idx + map_len;
        if (end_idx > (0x68C8 - 0x67F6)) end_idx = (0x68C8 - 0x67F6);

        const uint8_t *prop_tbl = &g_sram[0x7F00 - 0x6000];
        for (int idx = start_idx; idx < end_idx && s_goal_cache_count < EMISSIVE_MAX_GOAL_DOORS; idx++) {
            uint8_t sid = map_ptr[idx];
            if (sid >= 23) continue;
            int rel = idx - start_idx;
            int sr = rel / (int)num_screens;
            int sc_idx = rel % (int)num_screens;
            int scr_base_off = (0x68C8 - 0x6000) + (int)sid * 192;
            const uint8_t *scr = &g_sram[scr_base_off];

            for (int mr = 1; mr < 12 && s_goal_cache_count < EMISSIVE_MAX_GOAL_DOORS; mr++) {
                const uint8_t *row_cur = scr + mr * 16;
                const uint8_t *row_up  = scr + (mr - 1) * 16;
                for (int mc = 0; mc < 16; mc++) {
                    if (scr_base_off + mr * 16 + mc >= (0x7A00 - 0x6000)) break;
                    if (prop_tbl[row_cur[mc]] == 0x21 && prop_tbl[row_up[mc]] == 0x28) {
                        int wx = (sc_idx * 16 + mc) * 16 + 8;
                        int wy = (sr * 12 + mr) * 16 - 28; /* 36 px above metatile center = spinning star */
                        s_goal_cache_pos[s_goal_cache_count].wx = (int16_t)wx;
                        s_goal_cache_pos[s_goal_cache_count].wy = (int16_t)wy;
                        s_goal_cache_count++;
                        if (s_goal_cache_count >= EMISSIVE_MAX_GOAL_DOORS) break;
                    }
                }
            }
        }
    }

    for (int i = 0; i < s_goal_cache_count; i++) {
        int inten = 112 + pulse_tri16(g_frame_count + (uint64_t)i * 5u, 12);
        push_light(lights, count,
                   s_goal_cache_pos[i].wx, s_goal_cache_pos[i].wy,
                   28, 0xFF, 0xF0, 0xB8, (uint8_t)inten, 155);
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

    /* Cheap early-outs before inspecting entities or palette. */
    if (!s_enabled || !framebuf || out_w <= 0 || out_h != 240 ||
        out_w > NES_MAX_RENDER_WIDTH) {
        reset_temporal_state();
        return;
    }
    uint8_t ppumask = g_render_irq_fired ? g_render_irq_ppumask_before : g_ppumask;
    if (!(ppumask & 0x10) || !kirby_is_in_active_room() || (g_ram[0x05FB] & 0x80)) {
        reset_temporal_state();
        return;
    }

    /* Palette-based ambient modulation + Torch mode detection for unlit dark rooms. */
    int dark_room = 0;
    int env_scale = compute_env_scale(&dark_room);
    if (env_scale <= 0) {
        reset_temporal_state();
        return;
    }

    uint16_t room_id = kirby_current_room_id();
    uint64_t df = 0;
    int advance = 0;
    if (!s_temporal_valid || room_id != s_last_room_id || g_frame_count < s_last_frame_count) {
        reset_temporal_state();
        s_temporal_valid = 1;
    } else {
        df = g_frame_count - s_last_frame_count;
        if (df > 4) {
            reset_temporal_state();
            s_temporal_valid = 1;
            df = 0;
        } else if (df > 0) {
            advance = 1;
        }
    }
    s_last_frame_count = g_frame_count;
    s_last_room_id = room_id;

    EmissiveLight lights[EMISSIVE_MAX_LIGHTS];
    int num_lights = 0;
    int mounted_warp_star = 0;
    collect_entity_lights(lights, &num_lights, advance, df, &mounted_warp_star);
    collect_kirby_light(lights, &num_lights, advance, df, mounted_warp_star);
    collect_goal_door_lights(lights, &num_lights);
    if (num_lights == 0) return;

    ensure_luts();
    int active_sources = 0;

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

    int room_left_fb  = native_x0 - cam_x;
    int room_right_fb = native_x0 + (total_world_width - cam_x);

    int oob_style = kirby_widescreen_get_oob_style();
    int clip_left = 0;
    int clip_right = out_w;
    if (out_w <= 256 && !(ppumask & 0x04)) {
        clip_left = 8;
    } else if (!is_parallax_irq && oob_style == KIRBY_OOB_STYLE_OFF) {
        if (room_left_fb > clip_left) clip_left = room_left_fb;
        if (room_right_fb < clip_right) clip_right = room_right_fb;
    }
    if (clip_left >= clip_right) return;

    int oob_attenuates = (!is_parallax_irq &&
                          (oob_style == KIRBY_OOB_STYLE_FADE ||
                           oob_style == KIRBY_OOB_STYLE_BORDER));

    int bg_opq_w = 0, bg_col_w = 0;
    const uint8_t  *bg_opq_snap = ppu_renderer_get_bg_opaque_snapshot(&bg_opq_w);
    const uint32_t *bg_col_snap = dark_room ? ppu_renderer_get_bg_color_snapshot(&bg_col_w) : NULL;
    if (bg_opq_w <= 0) bg_opq_snap = NULL;
    if (!bg_opq_snap || bg_col_w != bg_opq_w) bg_col_snap = NULL;
    /* In widescreen custom-render mode, ppu_render_frame() records the 256-wide
     * native viewport snapshot (indexed by px - native_x0); in 4:3 or ppu_dot,
     * bg_opq_w == out_w (indexed directly by px). */
    const int bg_opq_x0 = (bg_opq_w == out_w) ? 0 : native_x0;

    KirbyWsBgSnapshot ws;
    const int ws_active = kirby_widescreen_get_bg_snapshot(&ws);
    const uint16_t ws_epoch      = ws_active ? ws.epoch : 0;
    const int      ws_stride     = ws_active ? ws.stride : 0;
    const int      ws_left_end   = ws_active ? ws.left_end : 0;
    const int      ws_right_start = ws_active ? ws.right_start : out_w;

    uint32_t bg_universal = g_nes_palette[g_ppu_pal[0] & 0x3F];
    /* Dark night/space/cave backdrop (NES row-0 dark hues & pure black, luma <= 48,
     * excluding pre-Light dark rooms): allow a gentle dithered halo in open dark sky
     * so mid-air stars, attacks & bosses glow cleanly instead of cutting off in empty
     * sky, while keeping daytime skies (luma >= 60) clean. */
    const int is_pure_black_sky = ((bg_universal & 0x00F0F0F0u) == 0u) ? 1 : 0;
    const int dark_sky = (!dark_room && (is_pure_black_sky || rgb_luma(bg_universal) <= 48u)) ? 1 : 0;

    int base_wx = cam_x - native_x0;
    int lit_pixels = 0;

    for (int i = 0; i < num_lights; i++) {
        const EmissiveLight *lt = &lights[i];
        int eff_intensity = ((int)lt->intensity * env_scale) >> 8;
        int rad = (int)lt->radius;
        if (dark_room) {
            if (lt->fade_target == 1) {
                /* Apply torch curve at peak first, then fade smoothly to (0, 0). */
                apply_torch_curve(&rad, &eff_intensity);
                rad = (rad * (int)lt->fade_ease + 128) >> 8;
                eff_intensity = (eff_intensity * (int)lt->fade_ease + 128) >> 8;
            } else if (lt->fade_target == 2) {
                /* Interpolate between peak torch curve and passive torch curve. */
                int b_rad = (int)lt->target_rad;
                int b_int = ((int)lt->target_inten * env_scale) >> 8;
                apply_torch_curve(&rad, &eff_intensity);
                apply_torch_curve(&b_rad, &b_int);
                rad = b_rad + (((rad - b_rad) * (int)lt->fade_ease + 128) >> 8);
                eff_intensity = b_int + (((eff_intensity - b_int) * (int)lt->fade_ease + 128) >> 8);
            } else {
                apply_torch_curve(&rad, &eff_intensity);
            }
        } else if (lt->fade_target == 1) {
            rad = (rad * (int)lt->fade_ease + 128) >> 8;
            eff_intensity = (eff_intensity * (int)lt->fade_ease + 128) >> 8;
        } else if (lt->fade_target == 2) {
            int b_rad = (int)lt->target_rad;
            int b_int = ((int)lt->target_inten * env_scale) >> 8;
            rad = b_rad + (((rad - b_rad) * (int)lt->fade_ease + 128) >> 8);
            eff_intensity = b_int + (((eff_intensity - b_int) * (int)lt->fade_ease + 128) >> 8);
        }
        if (rad <= 0 || eff_intensity <= 4) continue;
        active_sources++;

        if (rad > EMISSIVE_MAX_RADIUS) rad = EMISSIVE_MAX_RADIUS;
        int inv_r2 = (int)s_inv_r2_lut[rad];
        int d2_max = (int)s_d2_max_lut[rad];
        int max_r  = (int)s_isqrt_lut[d2_max];

        int cx_fb = native_x0 + ((int)lt->wx - cam_x);
        int cy_fb = (int)lt->wy - cam_y;

        int x0 = cx_fb - max_r;
        int x1 = cx_fb + max_r;
        int y0 = cy_fb - max_r;
        int y1 = cy_fb + max_r;

        if (x0 < clip_left) x0 = clip_left;
        if (x1 >= clip_right) x1 = clip_right - 1;
        if (y0 < 0) y0 = 0;
        if (y1 >= hud_split_y) y1 = hud_split_y - 1;
        if (x0 > x1 || y0 > y1) continue;

        int lr_base = (int)lt->r;
        int lg_base = (int)lt->g;
        int lb_base = (int)lt->b;

        /* Precompute per-band (1..4) weights and RGB contributions once per light. */
        int      band_w[5];
        uint32_t band_lr[5], band_lg[5], band_lb[5];
        int      sky_w[5];
        uint32_t sky_lr[5], sky_lg[5], sky_lb[5];
        for (int b = 1; b <= 4; b++) {
            int w = (b * eff_intensity) >> 2;
            band_w[b]  = w;
            band_lr[b] = (uint32_t)((lr_base * w) >> 8);
            band_lg[b] = (uint32_t)((lg_base * w) >> 8);
            band_lb[b] = (uint32_t)((lb_base * w) >> 8);
            if (dark_sky) {
                int sw = (w * 112) >> 8;
                sky_w[b]  = sw;
                sky_lr[b] = (uint32_t)((lr_base * sw) >> 8);
                sky_lg[b] = (uint32_t)((lg_base * sw) >> 8);
                sky_lb[b] = (uint32_t)((lb_base * sw) >> 8);
            }
        }

        const int light_needs_oob = oob_attenuates && (x0 < room_left_fb || x1 >= room_right_fb);

        if (!dark_room && !dark_sky) {
            /* Mode 0 (Daytime / mid-tone rooms): opaque BG surfaces only,
             * crisp black outlines preserved, zero BG color snapshot loads. */
            for (int py = y0; py <= y1; py++) {
                int dy = py - cy_fb;
                int dy2 = dy * dy;
                int max_dx = (int)s_isqrt_lut[d2_max - dy2];
                int rx0 = cx_fb - max_dx;
                int rx1 = cx_fb + max_dx;
                if (rx0 < clip_left) rx0 = clip_left;
                if (rx1 >= clip_right) rx1 = clip_right - 1;
                if (rx0 > rx1) continue;

                const uint8_t  *bayer_inv_row = s_bayer4_inv[(py + cam_y) & 3];
                uint32_t       *row_ptr       = framebuf + (size_t)py * (size_t)out_w;
                const uint8_t  *bg_opq_row    = bg_opq_snap ? (bg_opq_snap + (size_t)py * (size_t)bg_opq_w) : NULL;
                const uint16_t *ws_opq_row    = ws_active ? (ws.bg_opaque + (size_t)py * (size_t)ws_stride) : NULL;

                for (int px = rx0; px <= rx1; px++) {
                    int is_bg_opq;
                    int sx = px - bg_opq_x0;
                    if (ws_active && (px < ws_left_end || px >= ws_right_start)) {
                        uint16_t tag = ws_opq_row[px];
                        if ((uint16_t)(tag & ~1u) == ws_epoch) {
                            is_bg_opq = (int)(tag & 1u);
                        } else {
                            is_bg_opq = (bg_opq_row && sx >= 0 && sx < bg_opq_w) ? (bg_opq_row[sx] != 0) : (row_ptr[px] != bg_universal);
                        }
                    } else if (bg_opq_row && sx >= 0 && sx < bg_opq_w) {
                        /* Fast 4-pixel sky-skip in native playfield interior. */
                        if (px + 3 <= rx1 && sx + 3 < bg_opq_w && (!ws_active || px + 4 <= ws_right_start)) {
                            uint32_t m4;
                            memcpy(&m4, bg_opq_row + sx, 4);
                            if (m4 == 0u) {
                                px += 3;
                                continue;
                            }
                        }
                        is_bg_opq = (bg_opq_row[sx] != 0);
                    } else {
                        is_bg_opq = (row_ptr[px] != bg_universal);
                    }
                    if (!is_bg_opq) continue;

                    uint32_t dst = row_ptr[px];
                    if ((dst & 0x00F0F0F0u) == 0u) continue; /* preserve #000000 outlines */

                    int dx = px - cx_fb;
                    int norm_d2 = ((dx * dx + dy2) * inv_r2) >> 8;
                    int wx = base_wx + px;
                    int band = ((int)s_falloff_q_lut[norm_d2] + (int)bayer_inv_row[wx & 3]) >> 4;
                    if (band == 0) continue;

                    uint32_t lr, lg, lb;
                    if (light_needs_oob && (wx < 0 || wx >= total_world_width)) {
                        int w = oob_attenuate_weight(band_w[band], wx, total_world_width, oob_style);
                        if (w <= 0) continue;
                        lr = (uint32_t)((lr_base * w) >> 8);
                        lg = (uint32_t)((lg_base * w) >> 8);
                        lb = (uint32_t)((lb_base * w) >> 8);
                    } else {
                        lr = band_lr[band];
                        lg = band_lg[band];
                        lb = band_lb[band];
                    }

                    row_ptr[px] = screen_blend_rgb(dst, lr, lg, lb);
                    lit_pixels++;
                }
            }
        } else if (dark_sky) {
            /* Mode 1 (Dark-sky night/space/cave rooms): opaque BG surfaces + soft
             * dithered halo over open dark sky (guarding sprites & #000000 outlines). */
            for (int py = y0; py <= y1; py++) {
                int dy = py - cy_fb;
                int dy2 = dy * dy;
                int max_dx = (int)s_isqrt_lut[d2_max - dy2];
                int rx0 = cx_fb - max_dx;
                int rx1 = cx_fb + max_dx;
                if (rx0 < clip_left) rx0 = clip_left;
                if (rx1 >= clip_right) rx1 = clip_right - 1;
                if (rx0 > rx1) continue;

                const uint8_t  *bayer_inv_row = s_bayer4_inv[(py + cam_y) & 3];
                uint32_t       *row_ptr       = framebuf + (size_t)py * (size_t)out_w;
                const uint8_t  *bg_opq_row    = bg_opq_snap ? (bg_opq_snap + (size_t)py * (size_t)bg_opq_w) : NULL;
                const uint16_t *ws_opq_row    = ws_active ? (ws.bg_opaque + (size_t)py * (size_t)ws_stride) : NULL;

                for (int px = rx0; px <= rx1; px++) {
                    int is_bg_opq;
                    int sx = px - bg_opq_x0;
                    if (ws_active && (px < ws_left_end || px >= ws_right_start)) {
                        uint16_t tag = ws_opq_row[px];
                        if ((uint16_t)(tag & ~1u) == ws_epoch) {
                            is_bg_opq = (int)(tag & 1u);
                        } else {
                            is_bg_opq = (bg_opq_row && sx >= 0 && sx < bg_opq_w) ? (bg_opq_row[sx] != 0) : (row_ptr[px] != bg_universal);
                        }
                    } else {
                        is_bg_opq = (bg_opq_row && sx >= 0 && sx < bg_opq_w) ? (bg_opq_row[sx] != 0) : (row_ptr[px] != bg_universal);
                    }

                    int dx = px - cx_fb;
                    int d2 = dx * dx + dy2;
                    uint32_t dst = row_ptr[px];
                    int is_black = ((dst & 0x00F0F0F0u) == 0u);

                    if (!is_bg_opq) {
                        if (is_pure_black_sky) {
                            if (d2 < 36 || !is_black) continue;
                        } else {
                            if (dst != bg_universal) continue;
                        }
                        int norm_d2 = (d2 * inv_r2) >> 8;
                        int wx = base_wx + px;
                        int band = ((int)s_falloff_q_lut[norm_d2] + (int)bayer_inv_row[wx & 3]) >> 4;
                        if (band == 0) continue;

                        int sw = sky_w[band];
                        if (sw <= 0) continue;
                        uint32_t lr, lg, lb;
                        if (light_needs_oob && (wx < 0 || wx >= total_world_width)) {
                            int w = oob_attenuate_weight(sw, wx, total_world_width, oob_style);
                            if (w <= 0) continue;
                            lr = (uint32_t)((lr_base * w) >> 8);
                            lg = (uint32_t)((lg_base * w) >> 8);
                            lb = (uint32_t)((lb_base * w) >> 8);
                        } else {
                            lr = sky_lr[band];
                            lg = sky_lg[band];
                            lb = sky_lb[band];
                        }

                        row_ptr[px] = screen_blend_rgb(dst, lr, lg, lb);
                        lit_pixels++;
                    } else {
                        if (is_black) continue;
                        int norm_d2 = (d2 * inv_r2) >> 8;
                        int wx = base_wx + px;
                        int band = ((int)s_falloff_q_lut[norm_d2] + (int)bayer_inv_row[wx & 3]) >> 4;
                        if (band == 0) continue;

                        uint32_t lr, lg, lb;
                        if (light_needs_oob && (wx < 0 || wx >= total_world_width)) {
                            int w = oob_attenuate_weight(band_w[band], wx, total_world_width, oob_style);
                            if (w <= 0) continue;
                            lr = (uint32_t)((lr_base * w) >> 8);
                            lg = (uint32_t)((lg_base * w) >> 8);
                            lb = (uint32_t)((lb_base * w) >> 8);
                        } else {
                            lr = band_lr[band];
                            lg = band_lg[band];
                            lb = band_lb[band];
                        }

                        row_ptr[px] = screen_blend_rgb(dst, lr, lg, lb);
                        lit_pixels++;
                    }
                }
            }
        } else {
            /* Mode 2 (Unlit dark rooms — Torch mode): reveal unoccluded BG terrain
             * silhouettes by matching dst == bg_c while keeping sprites crisp. */
            for (int py = y0; py <= y1; py++) {
                int dy = py - cy_fb;
                int dy2 = dy * dy;
                int max_dx = (int)s_isqrt_lut[d2_max - dy2];
                int rx0 = cx_fb - max_dx;
                int rx1 = cx_fb + max_dx;
                if (rx0 < clip_left) rx0 = clip_left;
                if (rx1 >= clip_right) rx1 = clip_right - 1;
                if (rx0 > rx1) continue;

                const uint8_t  *bayer_inv_row = s_bayer4_inv[(py + cam_y) & 3];
                uint32_t       *row_ptr       = framebuf + (size_t)py * (size_t)out_w;
                const uint8_t  *bg_opq_row    = bg_opq_snap ? (bg_opq_snap + (size_t)py * (size_t)bg_opq_w) : NULL;
                const uint32_t *bg_col_row    = bg_col_snap ? (bg_col_snap + (size_t)py * (size_t)bg_opq_w) : NULL;
                const uint16_t *ws_opq_row    = ws_active ? (ws.bg_opaque + (size_t)py * (size_t)ws_stride) : NULL;
                const uint32_t *ws_col_row    = (ws_active && ws.bg_color) ? (ws.bg_color + (size_t)py * (size_t)ws_stride) : NULL;

                for (int px = rx0; px <= rx1; px++) {
                    int is_bg_opq;
                    uint32_t bg_c = bg_universal;
                    int has_bg_c = 0;
                    int sx = px - bg_opq_x0;

                    if (ws_active && (px < ws_left_end || px >= ws_right_start)) {
                        uint16_t tag = ws_opq_row[px];
                        if ((uint16_t)(tag & ~1u) == ws_epoch && ws_col_row != NULL) {
                            is_bg_opq = (int)(tag & 1u);
                            bg_c = ws_col_row[px];
                            has_bg_c = 1;
                        } else if (bg_opq_row && sx >= 0 && sx < bg_opq_w) {
                            is_bg_opq = (bg_opq_row[sx] != 0);
                            if (bg_col_row) {
                                bg_c = bg_col_row[sx];
                                has_bg_c = 1;
                            }
                        } else {
                            is_bg_opq = (row_ptr[px] != bg_universal);
                        }
                    } else if (bg_opq_row && sx >= 0 && sx < bg_opq_w) {
                        is_bg_opq = (bg_opq_row[sx] != 0);
                        if (bg_col_row) {
                            bg_c = bg_col_row[sx];
                            has_bg_c = 1;
                        }
                    } else {
                        is_bg_opq = (row_ptr[px] != bg_universal);
                    }
                    if (!is_bg_opq) continue;

                    uint32_t dst = row_ptr[px];
                    int is_black = ((dst & 0x00F0F0F0u) == 0u);
                    if (has_bg_c) {
                        if (dst != bg_c) continue; /* sprite pixel on top -> leave untouched */
                    } else if (!is_black) {
                        continue;
                    }

                    int dx = px - cx_fb;
                    int d2 = dx * dx + dy2;
                    if (is_black && d2 < 25) continue;

                    int norm_d2 = (d2 * inv_r2) >> 8;
                    int wx = base_wx + px;
                    int band = ((int)s_falloff_q_lut[norm_d2] + (int)bayer_inv_row[wx & 3]) >> 4;
                    if (band == 0) continue;

                    uint32_t lr, lg, lb;
                    if (light_needs_oob && (wx < 0 || wx >= total_world_width)) {
                        int w = oob_attenuate_weight(band_w[band], wx, total_world_width, oob_style);
                        if (w <= 0) continue;
                        lr = (uint32_t)((lr_base * w) >> 8);
                        lg = (uint32_t)((lg_base * w) >> 8);
                        lb = (uint32_t)((lb_base * w) >> 8);
                    } else {
                        lr = band_lr[band];
                        lg = band_lg[band];
                        lb = band_lb[band];
                    }

                    row_ptr[px] = screen_blend_rgb(dst, lr, lg, lb);
                    lit_pixels++;
                }
            }
        }
    }

    s_sources_this_frame = active_sources;
    s_pixels_lit_this_frame = lit_pixels;
}
