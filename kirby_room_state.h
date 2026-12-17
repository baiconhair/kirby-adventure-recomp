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

static inline int kirby_is_in_active_room(void) {
    if (mapper_get_mirroring() != 3) return 0;
    if (!(g_ppumask & 0x08)) return 0; /* Background rendering must be on */
    uint8_t num_screens = g_sram[0x67EE - 0x6000];
    if (num_screens == 0 || num_screens > 32) return 0;
    if (g_ram[0x055F] == 0xFF) return 0; /* No room loaded (title/menus/transitions) */
    return 1;
}

#endif /* KIRBY_ROOM_STATE_H */
