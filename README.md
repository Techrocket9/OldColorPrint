# Color printing on an Apple ImageWriter II from a modern Mac

## Warning: This project has never been tested on a real ImageWriter II. If you have one and try it, let me know how it goes!

This lets a current Mac print in full color on an Apple ImageWriter II with
the four-color ribbon. Once it is set up, the ImageWriter shows up in every
app's Print dialog like any other printer.

It works on Apple silicon and Intel Macs.

## What you need

- **An ImageWriter II** in working order, with a **color ribbon** (the
  yellow, magenta, cyan and black stripe one) and some paper. A black ribbon
  works too, for black and white.
- **A USB to serial adapter.** The StarTech USB-C adapter, model
  1P6FFC-USB-C-SERIAL:
  [startech.com/en-us/cards-adapters/1p6ffc-usb-c-serial](https://www.startech.com/en-us/cards-adapters/1p6ffc-usb-c-serial).
  macOS already includes the software it needs. If your Mac only has the
  older rectangular USB ports, get the USB-A version instead, model
  1P6FFC-USB-SERIAL. RetroFloppy's FTDI adapters (USB-C or USB-A, below) work
  the same way, if you'd rather buy both parts from one shop.
- **A cable from the adapter to the printer.** The ImageWriter II doesn't use
  the usual PC serial plug. It has a small round 8-pin socket, so you need a
  cable with a 9-pin "DB9 female" plug on one end and an 8-pin "mini-DIN male"
  plug on the other, wired the right way. The easiest one to get new is
  RetroFloppy's **"Apple IIgs, IIc+, LC III null modem"** cable, about $24 at
  [retrofloppy.com/products](https://retrofloppy.com/products/). It was made
  for Apple IIgs computers, but the IIgs port is wired like the ImageWriter's,
  so it fits. RetroFloppy currently ships only within North America.
  Elsewhere, look for a second-hand **Black Box EVMA08-0006**, or have one
  made from the wiring table in [docs/CABLE.md](docs/CABLE.md). Generic
  "mini-DIN-8 to DB9" cables sold for industrial equipment are wired
  differently and won't work.
- **An internet connection** the first time you install, so your Mac can
  download Apple's free developer tools.

## Check the printer's switches

The ImageWriter II has two small banks of switches inside, toward the front
left. Most printers still have the factory settings, which are what this
driver expects, but it's worth a look if the printer is second-hand.

1. Turn the printer off and lift off the front cover.
2. Slide the ribbon cartridge to the right. The switches are on the left,
   marked **SW1** and **SW2**.
3. On **SW2**, check that:
   - switches **1** and **2** are **closed** (down, or "on"). That sets the speed to 9600 baud.
   - switch **3** is **open** (up, or "off"). That turns on the "ready" signal the driver relies on.
   - switch **4** is **open**, unless your printer has an AppleTalk or memory card fitted.
4. Leave SW2 switches 5 and 6 alone. Apple sets them at the factory.

Some switch blocks are labelled On and Off instead of Closed and Open.
On means closed.

## Connect everything

1. With the printer **off**, plug the round end of the cable into the
   printer's round socket on the back. Turn the plug until its pins line up
   with the socket and push gently. Don't force it.
2. Plug the 9-pin end of the cable onto the StarTech adapter and tighten the
   two thumbscrews.
3. Plug the adapter into your Mac.
4. Fit the color ribbon, load a sheet of paper, and turn the printer on.
   Press **SELECT** so the Select light is lit.

## Install the driver

1. Download this project and unpack it. On GitHub, click the green **Code**
   button, then **Download ZIP**, then double-click the ZIP file in your
   Downloads folder.
2. Open **Terminal**: press Command and Space together, type `Terminal`, and
   press Return.
3. In the Terminal window, type `bash` followed by a space. Don't press
   Return yet.
4. Drag the **Install.command** file from the project folder into the
   Terminal window. Its location appears after `bash `. Now press Return.
5. If a window asks to install Apple's **command line developer tools**,
   click **Install** and wait for it to finish. This can take a while. Then
   repeat steps 3 and 4.
6. When asked, type the password you use to log in to your Mac and press
   Return. **Nothing appears on screen while you type**, not even dots. That
   is normal.
7. At the end the installer offers to print a color test page. Type `y` and
   press Return to try it.

Running the installer through Terminal like this avoids macOS blocking it
because it was downloaded from the internet.

## Print something

1. Open a photo in **Preview** (or anything else you want to print).
2. Choose **File > Print**.
3. Pick **Apple ImageWriter II (Color)** as the printer.
4. Click **Print**.

Be patient. The ImageWriter receives data through a slow serial link and
prints each color separately, so a full page of color photo takes about
ten minutes. Text and simple graphics are much quicker.

### Options in the Print dialog

Click **Show Details** if you only see a short dialog. Then open the menu in
the middle of the dialog and choose **Printer Features**:

- **Ribbon Installed**: set this to *Black* if you're using a black ribbon.
- **Dithering**: how shades are made out of dots. *Error Diffusion* is best
  for photos. *Color Diffusion* is a newer, experimental method that gives
  smoother middle and dark tones; try it on photos and compare. The
  *Ordered* choices give a more even, patterned look that some people
  prefer for charts and drawings.
- **Black Generation**: how much of the dark areas use the black stripe
  rather than layered colors. Lower it if dark areas look grey or flat.
- **Brightness** and **Saturation**: adjust these if prints come out too
  dark, too pale, or too dull. Old ribbons often print darker.
- **Print Direction**: leave this on *Unidirectional* for the cleanest
  color. *Bidirectional* is faster but the colors may not line up as well.

**Resolution** (*Best* or *Faster*) and **Color Mode** (*Color* or
*Grayscale*) are in the same dialog. *Faster* prints at half the vertical
detail and takes about half as long.

Paper sizes: US Letter, A4, US Legal, and 8.5 × 12 inch or 8.27 × 12 inch
fanfold.

## If something goes wrong

**The printer doesn't do anything.**
Check that the Select light is on and there's paper in the printer. Unplug
the adapter from the Mac and plug it back in, then try again. If it still
does nothing, the cable may be missing the "ready" wire (see
[docs/CABLE.md](docs/CABLE.md)).

**It prints a few lines, then stops or prints rubbish.**
The printer's "ready" signal isn't getting through. Check SW2 switch 3 is
open, and that the cable is one of those listed above. If it still happens,
switch the printer to its other way of saying "ready": turn it off, set SW2
switch 3 to **closed**, then in Terminal run this line (it asks for your
password):

```bash
sudo sed -i '' 's/^crtscts=1/crtscts=0/' /Library/Printers/ImageWriterII/iw2serial.conf
```

To undo it, set the switch back to open and run the same line with `0` and
`1` swapped.

**It prints random characters instead of a picture.**
The speed doesn't match. Check that SW2 switches 1 and 2 are both closed.

**The installer says "No USB serial adapter found".**
Plug in the StarTech adapter and press Return to look again.

**colors look muddy or too dark.**
Try *Black Generation: Low*, or *Brightness: Lighter*. A worn ribbon prints
darker than a fresh one.

**colors don't line up, or there are thin pale stripes.**
Use *Print Direction: Unidirectional* and *Resolution: Best*. Make sure the
paper moves freely. Between colors the printer winds the paper back very
slightly, so it mustn't be catching on anything.

## Other ways to connect

[AirWriter](https://hackaday.io/project/207077-airwriter) is a small Wi-Fi
box that plugs into the ImageWriter II with an ordinary Mac printer cable and
appears on Macs, iPhones and iPads as an AirPrint printer, with nothing to
install. It does its own color printing and doesn't use this driver. It was
sold out when this was written. There are notes on other options in
[docs/CABLE.md](docs/CABLE.md).

## Remove the driver

Open Terminal, type `bash` and a space, drag **Uninstall.command** into the
window, and press Return. Type your Mac password when asked.

## More information

- [docs/CABLE.md](docs/CABLE.md): cable wiring and why the printer needs a special cable
- [docs/ARCHITECTURE.md](docs/ARCHITECTURE.md): how the driver works and what it installs
- [docs/DEVELOPING.md](docs/DEVELOPING.md): building, testing, and printing from the command line
- [docs/PROTOCOL.md](docs/PROTOCOL.md): the printer protocol and color data, recovered from Microspot's MacPalette II driver
- [docs/DITHERING_RESEARCH.md](docs/DITHERING_RESEARCH.md): newer halftoning methods that could improve print quality

The driver has been tested end to end with a simulated printer, and with
Apple's own print system, but not yet on a physical ImageWriter II. Expect
to fine-tune color with the Brightness and Black Generation options on
your first prints.

## License

MIT, see [LICENSE](LICENSE).
