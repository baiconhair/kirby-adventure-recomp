/*
 * test_pillarbox_border.c — standalone unit tests for procedural pillarbox borders.
 * Zero SDL2 / ROM dependency.
 */
#include "pillarbox_border.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CHECK(cond) do { \
    if (!(cond)) { \
        fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
        exit(1); \
    } \
} while (0)

static void fill_solid(uint32_t *buf, int w, int h, uint32_t argb) {
    for (int i = 0; i < w * h; i++) buf[i] = argb;
}

static void fill_split(uint32_t *buf, int w, int h, uint32_t left, uint32_t right) {
    for (int y = 0; y < h; y++) {
        for (int x = 0; x < w; x++) {
            buf[y * w + x] = (x < w / 2) ? left : right;
        }
    }
}

static int avg_lum(const uint32_t *tex) {
    long sum = 0;
    int n = PILLARBOX_TEX_W * PILLARBOX_TEX_H;
    for (int i = 0; i < n; i++) {
        uint32_t p = tex[i];
        int r = (int)((p >> 16) & 0xFFu);
        int g = (int)((p >> 8) & 0xFFu);
        int b = (int)(p & 0xFFu);
        sum += r + g + b;
    }
    return (int)(sum / (n * 3));
}

static void test_parsing_and_clamp(void) {
    int st = -1;
    CHECK(pillarbox_border_from_name("off", &st) && st == PILLARBOX_BORDER_OFF);
    CHECK(pillarbox_border_from_name("NONE", &st) && st == PILLARBOX_BORDER_OFF);
    CHECK(pillarbox_border_from_name("0", &st) && st == PILLARBOX_BORDER_OFF);
    CHECK(pillarbox_border_from_name("blur", &st) && st == PILLARBOX_BORDER_BLUR);
    CHECK(pillarbox_border_from_name("ambient_blur", &st) && st == PILLARBOX_BORDER_BLUR);
    CHECK(pillarbox_border_from_name("1", &st) && st == PILLARBOX_BORDER_BLUR);
    CHECK(pillarbox_border_from_name("gradient", &st) && st == PILLARBOX_BORDER_GRADIENT);
    CHECK(pillarbox_border_from_name("Color_Match", &st) && st == PILLARBOX_BORDER_GRADIENT);
    CHECK(pillarbox_border_from_name("2", &st) && st == PILLARBOX_BORDER_GRADIENT);
    CHECK(pillarbox_border_from_name("bezel", &st) && st == PILLARBOX_BORDER_BEZEL);
    CHECK(pillarbox_border_from_name("CRT", &st) && st == PILLARBOX_BORDER_BEZEL);
    CHECK(pillarbox_border_from_name("3", &st) && st == PILLARBOX_BORDER_BEZEL);

    /* Reject invalid/whitespace/signed numeric strings and NULL pointers */
    CHECK(!pillarbox_border_from_name("invalid", &st));
    CHECK(!pillarbox_border_from_name("99", &st));
    CHECK(!pillarbox_border_from_name("", &st));
    CHECK(!pillarbox_border_from_name(" 1", &st));
    CHECK(!pillarbox_border_from_name("+2", &st));
    CHECK(!pillarbox_border_from_name("-0", &st));
    CHECK(!pillarbox_border_from_name(NULL, &st));
    CHECK(!pillarbox_border_from_name("blur", NULL));

    CHECK(strcmp(pillarbox_border_name(PILLARBOX_BORDER_OFF), "off") == 0);
    CHECK(strcmp(pillarbox_border_name(PILLARBOX_BORDER_BLUR), "blur") == 0);
    CHECK(strcmp(pillarbox_border_name(PILLARBOX_BORDER_GRADIENT), "gradient") == 0);
    CHECK(strcmp(pillarbox_border_name(PILLARBOX_BORDER_BEZEL), "bezel") == 0);
    CHECK(strcmp(pillarbox_border_name(999), "off") == 0);

    CHECK(pillarbox_border_clamp_intensity(-50) == 0);
    CHECK(pillarbox_border_clamp_intensity(0) == 0);
    CHECK(pillarbox_border_clamp_intensity(50) == 50);
    CHECK(pillarbox_border_clamp_intensity(100) == 100);
    CHECK(pillarbox_border_clamp_intensity(250) == 100);
}

static void test_game_rect_geometry(void) {
    PillarboxRect r;

    /* 16:9 window (1280x720) with 256x240 fractional */
    pillarbox_compute_game_rect(1280, 720, 256, 240, 0, &r);
    CHECK(r.h == 720 && r.w == 768 && r.x == 256 && r.y == 0);

    /* 16:9 window (1280x720) with 256x240 integer scale (3x = 768x720) */
    pillarbox_compute_game_rect(1280, 720, 256, 240, 1, &r);
    CHECK(r.h == 720 && r.w == 768 && r.x == 256 && r.y == 0);

    /* 16:9 1080p with 320x240 (CrtAspect=1) fractional */
    pillarbox_compute_game_rect(1920, 1080, 320, 240, 0, &r);
    CHECK(r.h == 1080 && r.w == 1440 && r.x == 240 && r.y == 0);

    /* 21:9 ultrawide (2560x1080) with 16:9 game (426x240) -> pillarbox */
    pillarbox_compute_game_rect(2560, 1080, 426, 240, 0, &r);
    CHECK(r.x > 0 && r.y == 0 && r.h == 1080 && r.w < 2560);

    /* Exact 4:3 window (1280x960) with 320x240 -> no pillarbox */
    pillarbox_compute_game_rect(1280, 960, 320, 240, 0, &r);
    CHECK(r.x == 0 && r.y == 0 && r.w == 1280 && r.h == 960);

    /* Narrower window than game -> letterbox only, no pillarbox */
    pillarbox_compute_game_rect(800, 1000, 256, 240, 0, &r);
    CHECK(r.x == 0 && r.y > 0 && r.w == 800 && r.h < 1000);

    /* integer_scale = 1 with output smaller than logical size -> fractional fallback */
    pillarbox_compute_game_rect(200, 100, 256, 240, 1, &r);
    CHECK(r.x > 0 && r.y == 0 && r.h == 100 && r.w < 200);

    /* overscan_crop = 1 (224p) + crt_aspect = 1 (299x224) + integer_scale = 1 */
    pillarbox_compute_game_rect(1280, 720, 299, 224, 1, &r);
    CHECK(r.w == 299 * 3 && r.h == 224 * 3);
    CHECK(r.x == (1280 - 299 * 3) / 2 && r.y == (720 - 224 * 3) / 2);

    /* NULL out_rect must be a safe no-op */
    pillarbox_compute_game_rect(1280, 720, 256, 240, 0, NULL);
}

static void test_ema_intensity_and_edges(void) {
    const int w = 256, h = 240;
    uint32_t *src = (uint32_t *)malloc((size_t)w * h * sizeof(uint32_t));
    uint32_t tex[PILLARBOX_TEX_W * PILLARBOX_TEX_H];
    CHECK(src != NULL);

    PillarboxBorderState st;
    pillarbox_border_reset(&st);

    /* NULL args return 0 */
    CHECK(pillarbox_border_render(NULL, src, w, h, PILLARBOX_BORDER_BLUR, 50, tex) == 0);
    CHECK(pillarbox_border_render(&st, src, w, h, PILLARBOX_BORDER_BLUR, 50, NULL) == 0);
    CHECK(pillarbox_border_render(&st, NULL, w, h, PILLARBOX_BORDER_BLUR, 50, tex) == 0);

    /* OFF returns 0 */
    fill_solid(src, w, h, 0xFF0040FFu);
    CHECK(pillarbox_border_render(&st, src, w, h, PILLARBOX_BORDER_OFF, 50, tex) == 0);

    /* BLUR: NaN in uninitialized EMA buffer must not poison first frame */
    pillarbox_border_reset(&st);
    st.cur_r[0] = (float)NAN;
    st.cur_g[0] = (float)NAN;
    st.cur_b[0] = (float)NAN;
    CHECK(pillarbox_border_render(&st, src, w, h, PILLARBOX_BORDER_BLUR, 50, tex) == 1);
    int blue_lum = avg_lum(tex);
    CHECK(blue_lum > 0);
    uint32_t center_blue = tex[(PILLARBOX_TEX_H / 2) * PILLARBOX_TEX_W + (PILLARBOX_TEX_W / 2)];
    CHECK(((center_blue >> 16) & 0xFFu) == 0);
    CHECK((center_blue & 0xFFu) > ((center_blue >> 8) & 0xFFu));

    /* 1-frame white flash is smoothed */
    fill_solid(src, w, h, 0xFFFFFFFFu);
    CHECK(pillarbox_border_render(&st, src, w, h, PILLARBOX_BORDER_BLUR, 50, tex) == 1);
    int flash1_lum = avg_lum(tex);
    CHECK(flash1_lum > blue_lum && flash1_lum < 90);

    /* Intensity 0% produces black, second call returns 0 (skip upload), 100% > 50% */
    pillarbox_border_reset(&st);
    fill_solid(src, w, h, 0xFF808080u);
    CHECK(pillarbox_border_render(&st, src, w, h, PILLARBOX_BORDER_BLUR, 0, tex) == 1);
    CHECK(avg_lum(tex) == 0);
    CHECK(pillarbox_border_render(&st, src, w, h, PILLARBOX_BORDER_BLUR, 0, tex) == 0);
    CHECK(pillarbox_border_render(&st, src, w, h, PILLARBOX_BORDER_BLUR, 50, tex) == 1);
    int l50 = avg_lum(tex);
    CHECK(pillarbox_border_render(&st, src, w, h, PILLARBOX_BORDER_BLUR, 100, tex) == 1);
    int l100 = avg_lum(tex);
    CHECK(l100 > l50 && l50 > 0);

    /* GRADIENT: left red, right blue */
    pillarbox_border_reset(&st);
    fill_split(src, w, h, 0xFFFF0000u, 0xFF0000FFu);
    CHECK(pillarbox_border_render(&st, src, w, h, PILLARBOX_BORDER_GRADIENT, 80, tex) == 1);
    uint32_t pl = tex[(PILLARBOX_TEX_H / 2) * PILLARBOX_TEX_W + 2];
    uint32_t pr = tex[(PILLARBOX_TEX_H / 2) * PILLARBOX_TEX_W + (PILLARBOX_TEX_W - 3)];
    CHECK(((pl >> 16) & 0xFFu) > (pl & 0xFFu));
    CHECK((pr & 0xFFu) > ((pr >> 16) & 0xFFu));

    /* GRADIENT: narrow source (src_w == 8, src_h == 1) overlapping edges */
    {
        uint32_t tiny[8];
        for (int x = 0; x < 8; x++) tiny[x] = (x < 4) ? 0xFFFF0000u : 0xFF0000FFu;
        pillarbox_border_reset(&st);
        CHECK(pillarbox_border_render(&st, tiny, 8, 1, PILLARBOX_BORDER_GRADIENT, 80, tex) == 1);
        uint32_t mid = tex[(PILLARBOX_TEX_H / 2) * PILLARBOX_TEX_W + 2];
        /* Overlapping bands both sample all 8 pixels -> equal R and B */
        CHECK(((mid >> 16) & 0xFFu) == (mid & 0xFFu));
    }

    /* Style switch resets EMA immediately (no bleed from red/blue gradient) */
    fill_solid(src, w, h, 0xFF00FF00u);
    CHECK(pillarbox_border_render(&st, src, w, h, PILLARBOX_BORDER_BLUR, 80, tex) == 1);
    uint32_t pg = tex[(PILLARBOX_TEX_H / 2) * PILLARBOX_TEX_W + (PILLARBOX_TEX_W / 2)];
    CHECK(((pg >> 16) & 0xFFu) == 0 && (pg & 0xFFu) == 0 && ((pg >> 8) & 0xFFu) > 0);

    /* BEZEL: static cache returns 0 when intensity unchanged; 100% > 50% > 0% */
    pillarbox_border_reset(&st);
    CHECK(pillarbox_border_render(&st, NULL, 0, 0, PILLARBOX_BORDER_BEZEL, 50, tex) == 1);
    int b50 = avg_lum(tex);
    CHECK(b50 > 0);
    CHECK(pillarbox_border_render(&st, NULL, 0, 0, PILLARBOX_BORDER_BEZEL, 50, tex) == 0);
    CHECK(pillarbox_border_render(&st, NULL, 0, 0, PILLARBOX_BORDER_BEZEL, 100, tex) == 1);
    int b100 = avg_lum(tex);
    CHECK(b100 > b50);
    CHECK(pillarbox_border_render(&st, NULL, 0, 0, PILLARBOX_BORDER_BEZEL, 0, tex) == 1);
    CHECK(avg_lum(tex) == 0);

    free(src);
}

int main(void) {
    test_parsing_and_clamp();
    test_game_rect_geometry();
    test_ema_intensity_and_edges();
    printf("PASS: test_pillarbox_border\n");
    return 0;
}
