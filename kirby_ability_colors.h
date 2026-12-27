#ifndef KIRBY_ABILITY_COLORS_H
#define KIRBY_ABILITY_COLORS_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

enum {
    KIRBY_ABILITY_COLORS_OFF = 0,
    KIRBY_ABILITY_COLORS_NES = 1,
    KIRBY_ABILITY_COLORS_RGB = 2,
    KIRBY_ABILITY_COLORS_COUNT
};

void kirby_ability_colors_init(void);
void kirby_ability_colors_set_mode(int mode);
int  kirby_ability_colors_get_mode(void);
int  kirby_ability_colors_parse_mode(const char *val, int *out_mode);
const char *kirby_ability_colors_mode_name(int mode);
const char *kirby_ability_colors_mode_label(int mode);

/* Clears shadow + active OAM ownership masks (safe on reset / old loadstate). */
void kirby_ability_colors_reset_masks(void);

/* Called from bank31 $DE09 right before clearing shadow OAM page ($0200/$0300). */
void kirby_ability_colors_clear_shadow(int buf_idx);

/* Called around bank31 $CD63 (entity draw trampoline $D7AB). */
void kirby_ability_colors_mark_oam_range(int buf_idx, uint8_t ent_slot,
                                         uint16_t draw_fn,
                                         uint8_t pre68, uint8_t post68,
                                         uint8_t pre69, uint8_t post69);

/* Called from $4014 OAM DMA hook with source page byte (e.g. 0x02 or 0x03). */
void kirby_ability_colors_on_oam_dma(uint8_t page);

/* PpuSpritePaletteFn implementation: fills out_argb[0..2] for color_idx 1..3
 * and returns 1 when Kirby's palette should be overridden, or 0 for stock. */
int  kirby_ability_colors_get_sprite_palette(int oam_slot, int spr_pal,
                                             uint32_t out_argb[3], void *user);

/* Internal helpers exposed for standalone unit testing. */
uint8_t  kirby_ability_colors_nes_fade(uint8_t nes_idx, int fade_steps);
uint64_t kirby_ability_colors_active_mask(void);

#ifdef __cplusplus
}
#endif

#endif /* KIRBY_ABILITY_COLORS_H */
