# The printer cable

The ImageWriter II has a serial port, but not the PC kind. It uses Apple's
round 8-pin mini-DIN socket with RS-422/423 signalling. A PC-style RS-232 port
(like the DB9 plug on the StarTech adapter) can drive it, but only through a
cable wired for the job. A plain "Mac to PC" or null-modem cable is not
enough on its own, because the printer's "ready" signal has to reach the
adapter's CTS pin.

## Ready-made cables

- **Black Box EVMA08-0006**, sold as "RS-232 Serial to ImageWriter Cable,
  8-Pin Mini DIN to DB9 Female". This is the one to look for first.
  ([data sheet](https://datasheets.globalspec.com/ds/black-box/evma08-0006/9a03b976-4a8e-4e6c-b99b-92654559bf55))
- **Cable Depot K1002**, a PC to ImageWriter II cable kit.
  ([data sheet](https://datasheets.globalspec.com/ds/cable-depot/k1002/7bf88e88-c357-4543-b161-e022d764e15c))

Both are old part numbers and may only turn up second-hand. If a seller's
pinout differs from the table below in the handshake line (mini-DIN pin 1),
ask before buying.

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

## Sources

- Apple, *ImageWriter II Owner's Guide*, Appendix C: pin connections and the
  RS-422 to RS-232 cable table.
- [comp.sys.apple2 FAQ: connecting an ImageWriter II to a PC](https://stason.org/TULARC/pc/apple2/faq/18-020-How-can-I-connect-my-Imagewriter-II-to-a-PC.html)
- [allpinouts.org: Apple ImageWriter serial](https://allpinouts.org/pinouts/connectors/computer_peripheral/apple-imagewriter-serial/)
