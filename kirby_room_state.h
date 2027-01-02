#ifndef KIRBY_ROOM_STATE_H
#define KIRBY_ROOM_STATE_H

#include <stdint.h>
#include "nes_runtime.h"
#include "mapper.h"

/* Kirby's Adventure stores the active room ID as a 16-bit value at ($055E, $055F).
 * World 1 (Vegetable Valley) hub has room_id == 0x0000 ($055E == 0, $055F == 0),
 * while the game's own sentinel for "no room loaded" (title, file select, intro,
 * menus, transitions, subgames) is $055F == 0xFF (see Bank 12 $8214/$8308,
 * Bank 28 $8000, Bank 30 $BD81/$BF94, Bank 31 $E4B8/$E4D1/$E514). */
static inline uint16_t kirby_current_room_id(void) {
    return (uint16_t)g_ram[0x055E] | ((uint16_t)g_ram[0x055F] << 8);
}

/* Kirby's Adventure sets $051E = 0x07 exclusively while the Pause screen is
 * active (Bank 28 $B164; restored from $0120 at $B116 on unpause). Both pause
 * variants — ability card ($0180 == 0x04) and cleared-stage exit menu
 * ($0180 == 0x00) — keep $051E == 0x07 while preserving the paused room's SRAM
 * and ($055E, $055F) room ID. */
static inline int kirby_is_paused(void) {
    if (!(g_ppumask & 0x08)) return 0; /* Background rendering must be on */
    if (g_ram[0x055F] == 0xFF) return 0;
    return g_ram[0x051E] == 0x07;
}

/* Title screen (task 0x69, Bank 30 $AA49..$AA5A) is the only screen in the ROM
 * that loads BG CHR 1KB banks $68, $69, $6A, $6B into $0044..$0047. The
 * embedded File Select popup remains inside task 0x69 with the exact same CHR
 * banks and star background, switching IRQ mode $0180 to 0x06 for the split
 * popup ($CB4C -> $FBBF). Gate on ($0180 == 0 || $0180 == 6) && $051E == 0
 * rather than $055F == 0xFF because attract-mode demo leaves a stale room ID
 * in $055F. */
static inline int kirby_is_title_screen(void) {
    if (!(g_ppumask & 0x08)) return 0; /* Background rendering must be on */
    if ((g_ram[0x0180] != 0 && g_ram[0x0180] != 6) || g_ram[0x051E] != 0) return 0;
    return g_ram[0x44] == 0x68 &&
           g_ram[0x45] == 0x69 &&
           g_ram[0x46] == 0x6A &&
           g_ram[0x47] == 0x6B;
}

/* Startup intro ("Drawing Kirby", task 0x68, Bank 30 $A29C..$A2AC) is the
 * only screen in the ROM that loads BG CHR 1KB banks $6E, $6F, $70, $DB into
 * $0044..$0047. Its outer canvas (cols 0..8 and 23..31) uses empty tile $BC
 * (universal backdrop g_ppu_pal[0]). Gate on $0180 == 0 && $051E == 0 because
 * attract-mode demo leaves a stale room ID in $055F. */
static inline int kirby_is_intro_screen(void) {
    if (!(g_ppumask & 0x08)) return 0; /* Background rendering must be on */
    if (g_ram[0x0180] != 0 || g_ram[0x051E] != 0) return 0;
    return g_ram[0x44] == 0x6E &&
           g_ram[0x45] == 0x6F &&
           g_ram[0x46] == 0x70 &&
           g_ram[0x47] == 0xDB;
}

/* Story screen (Bank 27 $8D93..$8DAD) loads BG CHR 1KB banks $FF, $DB, $F8..$FB,
 * $4C into $0044..$0047 across all pages/illustrations ($46 advances from $F8 on
 * pages 1-2 to $F9 on page 3+, while sprite banks $40..$41 rotate per page).
 * Outer borders are 100% tile $C0 (g_ppu_pal[0]). */
static inline int kirby_is_story_screen(void) {
    if (!(g_ppumask & 0x08)) return 0; /* Background rendering must be on */
    if (g_ram[0x0180] != 0 || g_ram[0x051E] != 0) return 0;
    return g_ram[0x44] == 0xFF &&
           g_ram[0x45] == 0xDB &&
           g_ram[0x46] >= 0xF8 && g_ram[0x46] <= 0xFB &&
           g_ram[0x47] == 0x4C;
}

/* Subgame explanation screens (Crane Fever, Egg Catcher, Quick Draw — Bank 30
 * $8111 / Bank 29 $B328) all load BG CHR 1KB banks $FF, $DB, $4D, $4E into
 * $0044..$0047. Columns 0..3 form a pure 4-column periodic icon wallpaper
 * (pal 0) across all 30 rows with no frame border invading. */
static inline int kirby_is_subgame_explanation(void) {
    if (!(g_ppumask & 0x08)) return 0; /* Background rendering must be on */
    if (g_ram[0x0180] != 0 || g_ram[0x051E] != 0) return 0;
    return g_ram[0x44] == 0xFF &&
           g_ram[0x45] == 0xDB &&
           g_ram[0x46] == 0x4D &&
           g_ram[0x47] == 0x4E;
}

/* Facility explanation screens (Arena, Warp Star Station, Museum — Bank 23
 * $8996 / $8A55, 8K b2E, identical in PRG0 and Rev 1) are the only screens in
 * the ROM that load BG CHR 1KB banks $FF, $DB, $62, $63 into $0044..$0047.
 * Like subgame explanations, columns 0..3 form a pure 4-column periodic icon
 * wallpaper (pal 0) across all 30 rows with zero sprites ($DE2F). */
static inline int kirby_is_facility_explanation(void) {
    if (!(g_ppumask & 0x08)) return 0; /* Background rendering must be on */
    if (g_ram[0x0180] != 0 || g_ram[0x051E] != 0) return 0;
    return g_ram[0x44] == 0xFF &&
           g_ram[0x45] == 0xDB &&
           g_ram[0x46] == 0x62 &&
           g_ram[0x47] == 0x63;
}

/* Extra Game unlock screen ("CONGRATULATIONS", Bank 23 $8998 / $8A55, A=3,
 * 8K b2E, identical in PRG0 and Rev 1) is the only screen in the ROM that
 * loads BG CHR 1KB banks $05, $DB, $80, $81 into $0044..$0047. Columns 0..1
 * and 30..31 are 100% tile $00 (all-zero pixels = universal backdrop pal[0],
 * white $20) with zero sprites ($DE2F). */
static inline int kirby_is_extra_game_congrats(void) {
    if (!(g_ppumask & 0x08)) return 0; /* Background rendering must be on */
    if (g_ram[0x0180] != 0 || g_ram[0x051E] != 0) return 0;
    return g_ram[0x44] == 0x05 &&
           g_ram[0x45] == 0xDB &&
           g_ram[0x46] == 0x80 &&
           g_ram[0x47] == 0x81;
}

/* Crane Fever gameplay loads BG CHR 1KB banks $00, $66, $67, $60. */
static inline int kirby_is_crane_fever(void) {
    if (!(g_ppumask & 0x08)) return 0; /* Background rendering must be on */
    if (g_ram[0x0180] != 0 || g_ram[0x051E] != 0) return 0;
    return g_ram[0x44] == 0x00 &&
           g_ram[0x45] == 0x66 &&
           g_ram[0x46] == 0x67 &&
           g_ram[0x47] == 0x60;
}

/* Egg Catcher gameplay loads BG CHR 1KB banks $00, $61, $5B, $60. */
static inline int kirby_is_egg_catcher(void) {
    if (!(g_ppumask & 0x08)) return 0; /* Background rendering must be on */
    if (g_ram[0x0180] != 0 || g_ram[0x051E] != 0) return 0;
    return g_ram[0x44] == 0x00 &&
           g_ram[0x45] == 0x61 &&
           g_ram[0x46] == 0x5B &&
           g_ram[0x47] == 0x60;
}

/* Quick Draw gameplay loads BG CHR 1KB banks $00, $5E, $5F, $77 across both
 * nametables (NT0 + NT1, 512px wide), switching $47 to $60 when "NO BONUS"
 * appears while keeping the letterbox bar tile $03 at NT0[0]. */
static inline int kirby_is_quick_draw(void) {
    if (!(g_ppumask & 0x08)) return 0; /* Background rendering must be on */
    if (g_ram[0x0180] != 0 || g_ram[0x051E] != 0) return 0;
    return g_ram[0x44] == 0x00 &&
           g_ram[0x45] == 0x5E &&
           g_ram[0x46] == 0x5F &&
           (g_ram[0x47] == 0x77 || g_ram[0x47] == 0x60) &&
           g_ppu_nt[0] == 0x03;
}

/* Quick Draw Bonus summary screen uses the same $00, $5E, $5F, $60 BG CHR
 * banks as "NO BONUS", but renders full-height 240p sky (NT0[0] != $03)
 * with residual duel tiles left in NT1. */
static inline int kirby_is_quick_draw_bonus(void) {
    if (!(g_ppumask & 0x08)) return 0; /* Background rendering must be on */
    if (g_ram[0x0180] != 0 || g_ram[0x051E] != 0) return 0;
    return g_ram[0x44] == 0x00 &&
           g_ram[0x45] == 0x5E &&
           g_ram[0x46] == 0x5F &&
           g_ram[0x47] == 0x60 &&
           g_ppu_nt[0] != 0x03;
}

/* Game Over / Continue screen (Bank 23 $A5E5) is the only screen in the ROM
 * that loads BG CHR 1KB banks $00, $C3, $BF, $C0 into $0044..$0047. Both
 * phases ("GAME OVER" and "CONTINUE / GAME END") share the same pink star
 * wallpaper frame in BG pal 0 ($02 fill, $A0/$B0/$A1/$B1 big star, $B2 small
 * star), with $0180 == 0 and $051E == 0 (identical in PRG0 and Rev 1). */
static inline int kirby_is_game_over_screen(void) {
    if (!(g_ppumask & 0x08)) return 0; /* Background rendering must be on */
    if (g_ram[0x0180] != 0 || g_ram[0x051E] != 0) return 0;
    return g_ram[0x44] == 0x00 &&
           g_ram[0x45] == 0xC3 &&
           g_ram[0x46] == 0xBF &&
           g_ram[0x47] == 0xC0;
}

/* World 1-7 opening animations (Bank 26 $AB75, $0557 = 0..6: Vegetable Valley
 * through Rainbow Resort) are the only screens in the ROM that load BG CHR 1KB
 * banks $00, <world>, $BC..$BE, $C0 into $0044..$0047 with $0180 == 0 and
 * $051E == 0 (identical in PRG0 and Rev 1). All 7 share the exact same star
 * wallpaper frame tiles ($02, $A0/$B0/$A1/$B1, $B2) rendered in BG pal 3. */
static inline int kirby_is_world_intro_screen(void) {
    if (!(g_ppumask & 0x08)) return 0; /* Background rendering must be on */
    if (g_ram[0x0180] != 0 || g_ram[0x051E] != 0) return 0;
    return g_ram[0x44] == 0x00 &&
           g_ram[0x46] >= 0xBC && g_ram[0x46] <= 0xBE &&
           g_ram[0x47] == 0xC0;
}

/* World 8 ("The Fountain of Dreams") opening animation (Bank 26 $AB97 /
 * Bank 27, $0557 = 7) is the only non-stage screen in the ROM that loads BG
 * CHR 1KB banks $C0/$00, $E3, $BF, $7A..$7D into $0044..$0047 ($44 starts at
 * $C0 on Screen 0/1 and switches to $00 via Bank 23 $8A1D once Screen 2 loads;
 * $47 animates through $7A..$7D via Bank 27 $A804) with $0180 == 0 and
 * $051E == 0 (identical in PRG0 and Rev 1). Active Fountain of Dreams rooms
 * always have $0180 != 0. */
static inline int kirby_is_world8_intro_screen(void) {
    if (!(g_ppumask & 0x08)) return 0; /* Background rendering must be on */
    if (g_ram[0x0180] != 0 || g_ram[0x051E] != 0) return 0;
    return (g_ram[0x44] == 0xC0 || g_ram[0x44] == 0x00) &&
           g_ram[0x45] == 0xE3 &&
           g_ram[0x46] == 0xBF &&
           g_ram[0x47] >= 0x7A && g_ram[0x47] <= 0x7D;
}

static inline int kirby_is_subgame_gameplay(void) {
    return kirby_is_crane_fever() ||
           kirby_is_egg_catcher() ||
           kirby_is_quick_draw();
}

/* Attract-mode title demo flag:
 * - USA (PRG0): $07F4 (Bank 12 $822B/$87B6, Bank 17 $A05F/$A20F, Bank 31 $E413/$E41E)
 * - USA (Rev 1 / PRG1): $07DD (shifted -0x17 in the same instructions) */
#ifndef KIRBY_DEMO_FLAG_ADDR
#ifdef KIRBY_ROM_REV1
#define KIRBY_DEMO_FLAG_ADDR 0x07DDu
#else
#define KIRBY_DEMO_FLAG_ADDR 0x07F4u
#endif
#endif

static inline int kirby_is_attract_demo(void) {
    return g_ram[KIRBY_DEMO_FLAG_ADDR] != 0;
}

static inline int kirby_is_in_active_room(void) {
    if (mapper_get_mirroring() != 3) return 0;
    if (!(g_ppumask & 0x08)) return 0; /* Background rendering must be on */
    uint8_t num_screens = g_sram[0x67EE - 0x6000];
    if (num_screens == 0 || num_screens > 32) return 0;
    if (g_ram[0x055F] == 0xFF) return 0; /* No room loaded (title/menus/transitions) */
    if (g_ram[0x051E] == 0x07) return 0; /* Pause screen overlays active room */
    if (g_ram[0x0180] == 0 || g_ram[0x0180] == 6) return 0; /* Non-stage screen (title/file-select/intro/story/menus even with stale $055F after demo) */
    return 1;
}

#endif /* KIRBY_ROOM_STATE_H */
