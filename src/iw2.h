/*
 * iw2.h - Apple ImageWriter II colour driver core.
 *
 * The colour pipeline and the printer protocol are reconstructed from
 * Microspot MacPalette II 2.5; see docs/PROTOCOL.md for the evidence.
 */
#ifndef IW2_H
#define IW2_H

#include <stdint.h>
#include <stdio.h>

/* Plane indices, in the order the printer prints them (lightest first). */
enum { IW2_Y = 0, IW2_M = 1, IW2_C = 2, IW2_K = 3, IW2_NPLANES = 4 };

/* Halftoning methods. The ordered ones use MacPalette's 8x8 TABL cells. */
enum {
    IW2_DITHER_DIFFUSION = 0, /* Jarvis-Judice-Ninke, serpentine */
    IW2_DITHER_BAYER = 1,
    IW2_DITHER_SPIRAL = 2,
    IW2_DITHER_SPIRAL45 = 3,
    IW2_DITHER_SPIRAL30 = 4,
    IW2_DITHER_MBVQ = 5,      /* experimental: colour diffusion, one of 8
                                 printable colours per dot (Shaked et al.) */
};

#define IW2_DPI_X 144        /* ESC p */
#define IW2_MAX_DOTS 1152    /* 8 inches at 144 dpi */
#define IW2_UNITS_PER_INCH 144

typedef struct {
    int color;        /* 1 = YMCK separation, 0 = grey (black plane only) */
    int black_ribbon; /* 1 = black ribbon fitted: never send ESC K */
    int dither;       /* IW2_DITHER_* */
    int vres;         /* 144 (interleaved two-pass) or 72 dpi */
    int bidirectional;
    float black_gen;  /* 0 = composite black only ... 1 = maximum GCR */
    float brightness; /* -0.5 .. 0.5, applied before separation */
    float saturation; /* 0 .. 2, 1 = unchanged */
} iw2_options;

void iw2_options_default(iw2_options *o);

/* ---------------------------------------------------------------- colour */

typedef struct iw2_color iw2_color;

/* Build the RGB -> nominal-dot-fraction tables (~50 ms). */
iw2_color *iw2_color_new(const iw2_options *o, int width);
void iw2_color_free(iw2_color *c);

/*
 * Convert one row of 8-bit pixels and halftone it into bit rows.
 *   rgb:    width pixels; 3 bytes each if channels == 3, else 1 (grey)
 *   y:      absolute raster row number (used for ordered-dither phase)
 *   out[p]: (width+7)/8 bytes per plane, MSB = left-most pixel
 */
void iw2_color_row(iw2_color *c, const uint8_t *px, int channels, int y,
                   uint8_t *out[IW2_NPLANES]);

/* Exposed for tests: the nominal fractions (0..65535) for one RGB value. */
void iw2_color_lookup(iw2_color *c, uint8_t r, uint8_t g, uint8_t b,
                      uint16_t out[IW2_NPLANES]);

/* --------------------------------------------------------------- encoder */

typedef struct {
    FILE *out;
    iw2_options opt;
    int width;        /* dots in a line (<= IW2_MAX_DOTS) */
    int want;         /* requested paper position, 1/144" from top of form */
    int actual;       /* where the paper actually is */
    int cur_color;    /* last ESC K plane sent, or -1 */
    uint8_t *line;    /* scratch for one pin line */
    long bytes;       /* bytes written */
} iw2_encoder;

int  iw2_enc_init(iw2_encoder *e, FILE *out, const iw2_options *o, int width);
void iw2_enc_free(iw2_encoder *e);
void iw2_enc_job_begin(iw2_encoder *e, int form_length_144);
void iw2_enc_page_begin(iw2_encoder *e, int top_margin_144);

/*
 * Print one band. rows[p][r] points at row r of plane p ((width+7)/8 bytes,
 * MSB = left). A band is 16 rows at vres 144 or 8 rows at vres 72; pass
 * nrows < band height for the last band of a page.
 */
void iw2_enc_band(iw2_encoder *e, uint8_t *rows[IW2_NPLANES][16], int nrows);
void iw2_enc_page_end(iw2_encoder *e);
void iw2_enc_job_end(iw2_encoder *e);

/* ------------------------------------------------------------- page loop */

/* Supplies device row y (width * channels bytes) into buf. Return 0 on success. */
typedef int (*iw2_row_fn)(void *ctx, int y, uint8_t *buf);

/*
 * Colour-convert, halftone and encode `rows` device rows (at opt.vres) of a
 * page whose imageable area starts at the top margin. `cancel`, if not NULL,
 * is polled between bands. Returns 0 on success.
 */
int iw2_print_page(iw2_encoder *e, iw2_color *c, int rows, int channels,
                   iw2_row_fn fn, void *ctx, volatile int *cancel);

static inline int iw2_band_rows(const iw2_options *o) { return o->vres == 72 ? 8 : 16; }

#endif
