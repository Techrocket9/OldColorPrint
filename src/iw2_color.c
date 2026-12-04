/*
 * iw2_color.c - colour separation and halftoning for the ImageWriter II.
 *
 * Built on the data recovered from MacPalette II (src/mp2_tables.h):
 *
 *   mp2_palette   measured colour of each ribbon overprint (clut 127)
 *   mp2_coverage  measured reflectance against dots fired (Cvg# -8192),
 *                 one curve per dither type: the dot-gain model
 *   mp2_dither8   the 8x8 ordered-dither cells (TABL)
 *
 * Pipeline, from 8-bit RGB to four bit planes:
 *   1. sRGB -> linear reflectance target (with brightness/saturation applied).
 *   2. Invert a Neugebauer model whose eight primaries are the measured
 *      ribbon colours, giving effective Y/M/C area coverage. Adding black
 *      (GCR) then re-solving gives Y/M/C/K.
 *   3. Map effective coverage to the nominal fraction of pins to fire,
 *      using the measured dot-gain curve.
 *   4. Halftone each plane: Jarvis-Judice-Ninke diffusion (MacPalette's
 *      "Diffuse bitmaps", made serpentine here) or a TABL ordered cell.
 *      Or, experimentally, halftone all planes together with MBVQ colour
 *      diffusion (see mbvq_row below).
 *
 * Steps 1-3 are precomputed into a 33^3 lookup table.
 */
#include "iw2.h"
#include "mp2_tables.h"

#include <math.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#define LUT_N 33
#define R_BLACK 0.025 /* reflectance of the black stripe, solid */

struct iw2_color {
    iw2_options opt;
    int width;
    double prim[8][3];   /* Neugebauer primaries, linear; index = Y|M<<1|C<<2 */
    float gain_curve[65];/* reflectance (0..1) vs dots/64 for the chosen dither */
    uint16_t lut[LUT_N][LUT_N][LUT_N][IW2_NPLANES];
    uint16_t grey[256];  /* K-only mode: grey level -> nominal K */
    /* error diffusion state: 3 rows per plane, padded by 2 on each side.
       MBVQ uses planes 0..2 for its device R, G, B error instead. */
    int32_t *err[IW2_NPLANES][3];
    int row_parity;
    uint16_t *vals[IW2_NPLANES]; /* one converted row */
};

/* ------------------------------------------------------------------ math */

static double srgb_to_linear(double v)
{
    return v <= 0.04045 ? v / 12.92 : pow((v + 0.055) / 1.055, 2.4);
}

static double clamp01(double v) { return v < 0 ? 0 : v > 1 ? 1 : v; }

/* Perceptual-ish encoding used for the solver's error metric. */
static double percept(double r) { return cbrt(r + 0.002); }

/* Neugebauer/Demichel reflectance for one channel. */
static double model(const struct iw2_color *c, const double x[3], double k, int ch)
{
    double y = x[0], m = x[1], cy = x[2];
    double r = 0;
    for (int i = 0; i < 8; i++) {
        double w = ((i & 1) ? y : 1 - y) * ((i & 2) ? m : 1 - m) * ((i & 4) ? cy : 1 - cy);
        r += w * c->prim[i][ch];
    }
    return r * (1.0 - k * (1.0 - R_BLACK));
}

/*
 * Damped Gauss-Newton fit of x (Y, M, C coverage) to target reflectance t,
 * with k fixed. `mu` adds a small penalty on ink so the solver prefers less
 * ink when several solutions fit (e.g. under heavy black).
 */
static void solve(const struct iw2_color *c, const double t[3], double k,
                  double mu, double x[3])
{
    double pt[3];
    for (int i = 0; i < 3; i++)
        pt[i] = percept(t[i]);
    double lambda = 1e-3;
    double prev = 1e30;

    for (int it = 0; it < 40; it++) {
        double f[3], J[3][3];
        for (int ch = 0; ch < 3; ch++)
            f[ch] = percept(model(c, x, k, ch)) - pt[ch];
        double cost = f[0] * f[0] + f[1] * f[1] + f[2] * f[2] +
                      mu * (x[0] + x[1] + x[2]);
        if (cost > prev)
            lambda *= 4;
        else
            lambda *= 0.5;
        if (fabs(prev - cost) < 1e-12)
            break;
        prev = cost;

        for (int j = 0; j < 3; j++) {
            double xs[3] = {x[0], x[1], x[2]};
            double h = 1e-5;
            xs[j] += (xs[j] + h > 1) ? -h : h;
            double dh = xs[j] - x[j];
            for (int ch = 0; ch < 3; ch++)
                J[ch][j] = (percept(model(c, xs, k, ch)) - pt[ch] - f[ch]) / dh;
        }
        /* (J^T J + lambda I) dx = -(J^T f + mu/2) */
        double A[3][3], g[3];
        for (int a = 0; a < 3; a++) {
            g[a] = mu * 0.5;
            for (int ch = 0; ch < 3; ch++)
                g[a] += J[ch][a] * f[ch];
            for (int b = 0; b < 3; b++) {
                A[a][b] = 0;
                for (int ch = 0; ch < 3; ch++)
                    A[a][b] += J[ch][a] * J[ch][b];
            }
            A[a][a] += lambda + 1e-9;
        }
        /* 3x3 solve by Cramer's rule */
        double det = A[0][0] * (A[1][1] * A[2][2] - A[1][2] * A[2][1]) -
                     A[0][1] * (A[1][0] * A[2][2] - A[1][2] * A[2][0]) +
                     A[0][2] * (A[1][0] * A[2][1] - A[1][1] * A[2][0]);
        if (fabs(det) < 1e-18)
            break;
        double dx[3];
        for (int j = 0; j < 3; j++) {
            double M[3][3];
            memcpy(M, A, sizeof M);
            for (int r = 0; r < 3; r++)
                M[r][j] = -g[r];
            dx[j] = (M[0][0] * (M[1][1] * M[2][2] - M[1][2] * M[2][1]) -
                     M[0][1] * (M[1][0] * M[2][2] - M[1][2] * M[2][0]) +
                     M[0][2] * (M[1][0] * M[2][1] - M[1][1] * M[2][0])) / det;
        }
        for (int j = 0; j < 3; j++)
            x[j] = clamp01(x[j] + dx[j]);
    }
}

/* Effective area coverage (0..1) -> nominal pin fraction (0..65535). */
static uint16_t gain_invert(const struct iw2_color *c, double a)
{
    double r = 1.0 - clamp01(a); /* desired reflectance */
    const float *g = c->gain_curve; /* decreasing from 1 to 0 */
    if (r >= g[0])
        return 0;
    if (r <= g[64])
        return 65535;
    int i = 0;
    while (i < 63 && g[i + 1] > r)
        i++;
    double t = (g[i] - r) / (g[i] - g[i + 1]);
    double f = (i + t) / 64.0;
    return (uint16_t)lround(clamp01(f) * 65535.0);
}

/* Black generation: how much of the grey component the K stripe takes. */
static double gcr(double g, double strength)
{
    if (strength <= 0)
        return 0;
    double t0 = 1.0 - 0.8 * strength; /* where black starts */
    if (g <= t0)
        return 0;
    double k = (g - t0) / (1.0 - t0);
    return pow(k, 1.3) * g;
}

static void adjust(const iw2_options *o, double rgb[3])
{
    double luma = 0.299 * rgb[0] + 0.587 * rgb[1] + 0.114 * rgb[2];
    for (int i = 0; i < 3; i++) {
        double v = luma + o->saturation * (rgb[i] - luma);
        rgb[i] = clamp01(v + o->brightness);
    }
}

static void build_lut(struct iw2_color *c)
{
    double prev[3] = {0, 0, 0};
    for (int ri = 0; ri < LUT_N; ri++)
        for (int gi = 0; gi < LUT_N; gi++) {
            for (int bi = 0; bi < LUT_N; bi++) {
                double rgb[3] = {ri / (double)(LUT_N - 1), gi / (double)(LUT_N - 1),
                                 bi / (double)(LUT_N - 1)};
                adjust(&c->opt, rgb);
                double t[3];
                for (int i = 0; i < 3; i++)
                    t[i] = srgb_to_linear(rgb[i]);

                /* initial guess: previous neighbour, or plain complement */
                /* Black from the colour's own blackness (1 - max channel),
                   shaped by the GCR curve. Taking it from the solved grey
                   component instead fails in the shadows, where composite
                   Y+M+C saturates and every dark colour would get solid K. */
                double blackness = 1.0 - fmax(rgb[0], fmax(rgb[1], rgb[2]));
                double k = gcr(blackness, c->opt.black_gen);

                /* Y absorbs blue, M absorbs green, C absorbs red */
                double x[3];
                x[0] = clamp01(1.0 - rgb[2] - k);
                x[1] = clamp01(1.0 - rgb[1] - k);
                x[2] = clamp01(1.0 - rgb[0] - k);
                if (bi > 0) {
                    x[0] = 0.5 * (x[0] + prev[0]);
                    x[1] = 0.5 * (x[1] + prev[1]);
                    x[2] = 0.5 * (x[2] + prev[2]);
                }
                solve(c, t, k, k > 0 ? 2e-3 : 1e-5, x);
                memcpy(prev, x, sizeof prev);

                uint16_t *e = c->lut[ri][gi][bi];
                e[IW2_Y] = gain_invert(c, x[0]);
                e[IW2_M] = gain_invert(c, x[1]);
                e[IW2_C] = gain_invert(c, x[2]);
                e[IW2_K] = gain_invert(c, k);
            }
        }
}

static void build_grey(struct iw2_color *c)
{
    for (int v = 0; v < 256; v++) {
        double rgb[3] = {v / 255.0, v / 255.0, v / 255.0};
        adjust(&c->opt, rgb);
        double t = srgb_to_linear(rgb[0]);
        double a = (1.0 - t) / (1.0 - R_BLACK);
        c->grey[v] = gain_invert(c, a);
    }
}

iw2_color *iw2_color_new(const iw2_options *o, int width)
{
    struct iw2_color *c = calloc(1, sizeof *c);
    if (!c)
        return NULL;
    c->opt = *o;
    if (c->opt.black_ribbon)
        c->opt.color = 0;
    c->width = width;

    /* Ribbon primaries: Mac RGB is gamma 1.8. Our index is Y|M<<1|C<<2 with
       0 = paper. The clut puts paper at 7 and black at 0 and never
       overprints Y+M+C, so that composite is estimated as the product. */
    static const int clut_index[8] = {7, 1, 2, 3, 4, 5, 6, -1};
    for (int i = 0; i < 8; i++)
        for (int ch = 0; ch < 3; ch++) {
            if (clut_index[i] >= 0)
                c->prim[i][ch] = pow(mp2_palette[clut_index[i]][ch] / 65535.0, 1.8);
        }
    for (int ch = 0; ch < 3; ch++)
        c->prim[7][ch] = fmax(c->prim[1][ch] * c->prim[2][ch] * c->prim[4][ch], 0.04);

    /* Dot gain curve for the chosen halftone. Diffusion is dispersed, so
       it uses the dispersed (Bayer) measurement. */
    int type = (o->dither >= IW2_DITHER_BAYER && o->dither <= IW2_DITHER_SPIRAL30)
                   ? o->dither - 1 : 0;
    for (int i = 0; i < 65; i++)
        c->gain_curve[i] = mp2_coverage[type][i] / 10000.0f;

    if (c->opt.color)
        build_lut(c);
    build_grey(c);

    for (int p = 0; p < IW2_NPLANES; p++) {
        for (int r = 0; r < 3; r++)
            c->err[p][r] = calloc((size_t)width + 4, sizeof(int32_t));
        c->vals[p] = calloc((size_t)width, sizeof(uint16_t));
        if (!c->err[p][0] || !c->err[p][1] || !c->err[p][2] || !c->vals[p]) {
            iw2_color_free(c);
            return NULL;
        }
    }
    return c;
}

void iw2_color_free(iw2_color *c)
{
    if (!c)
        return;
    for (int p = 0; p < IW2_NPLANES; p++) {
        for (int r = 0; r < 3; r++)
            free(c->err[p][r]);
        free(c->vals[p]);
    }
    free(c);
}

void iw2_color_lookup(iw2_color *c, uint8_t r, uint8_t g, uint8_t b,
                      uint16_t out[IW2_NPLANES])
{
    if (!c->opt.color) {
        int v = (r * 54 + g * 183 + b * 19 + 128) >> 8; /* Rec.709 luma */
        out[IW2_Y] = out[IW2_M] = out[IW2_C] = 0;
        out[IW2_K] = c->grey[v];
        return;
    }
    /* trilinear interpolation in the 33^3 table */
    int fr = r * 1024 * (LUT_N - 1) / 255, fg = g * 1024 * (LUT_N - 1) / 255,
        fb = b * 1024 * (LUT_N - 1) / 255;
    int ir = fr >> 10, ig = fg >> 10, ib = fb >> 10;
    int dr = fr & 1023, dg = fg & 1023, db = fb & 1023;
    if (ir == LUT_N - 1) { ir--; dr = 1024; }
    if (ig == LUT_N - 1) { ig--; dg = 1024; }
    if (ib == LUT_N - 1) { ib--; db = 1024; }
    for (int p = 0; p < IW2_NPLANES; p++) {
        int64_t c000 = c->lut[ir][ig][ib][p], c001 = c->lut[ir][ig][ib + 1][p];
        int64_t c010 = c->lut[ir][ig + 1][ib][p], c011 = c->lut[ir][ig + 1][ib + 1][p];
        int64_t c100 = c->lut[ir + 1][ig][ib][p], c101 = c->lut[ir + 1][ig][ib + 1][p];
        int64_t c110 = c->lut[ir + 1][ig + 1][ib][p], c111 = c->lut[ir + 1][ig + 1][ib + 1][p];
        int64_t c00 = c000 * (1024 - db) + c001 * db, c01 = c010 * (1024 - db) + c011 * db;
        int64_t c10 = c100 * (1024 - db) + c101 * db, c11 = c110 * (1024 - db) + c111 * db;
        int64_t c0 = c00 * (1024 - dg) + c01 * dg, c1 = c10 * (1024 - dg) + c11 * dg;
        int64_t v = (c0 * (1024 - dr) + c1 * dr) >> 30;
        out[p] = (uint16_t)(v > 65535 ? 65535 : v);
    }
}

/* Per-plane cell offsets for the ordered dithers, so the colours don't
   always land dot-on-dot. */
static const int kOrdOff[IW2_NPLANES][2] = {{0, 0}, {3, 5}, {6, 2}, {1, 4}};

static void diffuse_plane(struct iw2_color *c, int p, uint8_t *out)
{
    int w = c->width;
    int32_t *e0 = c->err[p][0] + 2, *e1 = c->err[p][1] + 2, *e2 = c->err[p][2] + 2;
    const uint16_t *v = c->vals[p];
    int ltr = !(c->row_parity & 1);
    int x0 = ltr ? 0 : w - 1, dx = ltr ? 1 : -1;

    for (int n = 0, x = x0; n < w; n++, x += dx) {
        int32_t want = (int32_t)v[x] + e0[x] / 48;
        int on = want > 32767;
        int32_t err = want - (on ? 65535 : 0);
        if (on)
            out[x >> 3] |= (uint8_t)(0x80 >> (x & 7));
        /* Jarvis-Judice-Ninke, the kernel in MacPalette's ErrDiffInnerLoops */
        e0[x + dx] += err * 7;
        e0[x + 2 * dx] += err * 5;
        e1[x - 2 * dx] += err * 3;
        e1[x - dx] += err * 5;
        e1[x] += err * 7;
        e1[x + dx] += err * 5;
        e1[x + 2 * dx] += err * 3;
        e2[x - 2 * dx] += err * 1;
        e2[x - dx] += err * 3;
        e2[x] += err * 5;
        e2[x + dx] += err * 3;
        e2[x + 2 * dx] += err * 1;
    }
    /* rotate the error rows */
    int32_t *t = c->err[p][0];
    c->err[p][0] = c->err[p][1];
    c->err[p][1] = c->err[p][2];
    c->err[p][2] = t;
    memset(t, 0, ((size_t)w + 4) * sizeof(int32_t));
}

static void ordered_plane(struct iw2_color *c, int p, int y, uint8_t *out)
{
    int type = c->opt.dither - 1;
    int ox = kOrdOff[p][0], oy = kOrdOff[p][1];
    int row = (y + oy) & 7;
    for (int x = 0; x < c->width; x++) {
        int level = (c->vals[p][x] * 64 + 32767) / 65535;
        uint8_t bits = mp2_dither8[type][level][row];
        if (bits & (0x80 >> ((x + ox) & 7)))
            out[x >> 3] |= (uint8_t)(0x80 >> (x & 7));
    }
}

/*
 * MBVQ colour diffusion (Shaked, Arad, Fitzhugh, Sobel, "Color diffusion:
 * error diffusion for color halftones", SPIE 3648, 1999).
 *
 * Independent per-plane diffusion lets the four colours land on top of each
 * other at random, so a pastel gets dark overprints (red, green, blue, black)
 * scattered over bare paper: that is most of the visible grain. MBVQ instead
 * picks ONE of the eight printable colours for each dot, restricted to the
 * four whose brightness varies least for that pixel's colour, and diffuses
 * the error as a colour vector.
 *
 * It runs in "device RGB": the fraction of paper left free of each of the
 * three absorbers, built from the same nominal per-plane fractions the other
 * modes use (so dot-gain compensation and grey balance carry over). Black is
 * treated as absorbing all three, combined with the colours as the random
 * overlap the separation assumed. The vertex (0,0,0) is printed with the
 * black stripe, never as a Y+M+C overprint.
 */
enum { V_W, V_C, V_M, V_Y, V_R, V_G, V_B, V_K };
static const uint8_t kVtxRGB[8][3] = {
    {1, 1, 1}, {0, 1, 1}, {1, 0, 1}, {1, 1, 0},
    {1, 0, 0}, {0, 1, 0}, {0, 0, 1}, {0, 0, 0},
};
#define PB(p) (1u << (p))
static const uint8_t kVtxPlanes[8] = {
    0, PB(IW2_C), PB(IW2_M), PB(IW2_Y),
    PB(IW2_Y) | PB(IW2_M), PB(IW2_Y) | PB(IW2_C), PB(IW2_M) | PB(IW2_C), PB(IW2_K),
};
/* The six minimum-brightness-variation quadruples. */
static const uint8_t kQuad[6][4] = {
    {V_C, V_M, V_Y, V_W}, /* CMYW */
    {V_M, V_Y, V_G, V_C}, /* MYGC */
    {V_R, V_G, V_M, V_Y}, /* RGMY */
    {V_K, V_R, V_G, V_B}, /* KRGB */
    {V_R, V_G, V_B, V_M}, /* RGBM */
    {V_C, V_M, V_G, V_B}, /* CMGB */
};

static int mbvq_quad(int32_t r, int32_t g, int32_t b)
{
    const int32_t one = 65535;
    if (r + g > one) {
        if (g + b > one)
            return r + g + b > 2 * one ? 0 : 1;
        return 2;
    }
    if (g + b <= one)
        return r + g + b <= one ? 3 : 4;
    return 5;
}

static void mbvq_row(struct iw2_color *c, uint8_t *out[IW2_NPLANES])
{
    int w = c->width;
    int32_t *e0[3], *e1[3], *e2[3];
    for (int ch = 0; ch < 3; ch++) {
        e0[ch] = c->err[ch][0] + 2;
        e1[ch] = c->err[ch][1] + 2;
        e2[ch] = c->err[ch][2] + 2;
    }
    int ltr = !(c->row_parity & 1);
    int x0 = ltr ? 0 : w - 1, dx = ltr ? 1 : -1;

    for (int n = 0, x = x0; n < w; n++, x += dx) {
        /* nominal fractions -> device RGB (paper free of C, M, Y absorbers) */
        int64_t k1 = 65535 - c->vals[IW2_K][x];
        int32_t d[3] = {
            (int32_t)((65535 - c->vals[IW2_C][x]) * k1 / 65535),
            (int32_t)((65535 - c->vals[IW2_M][x]) * k1 / 65535),
            (int32_t)((65535 - c->vals[IW2_Y][x]) * k1 / 65535),
        };
        const uint8_t *q = kQuad[mbvq_quad(d[0], d[1], d[2])];

        int32_t want[3];
        for (int ch = 0; ch < 3; ch++) {
            int32_t v = d[ch] + e0[ch][x] / 48;
            /* keep a runaway error from dragging on across the row */
            want[ch] = v < -32768 ? -32768 : v > 98303 ? 98303 : v;
        }
        int best = q[0];
        int64_t bestd = INT64_MAX;
        for (int i = 0; i < 4; i++) {
            int64_t dist = 0;
            for (int ch = 0; ch < 3; ch++) {
                int64_t t = want[ch] - (kVtxRGB[q[i]][ch] ? 65535 : 0);
                dist += t * t;
            }
            if (dist < bestd) {
                bestd = dist;
                best = q[i];
            }
        }
        for (int p = 0; p < IW2_NPLANES; p++)
            if (kVtxPlanes[best] & PB(p))
                out[p][x >> 3] |= (uint8_t)(0x80 >> (x & 7));

        for (int ch = 0; ch < 3; ch++) {
            int32_t err = want[ch] - (kVtxRGB[best][ch] ? 65535 : 0);
            int32_t *a = e0[ch], *b = e1[ch], *cc = e2[ch];
            a[x + dx] += err * 7;
            a[x + 2 * dx] += err * 5;
            b[x - 2 * dx] += err * 3;
            b[x - dx] += err * 5;
            b[x] += err * 7;
            b[x + dx] += err * 5;
            b[x + 2 * dx] += err * 3;
            cc[x - 2 * dx] += err * 1;
            cc[x - dx] += err * 3;
            cc[x] += err * 5;
            cc[x + dx] += err * 3;
            cc[x + 2 * dx] += err * 1;
        }
    }
    for (int ch = 0; ch < 3; ch++) {
        int32_t *t = c->err[ch][0];
        c->err[ch][0] = c->err[ch][1];
        c->err[ch][1] = c->err[ch][2];
        c->err[ch][2] = t;
        memset(t, 0, ((size_t)w + 4) * sizeof(int32_t));
    }
}

void iw2_color_row(iw2_color *c, const uint8_t *px, int channels, int y,
                   uint8_t *out[IW2_NPLANES])
{
    int bytes = (c->width + 7) / 8;
    uint16_t q[IW2_NPLANES];
    uint32_t last = 0xffffffff;

    for (int x = 0; x < c->width; x++) {
        uint8_t r, g, b;
        if (channels >= 3) {
            r = px[x * channels];
            g = px[x * channels + 1];
            b = px[x * channels + 2];
        } else {
            r = g = b = px[x];
        }
        uint32_t key = (uint32_t)r << 16 | (uint32_t)g << 8 | b;
        if (key != last) { /* flat areas are common: skip the lookup */
            iw2_color_lookup(c, r, g, b, q);
            last = key;
        }
        for (int p = 0; p < IW2_NPLANES; p++)
            c->vals[p][x] = q[p];
    }

    for (int p = 0; p < IW2_NPLANES; p++)
        memset(out[p], 0, (size_t)bytes);
    if (c->opt.color && c->opt.dither == IW2_DITHER_MBVQ) {
        mbvq_row(c, out);
        c->row_parity++;
        return;
    }
    for (int p = 0; p < IW2_NPLANES; p++) {
        if (!c->opt.color && p != IW2_K)
            continue;
        if (c->opt.dither == IW2_DITHER_DIFFUSION || c->opt.dither == IW2_DITHER_MBVQ)
            diffuse_plane(c, p, out[p]);
        else
            ordered_plane(c, p, y, out[p]);
    }
    c->row_parity++;
}
