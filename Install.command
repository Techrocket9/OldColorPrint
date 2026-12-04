#!/bin/bash
#
# Friendly installer for the ImageWriter II colour driver.
# Open Terminal, type "bash " (with a space), drag this file into the
# Terminal window, and press Return.
#
cd "$(dirname "$0")" || exit 1

QUEUE=ImageWriter_II_Color

say_step() { printf '\n\033[1m%s\033[0m\n' "$*"; }
pause()    { read -r -p "$* " _; }

say_step "ImageWriter II colour driver installer"
echo "This builds the driver on your Mac and adds an \"Apple ImageWriter II (Color)\" printer."

# Apple's free command line tools provide the compiler.
if ! xcode-select -p >/dev/null 2>&1 || ! xcrun --find clang >/dev/null 2>&1; then
    say_step "Apple's command line tools are needed first"
    echo "A window will appear asking to install them. Click Install and wait for it to finish"
    echo "(it can take 10 to 20 minutes). Then run this installer again."
    xcode-select --install 2>/dev/null
    pause "Press Return to close this installer."
    exit 1
fi

say_step "Building the driver"
if ! make; then
    echo
    echo "The build failed. Please copy everything above and report it."
    pause "Press Return to close."
    exit 1
fi

say_step "Looking for the USB serial adapter"
while ! ls /dev/cu.usbserial* >/dev/null 2>&1; do
    echo "No USB serial adapter found. Plug in the StarTech adapter (or unplug it and plug it back in)."
    read -r -p "Press Return to look again, or type s and Return to skip: " ans
    [ "$ans" = "s" ] && break
done
ls /dev/cu.usbserial* 2>/dev/null | sed 's/^/    found /'

say_step "Installing (macOS will ask for your password)"
echo "Type the password you use to log in to this Mac and press Return."
echo "Nothing appears on screen while you type. That is normal."
if ! sudo ./install.sh; then
    echo
    echo "Installation did not finish. Please copy everything above and report it."
    pause "Press Return to close."
    exit 1
fi

say_step "Test page"
read -r -p "Is the printer on, with paper loaded and the SELECT light lit? Print a colour test page now? [y/N] " ans
if [ "$ans" = "y" ] || [ "$ans" = "Y" ]; then
    tmp=$(mktemp -d)
    python3 tests/make_chart.py "$tmp/chart.png" &&
        sips -s dpiWidth 144 -s dpiHeight 144 "$tmp/chart.png" --out "$tmp/chart144.png" >/dev/null &&
        sips -s format pdf "$tmp/chart144.png" --out "$tmp/ImageWriter test page.pdf" >/dev/null 2>&1 &&
        lp -d "$QUEUE" "$tmp/ImageWriter test page.pdf" &&
        echo "Sent. A colour page takes several minutes because the head passes over each stripe once per colour."
fi

say_step "All done"
echo "Print from any app with File > Print and choose \"Apple ImageWriter II (Color)\"."
pause "Press Return to close."
