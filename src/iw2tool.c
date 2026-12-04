/*
 * iw2tool - convert images to ImageWriter II colour data without CUPS, and
 * simulate ImageWriter streams.
 *
 *   iw2tool [options] image.(png|jpg|tiff|pdf...) -o out.iw2 [-s preview.png]
 *   iw2tool --simulate in.iw2 preview.png
 *
 * Options:
 *   -g            greyscale (black only)
 *   -b            black ribbon fitted (implies -g, no ESC K)
 *   -d METHOD     diffusion | mbvq | bayer | spiral | spiral45 | spiral30
 *   -r 144|72     vertical resolution (default 144)
 *   -k GCR        black generation 0..1 (default 0.8)
 *   -B            bidirectional printing
 *   -p letter|a4|legal|fanfold   paper (default letter)
 */
#include "iw2.h"
#include "iw2_sim.h"

#include <ApplicationServices/ApplicationServices.h>
#include <ImageIO/ImageIO.h>
#include <getopt.h>
#include <stdlib.h>
#include <string.h>

typedef struct {
    const char *name;
    double w_in, h_in;
} paper;

static const paper kPapers[] = {
    {"letter", 8.5, 11.0},
    {"a4", 8.27, 11.69},
    {"legal", 8.5, 14.0},
    {"fanfold", 8.27, 12.0},
};

typedef struct {
    uint8_t *rgba;
    int w, h;
} raster;

static int load_image(const char *path, int max_w, int max_h, int vres, raster *out)
{
    CFStringRef s = CFStringCreateWithCString(NULL, path, kCFStringEncodingUTF8);
    CFURLRef url = CFURLCreateWithFileSystemPath(NULL, s, kCFURLPOSIXPathStyle, false);
    CFRelease(s);
    CGImageSourceRef src = CGImageSourceCreateWithURL(url, NULL);
    CFRelease(url);
    if (!src)
        return -1;
    CGImageRef img = CGImageSourceCreateImageAtIndex(src, 0, NULL);
    CFRelease(src);
    if (!img)
        return -1;

    /* Fit into the imageable area, keeping the aspect ratio. Device pixels
       are 1/144" wide and 1/vres" tall. */
    double iw = (double)CGImageGetWidth(img), ih = (double)CGImageGetHeight(img);
    double sx = max_w / iw;
    double sy_in = (max_h / (double)vres) / (ih / IW2_DPI_X); /* inches */
    double scale = sx < sy_in ? sx : sy_in;
    int w = (int)(iw * scale + 0.5);
    int h = (int)(ih * scale * vres / IW2_DPI_X + 0.5);
    if (w < 1) w = 1;
    if (h < 1) h = 1;

    out->w = w;
    out->h = h;
    out->rgba = calloc((size_t)w * h, 4);
    CGColorSpaceRef cs = CGColorSpaceCreateWithName(kCGColorSpaceSRGB);
    CGContextRef ctx = CGBitmapContextCreate(out->rgba, (size_t)w, (size_t)h, 8, (size_t)w * 4, cs,
                                             kCGImageAlphaPremultipliedLast);
    CGColorSpaceRelease(cs);
    CGContextSetRGBFillColor(ctx, 1, 1, 1, 1);
    CGContextFillRect(ctx, CGRectMake(0, 0, w, h));
    CGContextSetInterpolationQuality(ctx, kCGInterpolationHigh);
    CGContextDrawImage(ctx, CGRectMake(0, 0, w, h), img);
    CGContextRelease(ctx);
    CGImageRelease(img);
    return 0;
}

typedef struct {
    raster *r;
    int width;
} rowctx;

static int get_row(void *vctx, int y, uint8_t *buf)
{
    rowctx *c = vctx;
    for (int x = 0; x < c->width; x++) {
        uint8_t *d = buf + x * 3;
        if (y < c->r->h && x < c->r->w) {
            const uint8_t *s = c->r->rgba + ((size_t)y * c->r->w + x) * 4;
            d[0] = s[0]; d[1] = s[1]; d[2] = s[2];
        } else {
            d[0] = d[1] = d[2] = 255;
        }
    }
    return 0;
}

static int simulate_file(const char *in, const char *png)
{
    FILE *f = fopen(in, "rb");
    if (!f) { perror(in); return 1; }
    fseek(f, 0, SEEK_END);
    long n = ftell(f);
    fseek(f, 0, SEEK_SET);
    uint8_t *d = malloc((size_t)n);
    if (fread(d, 1, (size_t)n, f) != (size_t)n) { fclose(f); free(d); return 1; }
    fclose(f);
    iw2_sim_stats st;
    int rc = iw2_simulate(d, (size_t)n, png, &st);
    free(d);
    printf("simulated %ld bytes: %ld pages, %ld lines, %ld dots, %ld ESC K, %ld reverse feeds\n",
           n, st.pages, st.lines, st.dots, st.color_changes, st.reverse_feeds);
    if (st.errors || st.unknown_escapes || st.stray_bytes || st.overflow_lines)
        printf("WARNING: %ld errors, %ld unknown ESC, %ld stray bytes, %ld overflow lines\n",
               st.errors, st.unknown_escapes, st.stray_bytes, st.overflow_lines);
    return rc || st.errors ? 1 : 0;
}

static void usage(void)
{
    fprintf(stderr,
            "usage: iw2tool [-g] [-b] [-d diffusion|mbvq|bayer|spiral|spiral45|spiral30]\n"
            "               [-r 144|72] [-k gcr] [-B] [-p letter|a4|legal|fanfold]\n"
            "               image -o out.iw2 [-s preview.png]\n"
            "       iw2tool --simulate in.iw2 preview.png\n");
    exit(2);
}

int main(int argc, char **argv)
{
    if (argc == 4 && !strcmp(argv[1], "--simulate"))
        return simulate_file(argv[2], argv[3]);

    iw2_options o;
    iw2_options_default(&o);
    const char *outpath = NULL, *simpath = NULL;
    const paper *pp = &kPapers[0];
    const char *input = NULL;
    int ch;
    for (;;) {
        ch = getopt(argc, argv, "gbd:r:k:Bp:o:s:");
        if (ch == -1) { /* BSD getopt stops at the first operand */
            if (optind >= argc)
                break;
            if (input)
                usage();
            input = argv[optind++];
            continue;
        }
        switch (ch) {
        case 'g': o.color = 0; break;
        case 'b': o.black_ribbon = 1; o.color = 0; break;
        case 'd':
            if (!strcmp(optarg, "diffusion")) o.dither = IW2_DITHER_DIFFUSION;
            else if (!strcmp(optarg, "mbvq")) o.dither = IW2_DITHER_MBVQ;
            else if (!strcmp(optarg, "bayer")) o.dither = IW2_DITHER_BAYER;
            else if (!strcmp(optarg, "spiral")) o.dither = IW2_DITHER_SPIRAL;
            else if (!strcmp(optarg, "spiral45")) o.dither = IW2_DITHER_SPIRAL45;
            else if (!strcmp(optarg, "spiral30")) o.dither = IW2_DITHER_SPIRAL30;
            else usage();
            break;
        case 'r': o.vres = atoi(optarg) == 72 ? 72 : 144; break;
        case 'k': o.black_gen = (float)atof(optarg); break;
        case 'B': o.bidirectional = 1; break;
        case 'p': {
            pp = NULL;
            for (size_t i = 0; i < sizeof kPapers / sizeof kPapers[0]; i++)
                if (!strcmp(optarg, kPapers[i].name)) pp = &kPapers[i];
            if (!pp) usage();
            break;
        }
        case 'o': outpath = optarg; break;
        case 's': simpath = optarg; break;
        default: usage();
        }
    }
    if (!input || !outpath)
        usage();

    /* Same geometry as the PPD: 8" wide, 1/2" top and bottom margins. */
    int width = IW2_MAX_DOTS;
    int form_len = (int)(pp->h_in * IW2_UNITS_PER_INCH + 0.5);
    int rows = (int)((pp->h_in - 1.0) * o.vres + 0.5);

    raster img;
    if (load_image(input, width, rows, o.vres, &img)) {
        fprintf(stderr, "iw2tool: cannot read image %s\n", input);
        return 1;
    }

    FILE *out = !strcmp(outpath, "-") ? stdout : fopen(outpath, "wb");
    if (!out) { perror(outpath); return 1; }

    iw2_encoder enc;
    iw2_color *col = iw2_color_new(&o, width);
    if (!col || iw2_enc_init(&enc, out, &o, width)) {
        fprintf(stderr, "iw2tool: out of memory\n");
        return 1;
    }
    iw2_enc_job_begin(&enc, form_len);
    iw2_enc_page_begin(&enc, IW2_UNITS_PER_INCH / 2);
    rowctx rc = {&img, width};
    int used_rows = img.h < rows ? img.h : rows;
    iw2_print_page(&enc, col, used_rows, 3, get_row, &rc, NULL);
    iw2_enc_page_end(&enc);
    iw2_enc_job_end(&enc);
    long bytes = enc.bytes;
    iw2_enc_free(&enc);
    iw2_color_free(col);
    free(img.rgba);
    if (out != stdout)
        fclose(out);
    fprintf(stderr, "iw2tool: wrote %ld bytes (%dx%d dots)\n", bytes, img.w, used_rows);

    if (simpath && out != stdout)
        return simulate_file(outpath, simpath);
    return 0;
}
