#!/bin/bash
#
# Remove the ImageWriter II colour driver.
# Open Terminal, type "bash " (with a space), drag this file into the
# Terminal window, and press Return.
#
cd "$(dirname "$0")" || exit 1
echo "This removes the ImageWriter II colour driver and its printer."
echo "macOS will ask for your login password. Nothing appears on screen while you type."
sudo ./uninstall.sh
read -r -p "Press Return to close. " _
