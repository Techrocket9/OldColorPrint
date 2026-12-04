# Halftoning methods worth trying

The driver currently offers two kinds of halftoning, both taken from
MacPalette II:

- **Error diffusion**: Jarvis-Judice-Ninke, run separately on each of the
  Y, M, C and K planes, serpentine.
- **Ordered dither**: MacPalette's 8×8 Bayer and spiral cells, with a
  per-plane offset.

The methods below are newer and likely to print better on this printer.
Each would be added as an extra *Dithering* choice, so the
MacPalette methods stay available for comparison. Plain error-diffusion
variants (Floyd-Steinberg, Stucki, Sierra) are left out because they are
not expected to beat JJN here.

## Status

**MBVQ colour diffusion is implemented** as the experimental *Color
Diffusion* choice (`IWDither=ColorDiffusion`, `iw2tool -d mbvq`). On the
simulator's test patches (`tools/compare_dither.py`) it lowers grain against
the current diffusion by about a tenth at a fine eye blur and about a quarter
at a coarser one. The gain is largest in mid and dark tones, where
independent diffusion leaves bare-paper specks next to black dots: dark grey
grain fell from 2.26 to 0.72 delta E. Pale colours barely changed, because at
those light levels the independent planes rarely overlap anyway.

It moves average colour by about 2 to 3 delta E in mid and dark tones and
gives dark greys a slightly warm cast on the simulator, because those are
built from black plus red, green and blue dots instead of overprints. The
simulator's colours are approximate, so check this on paper before
recalibrating. The separation still assumes random overlap, as noted under
"Notes for implementation". *Black Generation* has less effect in this mode,
because the black stripe is chosen wherever the colour is dark enough.

The rest of this page is still to do.

## What limits quality on this printer

- **Heavy dot gain.** One dot is about 1/60" across on a 1/144" grid. From
  MacPalette's own measurements, a single dot in an 8×8 cell darkens about
  6.9% of the cell, so it spreads over roughly 4.4 grid positions. 16 dots
  out of 64 already cover 69% of the paper.
- **Grain from overprints.** Four independent diffusions land on top of each
  other at random. In light and middle colours that puts dark overprints
  (blue, or cyan + magenta + yellow) next to bare paper, which is the main
  source of visible noise.
- **Isolated dots are fragile.** Ribbon wear, varying impact, and
  misregistration between the two interleaved passes all affect single
  dots more than clusters.
- **The 8×8 cells repeat 18 times per inch**, which shows as a regular
  texture.

MacPalette's full-coverage cells fire neighbouring dots in the same row, so
the 144 dpi graphics mode has no "no adjacent dots" rule to work around.

## Candidates, best value first

### Colour diffusion with minimum-brightness-variation quadruples (MBVQ)

Shaked, Arad, Fitzhugh and Sobel, "Color diffusion: error diffusion for
color halftones", SPIE Color Imaging IV, 1999, pp. 459-465. HP patent
US 5,991,438 (filed 1997). Summarised in Monga, Damera-Venkata and Evans'
[survey of error diffusion artefacts](https://users.ece.utexas.edu/~bevans/papers/2004/artifactReduction/jeiErrorDiffArtifactReduction.pdf),
section 3.2.2.

Instead of four independent planes, each pixel picks one of the 8 printable
colours (white, Y, M, C, R, G, B, black). The pixel's original colour selects
one of six groups of four colours (CMYW, MYGC, RGMY, KRGB, RGBM, CMGB), the
groups with the least brightness variation. The output is the member of that
group nearest to the colour plus the carried error, and the colour error is
spread with an ordinary filter.

- **Fixes:** dark overprints in light and middle tones. Expect smoother
  pastels, skin tones and skies.
- **Adapting it:** measure distance and error in a linear colour space using
  the measured colours of the 8 primaries from clut 127. Use the black ribbon
  stripe for the K vertex rather than a CMY overprint.
- **Cost:** about the same as the current diffusion. Works row by row.
- **Risk:** patterns that avoid overprinting show misregistration between
  colour passes more.
- **Confidence:** medium-high. This is the single most promising change.

### Error diffusion against a per-pixel dot-overlap model

Pappas and Neuhoff, "Printer models and error diffusion", IEEE Trans. Image
Processing 4(1), 1995. Pappas, Dong and Neuhoff, "Measurement of printer
parameters for model-based halftoning", J. Electronic Imaging 2(3), 1993.
Colour version: Pappas, "Model-based halftoning of color images", IEEE TIP
6(7), 1997.

The current dot-gain curve corrects the average darkness of one reference
pattern. With this much spread, the printed darkness of an area depends on
how its dots are arranged (checkerboard, runs or clumps). "Modified error
diffusion" computes each error against the *modelled* printed result,
including the extra darkening a new dot adds to neighbours that have already
been decided.

- **Fixes:** tone that shifts with texture, and mottle.
- **Adapting it:** fit a 3×3 neighbourhood model by least squares to the
  Bayer and spiral patch measurements already extracted from MacPalette.
  Fit 144 × 144 and 144 × 72 separately. It replaces the scalar dot-gain
  curve; don't apply both. It combines with MBVQ (Pappas 1997).
- **Cost:** about twice plain error diffusion. Needs the previous output row.
- **Risk:** the papers target laser printers. Whether it stays stable with
  dots this much bigger than the grid is untested.
- **Confidence:** medium-high for tone accuracy. The same fitted model would
  also make the simulator's previews more realistic.

### Variable-coefficient error diffusion

Ostromoukhov, "A simple and efficient error-diffusion algorithm", SIGGRAPH
2001 ([PDF](https://scis.uohyd.ac.in/~chakcs/CIP2018/SIGGRAPH01_varcoeffED.pdf)).
Zhou and Fang, "Improving mid-tone quality of variable-coefficient error
diffusion using threshold modulation", SIGGRAPH 2003.

Three filter weights that change with the input level, from a published
table, plus (in Zhou and Fang) a small random threshold change in the
mid-tones.

- **Fixes:** "worms", and the regular patches that a fixed filter like JJN
  produces near 1/4, 1/3, 1/2 and 3/4 coverage. Ostromoukhov notes that dot
  gain makes those patches much more visible in print.
- **Use:** as a drop-in for the current per-plane diffusion, and as the
  filter inside MBVQ.
- **Cost:** cheaper than JJN.
- **Confidence:** medium. The table was tuned for a display, not for dot gain.

### Blue-noise threshold mask with joint colour selection

Ulichney, "The void-and-cluster method for dither array generation", SPIE
1913, 1993. Morovič et al., "PARAWACS: color halftoning with a single
selector matrix", IS&T CIC24, 2016. Morovič et al., "HANS", CIC18 2010 and
IEEE TIP 21(2), 2012.

A new ordered-dither choice. For each pixel, work out how much area each of
the 8 printable colours should cover, stack those shares in a fixed order,
and let a single 64×64 or 128×128 blue-noise mask value pick which colour
that pixel gets.

- **Fixes:** the visible 8×8 repeat, and uncontrolled overlap between inks
  in the ordered modes.
- **Benefits:** deterministic, with no worms or start-up delay, and because
  the patterns are fixed, each level can be calibrated by measurement the
  way MacPalette did for its cells.
- **Cost:** one table lookup per pixel. The mask is generated once, offline.
- **Risk:** HP may hold current patents on HANS and PARAWACS
  (for example US 8,213,055). Not checked.
- **Confidence:** medium-high against the current ordered modes.

### Green-noise (clustered) error diffusion

Levien, "Output dependent feedback in error diffusion halftoning", IS&T 46th
Annual Conference, 1993. Lau, Arce and Gallagher, "Green-noise digital
halftoning", Proc. IEEE 86(12), 1998, and the colour version in IEEE TIP
9(5), 2000.

Adds a filtered copy of the pixels already printed to the threshold
decision, controlled by a gain G. G = 0 is ordinary error diffusion; larger
G makes small random clusters. The colour version can also discourage or
encourage two inks landing on the same spot.

- **Fixes:** isolated dots, which this printer reproduces least reliably.
- **Cost:** under twice plain error diffusion.
- **Risk:** clusters make the grain coarser at only 144 dpi. Offer G as a
  "coarseness" setting rather than a fixed choice.
- **Confidence:** medium.

A green-noise *mask* (Lau, Arce and Gallagher, JOSA A 16(7), 1999) is the
ordered-dither equivalent and a candidate replacement for the spiral cells.

### Even-toned screening for highlights and shadows

Levien, [Even-Toned Screening](https://levien.com/artofcode/eventone/),
US 5,917,614 (granted 1999). Gutenprint ships it as EvenTone. Its sample
code is GPL, so reuse the idea, not the code, unless the licence suits.

Spaces light-tone dots evenly instead of letting them clump or form worms,
and removes the delayed start of dots at edges.

- **Why here:** a single dot already darkens about 7% of an 8×8 cell, so
  light tones are made of sparse single dots and their spacing is what you
  see.
- **Cost:** within twice Floyd-Steinberg, and it can be applied to light and
  dark tones only.
- **Confidence:** medium-high for smooth light tones; little effect in the
  middle.

### Hierarchical colour error diffusion

He, "Hierarchical error diffusion", IEEE TIP 18(7), 2009. Xerox patents
including US 7,952,764, probably still in force.

Decides how many dots and how much overlap first, places them with a single
blue-noise diffusion, then assigns colours. It works directly in the
C, M, Y, K, R, G, B dot domain that matches this printer.

- **Confidence:** medium-high on paper, but more work than MBVQ and a
  possible patent problem. A later upgrade to MBVQ.

### Colour direct binary search (slow, best)

Agar and Allebach, "Model-based color halftoning using direct binary
search", IEEE TIP 14(12), 2005.

Repeatedly flips and swaps dots to minimise the visible difference between
the original and the *modelled* print. It is the usual quality reference.

- **Cost:** estimated at seconds to tens of seconds per page with bands
  processed in parallel. Needs the dot-overlap model above and a model of
  human vision.
- **Risk:** the most work and the most to get wrong.
- **Confidence:** high quality if done well. Only worth it once the
  dot-overlap model has been checked against real prints.

## Suggested order

1. **MBVQ with Ostromoukhov's weights**, as a new "Colour diffusion" choice,
   and the **blue-noise selector mask** as a new ordered choice. These are
   cheap and likely give the biggest visible gain.
2. **Fit the dot-overlap model** from the existing patch data. Use it in the
   MBVQ error calculation, and in the simulator so previews show dot gain.
3. **A clustering control** (green noise) as an experimental option.
4. **Direct binary search** as a slow "best" mode, last.

Compare candidates by rendering them through the fitted printer model before
spending ribbon and paper.

## Notes for implementation

- MBVQ, the selector mask and hierarchical diffusion deliberately avoid
  overprints in light colours. The current colour separation assumes the
  four inks overlap at random, so those methods need the separation reworked
  to produce coverage of the 8 printable colours directly. Otherwise
  colours will shift.
- At 144 × 72 dpi the pixels are twice as tall as they are wide. Filters,
  masks and printer models need a 2:1 version.
- Everything here except direct binary search works row by row, so it fits
  the current band pipeline. All four planes of a band are decided before
  the Y, M, C and K passes are sent.

## Open questions

- HP Labs report numbers for the Shaked et al. work.
- Patent status of anything filed after about 2005.
