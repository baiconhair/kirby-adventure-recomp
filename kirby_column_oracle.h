#ifndef KIRBY_COLUMN_ORACLE_H
#define KIRBY_COLUMN_ORACLE_H

#include <stdint.h>

/* Decodes a vertical column of 24 8x8 tiles (rows 0..23, covering scanlines 0..191)
 * at world 8x8 tile column index `world_tile_col` and vertical screen row `screen_row`.
 * Returns 1 if column is in bounds and valid, 0 if out of bounds.
 */
int kirby_decode_world_column_row(int world_tile_col, int screen_row, uint8_t out_tiles[24], uint8_t out_palettes[24]);
int kirby_decode_world_column(int world_tile_col, uint8_t out_tiles[24], uint8_t out_palettes[24]);

/* Equivalence test runner and reporting */
void kirby_column_oracle_check_frame(uint64_t frame_count);
void kirby_column_oracle_summary(void);

#endif /* KIRBY_COLUMN_ORACLE_H */
