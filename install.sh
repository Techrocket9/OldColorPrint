#!/bin/bash
#
# Install the ImageWriter II colour driver on macOS.
#
#   make
#   sudo ./install.sh [--device /dev/cu.usbserial-XXXX] [--queue NAME] [--no-queue]
#
# Installs:
#   /Library/Printers/ImageWriterII/Filters/rastertoiw2   CUPS filter
#   /Library/Printers/ImageWriterII/bin/iw2serial         serial bridge
#   /Library/Printers/ImageWriterII/bin/iw2tool           test/convert tool
#   /Library/Printers/ImageWriterII/iw2serial.conf        port settings
#   /Library/Printers/PPDs/Contents/Resources/ImageWriterIIColor.ppd
#   /Library/LaunchDaemons/org.oldcolorprint.iw2serial.plist
# and creates a print queue using socket://127.0.0.1:9101.
set -euo pipefail

PREFIX=/Library/Printers/ImageWriterII
PPD_DIR=/Library/Printers/PPDs/Contents/Resources
PLIST=/Library/LaunchDaemons/org.oldcolorprint.iw2serial.plist
LABEL=org.oldcolorprint.iw2serial
QUEUE=ImageWriter_II_Color
DEVICE=""
MAKE_QUEUE=1

while [ $# -gt 0 ]; do
    case "$1" in
        --device) DEVICE="$2"; shift 2 ;;
        --queue) QUEUE="$2"; shift 2 ;;
        --no-queue) MAKE_QUEUE=0; shift ;;
        -h|--help) sed -n '2,16p' "$0"; exit 0 ;;
        *) echo "unknown option: $1" >&2; exit 2 ;;
    esac
done

cd "$(dirname "$0")"

if [ "$(id -u)" -ne 0 ]; then
    echo "Please run with sudo: sudo $0 $*" >&2
    exit 1
fi
for f in build/rastertoiw2 build/iw2serial build/iw2tool; do
    if [ ! -x "$f" ]; then
        echo "$f is missing; run 'make' first (as yourself, not root)." >&2
        exit 1
    fi
done

echo "==> Installing files"
install -d -o root -g wheel -m 0755 "$PREFIX" "$PREFIX/Filters" "$PREFIX/bin" "$PPD_DIR"
install -o root -g wheel -m 0755 build/rastertoiw2 "$PREFIX/Filters/rastertoiw2"
install -o root -g wheel -m 0755 build/iw2serial "$PREFIX/bin/iw2serial"
install -o root -g wheel -m 0755 build/iw2tool "$PREFIX/bin/iw2tool"
install -o root -g wheel -m 0644 ppd/ImageWriterIIColor.ppd "$PPD_DIR/ImageWriterIIColor.ppd"
install -o root -g wheel -m 0644 packaging/$LABEL.plist "$PLIST"

# Serial settings. Keep an existing file unless --device was given.
if [ -z "$DEVICE" ]; then
    DEVICE=$(ls /dev/cu.usbserial* 2>/dev/null | head -n 1 || true)
fi
if [ ! -f "$PREFIX/iw2serial.conf" ] || [ -n "${DEVICE}" ]; then
    cat > "$PREFIX/iw2serial.conf" <<EOF
# ImageWriter II serial link (MacPalette II used 9600 baud, 8N2, CTS + XON/XOFF).
# Leave device= empty to use the first /dev/cu.usbserial* port at print time.
device=${DEVICE}
baud=9600
stopbits=2
crtscts=1
xonxoff=1
EOF
    chown root:wheel "$PREFIX/iw2serial.conf"
    chmod 0644 "$PREFIX/iw2serial.conf"
fi
if [ -n "$DEVICE" ]; then
    echo "    serial port: $DEVICE"
else
    echo "    serial port: none found yet - plug in the adapter; it is detected at print time"
fi

echo "==> Starting the on-demand serial bridge (127.0.0.1:9101)"
launchctl bootout system "$PLIST" 2>/dev/null || true
launchctl bootstrap system "$PLIST"
launchctl enable "system/$LABEL"

if [ "$MAKE_QUEUE" -eq 1 ]; then
    echo "==> Creating print queue $QUEUE"
    lpadmin -p "$QUEUE" -E \
        -v "socket://127.0.0.1:9101?snmp=false" \
        -P "$PPD_DIR/ImageWriterIIColor.ppd" \
        -D "Apple ImageWriter II (Color)" \
        -L "USB serial adapter" \
        -o printer-is-shared=false 2>&1 | grep -v -i "deprecated" || true
    cupsenable "$QUEUE"
    cupsaccept "$QUEUE"
fi

echo
echo "Done. Print from any app's Print dialog (options are under 'Printer Features'),"
echo "or from the shell:  lp -d $QUEUE document.pdf"
echo "Bridge log: log show --last 10m --predicate 'process == \"iw2serial\"'"
