# The printer cable

The ImageWriter II has a serial port, but not the PC kind. It uses Apple's
round 8-pin mini-DIN socket with RS-422/423 signalling. A PC-style RS-232 port
(like the DB9 plug on the StarTech adapter) can drive it, but only through a
cable wired for the job. A plain "Mac to PC" or null-modem cable is not
enough on its own, because the printer's "ready" signal has to reach the
adapter's CTS pin.

## Ready-made cables

- **RetroFloppy "Apple IIgs, IIc+, LC III null modem"**, $23.95 new, about
  6 ft, shielded ([retrofloppy.com/products](https://retrofloppy.com/products/)).
  It is sold by the author of ADTPro, whose
  [serial cabling page](https://adtpro.com/connectionsserial.html) links to
  it from the mini-DIN-8 section and shows this wiring
  ([diagram](https://adtpro.com/images/ADTProNull8.png)): mini-DIN 5 to
  DE-9 3, 3 to 2, 4 and 8 together to 5, 1 to 8 (CTS), 2 to 7 and 4, 7 to 1.
  That matches the table below, plus RTS and an unused pin 7, both harmless.
  The product page itself gives no pinout, so the match is inferred from
  ADTPro's diagram. Ships only within North America.
- **Black Box EVMA08-0006**, sold as "RS-232 Serial to ImageWriter Cable,
  8-Pin Mini DIN to DB9 Female"
  ([data sheet](https://datasheets.globalspec.com/ds/black-box/evma08-0006/9a03b976-4a8e-4e6c-b99b-92654559bf55)).
  An old part number. Resellers list it from about $60 to $190, and its
  pinout isn't published.
- **Cable Depot K1002**, a PC to ImageWriter II cable kit
  ([data sheet](https://datasheets.globalspec.com/ds/cable-depot/k1002/7bf88e88-c357-4543-b161-e022d764e15c)).
  Also an old part number.

Cables to avoid:

- Generic "mini-DIN-8 to DB9" cables sold for PLCs and servo drives (for
  example uxcell or JSADZKJ), and Apple's M0199 / 590-0553 modem adapter.
  These are reported as wired differently
  ([Tinker Different thread](https://tinkerdifferent.com/threads/usb-serial-adapter-and-cable-options.5099/)).
- IIgs-to-PC cables that leave mini-DIN pin 8 unconnected. The printer's
  receiver then sees a floating reference, which may or may not work.
- Single USB-to-mini-DIN-8 cables. None found so far is documented as
  routing the printer's handshake, and one builder reports a generic one
  printing garbage on an ImageWriter.

If a seller's pinout differs from the table below in the handshake line
(mini-DIN pin 1), ask before buying.

## Wiring

One end is a **DB9 female** (it plugs onto the StarTech adapter's DB9 male).
The other is a **mini-DIN-8 male** (it plugs into the printer). This follows
Apple's own pin table in the ImageWriter II owner's guide, translated from
DB25 to DB9.

| DB9 female (adapter side) | signal | mini-DIN-8 male (printer side) | signal |
|---|---|---|---|
| 3 | TxD, data out | 5 | RxD-, data in |
| 2 | RxD, data in | 3 | TxD-, data out (carries XON/XOFF) |
| 5 | signal ground | 4 | signal ground |
| 5 | signal ground | 8 | RxD+, tie to ground at the mini-DIN |
| 8 | CTS | 1 | DTR, the printer's "ready" output |
| 6 and 1 | DSR, DCD | 1 | optional: jumper them to DB9 pin 8 |
| 4 | DTR | 2 | DSR |
| shell | shield | shell | shield |

Leave mini-DIN pins 6 (TxD+) and 7 unconnected.

Pin numbers are usually moulded into the mini-DIN plug. For a drawing of
the pin positions, see the allpinouts.org page listed under Sources, and
check whether it shows the plug or the socket before you solder.

## How the handshake works

The printer holds pin 1 high while it can accept data. It drops it when its
2 KB buffer is nearly full, when it is deselected, or when it runs out of
paper. The driver's serial bridge watches CTS and pauses until the line comes
back. With a meter, pin 1 should read positive against pin 4 while the
printer is on and SELECTed.

If the handshake wire is missing, the first few lines print and then the
output turns to garbage or stops, because the printer's buffer overflows.

## An Apple II printer cable

Apple's Apple IIe ImageWriter II cable (mini-DIN-8 to DB25 male) is wired for
a PC-style port, so with a DB9-female to DB25-female adapter it carries data
correctly. It sends the printer's ready signal to DSR and DCD rather than
CTS, though, which this driver does not watch. To use one, set the printer's
DIP switch SW2-3 to **closed** (XON/XOFF) and set `crtscts=0` in
`/Library/Printers/ImageWriterII/iw2serial.conf`. This has not been tested
on real hardware.

## Flow control through a USB adapter

The driver relies on the adapter stopping when CTS drops (`CCTS_OFLOW`).
There are a few unconfirmed reports from 2020 and 2021 of Apple's built-in
FTDI driver ignoring CTS. If prints start well and then turn to garbage with
a cable that is wired correctly, switch to XON/XOFF: set DIP switch SW2-3 to
closed and `crtscts=0` in `/Library/Printers/ImageWriterII/iw2serial.conf`
(the README's troubleshooting section has the command). The bridge always
listens for XON/XOFF.

## Other ways to connect

- **Keyspan USA-28X / USA-28XG** (USB to two Mac mini-DIN-8 ports, so an
  ordinary Mac printer cable would do): discontinued, and its macOS driver
  is Intel-only and stops at OS X 10.10. Not usable on current Macs. It
  still works on Linux.
- **AirWriter** ([project](https://hackaday.io/project/207077-airwriter),
  [source](https://github.com/wr/airwriter)): an ESP32 Wi-Fi box that makes
  the ImageWriter II an AirPrint printer, with its own colour support. It
  takes printer pin 1 to its UART's CTS, so flow control is right. It only
  accepts AirPrint jobs, so it replaces this driver rather than carrying its
  output.
- **Serial-to-network device servers** with RTS/CTS (for example the
  USR-TCP232-410S; the cheaper USR-TCP232-302 has no flow control). With
  the RetroFloppy cable, the print queue could point at
  `socket://<device address>:<port>` instead of the local bridge. The device
  then has to honour CTS itself. Untested.
- **A Raspberry Pi running CUPS**, as described in
  [this Tinker Different thread](https://tinkerdifferent.com/threads/imagewriter-ii-pi-print-server-for-modern-retro-printing.4332/).
  A do-it-yourself build.

## Sources

- Apple, *ImageWriter II Owner's Guide*, Appendix C: pin connections and the
  RS-422 to RS-232 cable table.
- [comp.sys.apple2 FAQ: connecting an ImageWriter II to a PC](https://stason.org/TULARC/pc/apple2/faq/18-020-How-can-I-connect-my-Imagewriter-II-to-a-PC.html)
- [allpinouts.org: Apple ImageWriter serial](https://allpinouts.org/pinouts/connectors/computer_peripheral/apple-imagewriter-serial/)
