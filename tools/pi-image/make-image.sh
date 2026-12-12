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
#   - getty@tty1 autologins whoever currently owns uid 1000 — the overlay
#     drop-in execs a wrapper that resolves uid 1000 at every boot, so the
#     OS's first-boot rename of the first user (what Raspberry Pi Imager's
#     customization triggers) cannot strand the kiosk; nobody owns uid 1000
#     and getty falls back to the plain login prompt
#   - the first user's tty1 login shell execs labwc (/etc/profile.d guard)
#   - labwc autostarts /opt/ads-b-viewer/ads-b-viewer --fullscreen from
#     /etc/xdg/labwc/autostart — the chain is system-level; a home-dir
#     autostart would override the system one, so homes stay kiosk-free
#   - Imager customization's wifi (a cloud-init network-config seed on the
#     boot FAT) becomes persistent NetworkManager keyfiles via the
#     wifi-seed hook (unit runs before NetworkManager, every boot,
#     idempotent) — the base's own seed->NM path is broken as shipped
#     (missing netplan_nm_patch glue, no wireless in its NM renderer),
#     which left customized cards with no wifi config at all
#   - radios are on at boot so those keyfiles actually get tried: the
#     base's rfkill default_state=0 (hard block at module load) is deleted
#     and replaced by the overlay's explicit default_state=1, and NM's
#     baked state file starts wireless-enabled — a card that remembers
#     its radio off never tries even a correct keyfile)
#   - the receiver stack: readsb (wiedehopf fork, pinned tag + sha — the same
#     version the ingest was proved against) built in the chroot with the
#     upstream's own debian packaging, RTL-SDR build profile; its service is
#     enabled with the card posture in /etc/default/readsb: decode the Pro
#     Stick Plus, snapshot to /run/readsb every second, listen on nothing, bake no
#     site coordinates; the DVB driver that would claim the stick is
#     blacklisted, and the build deps are purged once the package is in —
#     including the toolchain the stock base image ships itself (kernel headers
#     pin the compiler closure; the card compiles nothing)
#   - the first user's password is random per bake and ssh is disabled (stock
#     Raspberry Pi OS ships ssh enabled); Raspberry Pi Imager customization
#     is the supported path to wifi/ssh/a chosen user and password — through
#     the custom-repository manifest (os.json) the bake publishes beside the
#     image, on Imager 2.0.12 or newer
#   - no config.kv on the card: the viewer logs the miss and boots on
#     built-in defaults; the receiver stack ships without site coordinates on
#     purpose, so the stand-in opens the map; one pan + lift writes home
set -euo pipefail

APP_BINARY=${1:?usage: make-image.sh <built-binary> <out-dir>}
OUT_DIR=${2:?usage: make-image.sh <built-binary> <out-dir>}
BASE_URL=https://downloads.raspberrypi.org/raspios_lite_arm64_latest
SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
OVERLAY_DIR="$SCRIPT_DIR/overlay"
MNT=/mnt/card

fail() {
	echo "make-image.sh: $1" >&2
	exit 1
}

# What counts as build toolchain that must not survive the bake — one
# definition, read by the purge pass in the receiver step and by the
# verify gate at the end. Names from the closed set dpkg-buildpackage
# drags in on trixie arm64; re-verify the set when the base alias moves.
build_toolchain_left() {
	awk '/^Package:/{name=$2} /^Status: install ok installed/{print name}' \
		"$1/var/lib/dpkg/status" | grep -Ex \
		'build-essential|debhelper|dpkg-dev|help2man|autoconf|automake|autopoint|autotools-dev|libtool|libtool-bin|gettext|m4|fakeroot|dh-autoreconf|dh-strip-nondeterminism|dwz|po-debconf|intltool-debian|libdebhelper-perl|libfile-stripnondeterminism-perl|libarchive-zip-perl|gcc|g\+\+|cpp|make|gcc-14|gcc-14-for-host|g\+\+-14|g\+\+-14-for-host|cpp-14|cpp-14-for-host|libc6-dev|linux-headers.*' || true
}

# The radio posture gate (Issue 17) as ONE definition, run against the
# mounted card and against the fixture tree below. Empty output = the
# posture is healthy; non-empty names the violation. Anchored to real
# options lines, not prose: the posture file's own comment names the
# base's setting it replaces, and an unanchored grep made that comment
# fail its own gate (the fixture's planted-block direction catches any
# regression of that). Only existing modprobe.d dirs are passed — grep
# exits with an error, not a verdict, when handed a missing path, and
# the bake gates on matches, never on argument noise.
radio_posture_broken() {
	local dirs=() d
	for d in etc/modprobe.d lib/modprobe.d run/modprobe.d; do
		[ -d "$1/$d" ] && dirs+=("$1/$d")
	done
	if [ ${#dirs[@]} -gt 0 ] && grep -rqE '^[[:space:]]*options rfkill default_state=0' "${dirs[@]}"; then
		echo "a modprobe.d still defaults rfkill to blocked — radios would hard-block at module load"
	elif ! grep -q '^options rfkill default_state=1$' "$1/etc/modprobe.d/ads-b-viewer-radio-posture.conf" 2>/dev/null; then
		echo "radio posture file missing or not stating the explicit unblocked default"
	elif ! grep -q '^wireless-enabled=true$' "$1/var/lib/NetworkManager/NetworkManager.state" 2>/dev/null; then
		echo "NetworkManager baked state must start with wireless enabled"
	fi
	return 0
}

[ -f "$APP_BINARY" ] || fail "no binary at $APP_BINARY (run make app first)"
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
# The whole kiosk chain is in the overlay — system paths only. Nothing
# kiosk-related goes into any user's home: Imager customization renames (or
# replaces) the first user, and a home-dir labwc autostart would override the
# system one.
sudo cp -a "$OVERLAY_DIR/." "$MNT/"

# Radio posture (Issue 17): the base ships modprobe.d/rfkill_default.conf
# setting options rfkill default_state=0 — radios hard-blocked at module
# load — and NetworkManager then persists a soft-block state file and
# never tries even a correct keyfile (the owner's round-5 card forensics:
# "Wi-Fi disabled by radio killswitch" while a faithful keyfile sat in
# system-connections). Delete the base's statement from whichever modprobe.d
# ships it (verify names the failure if the base ever moves it: the gate
# greps every modprobe.d for a surviving default_state=0); the overlay's
# ads-b-viewer-radio-posture.conf is the single explicit posture.
sudo rm -f "$MNT/etc/modprobe.d/rfkill_default.conf" "$MNT/lib/modprobe.d/rfkill_default.conf"

# Every chroot below needs the pseudo-filesystems mounted: chpasswd's
# password hashing wants a randomness source, apt wants DNS.
echo "mounting the pseudo-filesystems for the chroot steps"
sudo mount --bind /dev "$MNT/dev"
sudo mount -t proc proc "$MNT/proc"
sudo mount -t sysfs sys "$MNT/sys"
sudo cp /etc/resolv.conf "$MNT/etc/resolv.conf"

# The card rootfs is UNEXPANDED at bake time (it grows on the card's first
# boot), leaving only tens of MB of headroom — a chroot apt step that parks
# its download cache on the card runs the bake out of space (CI run,
# 2026-12-11: the readsb build-dep install died in /var/cache/apt/archives
# with 8 MB to fetch). Every transient bake artifact — apt's archive dir,
# the readsb build tree with its object files and built .deb — is
# bind-mounted from the runner's disk, so the card holds only what ships.
BAKE_WORK="$PWD/.bake-work"
mkdir -p "$BAKE_WORK/apt-cache"
sudo mount --bind "$BAKE_WORK/apt-cache" "$MNT/var/cache/apt/archives"

# The current base image ships the pi user disabled — locked password and a
# /usr/sbin/nologin shell — and its enabled first-boot userconfig.service pops
# an interactive "rename the pi user" wizard unless /boot/firmware carries a
# userconf.txt. A nologin shell also dooms autologin, which execs the passwd
# shell. Do at bake time exactly what that wizard's helper would do, plus feed
# the wizard a pre-answered non-interactive config. The password is a random
# per-bake string: console autologin needs no password, and a published
# constant on a download-and-plug-straight-into-the-internet card is a
# liability. userconf.txt carries the real hash, so the first-boot machinery
# stays happy; only Imager customization (which overwrites that file) or a
# later password change can set a known one.
echo "pi:$(openssl rand -base64 18)" | sudo chroot "$MNT" chpasswd
sudo chroot "$MNT" usermod -s /bin/bash pi
PI_HASH=$(sudo chroot "$MNT" getent shadow pi | cut -d: -f2)
echo "pi:$PI_HASH" | sudo tee "$MNT/boot/firmware/userconf.txt" >/dev/null

# Stock Raspberry Pi OS ships ssh ENABLED (ssh.service/ssh.socket wants
# symlinks in the base image) — disable it in the bake. Remote access is the
# operator's to ask for: Imager customization re-enables ssh and sets a known
# password.
sudo chroot "$MNT" systemctl disable ssh.service ssh.socket

echo "installing the card's runtime packages (native chroot)"
sudo chroot "$MNT" apt-get update
# Runtime deps verified against the trixie (Debian 13) arm64 package index:
# SDL2_image's runtime package is the SONAME-named libsdl2-image-2.0-0 (the
# bookworm-era libsdl2-image-1.2.1 is gone); re-verify when the
# raspios_lite_arm64_latest alias moves to a new Debian release.
sudo chroot "$MNT" apt-get install -y --no-install-recommends \
	labwc libsdl2-2.0-0 libsdl2-image-2.0-0 libcurl4t64 \
	fonts-dejavu-core libegl1 libgl1 libgl1-mesa-dri
# The kiosk chain depends on labwc searching XDG_CONFIG_DIRS — it reads
# /etc/xdg/labwc/autostart when the user has none, and runs autostart as one
# whole shell script. Verified against labwc 0.8.3, the trixie build the base
# ships; re-verify against the base's labwc when the alias moves.
# The receiver stack (Issue 15): the card's promise is "USB stick in, planes
# on screen", so the bake installs what reads the stick. Pinned to the same
# upstream the ingest was proved against (Issue 01): wiedehopf readsb, tag
# v3.16.21, built in the chroot (native arm64) with the upstream's own debian
# packaging and the RTL-SDR build profile — so the image gets the packaged
# readsb.service, the readsb service user, and runtime deps via dpkg's shlibs
# resolution. The clone happens on the runner and the sha is asserted BEFORE
# the tree touches the card: a moved tag or doctored tree fails the bake, not
# someone's card. Build deps are purged once the package is in.
READSB_TAG=v3.16.21
READSB_SHA=321931802d89f1695a38f6dfb0a64ba5c1211be4
# One list, install and purge read the same one: a one-sided edit here would
# leak a build tool into the published card.
READSB_BUILD_DEPS=(build-essential debhelper pkg-config help2man
	libncurses-dev zlib1g-dev libzstd-dev libusb-1.0-0-dev librtlsdr-dev)
# The stock base ships its OWN toolchain — build-essential pre-installed
# MANUAL, plus kernel-header metas — and the versioned headers hard-Depend on
# gcc-14-for-host, which pins the whole compiler closure: no amount of
# autoremove can remove it while the headers stand (base-image dpkg status +
# apt extended_states read directly from the shipped base, 2026-12-11;
# reproduced end-to-end in a trixie container). The card compiles nothing, so
# the headers go too — kernel and firmware packages are untouched (verified:
# linux-image survives the purge).
BASE_TOOLCHAIN=(linux-headers-rpi-v8 linux-headers-rpi-2712)
echo "installing the receiver stack (readsb $READSB_TAG, native chroot build)"
# The tree lives on the runner's disk and is bind-mounted one level ABOVE
# its own dir, so dpkg-buildpackage's artifacts (written to the source
# tree's parent) land on the runner too — the card sees the build only as a
# mount point, never as used space.
mkdir -p "$BAKE_WORK/readsb-work"
git clone --quiet --depth 1 --branch "$READSB_TAG" https://github.com/wiedehopf/readsb "$BAKE_WORK/readsb-work/readsb"
if [ "$(git -C "$BAKE_WORK/readsb-work/readsb" rev-parse HEAD)" != "$READSB_SHA" ]; then
	fail "readsb $READSB_TAG does not resolve to $READSB_SHA — re-verify the pin before changing it"
fi
sudo mkdir -p "$MNT/tmp/readsb-work"
sudo mount --bind "$BAKE_WORK/readsb-work" "$MNT/tmp/readsb-work"
sudo chroot "$MNT" apt-get install -y --no-install-recommends "${READSB_BUILD_DEPS[@]}"
# The upstream's own invocation, verbatim from its README: -b for binary-only,
# -uc so the chroot is never asked to debsign the .changes it cannot sign.
sudo chroot "$MNT" sh -c 'cd /tmp/readsb-work/readsb && dpkg-buildpackage -b -ui -uc -us --build-profiles=rtlsdr'
sudo chroot "$MNT" sh -c 'apt-get install -y /tmp/readsb-work/readsb_*.deb'
sudo chroot "$MNT" apt-get purge -y --auto-remove "${READSB_BUILD_DEPS[@]}" "${BASE_TOOLCHAIN[@]}"
# The single purge --auto-remove left real chunks of the toolchain closure
# on the first shipped card (dpkg-dev, autoconf, automake, libtool, gettext
# — ~150 MB of build deps the issue promise says are gone). That closure
# was never only OURS: the base's build-essential (manual) and kernel
# headers pin the compiler, and an apt-Suggests edge keeps dpkg-dev out of
# autoremove's reach — so the purge command above names the base packages
# explicitly, and what remains is finished below. Two passes,
# both driven by dpkg's own books:
# 1. autoremove --purge while its own SIMULATION still lists a "REMOVED:"
#    set. Grepping the simulation for dpkg's Remv progress lines was this
#    loop's first bug — -s never runs dpkg, so Remv never prints and zero
#    passes ran; the gate then correctly named the survivors on CI.
# 2. Anything the build_toolchain_left set still lists after that is
#    purged EXPLICITLY by name. Marking those names auto and letting
#    autoremove decide was this fallback's second bug: the base's own
#    01autoremove ships APT::AutoRemove::VersionedKernelPackages, which
#    exempts the currently installed linux-headers-<version> from
#    autoremove no matter how they're flagged — apt-mark auto + autoremove
#    then removes zero packages, forever (reproduced against the shipped
#    base's dpkg state in an arm64 container: empty rdepends, auto flags
#    accepted, "0 to remove"). An explicit purge asks apt's resolver the
#    same safety question it would ask itself: nothing on the card
#    hard-depends on the headers or the compiler closure, so apt removes
#    them; if a kept package ever does, apt refuses and the verify gate
#    fails the bake naming what survived.
for i in 1 2 3; do
	if ! sudo chroot "$MNT" apt-get -s autoremove | grep -q 'REMOVED:'; then
		break
	fi
	sudo chroot "$MNT" apt-get autoremove --purge -y
done
LEFTOVER=$(build_toolchain_left "$MNT")
if [ -n "$LEFTOVER" ]; then
	echo "build toolchain immune to autoremove (kernel-memo policy); purging explicitly: $(echo "$LEFTOVER" | tr '\n' ' ')"
	sudo chroot "$MNT" apt-get purge -y $LEFTOVER
	sudo chroot "$MNT" apt-get autoremove --purge -y
fi
sudo umount "$MNT/tmp/readsb-work"
sudo rmdir "$MNT/tmp/readsb-work"
# The package default enables network listeners (NET_OPTIONS with --net and
# five ports) — the card posture is the overlay's own file, installed over
# it after the package lands: decode the stick, 1 s snapshots (the unit's
# ExecStart already passes --write-json /run/readsb; the JSON writer thread
# needs no --net), zero listeners, and no --lat/--lon — the card bakes no
# site coordinates (first-run defaults; one pan+lift writes config.kv).
# The posture file deliberately does NOT sit at overlay/etc/default/readsb:
# the wholesale cp -a above would land it before dpkg installs readsb, and
# dpkg's new-conffile handling would then decide the card's posture on the
# package's terms. Under the kiosk payload dir it is copied only here, after
# the package lands.
sudo install -Dm 644 "$OVERLAY_DIR/usr/lib/ads-b-viewer-kiosk/readsb.default" "$MNT/etc/default/readsb"
sudo chroot "$MNT" systemctl enable readsb.service

sudo chroot "$MNT" apt-get clean
sudo rm -rf "$MNT/var/lib/apt/lists"

# Verification of the artifact itself — the release gate is static: every
# property that makes the card survive Imager customization is checked on the
# mounted filesystem before it ships. Fail loudly; a card that silently loses
# its kiosk wiring wastes someone's afternoon on hardware CI cannot reach.
echo "verifying the baked card"
AUTOLOGIN_DROPIN="$MNT/etc/systemd/system/getty@tty1.service.d/kiosk-autologin.conf"
AUTOLOGIN_WRAPPER="$MNT/usr/lib/ads-b-viewer-kiosk/autologin-getty"
if ! [ -x "$AUTOLOGIN_WRAPPER" ] || ! grep -q 'getent passwd 1000' "$AUTOLOGIN_WRAPPER"; then
	fail "autologin wrapper missing, not executable, or not uid-resolving"
fi
if ! grep -q '/usr/lib/ads-b-viewer-kiosk/autologin-getty' "$AUTOLOGIN_DROPIN" \
	|| grep -q -- '--autologin' "$AUTOLOGIN_DROPIN"; then
	fail "autologin drop-in must exec the wrapper and name no user"
fi
# getty@tty1.service.d/autologin.conf and raspi-config-override.conf belong
# to raspi-config: its do_boot_behaviour (run by the first-boot
# customization flow) deletes or rewrites exactly those names — a kiosk
# drop-in under either name dies on the operator's first boot, not ours
# (Issue 14: the 2026-12-11 hardware rounds).
for reserved in autologin.conf raspi-config-override.conf; do
	if [ -e "$MNT/etc/systemd/system/getty@tty1.service.d/$reserved" ]; then
		fail "getty@tty1.service.d/$reserved is reserved for raspi-config — first boot deletes it"
	fi
done
if ! [ -f "$MNT/etc/profile.d/ads-b-viewer-kiosk.sh" ] || ! [ -f "$MNT/etc/xdg/labwc/autostart" ]; then
	fail "system-level kiosk chain (profile.d guard, /etc/xdg labwc autostart) incomplete"
fi
# Imager's wifi lands in a cloud-init network-config seed on the boot
# FAT; the base's own path to NetworkManager is broken as shipped
# (cloud.cfg names a netplan_nm_patch glue module the packaged
# cloud-init lacks, the netplan render persists nothing, and that
# cloud-init's NM renderer has no wireless support — card forensics
# 2026-12-11). The overlay's wifi-seed hook converts the seed itself;
# the hook must install AND pass its fixture before the image ships.
SEED_SCRIPT="$MNT/usr/lib/ads-b-viewer-kiosk/wifi-seed"
if ! [ -x "$SEED_SCRIPT" ] \
	|| ! [ -f "$MNT/etc/systemd/system/ads-b-viewer-wifi-seed.service" ] \
	|| [ ! -L "$MNT/etc/systemd/system/multi-user.target.wants/ads-b-viewer-wifi-seed.service" ]; then
	fail "wifi seed hook (script, unit, or enable symlink) missing"
fi
# Two PSK shapes pinned, both as VERBATIM conversion: a plain passphrase
# and a 64-hex value must reach the keyfile byte-for-byte, with no
# psk-flags added by us — NetworkManager interprets the shape itself
# (passphrase -> derives, 64-hex -> raw PSK), so a flag we invent is at
# best a no-op and at worst wrong for one shape.
if ! printf 'version: 2\nwifis:\n  wlan0:\n    access-points:\n      "Gate One":\n        password: "secret1"\n      "HexKey":\n        password: "00112233445566778899aabbccddeeff00112233445566778899aabbccddeeff"\n' | sudo tee /tmp/adsb-seed-fixture >/dev/null \
	|| ! sudo ADSB_WIFI_SEED=/tmp/adsb-seed-fixture ADSB_WIFI_DEST=/tmp/adsb-seed-out sh "$SEED_SCRIPT" 2>/dev/null \
	|| ! grep -q 'ssid=Gate One' /tmp/adsb-seed-out/adsb-Gate_One.nmconnection \
	|| ! grep -q '^psk=secret1$' /tmp/adsb-seed-out/adsb-Gate_One.nmconnection \
	|| ! grep -q 'ssid=HexKey' /tmp/adsb-seed-out/adsb-HexKey.nmconnection \
	|| ! grep -q '^psk=00112233445566778899aabbccddeeff00112233445566778899aabbccddeeff$' /tmp/adsb-seed-out/adsb-HexKey.nmconnection \
	|| grep -q 'psk-flags' /tmp/adsb-seed-out/adsb-Gate_One.nmconnection \
	|| grep -q 'psk-flags' /tmp/adsb-seed-out/adsb-HexKey.nmconnection; then
	fail "wifi seed hook fails its fixture"
fi
sudo rm -rf /tmp/adsb-seed-fixture /tmp/adsb-seed-out
# Radio posture fixture (Issue 17 AC3): the same gate function the
# mounted card is gated with must go RED on a planted base block and
# GREEN on the shipped overlay files — both directions, every bake,
# exactly the wifi-seed fixture's discipline above. Staging the real
# overlay files also pins that their prose never trips the anchored
# greps (that comment-trap was this gate's first bug).
RADIO_FIX=/tmp/adsb-radio-fixture
rm -rf "$RADIO_FIX"
mkdir -p "$RADIO_FIX/etc/modprobe.d" "$RADIO_FIX/var/lib/NetworkManager"
printf 'options rfkill default_state=0\n' > "$RADIO_FIX/etc/modprobe.d/rfkill_default.conf"
cp "$OVERLAY_DIR/etc/modprobe.d/ads-b-viewer-radio-posture.conf" "$RADIO_FIX/etc/modprobe.d/"
cp "$OVERLAY_DIR/var/lib/NetworkManager/NetworkManager.state" "$RADIO_FIX/var/lib/NetworkManager/"
if [ -z "$(radio_posture_broken "$RADIO_FIX")" ]; then
	fail "radio posture fixture: planted base hard-block not caught"
fi
rm -f "$RADIO_FIX/etc/modprobe.d/rfkill_default.conf"
if [ -n "$(radio_posture_broken "$RADIO_FIX")" ]; then
	fail "radio posture fixture: staged correct posture rejected"
fi
rm -rf "$RADIO_FIX"
RADIO_BROKEN=$(radio_posture_broken "$MNT")
if [ -n "$RADIO_BROKEN" ]; then
	fail "radio posture: $RADIO_BROKEN"
fi
if sudo grep -rlq labwc "$MNT/home" 2>/dev/null || [ -n "$(find "$MNT/home" -name labwc -print -quit)" ]; then
	fail "kiosk files found under a home directory"
fi
if [ -n "$(find "$MNT/etc/systemd/system" \( -name 'ssh.service' -o -name 'ssh.socket' -o -name 'sshd.service' \) -print -quit)" ]; then
	fail "ssh wants symlinks still enabled in the image"
fi
if ! grep -Eq '^[A-Za-z0-9_-]+:\$' "$MNT/boot/firmware/userconf.txt" \
	|| grep -q raspberry "$MNT/boot/firmware/userconf.txt"; then
	fail "userconf.txt missing or without a real (non-raspberry) password hash"
fi
# The receiver stack (Issue 15): hardware CI cannot reach RF, so every static
# property that lets the card read its own USB stick is checked on the
# mounted filesystem. A card that cannot produce its own aircraft.json does
# not ship. Only non-comment lines of the env file are grepped — prose
# naming the forbidden flags must not trip its own check.
if ! [ -x "$MNT/usr/bin/readsb" ]; then
	fail "readsb binary missing — the receiver stack did not install"
fi
if ! [ -L "$MNT/etc/systemd/system/default.target.wants/readsb.service" ]; then
	fail "readsb.service not enabled (no wants symlink)"
fi
if ! grep -q -- '--write-json /run/readsb' "$MNT/usr/lib/systemd/system/readsb.service"; then
	fail "readsb.service must write its snapshot to /run/readsb (the viewer's default status_url)"
fi
if ! grep -v '^#' "$MNT/etc/default/readsb" | grep -q -- '--write-json-every 1'; then
	fail "card readsb env must write 1 s snapshots (--write-json-every 1)"
fi
if grep -v '^#' "$MNT/etc/default/readsb" | grep -q -- '--net'; then
	fail "card readsb must listen on nothing — no --net/--net-api-port outside comments"
fi
if ! grep -q 'dvb_usb_rtl28xxu' "$MNT/etc/modprobe.d/ads-b-viewer-rtlsdr.conf"; then
	fail "DVB blacklist missing — the kernel driver would claim the Pro Stick before readsb can"
fi
if ! [ -f "$MNT/usr/lib/udev/rules.d/60-librtlsdr0.rules" ]; then
	fail "librtlsdr udev rule missing — the readsb user could not open the stick"
fi
if ! grep -q '^readsb:' "$MNT/etc/passwd" || ! grep -q '^plugdev:.*readsb' "$MNT/etc/group"; then
	fail "readsb service user or its plugdev membership missing"
fi
# "Build deps do not stay in the image" is a gate, not a comment: the first
# shipped card still carried dpkg-dev, autoconf, automake, libtool and
# gettext. The receiver step's purge passes tried to remove them; if any
# name in build_toolchain_left's set is STILL installed here, the bake
# fails and names them.
BUILD_LEFT=$(build_toolchain_left "$MNT")
if [ -n "$BUILD_LEFT" ]; then
	fail "build toolchain still installed in the image: $(echo "$BUILD_LEFT" | tr '\n' ' ')"
fi

# Release the host-side scratch mounts and drop the scratch tree — the
# out-dir carries only card artifacts. (umount -R below would catch these
# too; naming them keeps the mount set explicit.)
sudo umount "$MNT/var/cache/apt/archives"
rm -rf "$BAKE_WORK"

echo "packing the card image"
sudo umount -R "$MNT"
sudo losetup -d "$LOOP"
trap - EXIT
rm base.img.xz
# Imager manifest inputs (Issue 18): extract_sha256/extract_size describe
# the UNCOMPRESSED image, so capture them while card.img still exists —
# xz below removes it.
EXTRACT_SHA256=$(sha256sum card.img | cut -d' ' -f1)
EXTRACT_SIZE=$(stat -c %s card.img)
xz -T0 -6 card.img          # card.img -> card.img.xz (threaded; release artifact)
mv card.img.xz ads-b-viewer-pi.img.xz
sha256sum ads-b-viewer-pi.img.xz > ads-b-viewer-pi.img.xz.sha256
# The Imager custom-repository manifest (Issue 18), generated from the
# template and gated against this bake's own artifacts: the workflow
# publishes image/os.json beside the image, and customers point Imager
# at the rolling release asset. A manifest that contradicts the image
# fails this script, not someone's Imager.
python3 -I "$SCRIPT_DIR/make-manifest.py" "$SCRIPT_DIR/os.json" os.json \
	--extract-sha256 "$EXTRACT_SHA256" --extract-size "$EXTRACT_SIZE" \
	--download-size "$(stat -c %s ads-b-viewer-pi.img.xz)" \
	--release-date "$(date -u +%F)"
ls -la ads-b-viewer-pi.img.xz ads-b-viewer-pi.img.xz.sha256 os.json

# The script runs under sudo (the mount/losetup steps demand it), so every
# path it created — including the out-dir itself — is root-owned. Hand the
# artifacts back to the invoking user; the release job runs unprivileged
# and must be able to write release-notes.md into this directory.
if [ -n "${SUDO_USER:-}" ]; then
	chown -R "$SUDO_USER" .
fi
