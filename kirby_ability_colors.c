#include "kirby_ability_colors.h"
#include "kirby_room_state.h"
#include "nes_runtime.h"
#include "mod_savestate.h"

#include <stdlib.h>
#include <string.h>
#ifdef _WIN32
#  define strcasecmp _stricmp
#else
#  include <strings.h>
#endif

#define KIRBY_ENTITY_SLOT     1u
#define KIRBY_DRAW_FN_NORMAL  0xDDA3u /* bank62: Kirby normal draw (sets CHR bank $0042) */
#define KIRBY_DRAW_FN_SPECIAL 0xDDAAu /* bank62: Kirby special draw (Warp Star, Goal Game, Dance, Cannon) */
#define KIRBY_ABILITY_COUNT   0x19u
#define KIRBY_SAVESTATE_ID    "kirby_ability_colors"

typedef struct {
    uint8_t active;
    uint8_t c1;
    uint8_t c2;
    uint8_t c3;
} AbilityNesPalette;

typedef struct {
    uint8_t  active;
    uint32_t c1;
    uint32_t c2;
    uint32_t c3;
} AbilityRgbPalette;

typedef struct {
    uint64_t mask_0200;
    uint64_t mask_0300;
    uint64_t active_mask;
} AbilityColorsStateBlob;

static int      s_mode            = KIRBY_ABILITY_COLORS_OFF;
static int      s_ss_registered   = 0;
static uint64_t s_oam_mask_0200   = 0;
static uint64_t s_oam_mask_0300   = 0;
static uint64_t s_active_oam_mask = 0;

/* NES-indexed ability colors (0x00..0x18).
 * Kept original (active = 0):
 *   0x03 Sword, 0x08 Hammer, 0x09 Parasol, 0x0A Sleep,
 *   0x0C Ice, 0x0D Freeze, 0x11 Ball, 0x17 UFO, 0x18 Star Rod. */
static const AbilityNesPalette s_nes_table[KIRBY_ABILITY_COUNT] = {
    [0x00] = { 1, 0x26, 0x16, 0x0F }, /* Fire */
    [0x01] = { 1, 0x38, 0x2C, 0x0F }, /* Spark */
    [0x02] = { 1, 0x39, 0x28, 0x0F }, /* Cutter */
    [0x03] = { 0, 0x00, 0x00, 0x00 }, /* Sword (original) */
    [0x04] = { 1, 0x27, 0x16, 0x0F }, /* Fireball */
    [0x05] = { 1, 0x33, 0x23, 0x0F }, /* Laser */
    [0x06] = { 1, 0x37, 0x14, 0x0F }, /* Mike */
    [0x07] = { 1, 0x3D, 0x00, 0x0F }, /* Wheel (NiDL-inspired gray) */
    [0x08] = { 0, 0x00, 0x00, 0x00 }, /* Hammer (original) */
    [0x09] = { 0, 0x00, 0x00, 0x00 }, /* Parasol (original) */
    [0x0A] = { 0, 0x00, 0x00, 0x00 }, /* Sleep (original) */
    [0x0B] = { 1, 0x38, 0x16, 0x0F }, /* Needle (NiDL-inspired yellow/crimson) */
    [0x0C] = { 0, 0x00, 0x00, 0x00 }, /* Ice (original) */
    [0x0D] = { 0, 0x00, 0x00, 0x00 }, /* Freeze (original) */
    [0x0E] = { 1, 0x36, 0x15, 0x0F }, /* Hi-Jump */
    [0x0F] = { 1, 0x38, 0x26, 0x0F }, /* Beam */
    [0x10] = { 1, 0x37, 0x17, 0x0F }, /* Stone (NiDL-inspired sand/brown) */
    [0x11] = { 0, 0x00, 0x00, 0x00 }, /* Ball (original) */
    [0x12] = { 1, 0x3C, 0x1C, 0x0F }, /* Tornado */
    [0x13] = { 1, 0x24, 0x15, 0x0F }, /* Crash */
    [0x14] = { 1, 0x30, 0x28, 0x0F }, /* Light */
    [0x15] = { 1, 0x32, 0x12, 0x0F }, /* Backdrop */
    [0x16] = { 1, 0x3B, 0x1B, 0x0F }, /* Throw */
    [0x17] = { 0, 0x00, 0x00, 0x00 }, /* UFO (original) */
    [0x18] = { 0, 0x00, 0x00, 0x00 }, /* Star Rod (original) */
};

/* Expanded RGB ability colors (ARGB8888, outside the 64-color NES palette).
 * Laser, Crash, and Backdrop are tuned for strong contrast against dark
 * indigo/violet/magenta space stages. */
static const AbilityRgbPalette s_rgb_table[KIRBY_ABILITY_COUNT] = {
    [0x00] = { 1, 0xFFFF6A3Du, 0xFFA81C14u, 0xFF000000u }, /* Fire */
    [0x01] = { 1, 0xFFEEFA5Cu, 0xFF0098B8u, 0xFF000000u }, /* Spark */
    [0x02] = { 1, 0xFFC6EC78u, 0xFF8E9E00u, 0xFF000000u }, /* Cutter */
    [0x03] = { 0, 0, 0, 0 },                               /* Sword (original) */
    [0x04] = { 1, 0xFFFF9E2Cu, 0xFFB03608u, 0xFF000000u }, /* Fireball */
    [0x05] = { 1, 0xFFEED8FFu, 0xFFD024B8u, 0xFF000000u }, /* Laser */
    [0x06] = { 1, 0xFFF7D89Cu, 0xFF7D1DA6u, 0xFF000000u }, /* Mike */
    [0x07] = { 1, 0xFFB6BEC9u, 0xFF464E59u, 0xFF000000u }, /* Wheel */
    [0x08] = { 0, 0, 0, 0 },                               /* Hammer (original) */
    [0x09] = { 0, 0, 0, 0 },                               /* Parasol (original) */
    [0x0A] = { 0, 0, 0, 0 },                               /* Sleep (original) */
    [0x0B] = { 1, 0xFFFFD400u, 0xFFD81C14u, 0xFF000000u }, /* Needle */
    [0x0C] = { 0, 0, 0, 0 },                               /* Ice (original) */
    [0x0D] = { 0, 0, 0, 0 },                               /* Freeze (original) */
    [0x0E] = { 1, 0xFFFFBA9Eu, 0xFFA01242u, 0xFF000000u }, /* Hi-Jump */
    [0x0F] = { 1, 0xFFFFE85Au, 0xFFD83828u, 0xFF000000u }, /* Beam */
    [0x10] = { 1, 0xFFD8AE76u, 0xFF6B3E16u, 0xFF000000u }, /* Stone */
    [0x11] = { 0, 0, 0, 0 },                               /* Ball (original) */
    [0x12] = { 1, 0xFF7CE6F0u, 0xFF0B6A7Du, 0xFF000000u }, /* Tornado */
    [0x13] = { 1, 0xFFFF6088u, 0xFFA80C38u, 0xFF000000u }, /* Crash */
    [0x14] = { 1, 0xFFFFFCE8u, 0xFFB08E00u, 0xFF000000u }, /* Light */
    [0x15] = { 1, 0xFFB8C8FFu, 0xFFC42848u, 0xFF000000u }, /* Backdrop */
    [0x16] = { 1, 0xFF7EEB9Eu, 0xFF0B783Bu, 0xFF000000u }, /* Throw */
    [0x17] = { 0, 0, 0, 0 },                               /* UFO (original) */
    [0x18] = { 0, 0, 0, 0 },                               /* Star Rod (original) */
};

static void on_oam_dma_cb(uint8_t page, void *user) {
    (void)user;
    kirby_ability_colors_on_oam_dma(page);
}

static void on_session_reset_cb(void *user) {
    (void)user;
    kirby_ability_colors_reset_masks();
}

static int savestate_get_cb(uint8_t *buf, int cap) {
    if (!buf || cap < (int)sizeof(AbilityColorsStateBlob)) return -1;
    AbilityColorsStateBlob blob;
    blob.mask_0200   = s_oam_mask_0200;
    blob.mask_0300   = s_oam_mask_0300;
    blob.active_mask = s_active_oam_mask;
    memcpy(buf, &blob, sizeof(blob));
    return (int)sizeof(blob);
}

static int savestate_set_cb(const uint8_t *buf, int len) {
    if (!buf || len != (int)sizeof(AbilityColorsStateBlob)) return 0;
    AbilityColorsStateBlob blob;
    memcpy(&blob, buf, sizeof(blob));
    s_oam_mask_0200   = blob.mask_0200;
    s_oam_mask_0300   = blob.mask_0300;
    s_active_oam_mask = blob.active_mask;
    return 1;
}

static void ensure_savestate_registered(void) {
    if (!s_ss_registered) {
        if (nes_mod_register_savestate_hook(KIRBY_SAVESTATE_ID, savestate_get_cb, savestate_set_cb)) {
            s_ss_registered = 1;
        }
    }
}

void kirby_ability_colors_init(void) {
    kirby_ability_colors_reset_masks();
    ppu_renderer_set_sprite_palette_hook(kirby_ability_colors_get_sprite_palette, NULL);
    runtime_set_oam_dma_hook(on_oam_dma_cb, NULL);
    runtime_set_session_reset_hook(on_session_reset_cb, NULL);
}

void kirby_ability_colors_set_mode(int mode) {
    if (mode < 0 || mode >= KIRBY_ABILITY_COLORS_COUNT) {
        mode = KIRBY_ABILITY_COLORS_OFF;
    }
    s_mode = mode;
    if (s_mode != KIRBY_ABILITY_COLORS_OFF) {
        ensure_savestate_registered();
    }
}

int kirby_ability_colors_get_mode(void) {
    return s_mode;
}

int kirby_ability_colors_parse_mode(const char *val, int *out_mode) {
    if (!val || !*val || !out_mode) return 0;
    if (strcasecmp(val, "off") == 0 || strcasecmp(val, "none") == 0 ||
        strcasecmp(val, "vanilla") == 0 || strcasecmp(val, "false") == 0) {
        *out_mode = KIRBY_ABILITY_COLORS_OFF;
        return 1;
    }
    if (strcasecmp(val, "nes") == 0) {
        *out_mode = KIRBY_ABILITY_COLORS_NES;
        return 1;
    }
    if (strcasecmp(val, "rgb") == 0 || strcasecmp(val, "expanded") == 0) {
        *out_mode = KIRBY_ABILITY_COLORS_RGB;
        return 1;
    }
    char *end = NULL;
    long v = strtol(val, &end, 10);
    if (end != val && *end == '\0' && v >= 0 && v < KIRBY_ABILITY_COLORS_COUNT) {
        *out_mode = (int)v;
        return 1;
    }
    return 0;
}

const char *kirby_ability_colors_mode_name(int mode) {
    switch (mode) {
    case KIRBY_ABILITY_COLORS_NES: return "nes";
    case KIRBY_ABILITY_COLORS_RGB: return "rgb";
    case KIRBY_ABILITY_COLORS_OFF:
    default:                       return "off";
    }
}

const char *kirby_ability_colors_mode_label(int mode) {
    switch (mode) {
    case KIRBY_ABILITY_COLORS_NES: return "NES";
    case KIRBY_ABILITY_COLORS_RGB: return "Expanded RGB";
    case KIRBY_ABILITY_COLORS_OFF:
    default:                       return "Off";
    }
}

void kirby_ability_colors_reset_masks(void) {
    s_oam_mask_0200   = 0;
    s_oam_mask_0300   = 0;
    s_active_oam_mask = 0;
}

uint64_t kirby_ability_colors_active_mask(void) {
    return s_active_oam_mask;
}

void kirby_ability_colors_clear_shadow(int buf_idx) {
    if (buf_idx & 1) {
        s_oam_mask_0300 = 0;
    } else {
        s_oam_mask_0200 = 0;
    }
}

void kirby_ability_colors_mark_oam_range(int buf_idx, uint8_t ent_slot,
                                         uint16_t draw_fn,
                                         uint8_t pre68, uint8_t post68,
                                         uint8_t pre69, uint8_t post69) {
    uint64_t *mask = (buf_idx & 1) ? &s_oam_mask_0300 : &s_oam_mask_0200;
    int is_kirby = (ent_slot == KIRBY_ENTITY_SLOT) ||
                   (draw_fn == KIRBY_DRAW_FN_NORMAL) ||
                   (draw_fn == KIRBY_DRAW_FN_SPECIAL);

    /* $68 is post-incremented (+4 per emitted sprite, mod 256). */
    uint8_t steps68 = (uint8_t)(post68 - pre68) >> 2;
    for (uint8_t i = 0; i < steps68; i++) {
        uint8_t slot = (uint8_t)(((pre68 >> 2) + i) & 63u);
        uint64_t bit = 1ULL << slot;
        if (is_kirby) *mask |= bit;
        else          *mask &= ~bit;
    }

    /* $69 is post-decremented (-4 per emitted sprite, mod 256; confirmed in
     * 8Kbank 62 $DD3B..$DD4E / $DD8D..$DDA0). */
    uint8_t steps69 = (uint8_t)(pre69 - post69) >> 2;
    for (uint8_t i = 0; i < steps69; i++) {
        uint8_t slot = (uint8_t)(((pre69 >> 2) - i) & 63u);
        uint64_t bit = 1ULL << slot;
        if (is_kirby) *mask |= bit;
        else          *mask &= ~bit;
    }
}

void kirby_ability_colors_on_oam_dma(uint8_t page) {
    uint16_t src = (uint16_t)page << 8;
    if (page < 0x20u && (src & 0x0700u) == 0x0200u) {
        s_active_oam_mask = s_oam_mask_0200;
    } else if (page < 0x20u && (src & 0x0700u) == 0x0300u) {
        s_active_oam_mask = s_oam_mask_0300;
    } else {
        s_active_oam_mask = 0;
    }
}

/* Matches g_ppu_pal[17..19] strictly against the expected vanilla Kirby
 * palette ({36,26,0F} for copy abilities, or {35,25,0F} during the 1-frame
 * swap transition) stepped down by -0x10 * k for k in {0, 1, 2}.
 * Returns k, or -1 if the palette does not match (e.g. white flash $30,
 * special b54/b59 overrides, or fully faded k >= 3). */
static int match_vanilla_fade_step(void) {
    uint8_t p1 = g_ppu_pal[17] & 0x3F;
    uint8_t p2 = g_ppu_pal[18] & 0x3F;
    uint8_t p3 = g_ppu_pal[19] & 0x3F;

    if (p3 != 0x0F) return -1;

    static const uint8_t k_base[2][2] = {
        { 0x36, 0x26 }, /* Copy abilities (from $BCD0 table X=2) */
        { 0x35, 0x25 }, /* Normal Kirby (tolerance for 1-frame swap) */
    };

    for (int k = 0; k <= 2; k++) {
        uint8_t delta = (uint8_t)(k * 0x10);
        for (int b = 0; b < 2; b++) {
            uint8_t e1 = (uint8_t)(k_base[b][0] - delta);
            uint8_t e2 = (uint8_t)(k_base[b][1] - delta);
            if (p1 == e1 && p2 == e2) return k;
        }
    }
    return -1;
}

/* Steps a NES palette index down by -0x10 * fade_steps.
 * Explicitly clamps $1D and $0D (blacker-than-black / black) to $0F while
 * preserving $3D (light gray) and $2D (dark gray). */
uint8_t kirby_ability_colors_nes_fade(uint8_t nes_idx, int fade_steps) {
    uint8_t c = nes_idx & 0x3F;
    if (fade_steps <= 0) return c;
    if ((c & 0x0F) >= 0x0E) return 0x0F;
    int v = (int)c - 0x10 * fade_steps;
    if (v < 0) return 0x0F;
    if ((v & 0x0F) == 0x0D && v < 0x20) return 0x0F;
    return (uint8_t)v;
}

static inline uint32_t scale_argb(uint32_t argb, uint32_t scale256) {
    if (scale256 >= 256u) return argb;
    uint32_t r = (((argb >> 16) & 0xFFu) * scale256) >> 8;
    uint32_t g = (((argb >> 8)  & 0xFFu) * scale256) >> 8;
    uint32_t b = (( argb        & 0xFFu) * scale256) >> 8;
    return 0xFF000000u | (r << 16) | (g << 8) | b;
}

static int kirby_in_elemental_damage(void) {
    if (g_ram[0x05F9] == 0) return 0;
    uint8_t k_task = g_sram[(0x614C - 0x6000) + KIRBY_ENTITY_SLOT];
    if (k_task >= 32u) return 0;
    if (g_sram[(0x63C0 - 0x6000) + k_task] != 0x14u) return 0;
    uint16_t k_ip = (uint16_t)g_sram[(0x6380 - 0x6000) + k_task] |
                    ((uint16_t)g_sram[(0x63A0 - 0x6000) + k_task] << 8);
    /* bank 0x14: $A34A..$A429 burning, $A42A..$A458 electric shock. */
    return (k_ip >= 0xA34Au && k_ip < 0xA459u);
}

int kirby_ability_colors_get_sprite_palette(int oam_slot, int spr_pal,
                                            uint32_t out_argb[3], void *user) {
    (void)user;
    if (!out_argb) return 0;
    if (s_mode == KIRBY_ABILITY_COLORS_OFF) return 0;
    if (spr_pal != 4) return 0;
    if (oam_slot < 0 || oam_slot >= 64) return 0;
    if (!((s_active_oam_mask >> oam_slot) & 1ULL)) return 0;
    /* Guard composite $DDAA entities (Warp Star, Dance, Goal Game, Cannon):
     * Kirby's dynamic CHR bank $0042 maps to MMC3 R0 ($1000..$17FF, 2 KB)
     * under CHR A12 inversion ($C402). In gameplay 8x16 mode (g_ppuctrl & 0x20),
     * bit 0 selects $1000 (1) vs BG $0000 (0), so Kirby's $0042 tiles are odd
     * indices < 0x80 (0x01..0x7F); >= 0x80 belongs to $0043 (R1) and even tiles
     * belong to BG banks ($0044..$0047). In 8x8 mode, $0042 covers 0x00..0x7F. */
    uint8_t spr_tile = g_ppu_oam[oam_slot * 4 + 1];
    if (spr_tile >= 0x80u) return 0;
    if ((g_ppuctrl & 0x20u) && ((spr_tile & 1u) == 0u)) return 0;
    if (!kirby_is_in_active_room()) return 0;
    if (g_ram[0x05FB] & 0x40) return 0; /* Invincibility Candy */

    uint8_t ab = g_ram[0x05E3];
    if (ab >= KIRBY_ABILITY_COUNT) return 0;
    if (kirby_in_elemental_damage()) return 0;

    int fade_k = match_vanilla_fade_step();
    if (fade_k < 0) return 0;

    if (s_mode == KIRBY_ABILITY_COLORS_NES) {
        const AbilityNesPalette *p = &s_nes_table[ab];
        if (!p->active) return 0;
        out_argb[0] = g_nes_palette[kirby_ability_colors_nes_fade(p->c1, fade_k)];
        out_argb[1] = g_nes_palette[kirby_ability_colors_nes_fade(p->c2, fade_k)];
        out_argb[2] = g_nes_palette[kirby_ability_colors_nes_fade(p->c3, fade_k)];
        return 1;
    }

    if (s_mode == KIRBY_ABILITY_COLORS_RGB) {
        static const uint32_t k_rgb_scale[3] = { 256u, 170u, 85u };
        const AbilityRgbPalette *p = &s_rgb_table[ab];
        if (!p->active) return 0;
        uint32_t s = k_rgb_scale[fade_k];
        out_argb[0] = scale_argb(p->c1, s);
        out_argb[1] = scale_argb(p->c2, s);
        out_argb[2] = scale_argb(p->c3, s);
        return 1;
    }

    return 0;
}
