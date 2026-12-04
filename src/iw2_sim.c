/*
 * iw2_sim.c - software ImageWriter II: interprets the commands this driver
 * (and MacPalette) send and renders the result to a PNG at 144 dpi.
 *
 * It tracks the head column, the paper position in 1/144" units, line
 * pitch, feed direction and ribbon colour, and overprints the inks. Use it
 * to check output without a printer.
 */
#include "iw2_sim.h"
#include "mp2_tables.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <zlib.h>

#define W_DOTS 1152

typedef struct {
    int width, height; /* canvas pixels */
    float *rgb;        /* linear reflectance, 3 per pixel */
} canvas;

static void ensure_height(canvas *cv, int h)
{
    if (h <= cv->height)
        return;
    int nh = h + 1440;
    cv->rgb = realloc(cv->rgb, (size_t)cv->width * nh * 3 * sizeof(float));
    for (size_t i = (size_t)cv->width * cv->height * 3; i < (size_t)cv->width * nh * 3; i++)
        cv->rgb[i] = 1.0f;
    cv->height = nh;
}

static void ink(canvas *cv, int x, int y, const float t[3], float amount)
{
    if (x < 0 || x >= cv->width || y < 0)
        return;
    ensure_height(cv, y + 1);
    float *p = cv->rgb + ((size_t)y * cv->width + x) * 3;
    for (int i = 0; i < 3; i++)
        p[i] *= 1.0f - amount * (1.0f - t[i]);
}

static int read_digits(const uint8_t *d, size_t n, size_t *i, int count, int *out)
{
    int v = 0;
    for (int k = 0; k < count; k++) {
        if (*i >= n || d[*i] < '0' || d[*i] > '9')
            return -1;
        v = v * 10 + (d[(*i)++] - '0');
    }
    *out = v;
    return 0;
}

static int write_png(const char *path, const canvas *cv, int used_h)
{
    FILE *f = fopen(path, "wb");
    if (!f)
        return -1;
    int w = cv->width, h = used_h;
    size_t raw_len = (size_t)(w * 3 + 1) * h;
    uint8_t *raw = malloc(raw_len);
    for (int y = 0; y < h; y++) {
        uint8_t *row = raw + (size_t)y * (w * 3 + 1);
        row[0] = 0;
        for (int x = 0; x < w * 3; x++) {
            float v = cv->rgb[(size_t)y * w * 3 + x];
            v = v <= 0.0031308f ? v * 12.92f : 1.055f * powf(v, 1 / 2.4f) - 0.055f;
            row[1 + x] = (uint8_t)(v < 0 ? 0 : v > 1 ? 255 : lroundf(v * 255));
        }
    }
    uLongf zlen = compressBound(raw_len);
    uint8_t *z = malloc(zlen);
    compress2(z, &zlen, raw, raw_len, 6);

    static const uint8_t sig[8] = {137, 80, 78, 71, 13, 10, 26, 10};
    fwrite(sig, 1, 8, f);
#define BE32(v) (uint8_t)((v) >> 24), (uint8_t)((v) >> 16), (uint8_t)((v) >> 8), (uint8_t)(v)
    struct { const char *type; const uint8_t *data; uint32_t len; } chunks[3];
    uint8_t ihdr[13] = {BE32(w), BE32(h), 8, 2, 0, 0, 0};
    chunks[0].type = "IHDR"; chunks[0].data = ihdr; chunks[0].len = 13;
    chunks[1].type = "IDAT"; chunks[1].data = z; chunks[1].len = (uint32_t)zlen;
    chunks[2].type = "IEND"; chunks[2].data = NULL; chunks[2].len = 0;
    for (int c = 0; c < 3; c++) {
        uint8_t len[4] = {BE32(chunks[c].len)};
        fwrite(len, 1, 4, f);
        fwrite(chunks[c].type, 1, 4, f);
        if (chunks[c].len)
            fwrite(chunks[c].data, 1, chunks[c].len, f);
        uLong crc = crc32(0, (const Bytef *)chunks[c].type, 4);
        if (chunks[c].len)
            crc = crc32(crc, chunks[c].data, chunks[c].len);
        uint8_t cb[4] = {BE32((uint32_t)crc)};
        fwrite(cb, 1, 4, f);
    }
#undef BE32
    free(raw);
    free(z);
    return fclose(f);
}

int iw2_simulate(const uint8_t *d, size_t n, const char *png_path, iw2_sim_stats *st)
{
    return iw2_simulate_capture(d, n, png_path, st, NULL, 0, 0);
}

int iw2_simulate_capture(const uint8_t *d, size_t n, const char *png_path, iw2_sim_stats *st,
                         uint8_t *cap[4], int cap_w, int cap_h)
{
    canvas cv = {W_DOTS, 0, NULL};
    ensure_height(&cv, 1584);
    iw2_sim_stats s;
    memset(&s, 0, sizeof s);

    /* Ink transmittance: the measured ribbon colours (linear). */
    float tr[4][3];
    static const int idx[4] = {0, 1, 2, 4}; /* K, Y, M, C in clut order */
    for (int c = 0; c < 4; c++)
        for (int ch = 0; ch < 3; ch++)
            tr[c][ch] = powf(mp2_palette[idx[c]][ch] / 65535.0f, 1.8f);
    tr[0][0] = tr[0][1] = tr[0][2] = 0.03f;

    int pitch = 24;     /* power-on: 6 lpi */
    int forward = 1;
    int color = 0;      /* ESC K digit; 0 = black */
    int head = 0;       /* dot column */
    int paper = 0;      /* 1/144" from the start of the job */
    int page_top = 0;
    int form_len = 1584;
    int max_y = 0;

    for (size_t i = 0; i < n;) {
        uint8_t ch = d[i++];
        if (ch == '\r') { head = 0; continue; }
        if (ch == '\n') {
            paper += forward ? pitch : -pitch;
            if (!forward) s.reverse_feeds++;
            if (paper < s.min_paper) s.min_paper = paper;
            continue;
        }
        if (ch == '\f') {
            page_top += form_len;
            paper = page_top;
            head = 0;
            s.pages++;
            continue;
        }
        if (ch != 0x1b) { s.stray_bytes++; continue; }
        if (i >= n) break;
        uint8_t cmd = d[i++];
        int v;
        switch (cmd) {
        case 'c': pitch = 24; forward = 1; color = 0; break;
        case '<': case '>': case 'p': case '0': case 'O': case 'f':
            if (cmd == 'f') forward = 1;
            break;
        case 'r': forward = 0; break;
        case 'l': i++; break;
        case 'Z': case 'D': i += 2; break;
        case 'K':
            if (i < n) color = d[i++] - '0';
            s.color_changes++;
            break;
        case 'T':
            if (read_digits(d, n, &i, 2, &pitch)) goto bad;
            break;
        case 'H':
            if (read_digits(d, n, &i, 4, &form_len)) goto bad;
            break;
        case 'F':
            if (read_digits(d, n, &i, 4, &head)) goto bad;
            break;
        case 'G': {
            if (read_digits(d, n, &i, 4, &v)) goto bad;
            if (i + (size_t)v > n) goto bad;
            if (head + v > W_DOTS) s.overflow_lines++;
            int c = color >= 0 && color <= 3 ? color : 0;
            int slot = c == 0 ? 0 : c == 1 ? 1 : c == 2 ? 2 : 3;
            for (int k = 0; k < v; k++, head++) {
                uint8_t b = d[i + k];
                for (int pin = 0; pin < 8; pin++)
                    if (b & (1 << pin)) {
                        int y = paper + pin * 2;
                        /* a pin dot is ~1/72" round: full on its own row,
                           partial on the rows either side */
                        ink(&cv, head, y, tr[slot], 0.95f);
                        ink(&cv, head, y + 1, tr[slot], 0.55f);
                        ink(&cv, head + 1, y, tr[slot], 0.30f);
                        if (y + 2 > max_y) max_y = y + 2;
                        /* capture planes in driver order Y, M, C, K */
                        if (cap && head < cap_w && y >= 0 && y < cap_h) {
                            static const int to_plane[4] = {3, 0, 1, 2};
                            cap[to_plane[slot]][(size_t)y * cap_w + head]++;
                        }
                        s.dots++;
                    }
            }
            i += (size_t)v;
            s.lines++;
            break;
        }
        default:
            s.unknown_escapes++;
            break;
        }
        continue;
    bad:
        s.errors++;
        break;
    }
    int used = page_top > max_y ? page_top : max_y;
    if (used < 1) used = 1;
    ensure_height(&cv, used);
    s.form_length = form_len;
    int rc = png_path ? write_png(png_path, &cv, used) : 0;
    free(cv.rgb);
    if (st) *st = s;
    return rc;
}
