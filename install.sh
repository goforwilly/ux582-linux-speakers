#!/bin/bash
# Installs a patched Cirrus CS35L41 speaker-amp driver for the ASUS ZenBook Pro Duo UX582 (SSID 10431A8F) via DKMS.
#   Install:   sudo ./install.sh          then restart
#   Uninstall: sudo ./install.sh --remove then restart
set -euo pipefail
NAME=cs35l41-ux582
VER=1.0
HERE="$(cd "$(dirname "$0")" && pwd)"

[[ $EUID -eq 0 ]] || { echo "Please run with sudo."; exit 1; }

if [[ "${1:-}" == "--remove" ]]; then
    dkms remove "$NAME/$VER" --all || true
    rm -rf "/usr/src/$NAME-$VER"
    depmod -a
    echo "Removed. Restart to go back to the stock driver."
    exit 0
fi

if ! grep -qi 'UX582' /sys/class/dmi/id/product_name 2>/dev/null; then
    echo "This does not look like an ASUS UX582 ($(cat /sys/class/dmi/id/product_name 2>/dev/null))."
    read -r -p "Continue anyway? [y/N] " a; [[ "$a" == [yY] ]] || exit 1
fi

for cmd in dkms make; do
    command -v "$cmd" >/dev/null || { echo "Missing '$cmd'. Install it first (e.g. sudo apt install dkms build-essential)."; exit 1; }
done
[[ -d "/lib/modules/$(uname -r)/build" ]] || { echo "Kernel headers for $(uname -r) are missing (e.g. sudo apt install linux-headers-$(uname -r))."; exit 1; }

dkms remove "$NAME/$VER" --all >/dev/null 2>&1 || true
rm -rf "/usr/src/$NAME-$VER"
cp -r "$HERE/$NAME" "/usr/src/$NAME-$VER"
dkms add "$NAME/$VER"
dkms build "$NAME/$VER"
dkms install "$NAME/$VER" --force
depmod -a

echo
echo "Installed: $(modinfo -n snd-hda-scodec-cs35l41)"
echo "Restart, then check:  sudo dmesg | grep -i 'CS35L41 Bound'   (you should see CH: L and CH: R)"
