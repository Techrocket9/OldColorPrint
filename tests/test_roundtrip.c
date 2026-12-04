/*
 * Round-trip test: random bit planes -> encoder -> simulator capture.
 * Every dot must land exactly once at its (x, y), in its colour, for both
 * vertical resolutions and for colour, grey and black-ribbon modes.
 */
#include "iw2.h"
#include "iw2_sim.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int run(int vres, int color, int black_ribbon, unsigned seed, double density)
{
    iw2_options o;
    iw2_options_default(&o);
    o.vres = vres;
    o.color = color;
    o.black_ribbon = black_ribbon;
    const int W = 1152, ROWS = vres == 144 ? 200 : 100, TOP = 72;
    int bytes = W / 8;
    int band = iw2_band_rows(&o);
    int step = 144 / vres; /* 1/144" per raster row */
    srand(seed);

    uint8_t *planes = calloc((size_t)IW2_NPLANES * ROWS * bytes, 1);
    for (int p = 0; p < IW2_NPLANES; p++) {
        if (!o.color && p != IW2_K) continue;
        for (int i = 0; i < ROWS * bytes; i++)
            for (int b = 0; b < 8; b++)
                if (rand() / (double)RAND_MAX < density * (p + 1) / 4.0)
                    planes[(size_t)p * ROWS * bytes + i] |= (uint8_t)(1 << b);
        /* blank stretches exercise lazy motion and column trimming */
        memset(planes + (size_t)p * ROWS * bytes + 40 * bytes, 0, (size_t)24 * bytes);
    }

    char *buf = NULL; size_t len = 0;
    FILE *f = open_memstream(&buf, &len);
    iw2_encoder e;
    iw2_enc_init(&e, f, &o, W);
    iw2_enc_job_begin(&e, 1584);
    iw2_enc_page_begin(&e, TOP);
    for (int y0 = 0; y0 < ROWS; y0 += band) {
        uint8_t *rows[IW2_NPLANES][16];
        int n = ROWS - y0 < band ? ROWS - y0 : band;
        for (int p = 0; p < IW2_NPLANES; p++)
            for (int r = 0; r < 16; r++)
                rows[p][r] = planes + ((size_t)p * ROWS + (y0 + (r < n ? r : 0))) * bytes;
        iw2_enc_band(&e, rows, n);
    }
    iw2_enc_page_end(&e);
    iw2_enc_free(&e);
    fclose(f);

    int H = 1584;
    uint8_t *cap[4];
    for (int p = 0; p < 4; p++) cap[p] = calloc((size_t)W * H, 1);
    iw2_sim_stats st;
    iw2_simulate_capture((uint8_t *)buf, len, NULL, &st, cap, W, H);

    long bad = 0, dots = 0;
    for (int p = 0; p < 4; p++)
        for (int y = 0; y < H; y++)
            for (int x = 0; x < W; x++) {
                int want = 0;
                int ry = y - TOP;
                if (ry >= 0 && ry % step == 0 && ry / step < ROWS)
                    want = (planes[((size_t)p * ROWS + ry / step) * bytes + x / 8] >> (7 - x % 8)) & 1;
                if (cap[p][(size_t)y * W + x] != want) bad++;
                dots += want;
            }
    printf("vres=%d color=%d ribbon=%s: %ld bytes, %ld dots, %ld lines, %ld ESC K, %ld rev LFs, mismatches=%ld%s\n",
           vres, color, black_ribbon ? "black" : "color", (long)len, dots, st.lines, st.color_changes,
           st.reverse_feeds, bad, st.errors || st.unknown_escapes || st.stray_bytes ? " (STREAM ERRORS)" : "");
    int fail = bad != 0 || st.errors || st.unknown_escapes || st.stray_bytes || st.overflow_lines;
    if (black_ribbon && st.color_changes) { printf("  ESC K sent with black ribbon!\n"); fail = 1; }
    for (int p = 0; p < 4; p++) free(cap[p]);
    free(planes);
    free(buf);
    return fail;
}

int main(void)
{
    int fail = 0;
    fail |= run(144, 1, 0, 1, 0.08);
    fail |= run(144, 1, 0, 2, 0.6);
    fail |= run(72, 1, 0, 3, 0.2);
    fail |= run(144, 0, 0, 4, 0.3);
    fail |= run(144, 0, 1, 5, 0.3);
    fail |= run(72, 0, 1, 6, 0.3);
    printf(fail ? "FAIL\n" : "PASS\n");
    return fail;
}
