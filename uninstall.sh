#!/bin/bash
# Remove the ImageWriter II colour driver.   sudo ./uninstall.sh [--queue NAME]
set -uo pipefail

QUEUE=ImageWriter_II_Color
[ "${1:-}" = "--queue" ] && QUEUE="$2"
if [ "$(id -u)" -ne 0 ]; then
    echo "Please run with sudo." >&2
    exit 1
fi

lpadmin -x "$QUEUE" 2>/dev/null && echo "removed queue $QUEUE"
launchctl bootout system /Library/LaunchDaemons/org.oldcolorprint.iw2serial.plist 2>/dev/null
rm -f /Library/LaunchDaemons/org.oldcolorprint.iw2serial.plist
rm -f /Library/Printers/PPDs/Contents/Resources/ImageWriterIIColor.ppd
rm -rf /Library/Printers/ImageWriterII
echo "ImageWriter II driver removed."
