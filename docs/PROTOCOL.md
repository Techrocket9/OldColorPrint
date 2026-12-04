# ImageWriter II colour protocol, as used by MacPalette II 2.5

Recovered from Microspot's *MacPalette II* v2.5 (Dec 1994), a Chooser driver
for the Apple ImageWriter II. The archive `MacPalette-II.sit` holds a fat
driver: a 68k resource fork (`PDEF` 1/4/5/7, `PACK -4096`, `DRVR -8192 .xPrint`)
plus a PowerPC code fragment (data fork, `Joy!peffpwpc`) with the hot loops.

Tools used (all in `tools/`):

| tool | purpose |
|---|---|
| `rsrcdump.py` | parses the AppleDouble resource fork and lists/dumps resources |
| `dis68k.py`, `range.py` | capstone-based 68k disassembly and address-range viewing |
| `extract_tables.py` | turns the colour/dither resources into `src/mp2_tables.h` |

Addresses below are offsets into the dumped resources (e.g. `PDEF 5 +0x4470`).

Confidence labels:

- **confirmed**: read directly from the code or data.
- **believed**: matches the published ImageWriter II command set, but the code
  doesn't prove it.
- **unknown**: the bytes are reproduced as-is and the meaning isn't confirmed.

---

## Serial link

`PDEF 5 +0x4170` opens the port and `+0x4470` calls it with the configuration
long `0xCC0A0000`.

| item | value | source |
|---|---|---|
| port | `.BIn`/`.BOut` (printer port), or `.AIn`/`.AOut` (modem port), chosen by `SPConfig` | confirmed |
| `SerReset` config | `0xCC0A` = `stop20 + data8 + noParity + baud9600` | confirmed |
| framing | **9600 baud, 8 data bits, no parity, 2 stop bits** | confirmed |
| `SerHShake` | `fXOn=FF fCTS=FF xOn=0x11 xOff=0x13 errs=0 evts=0 fInX=0 fDTR=FF` | confirmed |

The driver turns on **both** CTS hardware handshake (the printer's DTR "ready"
line goes to the Mac's HSKi) **and** XON/XOFF output flow control. The modern
bridge in this repo does the same: RTS/CTS on, with optional IXON.

## Job initialisation (`PDEF 5 +0x4470`)

Sent once at the start of a job, in this order:

| bytes | meaning | confidence |
|---|---|---|
| `ESC c` | software reset to power-on defaults | confirmed byte / believed meaning |
| `ESC <` or `ESC >` | `<` bidirectional, `>` unidirectional (Option key held at Print forces `>`) | confirmed (`$13D` bit 4) |
| `ESC p` | pica proportional pitch, which gives **144 dpi** horizontal bit-image density | confirmed byte; the 144 dpi follows from the 1152-dot (8") line limit used by `ESC F` |
| `ESC 0` | unknown, sent verbatim | unknown |
| `ESC l 1` | CR/LF handling control (no automatic CR insertion) | believed |
| `ESC F 0000` | place the print head at dot column 0 | confirmed |
| `ESC Z 0x20 0x00` | clear software switch 1-6 | confirmed byte / believed meaning |
| `ESC O` | turn off paper-out detection, so it can print to the bottom of a sheet | believed |
| `ESC Z 0x00 0x20` | clear software switch 2-6 (auto-LF after CR off) | confirmed byte / believed meaning |
| `ESC H nnnn` | form length in 1/144", 4 ASCII digits | confirmed |

The form length is the imageable height plus 72 + 72 (½" top and ½" bottom
margins). When *No gaps between pages* is on (`$101` bit 4), it is the
imageable height alone.

## Vertical motion (`PDEF 5 +0x484C`)

All movement is in **1/144 inch** units. The driver keeps a *requested* line
(`$23E`) and an *actual* line (`$23C`), and only moves the paper when a band
has ink to print, so blank areas cost no motion commands.

- Forward, n ≤ 72: `ESC T nn` (2 ASCII digits, line pitch n/144"), then `ESC f`
  (forward line-feed mode), `CR`, `LF`.
- Forward, n > 72: repeated in steps of 72.
- **Reverse, −72 ≤ n < 0:** `ESC T (20+|n|)` `ESC r CR LF`, then `ESC T 20`
  `ESC f CR LF`. The driver overshoots by 20/144" in reverse and comes back
  forward, which takes up the gear backlash so that reverse moves land
  accurately. This is how it gets sub-dot vertical registration between colour
  passes.
- Reverse, n < −72: `ESC T 72 ESC r CR LF` in a loop.

**Page start** (`+0x4BA8`, colour only): `ESC T 01 ESC r CR LF ESC f CR LF`,
a 1/144" reverse-then-forward wiggle to preload the backlash. A ½" top margin
follows unless no-gaps is on.

## Colour selection (`PDEF 5 +0x4AEA`)

`ESC K n` selects the ribbon stripe. Internally the driver numbers its planes
differently from the printer:

| internal plane | `ESC K` | ink | plane buffer |
|---|---|---|---|
| 0 | `ESC K 0` | Black | `$234` |
| 1 | `ESC K 1` | Yellow | `$228` |
| 3 | `ESC K 2` | Magenta (the manual calls it "red") | `$22C` |
| 2 | `ESC K 3` | Cyan (the manual calls it "blue") | `$230` |

The ImageWriter can also overprint in firmware with `ESC K 4/5/6` (orange,
green, purple). MacPalette doesn't use these. It always builds secondary
colours itself from separate Y, M and C passes.

## Bit-image lines (`PDEF 5 +0x4ED2`, `+0x4D24`, `+0x4E18`)

One graphics line is one pass of the 8 vertical pins, which are 1/72" apart.

```
ESC F nnnn      ; head to dot column nnnn (first non-blank column), 4 ASCII digits
ESC G nnnn      ; nnnn bit-image bytes follow (4 ASCII digits)
<nnnn bytes>    ; one byte per 1/144" column; bit 0 (LSB) = TOP pin, bit 7 = bottom pin
CR
```

- Leading and trailing blank columns are trimmed. `ESC F` skips the leading
  blank columns and the byte count stops at the last non-blank column.
- `ESC F` positions are taken modulo 1152 (8" at 144 dpi).
- MacPalette doesn't use `ESC V` (repeat) compression.

## Band structure: 144 × 144 dpi colour (`PDEF 5 +0x50F2`)

Each band is 16 raster rows at 144 dpi, which is 16/144" of paper. The 8 pins
cover rows 0, 2, 4 … 14 in one pass and rows 1, 3 … 15 after a 1/144" feed.
Colours are printed lightest first, so the dark inks don't dirty the yellow
stripe. The paper zig-zags forward and back by one dot:

| step | colour | rows | feed after |
|---|---|---|---|
| 1 | `ESC K 1` Yellow | even | +1 |
| 2 | Yellow | odd | −1 (reverse with backlash compensation) |
| 3 | `ESC K 2` Magenta | even | +1 |
| 4 | Magenta | odd | −1 |
| 5 | `ESC K 3` Cyan | even | +1 |
| 6 | Cyan | odd | −1 |
| 7 | `ESC K 0` Black | even | +1 |
| 8 | Black | odd | +15, to the next band |

A plane that is empty in a band costs nothing, because paper motion is deferred until a band has ink (see "Vertical motion").

Other modes:

- **Black ribbon** (`$13E == 0x15`): even rows, +1, odd rows, +15. No `ESC K`.
- **Single colour** (`$107 == 1`): the same two passes after one `ESC K`, for
  the stripe chosen in `$1F8`.
- **Landscape**: `+0x5596` is the same algorithm reading a rotated bitmap.

## Colour imaging

### Ribbon gamut: `clut 127`

These are the measured colours of each overprint, used for "best match":

| idx | inks | R G B (16-bit) |
|---|---|---|
| 0 | K (black stripe) | 0000 0000 0000 |
| 1 | Y | F0FF F0FB 0001 |
| 2 | M | FFFF 0073 B403 |
| 3 | Y+M (red) | CFFF 0001 0001 |
| 4 | C | 0001 8199 BFFF |
| 5 | Y+C (green) | 0001 7FFF 0000 |
| 6 | M+C (blue) | 1A94 0282 9FFF |
| 7 | paper | FFFF FFFF FFFF |

The index is `Y | M<<1 | C<<2`, except that 0 and 7 are swapped, so 0 is the
black stripe and 7 is bare paper. The hints file confirms the "8 colours".

### Halftone cells: `TABL`

The Print dialog's *Dithering* menu offers Bayer, Spiral, 45° Spiral and
30° Spiral. *Palette* (Full / Medium / Small) picks the cell size.

`PDEF 1 +0x44C6` loads `TABL (base + n + 1)` for n = 0…7, where
`base = -8160 + 10*type`. Each `TABL` is an n×n cell stored as (n²+1)
8×8-bit patterns, one per level from 0 to n² dots set. When the landscape bit
is set, the patterns are transposed on load.

### Dot gain: `Cvg# -8192`

There are four curves, one for each dither type (`key = type+1`). Each has
65 entries giving the measured reflectance of paper (in 1/100 %, so
10000 = white) with k of 64 dots set in the 8×8 cell. `PDEF 1 +0x4664` loads
the curve for the active type and subsamples it to the active cell size.
Dot gain on cloth ribbon is large. For example, with Bayer, 1 dot in 64
(nominally 1.6 % ink) already measures 6.9 % ink, 16 dots (25 %) measure
69 %, and half the dots (32 of 64) measure 89 %.

### Error diffusion ("Diffuse bitmaps")

This is implemented in the PPC fragment `ErrDiffInnerLoops` (fragment offset
0x14EC onward).

- It is a pull-style 5×3 kernel. It sums the weighted errors of 2 pixels to
  the left on the current row and 5 pixels on each of the 2 rows above, then
  multiplies by `0x555` and shifts right 16, which divides by 48. That is the
  **Jarvis-Judice-Ninke** kernel:

  ```
          .  X  7  5
    3  5  7  5  3
    1  3  5  3  1      (÷48)
  ```

- It runs on 16-bit intensities per plane and thresholds at `0x7FFF`. The
  printed level (0 or `0xFFFF`) is subtracted to give the propagated error.
- In MacPalette it applies to colour/grey **bitmaps** only. Vector objects
  still get the halftone cells.

### Other resources

- `prof -8192`: a ColorSync-1 printer profile carrying a 65-point tone curve.
- `CAdj -8064/-8063`: 18 words of hue-sextant colour adjustment. The 68k code
  at `PDEF 1 +0x155xx` works in 0x2AAA = 1/6-turn hue units. The modern driver
  doesn't use it.

### Paper geometry: `PREC 3`, in 1/120"

| paper | imageable area (1/120") | inches |
|---|---|---|
| US Letter | 1320 × 960 | 11 × 8 |
| A4 Letter | 1400 × 960 | 11.67 × 8 |
| US Legal | 1680 × 960 | 14 × 8 |
| International Fanfold | 1440 × 960 | 12 × 8 |

The printable width is always **8 inches**, which is 1152 dots at 144 dpi.
