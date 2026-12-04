/*
 * iw2_page.c - the per-page loop shared by the CUPS filter and iw2tool.
 */
#include "iw2.h"

#include <stdlib.h>
#include <string.h>

int iw2_print_page(iw2_encoder *e, iw2_color *c, int rows, int channels,
                   iw2_row_fn fn, void *ctx, volatile int *cancel)
{
    int band = iw2_band_rows(&e->opt);
    int width = e->width;
    int bytes = (width + 7) / 8;
    uint8_t *px = malloc((size_t)width * (size_t)channels);
    uint8_t *store = calloc((size_t)IW2_NPLANES * 16 * bytes, 1);
    uint8_t *rowp[IW2_NPLANES][16];
    int rc = 0;

    if (!px || !store) {
        free(px);
        free(store);
        return -1;
    }
    for (int p = 0; p < IW2_NPLANES; p++)
        for (int r = 0; r < 16; r++)
            rowp[p][r] = store + ((size_t)p * 16 + r) * bytes;

    int filled = 0;
    for (int y = 0; y < rows; y++) {
        if (fn(ctx, y, px)) {
            rc = -1;
            break;
        }
        uint8_t *out[IW2_NPLANES];
        for (int p = 0; p < IW2_NPLANES; p++)
            out[p] = rowp[p][filled];
        iw2_color_row(c, px, channels, y, out);
        if (++filled == band) {
            iw2_enc_band(e, rowp, band);
            filled = 0;
            if (cancel && *cancel) {
                rc = 1;
                break;
            }
        }
    }
    if (filled && rc == 0)
        iw2_enc_band(e, rowp, filled);
    free(px);
    free(store);
    return rc;
}
