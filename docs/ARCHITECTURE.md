# How the driver works

This is a CUPS driver for the Apple ImageWriter II with the four-colour
(yellow, magenta, cyan, black) ribbon, connected through a USB serial adapter
such as the StarTech 1P6FFC-USB-C-SERIAL.

The printer protocol and the colour data were recovered from Microspot's 1994
**MacPalette II** driver. [PROTOCOL.md](PROTOCOL.md) has the details: the
escape sequences, the colour pass order, the backlash-compensated paper
motion, and the dither cells and dot-gain curves.

```
 any app ──► macOS print system (CUPS)
               │  cgpdftoraster: PDF to 144 dpi RGB raster   (driven by ppd/ImageWriterIIColor.ppd)
               ▼
             rastertoiw2  (this repo)
               │  colour separation, Y/M/C/K halftoning, ImageWriter II escape codes
               ▼
             socket://127.0.0.1:9101   (CUPS built-in backend)
               ▼
             launchd ──► iw2serial (this repo, started per job)
               │  9600 baud 8N2, CTS + XON/XOFF
               ▼
             StarTech USB-C to RS-232 (FTDI, /dev/cu.usbserial-*)  ──► ImageWriter II
```

The serial hop goes through a small launchd service because System Integrity
Protection stops third-party CUPS backends from being installed on current
macOS. The CUPS queue uses Apple's own `socket` backend aimed at localhost.
launchd starts `iw2serial` for each job, as the `_lp` user, and nothing runs
between jobs.

## Features

| | |
|---|---|
| Resolution | 144 × 144 dpi (two interleaved passes per colour, as MacPalette did) or 144 × 72 dpi |
| Colour order | Y, M, C, K: lightest first, so dark ink doesn't dirty the yellow stripe of the ribbon |
| Separation | Inverts a Neugebauer model built from MacPalette's measured ribbon colours, with grey-component replacement |
| Dot gain | Compensated using MacPalette's measured reflectance-vs-dots curves |
| Halftoning | Jarvis-Judice-Ninke error diffusion (MacPalette's "Diffuse bitmaps", made serpentine), or MacPalette's own 8×8 Bayer, Spiral, 45° and 30° cells. Experimental: MBVQ colour diffusion, which picks one of the 8 printable colours per dot |
| Paper | US Letter, A4, US Legal, 8.5×12 and 8.27×12 fanfold. The printable area is 8" wide with ½" top and bottom margins |
| Ribbon | Colour, or Black only (then no colour commands are sent) |

## Speed

The link runs at 9600 baud with 2 stop bits, about 870 bytes a second. The
test chart (a full Letter page of colour) is about 490 KB of printer data at
144 × 144 dpi, so it takes roughly ten minutes to send. The 144 × 72 dpi
setting halves that.

## Installed files

| path | what |
|---|---|
| `/Library/Printers/ImageWriterII/Filters/rastertoiw2` | CUPS filter |
| `/Library/Printers/ImageWriterII/bin/iw2serial` | serial bridge |
| `/Library/Printers/ImageWriterII/bin/iw2tool` | converter and printer simulator |
| `/Library/Printers/ImageWriterII/iw2serial.conf` | serial port settings |
| `/Library/Printers/PPDs/Contents/Resources/ImageWriterIIColor.ppd` | printer description |
| `/Library/LaunchDaemons/org.oldcolorprint.iw2serial.plist` | launchd job on 127.0.0.1:9101 |

`iw2serial.conf` keys:

```
device=            # empty: the first /dev/cu.usbserial* port at print time
baud=9600          # must match DIP switches SW2-1 and SW2-2
stopbits=2
crtscts=1          # pause while the printer drops its DTR line (cable pin 1)
xonxoff=1
```

## Mac compatibility

The build is a universal binary: Apple silicon and Intel. The Intel slice
targets macOS 10.13 and later, the Apple silicon slice macOS 11 and later.
Older Xcode versions that can't build for Apple silicon produce an
Intel-only build. Apple has deprecated PPD-based drivers, but they still work
on current macOS: the test suite runs Apple's own `cgpdftoraster` against this
PPD.

## Open questions

- A few bytes of MacPalette's job preamble (`ESC 0`, and the `ESC Z` switch
  bits) are sent exactly as the original sent them, but their meaning isn't
  confirmed. See [PROTOCOL.md](PROTOCOL.md).
- Everything except the physical printer has been exercised: the simulator,
  the CUPS raster path, and the serial bridge over a pseudo-terminal. The
  first run on real hardware may need colour tuning with the Brightness and
  Black Generation options.
