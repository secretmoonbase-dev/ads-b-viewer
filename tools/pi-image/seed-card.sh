#!/bin/sh
# seed-card — restore the customization workflow Raspberry Pi Imager
# lost, for the one setting that matters on this card: wifi. Evidence
# (hardware rounds, 2026-12-11): Imager before 2.0.12 writes a
# PBKDF2-DERIVED key instead of the typed passphrase into the seed
# (upstream's own v2.0.12 release note), and current Imager grays out
# OS customization for custom images entirely. Either way the key that
# must reach the card gets mangled or never asked. So seed it
# yourself, after the write, on the boot FAT — the card's wifi-seed
# hook converts it to NetworkManager keyfiles at every boot.
#
#   sudo tools/pi-image/seed-card.sh /run/media/<you>/bootfs
#
# Run against the freshly written (or any) card while it is mounted;
# re-running with a new network just replaces the seed (the hook only
# creates keyfiles for SSIDs not already in system-connections, so
# edit or delete the old keyfile on the card to change a live network).
set -eu

BOOTFS=${1:?usage: sudo tools/pi-image/seed-card.sh <mounted-bootfs-dir>}
[ -d "$BOOTFS" ] || { echo "seed-card: not a directory: $BOOTFS" >&2; exit 1; }
# The bake puts userconf.txt on every card's boot FAT; its absence means
# this is not a written ads-b-viewer card (or not the boot partition).
[ -f "$BOOTFS/userconf.txt" ] \
	|| { echo "seed-card: no userconf.txt here — flash the card first, and point at the BOOT partition" >&2; exit 1; }

printf 'SSID: '
read -r ssid
printf 'wifi password (input hidden): '
# /bin/sh read has no -s (dash); mask via the tty, tolerate no-tty use.
trap 'stty echo 2>/dev/null || true' EXIT INT TERM
stty -echo 2>/dev/null || true
read -r psk
stty echo 2>/dev/null || true
echo
[ -n "$ssid" ] && [ -n "$psk" ] || { echo "seed-card: empty SSID or password" >&2; exit 1; }
# Quote characters would break the YAML shape the card's hook parses —
# reject at the boundary instead of writing a seed that fails silently.
case "$ssid$psk" in
	*'"'*) echo 'seed-card: double-quote in SSID or password is not supported' >&2; exit 1 ;;
esac

tmp="$BOOTFS/.network-config.XXXXXX"
tmp=$(mktemp "$tmp") || { echo "seed-card: cannot write to $BOOTFS" >&2; exit 1; }
# The exact cloud-init v2 shape Imager writes and the hook parses — the
# base OS's own seed path would consume it too, if it were not broken
# as shipped (netplan_nm_patch missing, no NM wireless renderer).
printf 'version: 2\nwifis:\n  wlan0:\n    dhcp4: true\n    optional: true\n    access-points:\n      "%s":\n        password: "%s"\n' "$ssid" "$psk" >"$tmp"
chmod 644 "$tmp"
mv "$tmp" "$BOOTFS/network-config"
# FAT write must be on the card before it is pulled.
sync

echo "seed-card: wrote $BOOTFS/network-config for SSID $ssid."
echo "The card converts it at every boot; uncustomized boot keeps wifi from this file."
