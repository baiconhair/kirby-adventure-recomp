#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "kirby_ability_colors.h"
#include "kirby_room_state.h"
#include "nes_runtime.h"
#include "mod_savestate.h"

/* Minimal runtime stubs for standalone unit testing of kirby_ability_colors.c */
uint8_t g_ram[0x0800];
uint8_t g_sram[0x2000];
uint8_t g_chr_ram[0x2000];
uint8_t g_ppu_oam[0x100];
uint8_t g_ppu_pal[0x20];
uint8_t g_ppu_nt[0x1000];
uint8_t g_ppuctrl = 0;
uint8_t g_ppumask = 0x1E;
uint64_t g_frame_count = 0;

const uint32_t g_nes_palette[64] = {
    0xFF545454,0xFF001E74,0xFF081090,0xFF300088,0xFF440064,0xFF5C0030,0xFF540400,0xFF3C1800,
    0xFF202A00,0xFF083A00,0xFF004000,0xFF003C00,0xFF00323C,0xFF000000,0xFF000000,0xFF000000,
    0xFF989698,0xFF084CC4,0xFF3032EC,0xFF5C1EE4,0xFF8814B0,0xFFA01464,0xFF982220,0xFF783C00,
    0xFF545A00,0xFF287200,0xFF087C00,0xFF007628,0xFF006678,0xFF000000,0xFF000000,0xFF000000,
    0xFFECEEEC,0xFF4C9AEC,0xFF787CEC,0xFFB062EC,0xFFE454EC,0xFFEC58B4,0xFFEC6A64,0xFFD48820,
    0xFFA0AA00,0xFF74C400,0xFF4CD020,0xFF38CC6C,0xFF38B4CC,0xFF3C3C3C,0xFF000000,0xFF000000,
    0xFFECEEEC,0xFFA8CCEC,0xFFBCBCEC,0xFFD4B2EC,0xFFECAEEC,0xFFECAED4,0xFFECB4B0,0xFFE4C490,
    0xFFCCD278,0xFFB4DE78,0xFFA8E290,0xFF98E2B4,0xFFA0D6E4,0xFFA0A2A0,0xFF000000,0xFF000000,
};

static NESModSavestateGet s_saved_get = NULL;
static NESModSavestateSet s_saved_set = NULL;
static NesSessionResetFn  s_reset_cb  = NULL;
static void              *s_reset_usr = NULL;

int mapper_get_mirroring(void) { return 3; }
void ppu_renderer_set_sprite_palette_hook(PpuSpritePaletteFn fn, void *user) { (void)fn; (void)user; }
void runtime_set_oam_dma_hook(NesOamDmaFn fn, void *user) { (void)fn; (void)user; }
void runtime_set_session_reset_hook(NesSessionResetFn fn, void *user) {
    s_reset_cb = fn;
    s_reset_usr = user;
}
int nes_mod_register_savestate_hook(const char *id, NESModSavestateGet get, NESModSavestateSet set) {
    (void)id;
    s_saved_get = get;
    s_saved_set = set;
    return 1;
}

static void setup_active_room(uint8_t ability) {
    memset(g_ram, 0, sizeof(g_ram));
    memset(g_sram, 0xFF, sizeof(g_sram));
    memset(g_ppu_pal, 0x0F, sizeof(g_ppu_pal));
    g_ppumask = 0x1E;
    g_ram[0x055E] = 0x01;
    g_ram[0x055F] = 0x00;
    g_ram[0x051E] = 0x00;
    g_ram[0x0180] = 0x01;
    g_ram[0x05E3] = ability;
    g_sram[0x67EE - 0x6000] = 4;
    g_ppu_pal[17] = 0x36;
    g_ppu_pal[18] = 0x26;
    g_ppu_pal[19] = 0x0F;
    kirby_ability_colors_init();
}

static int g_failures = 0;
#define EXPECT(cond, msg) do { \
    if (!(cond)) { \
        fprintf(stderr, "FAIL [%s:%d]: %s\n", __FILE__, __LINE__, msg); \
        g_failures++; \
    } \
} while (0)

static void test_oam_double_buffer_and_wrap(void) {
    setup_active_room(0x00);
    kirby_ability_colors_set_mode(KIRBY_ABILITY_COLORS_NES);

    /* Buffer 0 ($0200): Kirby emits slots 0..3 via $68, enemy emits 4..5. */
    kirby_ability_colors_clear_shadow(0);
    kirby_ability_colors_mark_oam_range(0, 1, 0xDDA3, 0x00, 0x10, 0xFC, 0xFC);
    kirby_ability_colors_mark_oam_range(0, 9, 0xDA89, 0x10, 0x18, 0xFC, 0xFC);

    /* Buffer 1 ($0300): Kirby emits via $69 post-decrement with wrap 0x04 -> 0xFC
     * (slots 1, 0, 63), then enemy overwrites slot 0 via $68 collision. */
    kirby_ability_colors_clear_shadow(1);
    kirby_ability_colors_mark_oam_range(1, 1, 0xDDA3, 0x00, 0x00, 0x04, 0xF8);
    kirby_ability_colors_mark_oam_range(1, 9, 0xDA89, 0x00, 0x04, 0xF8, 0xF8);

    kirby_ability_colors_on_oam_dma(0x02);
    EXPECT(kirby_ability_colors_active_mask() == 0x0FULL, "DMA $0200 mask == slots 0..3");

    kirby_ability_colors_on_oam_dma(0x03);
    uint64_t expected_b1 = (1ULL << 1) | (1ULL << 63); /* slot 0 overwritten by enemy 9 */
    EXPECT(kirby_ability_colors_active_mask() == expected_b1, "DMA $0300 post-dec wrap + collision");

    /* Alternating frames ($603D parity 0 -> 1 -> 0 -> 1) never drop active mask. */
    for (int f = 0; f < 6; f++) {
        int buf = f & 1;
        kirby_ability_colors_clear_shadow(buf);
        kirby_ability_colors_mark_oam_range(buf, 1, 0xDDA3, 0x00, 0x08, 0xFC, 0xFC);
        kirby_ability_colors_on_oam_dma(buf ? 0x03 : 0x02);
        EXPECT(kirby_ability_colors_active_mask() == 0x03ULL, "Alternating double-buffer stays stable");
    }

    /* DMA from non-entity page ($0400) clears active mask. */
    kirby_ability_colors_on_oam_dma(0x04);
    EXPECT(kirby_ability_colors_active_mask() == 0ULL, "DMA $0400 clears active mask");
}

static void test_warp_star_and_special_draw_fn(void) {
    setup_active_room(0x02); /* Cutter */
    kirby_ability_colors_set_mode(KIRBY_ABILITY_COLORS_RGB);

    /* Simulate slot04.sav Warp Star flight:
     * - slot 1 (normal Kirby) is inactive
     * - slots 11,13,15,16 (sparkles, draw_fn=$DA89) emit OAM 0..3
     * - slot 12 (Warp Star + Kirby, draw_fn=$DDAA) emits OAM 4..9
     *   (OAM 4..5 pal=0 Kirby; OAM 6..9 pal=1 Warp Star)
     * - Nightmare Wizard (slot 13, draw_fn=$DDD9) emits OAM 10..11 */
    kirby_ability_colors_clear_shadow(0);
    kirby_ability_colors_mark_oam_range(0, 11, 0xDA89, 0x00, 0x10, 0xFC, 0xFC);
    kirby_ability_colors_mark_oam_range(0, 12, 0xDDAA, 0x10, 0x28, 0xFC, 0xFC);
    kirby_ability_colors_mark_oam_range(0, 13, 0xDDD9, 0x28, 0x30, 0xFC, 0xFC);
    kirby_ability_colors_on_oam_dma(0x02);

    uint64_t expected_ws = 0x03F0ULL; /* bits 4..9 */
    EXPECT(kirby_ability_colors_active_mask() == expected_ws, "Warp Star ($DDAA) marks slots 4..9 only");

    uint32_t out[3];
    /* Sparkles (0..3) and Nightmare Wizard (10..11) are NOT recolored even on spr_pal == 4 */
    EXPECT(!kirby_ability_colors_get_sprite_palette(0, 4, out, NULL), "Warp Star sparkle not recolored");
    EXPECT(!kirby_ability_colors_get_sprite_palette(10, 4, out, NULL), "Nightmare Wizard ($DDD9) not recolored");

    /* Kirby on Warp Star (slots 4..5, spr_pal == 4) gets Cutter RGB Option A */
    EXPECT(kirby_ability_colors_get_sprite_palette(4, 4, out, NULL) &&
           out[0] == 0xFFC6EC78u && out[1] == 0xFF8E9E00u && out[2] == 0xFF000000u,
           "Warp Star Kirby (slot 4, pal 0) gets Cutter RGB Option A");
    EXPECT(kirby_ability_colors_get_sprite_palette(5, 4, out, NULL),
           "Warp Star Kirby (slot 5, pal 0) recolored");

    /* Star tiles of the same entity (slots 6..9, spr_pal == 5) remain original */
    EXPECT(!kirby_ability_colors_get_sprite_palette(6, 5, out, NULL),
           "Warp Star tiles (slot 6, pal 1) remain original");
    EXPECT(!kirby_ability_colors_get_sprite_palette(9, 5, out, NULL),
           "Warp Star tiles (slot 9, pal 1) remain original");
}

static void test_reset_and_savestate(void) {
    setup_active_room(0x00);
    kirby_ability_colors_set_mode(KIRBY_ABILITY_COLORS_NES);
    kirby_ability_colors_clear_shadow(0);
    kirby_ability_colors_mark_oam_range(0, 1, 0xDDA3, 0x08, 0x14, 0xFC, 0xFC);
    kirby_ability_colors_on_oam_dma(0x02);
    EXPECT(kirby_ability_colors_active_mask() == (0x7ULL << 2), "Active mask populated");

    uint8_t blob[64];
    EXPECT(s_saved_get != NULL && s_saved_set != NULL, "Savestate hooks registered");
    int n = s_saved_get(blob, (int)sizeof(blob));
    EXPECT(n == 24, "Savestate blob is 24 bytes");

    /* Simulate reset / loading old savestate without record. */
    EXPECT(s_reset_cb != NULL, "Session reset hook registered");
    s_reset_cb(s_reset_usr);
    EXPECT(kirby_ability_colors_active_mask() == 0ULL, "Reset clears active mask");

    /* Restore from saved blob. */
    EXPECT(s_saved_set(blob, n) == 1, "Savestate restore succeeds");
    EXPECT(kirby_ability_colors_active_mask() == (0x7ULL << 2), "Savestate restore recovers mask");
}

static void test_guards_and_originals(void) {
    setup_active_room(0x00);
    kirby_ability_colors_mark_oam_range(0, 1, 0xDDA3, 0x00, 0x04, 0xFC, 0xFC);
    kirby_ability_colors_on_oam_dma(0x02);

    uint32_t out[3];
    /* OFF mode */
    kirby_ability_colors_set_mode(KIRBY_ABILITY_COLORS_OFF);
    EXPECT(!kirby_ability_colors_get_sprite_palette(0, 4, out, NULL), "OFF returns 0");

    kirby_ability_colors_set_mode(KIRBY_ABILITY_COLORS_NES);
    EXPECT(kirby_ability_colors_get_sprite_palette(0, 4, out, NULL), "NES Fire active");
    EXPECT(!kirby_ability_colors_get_sprite_palette(0, 5, out, NULL), "spr_pal != 4 ignored");
    EXPECT(!kirby_ability_colors_get_sprite_palette(0, 0, out, NULL), "spr_pal 0 (non-offset) ignored");
    EXPECT(!kirby_ability_colors_get_sprite_palette(1, 4, out, NULL), "non-Kirby slot ignored");

    /* Credits / demo (demo flag == 1) MUST apply */
    g_ram[KIRBY_DEMO_FLAG_ADDR] = 1;
    EXPECT(kirby_ability_colors_get_sprite_palette(0, 4, out, NULL), "Applies during credits/demo");
    g_ram[KIRBY_DEMO_FLAG_ADDR] = 0;

    /* Pause screen */
    g_ram[0x051E] = 0x07;
    EXPECT(!kirby_ability_colors_get_sprite_palette(0, 4, out, NULL), "Suppressed on Pause");
    g_ram[0x051E] = 0x00;

    /* Non-stage subgames / title / file select ($0180 == 0x00 or 0x06) */
    g_ram[0x0180] = 0x00;
    EXPECT(!kirby_ability_colors_get_sprite_palette(0, 4, out, NULL), "Suppressed on subgame/non-stage ($0180=0)");
    g_ram[0x0180] = 0x06;
    EXPECT(!kirby_ability_colors_get_sprite_palette(0, 4, out, NULL), "Suppressed on File Select ($0180=6)");
    g_ram[0x0180] = 0x01;

    /* Invincibility Candy */
    g_ram[0x05FB] = 0x40;
    EXPECT(!kirby_ability_colors_get_sprite_palette(0, 4, out, NULL), "Suppressed during Candy");
    g_ram[0x05FB] = 0x00;

    /* Elemental damage (bank 0x14, IP $A360) */
    g_ram[0x05F9] = 10;
    g_sram[0x614D - 0x6000] = 3;
    g_sram[0x63C0 - 0x6000 + 3] = 0x14;
    g_sram[0x6380 - 0x6000 + 3] = 0x60;
    g_sram[0x63A0 - 0x6000 + 3] = 0xA3;
    EXPECT(!kirby_ability_colors_get_sprite_palette(0, 4, out, NULL), "Suppressed during elemental hurt");
    g_ram[0x05F9] = 0;

    /* White flash ($30/$30/$30) must NOT be overridden */
    g_ppu_pal[17] = 0x30; g_ppu_pal[18] = 0x30; g_ppu_pal[19] = 0x30;
    EXPECT(!kirby_ability_colors_get_sprite_palette(0, 4, out, NULL), "White flash not overridden");
    g_ppu_pal[17] = 0x36; g_ppu_pal[18] = 0x26; g_ppu_pal[19] = 0x0F;

    /* Originals skipped in BOTH NES and RGB modes */
    static const uint8_t k_orig[] = { 0x03, 0x08, 0x09, 0x0A, 0x0C, 0x0D, 0x11, 0x17, 0x18, 0x19, 0xFF };
    for (int m = 1; m <= 2; m++) {
        kirby_ability_colors_set_mode(m);
        for (size_t i = 0; i < sizeof(k_orig); i++) {
            g_ram[0x05E3] = k_orig[i];
            EXPECT(!kirby_ability_colors_get_sprite_palette(0, 4, out, NULL), "Original ability skipped");
        }
    }
}

static void test_fades_and_palettes(void) {
    /* Verify NES fade helper never emits $0D or $1D */
    EXPECT(kirby_ability_colors_nes_fade(0x3D, 0) == 0x3D, "3D fade 0 -> 3D");
    EXPECT(kirby_ability_colors_nes_fade(0x3D, 1) == 0x2D, "3D fade 1 -> 2D");
    EXPECT(kirby_ability_colors_nes_fade(0x3D, 2) == 0x0F, "3D fade 2 -> 0F (no 1D)");
    EXPECT(kirby_ability_colors_nes_fade(0x3D, 3) == 0x0F, "3D fade 3 -> 0F (no 0D)");
    EXPECT(kirby_ability_colors_nes_fade(0x00, 1) == 0x0F, "00 fade 1 -> 0F");
    EXPECT(kirby_ability_colors_nes_fade(0x26, 2) == 0x06, "26 fade 2 -> 06");
    EXPECT(kirby_ability_colors_nes_fade(0x0F, 1) == 0x0F, "0F stays 0F");

    /* Verify Wheel (0x07) NES fade across k=0,1,2 and k=3 */
    setup_active_room(0x07);
    kirby_ability_colors_mark_oam_range(0, 1, 0xDDA3, 0x00, 0x04, 0xFC, 0xFC);
    kirby_ability_colors_on_oam_dma(0x02);
    kirby_ability_colors_set_mode(KIRBY_ABILITY_COLORS_NES);
    uint32_t out[3];

    g_ppu_pal[17] = 0x36; g_ppu_pal[18] = 0x26; g_ppu_pal[19] = 0x0F;
    EXPECT(kirby_ability_colors_get_sprite_palette(0, 4, out, NULL) &&
           out[0] == g_nes_palette[0x3D] && out[1] == g_nes_palette[0x00] && out[2] == g_nes_palette[0x0F],
           "Wheel NES k=0 -> 3D/00/0F");

    g_ppu_pal[17] = 0x26; g_ppu_pal[18] = 0x16; g_ppu_pal[19] = 0x0F;
    EXPECT(kirby_ability_colors_get_sprite_palette(0, 4, out, NULL) &&
           out[0] == g_nes_palette[0x2D] && out[1] == g_nes_palette[0x0F] && out[2] == g_nes_palette[0x0F],
           "Wheel NES k=1 -> 2D/0F/0F");

    g_ppu_pal[17] = 0x16; g_ppu_pal[18] = 0x06; g_ppu_pal[19] = 0x0F;
    EXPECT(kirby_ability_colors_get_sprite_palette(0, 4, out, NULL) &&
           out[0] == g_nes_palette[0x0F] && out[1] == g_nes_palette[0x0F] && out[2] == g_nes_palette[0x0F],
           "Wheel NES k=2 -> 0F/0F/0F");

    g_ppu_pal[17] = 0x06; g_ppu_pal[18] = 0x0F; g_ppu_pal[19] = 0x0F;
    EXPECT(!kirby_ability_colors_get_sprite_palette(0, 4, out, NULL), "k=3 returns 0");

    /* Verify RGB mode exact values for Needle, Laser, Crash, Backdrop + fade */
    kirby_ability_colors_set_mode(KIRBY_ABILITY_COLORS_RGB);
    g_ppu_pal[17] = 0x36; g_ppu_pal[18] = 0x26; g_ppu_pal[19] = 0x0F;

    g_ram[0x05E3] = 0x02; /* Cutter (Option A — NES-aligned chartreuse/olive-gold) */
    EXPECT(kirby_ability_colors_get_sprite_palette(0, 4, out, NULL) &&
           out[0] == 0xFFC6EC78u && out[1] == 0xFF8E9E00u && out[2] == 0xFF000000u,
           "Cutter RGB exact (Option A)");
    g_ram[0x05E3] = 0x0B; /* Needle */
    EXPECT(kirby_ability_colors_get_sprite_palette(0, 4, out, NULL) &&
           out[0] == 0xFFFFD400u && out[1] == 0xFFD81C14u && out[2] == 0xFF000000u,
           "Needle RGB exact");
    g_ram[0x05E3] = 0x05; /* Laser */
    EXPECT(kirby_ability_colors_get_sprite_palette(0, 4, out, NULL) &&
           out[0] == 0xFFEED8FFu && out[1] == 0xFFD024B8u && out[2] == 0xFF000000u,
           "Laser RGB exact");
    g_ram[0x05E3] = 0x13; /* Crash */
    EXPECT(kirby_ability_colors_get_sprite_palette(0, 4, out, NULL) &&
           out[0] == 0xFFFF6088u && out[1] == 0xFFA80C38u && out[2] == 0xFF000000u,
           "Crash RGB exact");
    g_ram[0x05E3] = 0x15; /* Backdrop */
    EXPECT(kirby_ability_colors_get_sprite_palette(0, 4, out, NULL) &&
           out[0] == 0xFFB8C8FFu && out[1] == 0xFFC42848u && out[2] == 0xFF000000u,
           "Backdrop RGB exact");

    g_ppu_pal[17] = 0x26; g_ppu_pal[18] = 0x16; g_ppu_pal[19] = 0x0F;
    g_ram[0x05E3] = 0x0B; /* Needle at fade k=1 (170/256) */
    EXPECT(kirby_ability_colors_get_sprite_palette(0, 4, out, NULL) &&
           out[0] < 0xFFFFD400u && out[0] > 0xFF000000u,
           "Needle RGB fades proportionally at k=1");

    /* Parsing check */
    int m = -1;
    EXPECT(kirby_ability_colors_parse_mode("off", &m) && m == 0, "parse off");
    EXPECT(kirby_ability_colors_parse_mode("nes", &m) && m == 1, "parse nes");
    EXPECT(kirby_ability_colors_parse_mode("rgb", &m) && m == 2, "parse rgb");
    EXPECT(kirby_ability_colors_parse_mode("expanded", &m) && m == 2, "parse expanded");
    EXPECT(kirby_ability_colors_parse_mode("0", &m) && m == 0, "parse 0");
    EXPECT(kirby_ability_colors_parse_mode("1", &m) && m == 1, "parse 1");
    EXPECT(kirby_ability_colors_parse_mode("2", &m) && m == 2, "parse 2");
    EXPECT(!kirby_ability_colors_parse_mode("bogus", &m), "parse bogus rejected");
}

static void test_de2f_dual_oam_reset_and_chr0042_guard(void) {
    setup_active_room(0x02); /* Cutter */
    kirby_ability_colors_set_mode(KIRBY_ABILITY_COLORS_RGB);

    /* Populate BOTH shadow OAM buffers ($0200 and $0300) */
    kirby_ability_colors_clear_shadow(0);
    kirby_ability_colors_mark_oam_range(0, 1, 0xDDA3, 0x00, 0x10, 0xFC, 0xFC);
    kirby_ability_colors_clear_shadow(1);
    kirby_ability_colors_mark_oam_range(1, 1, 0xDDA3, 0x10, 0x20, 0xFC, 0xFC);
    kirby_ability_colors_on_oam_dma(0x02);
    EXPECT(kirby_ability_colors_active_mask() == 0x0FULL, "Buf 0 populated before func_DE2F");

    /* Simulate func_DE2F clearing both $0200 and $0300 without passing through $DE09 */
    kirby_ability_colors_reset_masks();
    EXPECT(kirby_ability_colors_active_mask() == 0ULL, "func_DE2F clears active mask immediately");
    kirby_ability_colors_on_oam_dma(0x02);
    EXPECT(kirby_ability_colors_active_mask() == 0ULL, "func_DE2F cleared $0200 shadow mask");
    kirby_ability_colors_on_oam_dma(0x03);
    EXPECT(kirby_ability_colors_active_mask() == 0ULL, "func_DE2F cleared $0300 shadow mask");

    /* Verify $0042 2 KB CHR-window guard for composite $DDAA entities */
    kirby_ability_colors_mark_oam_range(0, 12, 0xDDAA, 0x00, 0x18, 0xFC, 0xFC); /* slots 0..5 */
    kirby_ability_colors_on_oam_dma(0x02);

    uint32_t out[3];
    /* Gameplay 8x16 sprite mode (g_ppuctrl bit 5 set): $0042 = odd tiles 0x01..0x7F */
    g_ppuctrl = 0xA8;
    g_ppu_oam[0 * 4 + 1] = 0x05; /* Kirby body tile in lower $0042 */
    g_ppu_oam[1 * 4 + 1] = 0x49; /* Warp Star Kirby tile in upper $0042 (0x40..0x7F) */
    g_ppu_oam[2 * 4 + 1] = 0x7F; /* Max valid $0042 tile */
    g_ppu_oam[3 * 4 + 1] = 0x3E; /* Even BG-bank prop tile (e.g. Dance frame 87) */
    g_ppu_oam[4 * 4 + 1] = 0x81; /* $0043 (MMC3 R1) non-Kirby tile */
    g_ppu_oam[5 * 4 + 1] = 0xFE; /* Even >= 0x80 non-Kirby tile */

    EXPECT(kirby_ability_colors_get_sprite_palette(0, 4, out, NULL), "8x16 $0042 tile 0x05 recolored");
    EXPECT(kirby_ability_colors_get_sprite_palette(1, 4, out, NULL), "8x16 $0042 tile 0x49 recolored");
    EXPECT(kirby_ability_colors_get_sprite_palette(2, 4, out, NULL), "8x16 $0042 tile 0x7F recolored");
    EXPECT(!kirby_ability_colors_get_sprite_palette(3, 4, out, NULL), "8x16 even BG tile 0x3E rejected");
    EXPECT(!kirby_ability_colors_get_sprite_palette(4, 4, out, NULL), "8x16 $0043 tile 0x81 rejected");
    EXPECT(!kirby_ability_colors_get_sprite_palette(5, 4, out, NULL), "8x16 tile 0xFE rejected");

    /* 8x8 sprite mode (g_ppuctrl bit 5 clear): $0042 = tiles 0x00..0x7F */
    g_ppuctrl = 0x08;
    g_ppu_oam[0 * 4 + 1] = 0x00;
    g_ppu_oam[1 * 4 + 1] = 0x7F;
    g_ppu_oam[2 * 4 + 1] = 0x80;
    g_ppu_oam[3 * 4 + 1] = 0xFF;
    EXPECT(kirby_ability_colors_get_sprite_palette(0, 4, out, NULL), "8x8 $0042 tile 0x00 recolored");
    EXPECT(kirby_ability_colors_get_sprite_palette(1, 4, out, NULL), "8x8 $0042 tile 0x7F recolored");
    EXPECT(!kirby_ability_colors_get_sprite_palette(2, 4, out, NULL), "8x8 $0043 tile 0x80 rejected");
    EXPECT(!kirby_ability_colors_get_sprite_palette(3, 4, out, NULL), "8x8 $0043 tile 0xFF rejected");
    g_ppuctrl = 0x00;
}

int main(void) {
    test_oam_double_buffer_and_wrap();
    test_warp_star_and_special_draw_fn();
    test_reset_and_savestate();
    test_guards_and_originals();
    test_fades_and_palettes();
    test_de2f_dual_oam_reset_and_chr0042_guard();

    if (g_failures != 0) {
        fprintf(stderr, "test_ability_colors: %d failure(s)\n", g_failures);
        return 1;
    }
    printf("test_ability_colors: ALL PASSED\n");
    return 0;
}
