#define _POSIX_C_SOURCE 200809L
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "kirby_column_oracle.h"
#include "nes_runtime.h"

/* Minimal runtime stubs for standalone unit testing of kirby_column_oracle.c */
uint8_t g_ram[0x0800];
uint8_t g_sram[0x2000];
uint8_t g_ppu_nt[0x1000];
uint8_t g_ppumask = 0x1E;
int     g_render_irq_scanline = 183;
int     g_render_irq_fired = 1;

static int s_mirroring = 3;
int mapper_get_mirroring(void) { return s_mirroring; }

static int g_failures = 0;
static int g_tests_run = 0;

#define EXPECT(cond, msg) do { \
    if (!(cond)) { \
        fprintf(stderr, "FAIL [%s:%d]: %s\n", __FILE__, __LINE__, msg); \
        g_failures++; \
    } \
} while (0)

typedef struct {
    unsigned long long frames;
    unsigned long long skipped_lag_frames;
    unsigned long long tiles;
    unsigned long long matched_tiles;
    unsigned long long mismatched_tiles;
    unsigned long long matched_attrs;
    unsigned long long tested_attrs;
    int has_output;
} OracleStats;

/* Captures kirby_column_oracle_summary() stdout via an in-memory POSIX pipe. */
static OracleStats capture_oracle_summary(void) {
    OracleStats st;
    memset(&st, 0, sizeof(st));

    fflush(stdout);
    int pipefd[2];
    if (pipe(pipefd) != 0) return st;

    int saved_stdout = dup(STDOUT_FILENO);
    if (saved_stdout < 0) {
        close(pipefd[0]);
        close(pipefd[1]);
        return st;
    }

    dup2(pipefd[1], STDOUT_FILENO);
    close(pipefd[1]);

    kirby_column_oracle_summary();
    fflush(stdout);

    dup2(saved_stdout, STDOUT_FILENO);
    close(saved_stdout);

    char buf[2048];
    size_t total = 0;
    for (;;) {
        ssize_t n = read(pipefd[0], buf + total, sizeof(buf) - 1 - total);
        if (n <= 0) break;
        total += (size_t)n;
        if (total >= sizeof(buf) - 1) break;
    }
    close(pipefd[0]);
    buf[total] = '\0';

    if (total == 0) return st;
    st.has_output = 1;

    const char *p;
    if ((p = strstr(buf, "Tested Frames:")) != NULL) {
        sscanf(p, "Tested Frames: %llu", &st.frames);
    }
    if ((p = strstr(buf, "Skipped Lag Frames:")) != NULL) {
        sscanf(p, "Skipped Lag Frames: %llu", &st.skipped_lag_frames);
    }
    if ((p = strstr(buf, "Tested Tiles:")) != NULL) {
        sscanf(p, "Tested Tiles: %llu", &st.tiles);
    }
    if ((p = strstr(buf, "Matched Tiles:")) != NULL) {
        sscanf(p, "Matched Tiles: %llu", &st.matched_tiles);
    }
    if ((p = strstr(buf, "Mismatched Tiles:")) != NULL) {
        sscanf(p, "Mismatched Tiles: %llu", &st.mismatched_tiles);
    }
    if ((p = strstr(buf, "Palette Match:")) != NULL) {
        double pct = 0.0;
        sscanf(p, "Palette Match: %lf%% (%llu/%llu)", &pct, &st.matched_attrs, &st.tested_attrs);
    }
    return st;
}

static void setup_multi_screen_room(uint8_t num_screens, int num_rows) {
    memset(g_ram, 0, sizeof(g_ram));
    memset(g_sram, 0, sizeof(g_sram));
    memset(g_ppu_nt, 0, sizeof(g_ppu_nt));

    s_mirroring = 3;
    g_ppumask = 0x1E;
    g_ram[0x055E] = 0x05;
    g_ram[0x055F] = 0x00;
    g_ram[0x051E] = 0x00; /* bg_mode = 0 ($DD/$DE) */
    g_ram[0x0180] = 0x01;
    g_render_irq_fired = 1;
    g_render_irq_scanline = 175; /* hud_split_y = 176 -> max_r = 22 */

    g_sram[0x67EE - 0x6000] = num_screens;
    g_sram[0x67ED - 0x6000] = (uint8_t)(num_screens * num_rows);

    /* Assign distinct screen_id for each (sr, sc) */
    uint8_t next_sid = 0;
    for (int sr = 0; sr < num_rows; sr++) {
        for (int sc = 0; sc < num_screens; sc++) {
            uint8_t sid = next_sid++;
            g_sram[(0x67F6 - 0x6000) + sr * num_screens + sc] = sid;
            for (int mr = 0; mr < 12; mr++) {
                for (int mc = 0; mc < 16; mc++) {
                    uint8_t meta = (uint8_t)(((sid * 37 + mr * 13 + mc * 5) & 0x7F) + 1);
                    g_sram[(0x68C8 - 0x6000) + sid * 192 + mr * 16 + mc] = meta;
                }
            }
        }
    }

    /* Populate TL/TR/BL/BR tile tables ($7A00..$7D00) and palette table ($7E00)
     * avoiding 0xFA wildcard so mismatches are detected reliably. */
    for (int m = 0; m < 256; m++) {
        g_sram[(0x7A00 - 0x6000) + m] = (uint8_t)((m * 3 + 1) & 0x7F);
        g_sram[(0x7B00 - 0x6000) + m] = (uint8_t)((m * 3 + 2) & 0x7F);
        g_sram[(0x7C00 - 0x6000) + m] = (uint8_t)(((m * 3 + 3) & 0x7F) | 0x80);
        g_sram[(0x7D00 - 0x6000) + m] = (uint8_t)(((m * 3 + 4) & 0x7F) | 0x80);
        /* Deliberately set upper bits (0xFC) to verify & 0x03 masking */
        g_sram[(0x7E00 - 0x6000) + m] = (uint8_t)(0xFCu | (uint8_t)(m & 0x03));
    }
}

/* Writes decoded world tiles/palettes into g_ppu_nt for a viewport at (world_x, world_y). */
static void populate_nametable_for_scroll(int world_x, int world_y, int max_r) {
    memset(g_ppu_nt, 0, sizeof(g_ppu_nt));
    int fine_x = world_x & 7;
    int base_wt_col = world_x >> 3;
    int base_tr = world_y >> 3;

    uint8_t tiles[24], pals[24];
    for (int col = 0; col < 32; col++) {
        int wt_col = (fine_x > 0 && col == 0) ? (base_wt_col + 32) : (base_wt_col + col);
        int nt_col = wt_col & 31;

        for (int r = 0; r < max_r; r++) {
            int tr = base_tr + r;
            if (tr < 0) continue;
            int sr = tr / 24;
            int local_tr = tr % 24;
            if (!kirby_decode_world_column_row(wt_col, sr, tiles, pals)) continue;

            int nt_row = tr % 30;
            int phys_nt = (tr / 30) & 1;
            int nt_off = phys_nt * 0x400;

            g_ppu_nt[nt_off + nt_row * 32 + nt_col] = tiles[local_tr];

            int attr_by = nt_row >> 2;
            int attr_bx = nt_col >> 2;
            int sub_x = (nt_col >> 1) & 1;
            int sub_y = (nt_row >> 1) & 1;
            int shift = (sub_y * 2 + sub_x) * 2;
            uint8_t *attr = &g_ppu_nt[nt_off + 0x3C0 + attr_by * 8 + attr_bx];
            *attr = (uint8_t)((*attr & ~(0x03u << shift)) | ((pals[local_tr] & 0x03u) << shift));
        }
    }
}

static void test_decode_invalid_and_uninitialized_states(void) {
    g_tests_run++;
    uint8_t tiles[24], pals[24];

    /* Uninitialized / zeroed SRAM (num_screens == 0) */
    memset(g_sram, 0, sizeof(g_sram));
    EXPECT(kirby_decode_world_column(0, tiles, pals) == 0, "num_screens=0 rejected");

    /* num_screens > 32 */
    g_sram[0x67EE - 0x6000] = 33;
    EXPECT(kirby_decode_world_column(0, tiles, pals) == 0, "num_screens=33 rejected");
    g_sram[0x67EE - 0x6000] = 255;
    EXPECT(kirby_decode_world_column(0, tiles, pals) == 0, "num_screens=255 rejected");

    /* Valid 2-screen room boundary tests */
    setup_multi_screen_room(2, 2);
    EXPECT(kirby_decode_world_column(-1, tiles, pals) == 0, "negative world_tile_col rejected");
    EXPECT(kirby_decode_world_column(64, tiles, pals) == 0, "world_tile_col == num_screens*32 rejected");
    EXPECT(kirby_decode_world_column_row(0, -1, tiles, pals) == 0, "negative screen_row rejected");

    /* map_index >= (0x68C8 - 0x67F6) == 210 */
    g_sram[0x67EE - 0x6000] = 32;
    EXPECT(kirby_decode_world_column_row(0, 7, tiles, pals) == 0, "map_index >= 210 rejected");

    /* screen_id >= 23 */
    setup_multi_screen_room(1, 1);
    g_sram[0x67F6 - 0x6000] = 23;
    EXPECT(kirby_decode_world_column(0, tiles, pals) == 0, "screen_id=23 rejected");
    g_sram[0x67F6 - 0x6000] = 0xFF;
    EXPECT(kirby_decode_world_column(0, tiles, pals) == 0, "screen_id=0xFF rejected");

    /* screen_id == 22 boundary: sc=7 (col 14..15) stays below $7A00, sc=8 (col 16) hits $7A00 at mr=11 */
    g_sram[0x67F6 - 0x6000] = 22;
    EXPECT(kirby_decode_world_column(15, tiles, pals) == 1, "screen_id=22 sc=7 stays within $68C8..$79FF");
    EXPECT(kirby_decode_world_column(16, tiles, pals) == 0, "screen_id=22 sc=8 guarded against $7A00 overrun");
}

static void test_decode_quadrants_palettes_and_null_outputs(void) {
    g_tests_run++;
    setup_multi_screen_room(3, 2);

    /* Inspect metatile at screen_row=1, screen_col=2 (sid=5), mr=4, mc=6 -> world_tile_col = 2*32 + 12 = 76, 77 */
    uint8_t sid = g_sram[(0x67F6 - 0x6000) + 1 * 3 + 2];
    uint8_t meta = g_sram[(0x68C8 - 0x6000) + sid * 192 + 4 * 16 + 6];

    uint8_t t_left[24], p_left[24], t_right[24], p_right[24];
    EXPECT(kirby_decode_world_column_row(76, 1, t_left, p_left) == 1, "decode even col row 1 succeeds");
    EXPECT(kirby_decode_world_column_row(77, 1, t_right, p_right) == 1, "decode odd col row 1 succeeds");

    EXPECT(t_left[8]  == g_sram[(0x7A00 - 0x6000) + meta], "TL quadrant decoded from $7A00");
    EXPECT(t_right[8] == g_sram[(0x7B00 - 0x6000) + meta], "TR quadrant decoded from $7B00");
    EXPECT(t_left[9]  == g_sram[(0x7C00 - 0x6000) + meta], "BL quadrant decoded from $7C00");
    EXPECT(t_right[9] == g_sram[(0x7D00 - 0x6000) + meta], "BR quadrant decoded from $7D00");

    uint8_t exp_pal = g_sram[(0x7E00 - 0x6000) + meta] & 0x03;
    EXPECT(p_left[8] == exp_pal && p_left[9] == exp_pal &&
           p_right[8] == exp_pal && p_right[9] == exp_pal,
           "all 4 quadrant rows receive masked 2-bit palette");

    /* kirby_decode_world_column() equals screen_row == 0 */
    uint8_t t0[24], p0[24], t0_row[24], p0_row[24];
    EXPECT(kirby_decode_world_column(45, t0, p0) == 1, "wrapper decode col 45 succeeds");
    EXPECT(kirby_decode_world_column_row(45, 0, t0_row, p0_row) == 1, "row 0 decode col 45 succeeds");
    EXPECT(memcmp(t0, t0_row, 24) == 0 && memcmp(p0, p0_row, 24) == 0,
           "kirby_decode_world_column matches screen_row=0");

    /* NULL out_tiles / out_palettes safety */
    EXPECT(kirby_decode_world_column(0, NULL, p0) == 1, "NULL out_tiles safe");
    EXPECT(kirby_decode_world_column(0, t0, NULL) == 1, "NULL out_palettes safe");
    EXPECT(kirby_decode_world_column(0, NULL, NULL) == 1, "both NULL outputs safe");
}

static void test_oracle_check_frame_inactive_and_negative_scroll(void) {
    g_tests_run++;

    /* Before any active frame, summary emits nothing */
    OracleStats s0 = capture_oracle_summary();
    EXPECT(s0.has_output == 0, "summary prints nothing when 0 frames tested");

    /* Inactive states must not increment tested frames */
    setup_multi_screen_room(2, 1);
    s_mirroring = 0;
    kirby_column_oracle_check_frame(1);
    s_mirroring = 3;

    g_ppumask = 0x00;
    kirby_column_oracle_check_frame(2);
    g_ppumask = 0x1E;

    g_ram[0x055F] = 0xFF;
    kirby_column_oracle_check_frame(3);
    g_ram[0x055F] = 0x00;

    g_ram[0x051E] = 0x07; /* Pause */
    kirby_column_oracle_check_frame(4);
    g_ram[0x051E] = 0x00;

    g_ram[0x0180] = 0x00; /* Title/menu */
    kirby_column_oracle_check_frame(5);
    g_ram[0x0180] = 0x01;

    /* Negative world_x (-16 = 0xFFF0) ignored */
    g_ram[0xDD] = 0xF0;
    g_ram[0xDE] = 0xFF;
    kirby_column_oracle_check_frame(6);

    OracleStats s1 = capture_oracle_summary();
    EXPECT(s1.has_output == 0 && s1.frames == 0, "inactive states and negative world_x skipped");
}

static void test_oracle_check_frame_scroll_wrap_fine_x_and_mismatches(void) {
    g_tests_run++;

    /* 1. Frame 1: world_x=0, world_y=0, IRQ scanline=175 (max_r=22) -> 32*22 = 704 exact matches */
    setup_multi_screen_room(3, 2);
    populate_nametable_for_scroll(0, 0, 22);
    kirby_column_oracle_check_frame(1);

    OracleStats st = capture_oracle_summary();
    EXPECT(st.frames == 1, "1 frame tested");
    EXPECT(st.tiles == 704 && st.matched_tiles == 704 && st.mismatched_tiles == 0,
           "frame 1: 704/704 tiles matched");
    EXPECT(st.tested_attrs == 704 && st.matched_attrs == 704, "frame 1: 704/704 palettes matched");

    /* 2. Frame 2: Horizontal nametable wrap (world_x = 240 -> base_wt_col = 30, aligned to 16px
     * metatile attribute block, wrapping nt_col 30,31 -> 0..29 across screens 0 and 1)
     * with IRQ not fired (hud_split_y = 184 -> max_r = 23 -> 32*23 = 736 tiles) */
    g_render_irq_fired = 0;
    g_ram[0xDD] = 240;
    g_ram[0xDE] = 0;
    populate_nametable_for_scroll(240, 0, 23);
    kirby_column_oracle_check_frame(2);

    OracleStats st2 = capture_oracle_summary();
    EXPECT(st2.frames == 2, "2 frames tested");
    EXPECT(st2.tiles == 704 + 736 && st2.mismatched_tiles == 0,
           "horizontal NT wrap (world_x=240, max_r=23) 100% tile match");
    EXPECT(st2.matched_attrs == st2.tested_attrs, "horizontal NT wrap 100% palette match");

    /* 3. Frame 3: Fine scroll (world_x = 243, base_wt_col = 30, fine_x = 3) testing:
     *    - col 0 incoming column (base_wt_col + 32 = 62) in nt_col = 30
     *    - col 0 fallback to base_wt_col (= 30) on row 2
     *    - wildcard 0xFA tile acceptance on row 4 */
    g_render_irq_fired = 1;
    g_render_irq_scanline = 175; /* max_r = 22 */
    g_ram[0xDD] = 243;
    g_ram[0xDE] = 0;
    populate_nametable_for_scroll(243, 0, 22);
    /* Overwrite (nt_col=30, nt_row=2) with base_wt_col=30 tile+pal -> fallback should match! */
    uint8_t base_t[24], base_p[24];
    kirby_decode_world_column_row(30, 0, base_t, base_p);
    g_ppu_nt[2 * 32 + 30] = base_t[2];
    /* Set attribute nibble for (nt_col=30, nt_row=2) to base_p[2] */
    {
        int shift = (((2 >> 1) & 1) * 2 + ((30 >> 1) & 1)) * 2;
        uint8_t *attr = &g_ppu_nt[0x3C0 + (2 >> 2) * 8 + (30 >> 2)];
        *attr = (uint8_t)((*attr & ~(0x03u << shift)) | ((base_p[2] & 0x03u) << shift));
    }
    /* Overwrite (nt_col=5, nt_row=4) with wildcard 0xFA -> should match! */
    g_ppu_nt[4 * 32 + 5] = 0xFA;
    kirby_column_oracle_check_frame(3);

    OracleStats st3 = capture_oracle_summary();
    EXPECT(st3.frames == 3 && st3.mismatched_tiles == 0 && st3.matched_attrs == st3.tested_attrs,
           "fine_x incoming col + base_wt_col fallback + 0xFA wildcard all match cleanly");

    /* 4. Frame 4: Vertical scroll crossing BOTH screen_row 0->1 (tr 23->24) AND phys_nt 0->1 (tr 29->30)
     * plus bg_mode = 1 reading $EB/$EC for X and $EA for nametable Y ($C3F1)! */
    g_ram[0x051E] = 0x01; /* bg_mode = 1 -> uses $EB/$EC and $EA */
    g_ram[0xDD] = 0;      /* decoy in $DD/$DE */
    g_ram[0xEB] = 64;     /* actual world_x = 64 */
    g_ram[0xEC] = 0;
    g_ram[0xE0] = 160;    /* world_y = 160 -> base_tr = 20, tr = 20..41 (crosses 24 and 30!) */
    g_ram[0xE1] = 0;
    g_ram[0xEA] = 160;    /* synced hardware scroll Y for bg_mode = 1 */
    populate_nametable_for_scroll(64, 160, 22);
    kirby_column_oracle_check_frame(4);

    OracleStats st4 = capture_oracle_summary();
    EXPECT(st4.frames == 4 && st4.mismatched_tiles == 0 && st4.matched_attrs == st4.tested_attrs,
           "vertical screen_row & phys_nt wrap + bg_mode=1 ($EB/$EC) 100% match");

    /* 5. Frame 5: Negative world_y (-16 -> base_tr = -2): skips tr < 0, checks 20 rows * 32 = 640 */
    g_ram[0x051E] = 0x00;
    g_ram[0xDD] = 0;
    g_ram[0xE0] = 0xF0;
    g_ram[0xE1] = 0xFF; /* -16 */
    populate_nametable_for_scroll(0, -16, 22);
    kirby_column_oracle_check_frame(5);

    OracleStats st5 = capture_oracle_summary();
    EXPECT(st5.frames == 5 && st5.tiles == st4.tiles + 640 && st5.mismatched_tiles == 0,
           "negative world_y skips tr < 0 and matches remaining 640 tiles");

    /* 6. Frame 6: Intentional tile mismatch and palette mismatch are detected and counted */
    g_ram[0xE0] = 0;
    g_ram[0xE1] = 0;
    populate_nametable_for_scroll(0, 0, 22);
    /* Corrupt tile at (col=10, row=6) to guaranteed wrong non-0xFA value */
    uint8_t orig_tile = g_ppu_nt[6 * 32 + 10];
    g_ppu_nt[6 * 32 + 10] = (orig_tile == 0x55) ? 0x56 : 0x55;
    /* Flip palette bits for the 2x2 block at (col=0..1, row=0..1) -> 4 palette mismatches */
    g_ppu_nt[0x3C0] ^= 0x03;

    kirby_column_oracle_check_frame(6);
    OracleStats st6 = capture_oracle_summary();
    EXPECT(st6.frames == 6, "6 frames tested");
    EXPECT(st6.mismatched_tiles == 1, "1 intentional tile mismatch counted");
    EXPECT((st6.tested_attrs - st6.matched_attrs) == 4, "4 intentional palette mismatches counted");
}

static void test_oracle_vertical_ea_col1_and_lag_skip(void) {
    g_tests_run++;

    /* 1. Reset state via inactive frame, then enter a 1x3 vertical room (bg_mode=1,
     * world_y=392 -> sr=2, ltr=1..22). Populate NT0 rows 1..22 (NOT tr%30 = NT1 row 19)
     * and set stale bit 1 in $35 (0xAA) to verify $C3F1 base NT 0 behavior. */
    setup_multi_screen_room(1, 3);
    g_ram[0x055F] = 0xFF;
    kirby_column_oracle_check_frame(10);

    g_ram[0x055E] = 0x30;
    g_ram[0x055F] = 0x00;
    g_ram[0x051E] = 0x01;
    g_ram[0x35]   = 0xAA; /* stale bit 1 must be ignored in bg_mode 1..6 */
    g_ram[0xE0]   = (uint8_t)(392 & 0xFF);
    g_ram[0xE1]   = (uint8_t)(392 >> 8);
    g_ram[0xEA]   = 0;    /* cold room-entry frame: lagged $EA */
    g_render_irq_fired = 1;
    g_render_irq_scanline = 175; /* max_r = 22 */

    /* Populate NT0 rows 1..22 with screen_row=2, local_tr=1..22 */
    memset(g_ppu_nt, 0, sizeof(g_ppu_nt));
    uint8_t col_t[24], col_p[24];
    for (int col = 0; col < 32; col++) {
        EXPECT(kirby_decode_world_column_row(col, 2, col_t, col_p) == 1, "decode vertical sr=2 col");
        for (int r = 0; r < 22; r++) {
            int nr = 1 + r;
            g_ppu_nt[nr * 32 + col] = col_t[1 + r];
            int shift = (((nr >> 1) & 1) * 2 + ((col >> 1) & 1)) * 2;
            uint8_t *attr = &g_ppu_nt[0x3C0 + (nr >> 2) * 8 + (col >> 2)];
            *attr = (uint8_t)((*attr & ~(0x03u << shift)) | ((col_p[1 + r] & 0x03u) << shift));
        }
    }

    OracleStats before = capture_oracle_summary();
    /* Frame 11 (cold entry): skipped as lag */
    kirby_column_oracle_check_frame(11);
    /* Frame 12 ($EA jumps 0 -> 8 while world_y stays 392): skipped as transition lag */
    g_ram[0xEA] = 8;
    kirby_column_oracle_check_frame(12);
    /* Frame 13 (synced $EA=8, world_y=392, stale $35=0xAA): must match 100% in NT0 */
    kirby_column_oracle_check_frame(13);
    /* Frame 14 (vertical step lag: world_y=393, $EA still 8): skipped */
    g_ram[0xE0] = (uint8_t)(393 & 0xFF);
    kirby_column_oracle_check_frame(14);

    OracleStats after = capture_oracle_summary();
    EXPECT(after.frames == before.frames + 1, "only synced vertical frame 13 counted");
    EXPECT(after.skipped_lag_frames == before.skipped_lag_frames + 3, "3 lag frames skipped and reported");
    EXPECT(after.mismatched_tiles == before.mismatched_tiles, "vertical $EA NT0 match has 0 tile mismatches");
    EXPECT((after.tested_attrs - after.matched_attrs) == (before.tested_attrs - before.matched_attrs),
           "vertical $EA NT0 match has 0 palette mismatches");

    /* 2. fine_x > 0 in horizontal 2-screen room: col=1 accepts palette of wt=32 (2x2 attr block)
     *    but MUST still flag a wrong tile on col=1. */
    setup_multi_screen_room(2, 1);
    g_ram[0x055F] = 0xFF;
    kirby_column_oracle_check_frame(20);
    g_ram[0x055F] = 0x00;
    g_ram[0x051E] = 0x00;
    g_ram[0xDD] = 2; /* fine_x = 2, base_wt_col = 0 */
    populate_nametable_for_scroll(2, 0, 22);
    /* Force incoming wt=32 palette onto the shared (col=0..1, row=0..1) attr nibble */
    uint8_t t32[24], p32[24];
    kirby_decode_world_column_row(32, 0, t32, p32);
    {
        uint8_t *attr = &g_ppu_nt[0x3C0];
        *attr = (uint8_t)((*attr & ~0x03u) | (p32[0] & 0x03u));
    }
    OracleStats c1_before = capture_oracle_summary();
    kirby_column_oracle_check_frame(21);
    OracleStats c1_pal = capture_oracle_summary();
    EXPECT(c1_pal.mismatched_tiles == c1_before.mismatched_tiles, "col=1 clean tile passes with incoming wt=32 attr");
    EXPECT((c1_pal.tested_attrs - c1_pal.matched_attrs) == (c1_before.tested_attrs - c1_before.matched_attrs),
           "col=1 accepts shared 2x2 palette nibble from incoming wt=32");

    /* Corrupt col=1 row=0 tile -> MUST be flagged as tile mismatch (no tile grace on col=1) */
    uint8_t orig = g_ppu_nt[1];
    g_ppu_nt[1] = (orig == 0x44) ? 0x45 : 0x44;
    kirby_column_oracle_check_frame(22);
    OracleStats c1_tile = capture_oracle_summary();
    EXPECT(c1_tile.mismatched_tiles == c1_pal.mismatched_tiles + 1, "col=1 tile mismatch is still rejected");
}

int main(void) {
    test_decode_invalid_and_uninitialized_states();
    test_decode_quadrants_palettes_and_null_outputs();
    test_oracle_check_frame_inactive_and_negative_scroll();
    test_oracle_check_frame_scroll_wrap_fine_x_and_mismatches();
    test_oracle_vertical_ea_col1_and_lag_skip();

    if (g_failures != 0) {
        fprintf(stderr, "test_column_oracle: %d failure(s) across %d test groups\n",
                g_failures, g_tests_run);
        return 1;
    }
    printf("PASS: test_column_oracle (%d test groups passed)\n", g_tests_run);
    return 0;
}
