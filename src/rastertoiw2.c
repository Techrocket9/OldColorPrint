/*
 * rastertoiw2 - CUPS filter: CUPS raster (8-bit RGB or grey) to Apple
 * ImageWriter II colour bit-image data.
 *
 *   rastertoiw2 job user title copies options [file]
 *
 * PPD options (see ppd/ImageWriterIIColor.ppd):
 *   ColorModel   RGB | Gray
 *   Resolution   144x144dpi | 144x72dpi
 *   IWRibbon     Color | Black
 *   IWDither     Diffusion | ColorDiffusion | Bayer | Spiral | Spiral45 | Spiral30
 *   IWBlackGen   Off | Low | Normal | Max
 *   IWDirection  Uni | Bi
 *   IWBrightness Darker2 | Darker | Normal | Lighter | Lighter2
 *   IWSaturation Low | Normal | High
 */
#include "iw2.h"

#include <cups/cups.h>
#include <cups/ppd.h>
#include <cups/raster.h>
#include <fcntl.h>
#include <signal.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

static volatile int g_cancel = 0;

static void on_term(int sig)
{
    (void)sig;
    g_cancel = 1;
}

/* Look an option up in the job options, then the PPD's marked choice. */
static const char *opt(const char *name, int nopts, cups_option_t *opts, ppd_file_t *ppd)
{
    const char *v = cupsGetOption(name, nopts, opts);
    if (v)
        return v;
    if (ppd) {
        ppd_choice_t *c = ppdFindMarkedChoice(ppd, name);
        if (c)
            return c->choice;
    }
    return NULL;
}

static int is(const char *v, const char *s) { return v && !strcasecmp(v, s); }

static void read_options(iw2_options *o, int nopts, cups_option_t *opts, ppd_file_t *ppd)
{
    const char *v;
    if ((v = opt("IWRibbon", nopts, opts, ppd)) && is(v, "Black"))
        o->black_ribbon = 1;
    if ((v = opt("IWDither", nopts, opts, ppd))) {
        if (is(v, "ColorDiffusion")) o->dither = IW2_DITHER_MBVQ;
        else if (is(v, "Bayer")) o->dither = IW2_DITHER_BAYER;
        else if (is(v, "Spiral")) o->dither = IW2_DITHER_SPIRAL;
        else if (is(v, "Spiral45")) o->dither = IW2_DITHER_SPIRAL45;
        else if (is(v, "Spiral30")) o->dither = IW2_DITHER_SPIRAL30;
        else o->dither = IW2_DITHER_DIFFUSION;
    }
    if ((v = opt("IWBlackGen", nopts, opts, ppd))) {
        if (is(v, "Off")) o->black_gen = 0.0f;
        else if (is(v, "Low")) o->black_gen = 0.4f;
        else if (is(v, "Max")) o->black_gen = 1.0f;
        else o->black_gen = 0.8f;
    }
    if ((v = opt("IWDirection", nopts, opts, ppd)))
        o->bidirectional = is(v, "Bi");
    if ((v = opt("IWBrightness", nopts, opts, ppd))) {
        if (is(v, "Darker2")) o->brightness = -0.15f;
        else if (is(v, "Darker")) o->brightness = -0.075f;
        else if (is(v, "Lighter")) o->brightness = 0.075f;
        else if (is(v, "Lighter2")) o->brightness = 0.15f;
        else o->brightness = 0.0f;
    }
    if ((v = opt("IWSaturation", nopts, opts, ppd))) {
        if (is(v, "Low")) o->saturation = 0.8f;
        else if (is(v, "High")) o->saturation = 1.25f;
        else o->saturation = 1.0f;
    }
}

/* Streams raster rows, mapping device rows/columns to source pixels. */
typedef struct {
    cups_raster_t *ras;
    cups_page_header2_t *h;
    int channels;      /* 1 or 3 */
    int invert;        /* CUPS_CSPACE_K: 0 = white */
    unsigned src_row;  /* next row to be read from the raster */
    uint8_t *line;     /* one source line (cupsBytesPerLine) */
    int have_line;     /* line holds row src_row - 1 */
    int left_px;       /* source columns to skip */
    int top_px;        /* source rows to skip */
    double sx, sy;     /* source pixels per device pixel */
    int width;         /* device dots */
} source;

static int src_read_to(source *s, unsigned row)
{
    while (s->src_row <= row) {
        if (s->src_row >= s->h->cupsHeight) {
            /* past the bottom of the raster: white */
            memset(s->line, s->invert ? 0 : 255, s->h->cupsBytesPerLine);
            s->src_row++;
            s->have_line = 1;
            continue;
        }
        if (cupsRasterReadPixels(s->ras, s->line, s->h->cupsBytesPerLine) == 0)
            return -1;
        s->src_row++;
        s->have_line = 1;
    }
    return 0;
}

static int src_row(void *ctx, int y, uint8_t *buf)
{
    source *s = ctx;
    unsigned want = (unsigned)(s->top_px + (int)(y * s->sy));
    if (src_read_to(s, want))
        return -1;
    for (int x = 0; x < s->width; x++) {
        unsigned sxp = (unsigned)(s->left_px + (int)(x * s->sx));
        for (int c = 0; c < s->channels; c++) {
            uint8_t v = 255;
            if (sxp < s->h->cupsWidth)
                v = s->line[sxp * (unsigned)s->channels + (unsigned)c];
            buf[x * s->channels + c] = s->invert ? (uint8_t)(255 - v) : v;
        }
    }
    return 0;
}

static void drain_page(source *s)
{
    while (s->src_row < s->h->cupsHeight) {
        if (cupsRasterReadPixels(s->ras, s->line, s->h->cupsBytesPerLine) == 0)
            break;
        s->src_row++;
    }
}

int main(int argc, char **argv)
{
    if (argc < 6 || argc > 7) {
        fprintf(stderr, "Usage: %s job user title copies options [file]\n", argv[0]);
        return 1;
    }
    setbuf(stderr, NULL);

    int fd = 0;
    if (argc == 7 && (fd = open(argv[6], O_RDONLY)) < 0) {
        perror("ERROR: Unable to open raster file");
        return 1;
    }

    struct sigaction sa;
    memset(&sa, 0, sizeof sa);
    sa.sa_handler = on_term;
    sigaction(SIGTERM, &sa, NULL);

    cups_option_t *opts = NULL;
    int nopts = cupsParseOptions(argv[5], 0, &opts);
    ppd_file_t *ppd = NULL;
    const char *ppdpath = getenv("PPD");
    if (ppdpath && (ppd = ppdOpenFile(ppdpath)) != NULL) {
        ppdMarkDefaults(ppd);
        cupsMarkOptions(ppd, nopts, opts);
    }

    iw2_options base;
    iw2_options_default(&base);
    read_options(&base, nopts, opts, ppd);

    cups_raster_t *ras = cupsRasterOpen(fd, CUPS_RASTER_READ);
    cups_page_header2_t h;
    iw2_encoder enc;
    int enc_ready = 0;
    int page = 0;
    int last_form = -1;
    iw2_options cur = base;
    iw2_color *col = NULL;
    int status = 0;

    while (!g_cancel && cupsRasterReadHeader2(ras, &h)) {
        page++;
        fprintf(stderr, "INFO: Printing page %d\n", page);

        if (h.cupsBitsPerColor != 8) {
            fprintf(stderr, "ERROR: Unsupported raster: %u bits per colour\n", h.cupsBitsPerColor);
            status = 1;
            break;
        }
        int channels;
        int invert = 0;
        switch (h.cupsColorSpace) {
        case CUPS_CSPACE_RGB:
        case CUPS_CSPACE_SRGB:
        case CUPS_CSPACE_ADOBERGB:
            channels = 3;
            break;
        case CUPS_CSPACE_W:
        case CUPS_CSPACE_SW:
            channels = 1;
            break;
        case CUPS_CSPACE_K:
            channels = 1;
            invert = 1;
            break;
        default:
            fprintf(stderr, "ERROR: Unsupported colour space %d\n", h.cupsColorSpace);
            status = 1;
            goto done;
        }
        if (h.cupsBitsPerPixel != 8u * (unsigned)channels ||
            h.cupsColorOrder != CUPS_ORDER_CHUNKED) {
            fprintf(stderr, "ERROR: Unsupported raster layout\n");
            status = 1;
            break;
        }

        iw2_options o = base;
        if (channels == 1)
            o.color = 0;
        o.vres = h.HWResolution[1] >= 144 ? 144 : 72;
        if (o.black_ribbon)
            o.color = 0;

        /* Geometry, in points: 8" printable width centred on the sheet,
           1/2" top and bottom margins (MacPalette's PREC 3 layout). */
        double page_w = h.cupsPageSize[0] > 0 ? h.cupsPageSize[0] : h.PageSize[0];
        double page_h = h.cupsPageSize[1] > 0 ? h.cupsPageSize[1] : h.PageSize[1];
        double left_pt = (page_w - 576.0) / 2.0;
        if (left_pt < 0)
            left_pt = 0;
        double top_pt = 36.0;
        double img_h_pt = page_h - 72.0;

        /* Is the raster the whole sheet, or just the imageable area? */
        double full_w = page_w * h.HWResolution[0] / 72.0;
        int full_page = h.cupsWidth > full_w * 0.97;
        source s;
        memset(&s, 0, sizeof s);
        s.ras = ras;
        s.h = &h;
        s.channels = channels;
        s.invert = invert;
        s.line = malloc(h.cupsBytesPerLine);
        s.sx = h.HWResolution[0] / (double)IW2_DPI_X;
        s.sy = h.HWResolution[1] / (double)o.vres;
        if (full_page) {
            s.left_px = (int)(left_pt * h.HWResolution[0] / 72.0 + 0.5);
            s.top_px = (int)(top_pt * h.HWResolution[1] / 72.0 + 0.5);
        }
        double avail_w = (h.cupsWidth - s.left_px) / s.sx;
        s.width = avail_w < IW2_MAX_DOTS ? (int)avail_w : IW2_MAX_DOTS;
        if (s.width < 8) s.width = 8;
        int rows = (int)(img_h_pt * o.vres / 72.0);
        int avail_rows = (int)((h.cupsHeight - s.top_px) / s.sy);
        if (rows > avail_rows)
            rows = avail_rows;

        int form = (int)(page_h * 2 + 0.5); /* points -> 1/144" */

        if (!enc_ready || memcmp(&o, &cur, sizeof o) != 0 || enc.width != s.width) {
            if (enc_ready) {
                iw2_enc_free(&enc);
                enc_ready = 0;
            }
            iw2_color_free(col);
            col = iw2_color_new(&o, s.width);
            if (!col || iw2_enc_init(&enc, stdout, &o, s.width)) {
                fprintf(stderr, "ERROR: Out of memory\n");
                status = 1;
                free(s.line);
                break;
            }
            enc_ready = 1;
            cur = o;
            last_form = -1;
        }
        if (form != last_form) {
            iw2_enc_job_begin(&enc, form);
            last_form = form;
        }

        fprintf(stderr, "DEBUG: page %d: %ux%u @ %ux%u dpi, cs=%d, %s, %d dots x %d rows, %s\n",
                page, h.cupsWidth, h.cupsHeight, h.HWResolution[0], h.HWResolution[1],
                h.cupsColorSpace, full_page ? "full sheet" : "imageable area", s.width, rows,
                o.color ? "colour" : "grey");

        iw2_enc_page_begin(&enc, IW2_UNITS_PER_INCH / 2);
        int rc = iw2_print_page(&enc, col, rows, channels, src_row, &s, &g_cancel);
        iw2_enc_page_end(&enc);
        drain_page(&s);
        free(s.line);
        if (rc < 0) {
            fprintf(stderr, "ERROR: Raster data ended early on page %d\n", page);
            status = 1;
            break;
        }
        fprintf(stderr, "PAGE: %d 1\n", page);
    }
done:
    if (enc_ready) {
        iw2_enc_job_end(&enc);
        iw2_enc_free(&enc);
    }
    iw2_color_free(col);
    cupsRasterClose(ras);
    if (ppd)
        ppdClose(ppd);
    cupsFreeOptions(nopts, opts);
    if (fd)
        close(fd);
    if (page == 0)
        fprintf(stderr, "ERROR: No pages found\n");
    else if (!status)
        fprintf(stderr, "INFO: Ready to print\n");
    return status || page == 0;
}
