#!/usr/bin/env bash
# make-image.sh — bake a Raspberry Pi kiosk card from stock Raspberry Pi OS Lite.
#
#   tools/pi-image/make-image.sh <built-binary> <out-dir>
#
# Run on an arm64 Linux host with sudo (the GitHub ubuntu-24.04-arm runner):
# the base image is arm64, so the chroot below is native — no qemu, no
# cross-compilation. The app binary is built by the workflow's `make app` on
# the same arch the card boots.
#
# What the card ends up running (the manual Pi recipe, restated in files):
#   - getty autologin as pi on tty1 (overlay drop-in), tty1 guard starts labwc
#   - labwc autostart launches /opt/ads-b-viewer/ads-b-viewer --fullscreen
#   - no config.kv on the card: the viewer echoes the miss and boots Decision
#     0017's defaults (site from /etc/default/readsb if the receiver stack is
#     installed, else the stand-in); one pan + lift writes home (story 9)
set -euo pipefail

APP_BINARY=${1:?usage: make-image.sh <built-binary> <out-dir>}
OUT_DIR=${2:?usage: make-image.sh <built-binary> <out-dir>}
BASE_URL=https://downloads.raspberrypi.org/raspios_lite_arm64_latest
OVERLAY_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)/overlay"
MNT=/mnt/card

[ -f "$APP_BINARY" ] || { echo "make-image.sh: no binary at $APP_BINARY (run make app first)" >&2; exit 1; }
# Absolutize before the cd below: the binary path arrives relative to the
# caller's directory (the workflow passes build/ads-b-viewer), and every
# path after cd "$OUT_DIR" would otherwise resolve against the out-dir.
APP_BINARY=$(realpath "$APP_BINARY")

mkdir -p "$OUT_DIR"
cd "$OUT_DIR"

echo "fetching stock Raspberry Pi OS Lite (arm64)"
curl -fL --retry 3 -o base.img.xz "$BASE_URL"
xz -dc base.img.xz > card.img

LOOP=$(sudo losetup -f -P --show card.img)
cleanup() {
	sudo umount -R "$MNT" 2>/dev/null || true
	sudo losetup -d "$LOOP" 2>/dev/null || true
}
trap cleanup EXIT

sudo mkdir -p "$MNT"
sudo mount "${LOOP}p2" "$MNT"                    # rootfs
sudo mkdir -p "$MNT/boot/firmware"
sudo mount "${LOOP}p1" "$MNT/boot/firmware"      # RPi OS boot partition

echo "installing the viewer and the kiosk wiring"
sudo install -Dm 755 "$APP_BINARY" "$MNT/opt/ads-b-viewer/ads-b-viewer"
sudo cp -a "$OVERLAY_DIR/." "$MNT/"

# The tty1 kiosk launcher, appended to pi's .bashrc as three guarded lines:
# it only execs labwc on the autologin console, never from ssh or a shell
# that already has a session.
if ! sudo grep -q labwc "$MNT/home/pi/.bashrc"; then
	sudo tee -a "$MNT/home/pi/.bashrc" >/dev/null <<'KIOSK'

# Kiosk (ads-b-viewer): start the panel session on the autologin console.
if [ -z "${WAYLAND_DISPLAY:-}" ] && [ "$(tty)" = "/dev/tty1" ]; then
	exec labwc
fi
KIOSK
fi
sudo chown 1000:1000 "$MNT/home/pi/.bashrc"
sudo chown -R 1000:1000 "$MNT/home/pi/.config"

# Every chroot below needs the pseudo-filesystems mounted: chpasswd's
# password hashing wants a randomness source, apt wants DNS.
echo "mounting the pseudo-filesystems for the chroot steps"
sudo mount --bind /dev "$MNT/dev"
sudo mount -t proc proc "$MNT/proc"
sudo mount -t sysfs sys "$MNT/sys"
sudo cp /etc/resolv.conf "$MNT/etc/resolv.conf"

# The current base image ships the pi user disabled — locked password and a
# /usr/sbin/nologin shell — and its enabled first-boot userconfig.service pops
# an interactive "rename the pi user" wizard unless /boot/firmware carries a
# userconf.txt. A nologin shell also dooms `agetty --autologin pi`, which
# execs the passwd shell. Do at bake time exactly what that wizard's helper
# would do, plus feed the wizard a pre-answered non-interactive config:
echo 'pi:raspberry' | sudo chroot "$MNT" chpasswd
sudo chroot "$MNT" usermod -s /bin/bash pi
PI_HASH=$(sudo chroot "$MNT" getent shadow pi | cut -d: -f2)
echo "pi:$PI_HASH" | sudo tee "$MNT/boot/firmware/userconf.txt" >/dev/null

echo "installing the card's runtime packages (native chroot)"
sudo chroot "$MNT" apt-get update
# Runtime deps verified against the trixie (Debian 13) arm64 package index:
# SDL2_image's runtime package is the SONAME-named libsdl2-image-2.0-0 (the
# bookworm-era libsdl2-image-1.2.1 is gone); re-verify when the
# raspios_lite_arm64_latest alias moves to a new Debian release.
sudo chroot "$MNT" apt-get install -y --no-install-recommends \
	labwc libsdl2-2.0-0 libsdl2-image-2.0-0 libcurl4t64 \
	fonts-dejavu-core libegl1 libgl1 libgl1-mesa-dri
sudo chroot "$MNT" apt-get clean
sudo rm -rf "$MNT/var/lib/apt/lists"

echo "packing the card image"
sudo umount -R "$MNT"
sudo losetup -d "$LOOP"
trap - EXIT
rm base.img.xz
xz -T0 -6 card.img          # card.img -> card.img.xz (threaded; release artifact)
mv card.img.xz ads-b-viewer-pi.img.xz
sha256sum ads-b-viewer-pi.img.xz > ads-b-viewer-pi.img.xz.sha256
ls -la ads-b-viewer-pi.img.xz ads-b-viewer-pi.img.xz.sha256

# The script runs under sudo (the mount/losetup steps demand it), so every
# path it created — including the out-dir itself — is root-owned. Hand the
# artifacts back to the invoking user; the release job runs unprivileged
# and must be able to write release-notes.md into this directory.
if [ -n "${SUDO_USER:-}" ]; then
	chown -R "$SUDO_USER" .
fi
