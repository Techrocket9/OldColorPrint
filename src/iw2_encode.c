/*
 * iw2_encode.c - ImageWriter II byte-stream encoder.
 *
 * Mirrors MacPalette II's PDEF 5 output routines (docs/PROTOCOL.md 2-6):
 * lazy 1/144" paper motion with backlash-compensated reverse feeds, ESC K
 * colour selection, and ESC F / ESC G bit-image lines with blank columns
 * trimmed.
 */
#include "iw2.h"

#include <stdlib.h>
#include <string.h>

#define ESC 0x1b

/* ESC K digit for each plane (Y, M, C, K). PDEF 5 +0x4AEA. */
static const char kColorDigit[IW2_NPLANES] = {'1', '2', '3', '0'};

/* Reverse feeds overshoot by this much, then come forward (PDEF 5 +0x4920). */
#define BACKLASH 20
#define MAX_STEP 72

void iw2_options_default(iw2_options *o)
{
    memset(o, 0, sizeof *o);
    o->color = 1;
    o->black_ribbon = 0;
    o->dither = IW2_DITHER_DIFFUSION;
    o->vres = 144;
    o->bidirectional = 0;
    o->black_gen = 0.8f;
    o->brightness = 0.0f;
    o->saturation = 1.0f;
}

static void put(iw2_encoder *e, int c)
{
    putc(c, e->out);
    e->bytes++;
}

static void putn(iw2_encoder *e, const void *p, size_t n)
{
    fwrite(p, 1, n, e->out);
    e->bytes += (long)n;
}

static void put_digits(iw2_encoder *e, int v, int ndigits)
{
    char buf[8];
    for (int i = ndigits - 1; i >= 0; i--) {
        buf[i] = (char)('0' + v % 10);
        v /= 10;
    }
    putn(e, buf, (size_t)ndigits);
}

/* One raw line feed of n/144" in the given direction (1 <= n <= 99). */
static void feed(iw2_encoder *e, int n, int forward)
{
    put(e, ESC); put(e, 'T'); put_digits(e, n, 2);
    put(e, ESC); put(e, forward ? 'f' : 'r');
    put(e, '\r'); put(e, '\n');
    e->actual += forward ? n : -n;
}

/* Bring the paper from e->actual to e->want (PDEF 5 +0x484C). */
static void sync_position(iw2_encoder *e)
{
    int d = e->want - e->actual;
    if (d == 0)
        return;
    if (d > 0) {
        while (d > 0) {
            int s = d > MAX_STEP ? MAX_STEP : d;
            feed(e, s, 1);
            d -= s;
        }
        return;
    }
    /* Reverse: go back |d| + BACKLASH, then forward BACKLASH so the
       gear train is always loaded in the forward direction. */
    int back = -d + BACKLASH;
    while (back > 0) {
        int s = back > MAX_STEP ? MAX_STEP : back;
        feed(e, s, 0);
        back -= s;
    }
    feed(e, BACKLASH, 1);
}

int iw2_enc_init(iw2_encoder *e, FILE *out, const iw2_options *o, int width)
{
    memset(e, 0, sizeof *e);
    e->out = out;
    e->opt = *o;
    if (e->opt.black_ribbon)
        e->opt.color = 0;
    e->width = width > IW2_MAX_DOTS ? IW2_MAX_DOTS : width;
    e->cur_color = -1;
    e->line = malloc((size_t)e->width);
    return e->line ? 0 : -1;
}

void iw2_enc_free(iw2_encoder *e)
{
    free(e->line);
    e->line = NULL;
}

/* PDEF 5 +0x4470: the job preamble, reproduced byte for byte. */
void iw2_enc_job_begin(iw2_encoder *e, int form_length_144)
{
    put(e, ESC); put(e, 'c');                               /* reset */
    put(e, ESC); put(e, e->opt.bidirectional ? '<' : '>');  /* direction */
    put(e, ESC); put(e, 'p');                               /* 144 dpi */
    put(e, ESC); put(e, '0');
    put(e, ESC); put(e, 'l'); put(e, '1');
    put(e, ESC); put(e, 'F'); put_digits(e, 0, 4);
    put(e, ESC); put(e, 'Z'); put(e, 0x20); put(e, 0x00);
    put(e, ESC); put(e, 'O');
    put(e, ESC); put(e, 'Z'); put(e, 0x00); put(e, 0x20);
    if (form_length_144 > 9999)
        form_length_144 = 9999;
    put(e, ESC); put(e, 'H'); put_digits(e, form_length_144, 4);
    e->cur_color = -1;
}

void iw2_enc_page_begin(iw2_encoder *e, int top_margin_144)
{
    e->actual = 0;
    e->want = 0;
    /* PDEF 5 +0x4BA8: in colour mode, preload the feed backlash. */
    if (e->opt.color && !e->opt.black_ribbon) {
        feed(e, 1, 0);
        /* ESC f + LF advances by the current pitch (1/144"): net zero. */
        put(e, ESC); put(e, 'f'); put(e, '\r'); put(e, '\n');
        e->actual = 0;
    }
    e->want = top_margin_144;
}

/*
 * Emit one pin pass: for each column, bit i (LSB = top pin) is the pixel
 * at rows[first + i*step]. Returns 1 if something was printed.
 */
static int pass(iw2_encoder *e, int plane, uint8_t *rows[16], int nrows,
                int first, int step)
{
    int w = e->width;
    int lo = -1, hi = -1;

    for (int x = 0; x < w; x++) {
        int byte = x >> 3;
        uint8_t mask = (uint8_t)(0x80 >> (x & 7));
        uint8_t v = 0;
        for (int i = 0; i < 8; i++) {
            int r = first + i * step;
            if (r < nrows && (rows[r][byte] & mask))
                v |= (uint8_t)(1u << i);
        }
        e->line[x] = v;
        if (v) {
            if (lo < 0)
                lo = x;
            hi = x;
        }
    }
    if (lo < 0)
        return 0;

    sync_position(e);
    if (!e->opt.black_ribbon && e->cur_color != plane) {
        put(e, ESC); put(e, 'K'); put(e, kColorDigit[plane]);
        e->cur_color = plane;
    }
    int n = hi - lo + 1;
    put(e, ESC); put(e, 'F'); put_digits(e, lo, 4);
    put(e, ESC); put(e, 'G'); put_digits(e, n, 4);
    putn(e, e->line + lo, (size_t)n);
    put(e, '\r');
    return 1;
}

static int plane_empty(uint8_t *rows[16], int nrows, int bytes)
{
    for (int r = 0; r < nrows; r++)
        for (int i = 0; i < bytes; i++)
            if (rows[r][i])
                return 0;
    return 1;
}

/*
 * PDEF 5 +0x50F2: per band, for each colour Y, M, C, K print the even rows,
 * step +1/144", print the odd rows, step back -1/144" (the black pass steps
 * on to the next band instead). Motion is lazy, so a blank pass costs nothing.
 */
void iw2_enc_band(iw2_encoder *e, uint8_t *rows[IW2_NPLANES][16], int nrows)
{
    int bytes = (e->width + 7) / 8;
    int band_top = e->want;
    int first = e->opt.color ? IW2_Y : IW2_K;

    for (int p = first; p < IW2_NPLANES; p++) {
        if (plane_empty(rows[p], nrows, bytes))
            continue;
        if (e->opt.vres == 72) {
            e->want = band_top;
            pass(e, p, rows[p], nrows, 0, 1);
        } else {
            e->want = band_top;
            pass(e, p, rows[p], nrows, 0, 2);
            e->want = band_top + 1;
            pass(e, p, rows[p], nrows, 1, 2);
        }
    }
    /* A band covers 16/144" at either resolution (8 pins at 1/72"). */
    e->want = band_top + 16;
}

void iw2_enc_page_end(iw2_encoder *e)
{
    /* The form length was set with ESC H; ensure forward mode and eject. */
    put(e, ESC); put(e, 'f');
    put(e, '\f');
    e->actual = e->want = 0;
    fflush(e->out);
}

void iw2_enc_job_end(iw2_encoder *e)
{
    fflush(e->out);
}
