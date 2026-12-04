#!/usr/bin/env python3
"""Compare halftoning methods on flat colour patches, without a printer.

Makes a page of flat patches, runs it through build/iw2tool with each
--dither method, renders the printer stream with the simulator, then
measures each patch as an eye at reading distance would see it:

  grain  RMS deviation in CIELAB (delta E) after a Gaussian blur that stands
         in for the eye's blur at ~30 cm. Lower is smoother.
  shift  delta E between the patch's average colour and the same patch
         printed with the reference method (diffusion), i.e. how much the
         method changes the colour rather than the texture.

The simulator's dot model is approximate, so treat the numbers as relative.

    .venv/bin/python tools/compare_dither.py [methods...]

Needs numpy and Pillow.
"""
import os
import subprocess
import sys

import numpy as np
from PIL import Image

PATCHES = [
    ("pale yellow", (255, 245, 190)), ("pale pink", (250, 210, 215)),
    ("light blue", (190, 215, 240)), ("pale green", (205, 235, 200)),
    ("skin light", (240, 205, 180)), ("skin mid", (205, 150, 120)),
    ("sky", (120, 170, 220)), ("lavender", (190, 170, 220)),
    ("light grey", (200, 200, 200)), ("mid grey", (128, 128, 128)),
    ("orange", (240, 150, 60)), ("teal", (60, 150, 150)),
    ("olive", (130, 130, 60)), ("brick", (160, 70, 60)),
    ("navy", (40, 50, 110)), ("dark grey", (60, 60, 60)),
]
COLS, PW, PH, GAP = 4, 258, 160, 24  # 1152 px wide: no scaling in iw2tool
OUT = "out/compare"


def make_page(path):
    rows = (len(PATCHES) + COLS - 1) // COLS
    w = COLS * (PW + GAP) + GAP
    h = rows * (PH + GAP) + GAP
    img = Image.new("RGB", (w, h), (255, 255, 255))
    boxes = []
    for i, (_, rgb) in enumerate(PATCHES):
        x0 = GAP + (i % COLS) * (PW + GAP)
        y0 = GAP + (i // COLS) * (PH + GAP)
        img.paste(rgb, (x0, y0, x0 + PW, y0 + PH))
        boxes.append((x0, y0))
    img.save(path, dpi=(144, 144))
    return boxes


def srgb_to_lab(a):
    a = a / 255.0
    lin = np.where(a <= 0.04045, a / 12.92, ((a + 0.055) / 1.055) ** 2.4)
    m = np.array([[0.4124, 0.3576, 0.1805], [0.2126, 0.7152, 0.0722], [0.0193, 0.1192, 0.9505]])
    xyz = lin @ m.T / np.array([0.9505, 1.0, 1.089])
    f = np.where(xyz > 0.008856, np.cbrt(xyz), 7.787 * xyz + 16 / 116)
    L = 116 * f[..., 1] - 16
    A = 500 * (f[..., 0] - f[..., 1])
    B = 200 * (f[..., 1] - f[..., 2])
    return np.stack([L, A, B], -1)


def blur(a, sigma):
    r = int(3 * sigma + 0.5)
    k = np.exp(-0.5 * (np.arange(-r, r + 1) / sigma) ** 2)
    k /= k.sum()
    out = a.astype(np.float64)
    for axis in (0, 1):
        out = np.apply_along_axis(lambda v: np.convolve(v, k, mode="same"), axis, out)
    return out


def measure(png, boxes, sigma):
    img = np.asarray(Image.open(png).convert("RGB"), dtype=np.float64)
    # the simulator's page starts at the top margin; find the first inked row
    ink = np.where(img.min(axis=(1, 2)) < 250)[0]
    top = ink[0] - GAP if len(ink) else 0
    lab = srgb_to_lab(blur(img, sigma))
    res = []
    m = 3 * int(sigma + 1) + 4
    for (x0, y0) in boxes:
        p = lab[top + y0 + m: top + y0 + PH - m, x0 + m: x0 + PW - m].reshape(-1, 3)
        mean = p.mean(0)
        grain = np.sqrt(((p - mean) ** 2).sum(1).mean())
        res.append((mean, grain))
    return res


def main():
    methods = sys.argv[1:] or ["diffusion", "mbvq"]
    os.makedirs(OUT, exist_ok=True)
    src = os.path.join(OUT, "patches.png")
    boxes = make_page(src)
    results = {}
    for d in methods:
        stream = os.path.join(OUT, f"patches-{d}.iw2")
        prev = os.path.join(OUT, f"patches-{d}.png")
        subprocess.run(["./build/iw2tool", "-d", d, src, "-o", stream, "-s", prev],
                       check=True, stdout=subprocess.DEVNULL)
        results[d] = {s: measure(prev, boxes, s) for s in (1.5, 3.0)}

    ref = methods[0]
    for sigma in (1.5, 3.0):
        print(f"\neye blur sigma {sigma} px (1 px = 1/144\")")
        hdr = f"{'patch':<12}" + "".join(f"{d + ' grain':>16}" for d in methods)
        hdr += "".join(f"{d + ' shift':>14}" for d in methods[1:])
        print(hdr)
        tot = {d: 0.0 for d in methods}
        for i, (name, _) in enumerate(PATCHES):
            line = f"{name:<12}"
            for d in methods:
                g = results[d][sigma][i][1]
                tot[d] += g
                line += f"{g:16.2f}"
            for d in methods[1:]:
                sh = np.linalg.norm(results[d][3.0][i][0] - results[ref][3.0][i][0])
                line += f"{sh:14.2f}"
            print(line)
        print(f"{'mean':<12}" + "".join(f"{tot[d] / len(PATCHES):16.2f}" for d in methods))


if __name__ == "__main__":
    main()
