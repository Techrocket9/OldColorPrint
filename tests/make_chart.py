#!/usr/bin/env python3
"""Write a colour test chart PNG (pure Python, no dependencies).

Rows: primary/secondary patches, a hue sweep at three lightness levels,
a grey ramp, and a smooth 2-D gradient. 1152x1296 px = 8x9" at 144 dpi.
"""
import colorsys, struct, sys, zlib

W, H = 1152, 1296
img = bytearray(W * H * 3)

def put(x, y, rgb):
    i = (y * W + x) * 3
    img[i:i+3] = bytes(rgb)

def rect(x0, y0, x1, y1, rgb):
    for y in range(y0, y1):
        for x in range(x0, x1):
            put(x, y, rgb)

for i in range(len(img)): img[i] = 255
patches = [(255,255,255),(255,255,0),(255,0,255),(0,255,255),(255,0,0),(0,255,0),(0,0,255),(0,0,0)]
pw = W // len(patches)
for i, c in enumerate(patches):
    rect(i*pw+4, 4, (i+1)*pw-4, 200, c)
for band, (l, s) in enumerate([(0.75, 1.0), (0.5, 1.0), (0.3, 0.8)]):
    y0 = 220 + band * 130
    for x in range(W):
        r, g, b = colorsys.hls_to_rgb(x / W, l, s)
        c = (int(r*255), int(g*255), int(b*255))
        for y in range(y0, y0 + 120):
            put(x, y, c)
for x in range(W):
    v = int(255 * x / (W - 1))
    for y in range(620, 740):
        put(x, y, (v, v, v))
for y in range(760, H):
    t = (y - 760) / (H - 761)
    for x in range(W):
        u = x / (W - 1)
        put(x, y, (int(255*u), int(255*t), int(255*(1-u)*(1-t)*0.9 + 25)))

raw = b''.join(b'\x00' + bytes(img[y*W*3:(y+1)*W*3]) for y in range(H))
def chunk(t, d):
    return struct.pack('>I', len(d)) + t + d + struct.pack('>I', zlib.crc32(t + d) & 0xffffffff)
png = b'\x89PNG\r\n\x1a\n' + chunk(b'IHDR', struct.pack('>IIBBBBB', W, H, 8, 2, 0, 0, 0)) \
    + chunk(b'IDAT', zlib.compress(raw, 6)) + chunk(b'IEND', b'')
open(sys.argv[1], 'wb').write(png)
