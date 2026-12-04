#ifndef IW2_SIM_H
#define IW2_SIM_H
#include <stddef.h>
#include <stdint.h>

typedef struct {
    long dots, lines, pages, reverse_feeds, color_changes;
    long stray_bytes, unknown_escapes, overflow_lines, errors;
    int min_paper, form_length;
} iw2_sim_stats;

/* Render an ImageWriter II byte stream to a PNG (144 dpi). Returns 0 on success. */
int iw2_simulate(const uint8_t *data, size_t n, const char *png_path, iw2_sim_stats *st);

/*
 * As iw2_simulate, and also counts each dot into cap[plane][y * cap_w + x]
 * (planes Y, M, C, K; y in 1/144" from the start of the job). png_path may be NULL.
 */
int iw2_simulate_capture(const uint8_t *data, size_t n, const char *png_path, iw2_sim_stats *st,
                         uint8_t *cap[4], int cap_w, int cap_h);

#endif
