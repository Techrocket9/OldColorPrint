# ImageWriter II colour driver for modern macOS

This is a full-colour CUPS driver for the **Apple ImageWriter II with the
four-colour (yellow / magenta / cyan / black) ribbon**. It connects through a
USB serial adapter such as the **StarTech 1P6FFC-USB-C-SERIAL**.

The printer protocol and the colour data were recovered from Microspot's
1994 **MacPalette II** driver. [docs/PROTOCOL.md](docs/PROTOCOL.md) has the
details: the exact escape sequences, the colour pass order, the
backlash-compensated paper motion, and the dither cells and dot-gain curves.

```
 any app ──► macOS print system (CUPS)
               │  cgpdftoraster: PDF → 144 dpi RGB raster   (driven by ppd/ImageWriterIIColor.ppd)
               ▼
             rastertoiw2  (this repo)
               │  colour separation → Y/M/C/K → halftone → ImageWriter II escape codes
               ▼
             socket://127.0.0.1:9101   (CUPS built-in backend)
               ▼
             launchd ──► iw2serial (this repo, started per job)
               │  9600 baud 8N2, CTS + XON/XOFF
               ▼
             StarTech USB-C ⇄ RS-232 (FTDI, /dev/cu.usbserial-*)  ──► ImageWriter II
```

The serial hop goes through a small launchd service because SIP stops
third-party CUPS backends from being installed on current macOS. The CUPS
queue uses Apple's own `socket` backend aimed at localhost. launchd starts
`iw2serial` for each job and returns it to idle when the job ends.

## What it does

| | |
|---|---|
| Resolution | 144 × 144 dpi (two interleaved passes per colour, as MacPalette did) or 144 × 72 dpi |
| Colour | Y → M → C → K, lightest first so dark ink doesn't dirty the yellow stripe |
| Separation | Inverts a Neugebauer model built from MacPalette's measured ribbon colours, with grey-component replacement |
| Dot gain | Compensated using MacPalette's measured reflectance-vs-dots curves |
| Halftoning | Jarvis-Judice-Ninke error diffusion (MacPalette's "Diffuse bitmaps", made serpentine), or MacPalette's own 8×8 Bayer / Spiral / 45° / 30° cells |
| Paper | US Letter, A4, US Legal, 8.5×12 and 8.27×12 fanfold. The printable area is 8" wide with ½" top and bottom margins |
| Ribbon | Colour, or Black only (then no colour commands are sent) |

## Hardware

### Adapter

The StarTech **1P6FFC-USB-C-SERIAL** uses an FTDI chip, so macOS's built-in
driver supports it and you don't need to install anything. When you plug it
in it appears as `/dev/cu.usbserial-XXXXXXXX`. Check with:

```bash
ls /dev/cu.usbserial*
```

### Cable: DB-9 to ImageWriter II mini-DIN-8

The adapter has a **DB-9 male** (PC/DTE) connector. The ImageWriter II has an
8-pin mini-DIN socket. Buy or make a "PC to Mac serial printer" cable with a
**DB-9 female** on one end and a **mini-DIN-8 male** on the other, wired like
this:

| DB-9 (adapter) | signal | mini-DIN-8 (printer) | signal |
|---|---|---|---|
| 3 | TxD (data out) | 5 | RxD− (data in) |
| 5 | Ground | 8 | RxD+ (tie to ground) |
| 5 | Ground | 4 | Signal ground |
| 2 | RxD (data in) | 3 | TxD− (data out, for XON/XOFF) |
| 8 | CTS (flow control in) | 1 | HSKo / DTR: the printer's "ready" output |

Leave mini-DIN pins 2, 6 and 7 unconnected.

The printer drops its handshake line (pin 1) when its buffer fills, it is
deselected, or it runs out of paper. `iw2serial` stops sending until the line
comes back. The bridge logs "CTS low" if it gets stuck.

If you have a meter: with the printer on and SELECTed, the handshake pin
should be positive with respect to ground. If your cable has it on pin 2
instead, move the wire.

### Printer switches

Use the ImageWriter II's normal Macintosh settings, which is how MacPalette
expected the printer to be set:

- 9600 baud
- 8 data bits
- hardware (DTR) handshake

See the DIP-switch table in the ImageWriter II owner's guide. If you change
the baud rate, set `baud=` in `/Library/Printers/ImageWriterII/iw2serial.conf`
to match.

Fit the colour ribbon, load paper, and press SELECT so the light is on.

## Build and install

You need the Xcode command-line tools (`xcode-select --install`). Then:

```bash
make
```

```bash
make test
```

```bash
sudo ./install.sh
```

`install.sh` copies the filter, the bridge, the PPD and the launchd job into
`/Library`, finds the first `/dev/cu.usbserial*` port, and creates the queue
**ImageWriter_II_Color**. Options:

- `--device /dev/cu.usbserial-XXXX` uses that port instead of the first one found.
- `--queue NAME` names the queue.
- `--no-queue` installs everything but doesn't create the queue.

Print from any app. The ImageWriter settings are in the Print dialog under
**Printer Features**: Ribbon, Dithering, Black Generation, Brightness,
Saturation and Print Direction. **Color Mode** and **Resolution** are there
too. From the shell:

```bash
lp -d ImageWriter_II_Color -o IWDither=Diffusion -o Resolution=144x144dpi photo.pdf
```

To remove everything:

```bash
sudo ./uninstall.sh
```

## Printing without CUPS / testing without a printer

`build/iw2tool` turns any image macOS can read into printer data, and can
also *simulate* a printer stream into a 144 dpi PNG preview:

```bash
./build/iw2tool -d diffusion photo.jpg -o photo.iw2 -s preview.png
```

```bash
./build/iw2tool --simulate photo.iw2 preview.png
```

```bash
./build/iw2serial -d /dev/cu.usbserial-XXXX photo.iw2
```

The second command simulates any stream, including one captured from CUPS.
The third sends a stream straight to the printer.

`iw2tool` options:

- `-g`: grey
- `-b`: black ribbon
- `-r 72`: 144 × 72 dpi
- `-k 0..1`: black generation
- `-B`: bidirectional
- `-p letter|a4|legal|fanfold`: paper

`make test` runs these checks, all without a printer:

- a bit-exact round trip: random bit planes → encoder → simulated printer → compare
- the colour chart through every dither method
- the real CUPS path: PDF → Apple's `cgpdftoraster` using this PPD → `rastertoiw2` → simulator

## Troubleshooting

- **The job stays at "printing" and nothing happens.** Check the printer is
  SELECTed and has paper, then check the cable's handshake wire. To see
  what the bridge is doing:

  ```bash
  log show --last 10m --predicate 'process == "iw2serial"'
  ```

- **"no USB serial adapter found".** Plug the adapter in, or set `device=` in
  `/Library/Printers/ImageWriterII/iw2serial.conf`.
- **Colours are misregistered, or there are faint stripes between bands.**
  Use *Print Direction: Unidirectional* (the default) and the 144 × 144
  resolution. Make sure the paper isn't binding: the driver moves the paper
  backwards 1/144" between colour passes.
- **Too dark or muddy.** Lower *Black Generation*, or set *Brightness* to
  *Lighter*. Ribbons vary a lot with age.
- **Garbage characters print.** The baud rate or stop bits don't match the
  printer's DIP switches.

## Repository layout

| path | what |
|---|---|
| `src/rastertoiw2.c` | CUPS filter |
| `src/iw2_color.c` | colour separation, dot-gain inversion, halftoning |
| `src/iw2_encode.c` | ImageWriter II command encoder, faithful to MacPalette |
| `src/iw2_page.c` | per-page band loop |
| `src/iw2serial.c` | serial bridge (launchd inetd job, or by hand) |
| `src/iw2_sim.c`, `src/iw2tool.c` | printer simulator and stand-alone converter |
| `src/mp2_tables.h` | tables extracted from MacPalette II (generated) |
| `ppd/ImageWriterIIColor.ppd` | printer description |
| `packaging/*.plist` | launchd job |
| `docs/PROTOCOL.md` | reverse-engineering notes |
| `tools/` | resource-fork parser, 68k disassembly helpers, table extractor |

### Regenerating the tables

The original MacPalette II archive is **not** committed, because it's
Microspot's copyrighted software. To regenerate `src/mp2_tables.h` from your
own copy, first install the extractor and unpack the archive:

```bash
brew install unar
```

```bash
unar -o legacy -k visible MacPalette-II.sit
```

Then regenerate:

```bash
make tables
```

## Status and caveats

- Everything except the physical printer has been exercised: the simulator,
  the CUPS raster path, and the serial bridge over a pseudo-terminal. The
  first run on real hardware may need colour tuning with the Brightness and
  Black Generation options.
- A few bytes of MacPalette's job preamble (`ESC 0`, and the `ESC Z` switch
  bits) are sent exactly as the original sent them, but their meaning isn't
  confirmed. See [docs/PROTOCOL.md](docs/PROTOCOL.md).
- Apple has deprecated PPD-based drivers. They still work on current macOS:
  the test suite runs Apple's own `cgpdftoraster` against this PPD.
