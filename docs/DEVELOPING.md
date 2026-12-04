# Building and testing

You need the Xcode command line tools (`xcode-select --install`).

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

`Install.command` in the top folder wraps `make` and `install.sh` for people
who don't use Terminal often. To remove everything:

```bash
sudo ./uninstall.sh
```

## Build options

The Makefile builds a universal binary when the compiler can target arm64,
and Intel-only otherwise. Override with `ARCHS` or `MACOS_MIN`:

```bash
make ARCHS="-arch x86_64" MACOS_MIN=10.13
```

To check the Intel slice on an Apple silicon Mac (needs Rosetta):

```bash
arch -x86_64 ./build/test_roundtrip
```

## Printing from the shell

```bash
lp -d ImageWriter_II_Color -o IWDither=Diffusion -o Resolution=144x144dpi photo.pdf
```

PPD options: `IWRibbon` (Color, Black), `IWDither` (Diffusion, ColorDiffusion,
Bayer, Spiral, Spiral45, Spiral30), `IWBlackGen` (Off, Low, Normal, Max), `IWBrightness`
(Darker2, Darker, Normal, Lighter, Lighter2), `IWSaturation` (Low, Normal,
High), `IWDirection` (Uni, Bi), `ColorModel` (RGB, Gray), `Resolution`
(144x144dpi, 144x72dpi).

## Testing without a printer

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
- `-d diffusion|mbvq|bayer|spiral|spiral45|spiral30`: halftoning
- `-r 72`: 144 × 72 dpi
- `-k 0..1`: black generation
- `-B`: bidirectional
- `-p letter|a4|legal|fanfold`: paper

`make test` runs these checks, all without a printer:

- a bit-exact round trip: random bit planes through the encoder and the simulated printer, compared with the input
- the colour chart through every dither method
- the real CUPS path: a PDF through Apple's `cgpdftoraster` with this PPD, then `rastertoiw2`, then the simulator

Previews land in `out/test/`.

## Comparing halftoning methods

`tools/compare_dither.py` prints a page of flat colour patches with each
method, renders them with the simulator, and reports grain (colour
variation after a blur standing in for the eye at reading distance) and how
far each method moves the average colour. It needs numpy and Pillow:

```bash
python3 -m venv .venv
```

```bash
.venv/bin/pip install numpy pillow
```

```bash
.venv/bin/python tools/compare_dither.py diffusion mbvq bayer
```

The simulator's dot model is approximate, so compare methods with each
other rather than reading the colours as absolute.

## Bridge log

```bash
log show --last 10m --predicate 'process == "iw2serial"'
```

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
| `Install.command`, `Uninstall.command` | Terminal-friendly wrappers |
| `docs/` | protocol notes, cable wiring, architecture, dithering research |
| `tools/` | resource-fork parser, 68k disassembly helpers, table extractor, halftone comparison |
| `tests/` | test chart generator, round-trip test, test runner |

## Regenerating the tables

The original MacPalette II archive is **not** in the repository, because it is
Microspot's copyrighted software, and `.gitignore` keeps it out. To regenerate
`src/mp2_tables.h` from your own copy, install the extractor and unpack the
archive:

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
