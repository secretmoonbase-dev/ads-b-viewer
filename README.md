# ads-b-viewer

[![pi-image](https://github.com/secretmoonbase-dev/ads-b-viewer/actions/workflows/pi-image.yml/badge.svg)](https://github.com/secretmoonbase-dev/ads-b-viewer/actions/workflows/pi-image.yml)
[![latest release](https://img.shields.io/github/v/release/secretmoonbase-dev/ads-b-viewer?label=card%20image)](https://github.com/secretmoonbase-dev/ads-b-viewer/releases/latest)

A fullscreen ADS-B map for a Raspberry Pi touchscreen kiosk. It reads your own
receiver's aircraft snapshot and paints the sky around you: a real street map,
nearby aircraft as icons colored by altitude, and the flight paths they have
flown trailing behind them. Drag to pan, pinch (or scroll) to zoom, tap an
aircraft for a stats card with its photo. It also runs as a windowed app on any
SDL2 desktop.

Aircraft data comes entirely from your own receiver — the only network traffic
is map tiles (OpenStreetMap) and aircraft photos (PlaneSpotters.net).

## Hardware

The kiosk card is built for exactly this kit:

- **Raspberry Pi 4** — the image is stock 64-bit Raspberry Pi OS Lite (arm64)
- **FlightAware Pro Stick Plus** (a 1090 MHz ADS-B USB dongle) with a
  1090 MHz antenna — [flightaware.store](https://flightaware.store/products/pro-stick-plus)
- **10" touchscreen** — ELECROW 1280x800 portable monitor, video over HDMI,
  capacitive touch over USB — [Amazon](https://www.amazon.com/ELECROW-Portable-Monitor-1280x800-Raspberry/dp/B0BHHQLKPY)

The card carries the viewer **and the receiver stack** (readsb): plug in the
Pro Stick Plus and the viewer picks up `/run/readsb/aircraft.json` on its own,
with zero configuration and nothing listening on the network. The USB dongle
is the only physical thing left to install. Without a stick the map still
boots on its built-in defaults, so you can see the whole UI before buying the
dongle.

## Install — write the card and go

1. Download **`ads-b-viewer-pi.img.xz`** from the
   [latest release](https://github.com/secretmoonbase-dev/ads-b-viewer/releases/latest)
   — the release page carries its sha256.
2. Write it to a microSD card with Raspberry Pi Imager
   (OS → *Raspberry Pi OS (other)* → **Use custom**), balenaEtcher, or `dd`.
3. Plug in the Pro Stick Plus, attach the antenna, connect the display,
   power up.

The card autologs into the console, starts the labwc Wayland session, and
opens the viewer fullscreen. There is deliberately no config file on the card:
the viewer logs the defaults it is using to `ads-b-viewer.log` in the kiosk
user's home and opens the map at a stand-in location. Drag to your location
and lift a finger — your home position is saved to the card, and taps open
the plane card.

**Raspberry Pi Imager customization: supported.** Its OS customization settings
(gear icon: wifi, hostname, SSH, your own username) are stock OS behavior, and
the kiosk follows the first user — the console account the OS creates, by uid,
wherever the OS renames it — so a customized card of any username still boots
straight to the fullscreen map. Two honest caveats, both upstream of this
image: the base OS's own path from Imager's wifi settings to NetworkManager is
broken as shipped (confirmed on stock Raspberry Pi OS, not just this image), so
the card carries its own wifi-seed converter to make customization land; and
Imager's versions disagree about wifi — versions before 2.0.12 wrote a
derived key instead of the passphrase you typed, and current versions gray
out the customization gear for custom images.

The intended flow is write-and-boot: most users enter wifi in the
customizer once and never touch anything else. The two upstream breakages
above hit some Imager versions, so if yours mangles or skips the wifi step,
there is a 30-second manual fallback — after writing the card, open the
boot partition and create `network-config` with:

```
version: 2
wifis:
  wlan0:
    access-points:
      "YourSSID":
        password: "your passphrase"
```

The card reads that file at every boot. (`userconf.txt` on the same partition
sets the first user and password the same way, without Imager.) With the repo
checked out, `sudo tools/pi-image/seed-card.sh /run/media/…/bootfs` writes
that file for you in one command — ask it for your network, mount the written
card, done.

One safety note: an uncustomized card boots on wired ethernet with the
first-boot wizard pre-answered, the first user's password randomized when the
image is built, and SSH disabled. Customization is the supported way to enable
SSH and set a known password before putting this card on a network you do not
own.

## Building from source

Debian/Ubuntu dependencies:

    sudo apt install g++ make pkg-config \
      libsdl2-dev libsdl2-image-dev libcurl4-openssl-dev

C++23 needs the g++ from Debian 13 / Ubuntu 24.04 or newer. The third-party
dependencies (nlohmann/json, stb_truetype, qrcodegen) are vendored under
`source/third_party/`.

    make test   # build and run the unit-test suite (pure core: no network, no display)
    make app    # build build/ads-b-viewer
    make probe  # live-check harnesses: tile fetch, render, photo chain

    ./build/ads-b-viewer [--fullscreen] [--record file.jsonl | --replay file.jsonl]

Layout: `source/` is all C++23 code with its unit tests in `source/tests/`;
`fixtures/` holds recorded receiver snapshots and edge-case JSONL used as
replay test input; `tools/pi-image/` bakes the SD-card image — the GitHub
workflow in `.github/workflows/pi-image.yml` runs it on every push to `main`
(test suite gates the release first), and you can bake one yourself with
`tools/pi-image/make-image.sh` on an arm64 Debian host.

## Configuration

`~/.config/ads-b-viewer/config.kv` — one `key = value` per line. With no
config file the viewer warns on stderr, logs the defaults it booted on, and
starts anyway: the map site comes from the receiver's own position in
`/etc/default/readsb` when it names one, else a Minneapolis, MN stand-in.
Once the file exists it is strict — every key is required, and a malformed or
missing one refuses startup naming what was expected.

Keys: `lat`, `lon`, `ground_elev_ft`, `status_url` (readsb snapshot: a file
path or a localhost URL), `width`, `height`, `zoom_min`, `zoom_max`,
`zoom_default`, `track_unheard_secs`, `touch_tap_ms`, `tile_cache_max`,
`tile_rate_per_s`, `font_path`, `color_bands`, `coloring`, `labels`,
`tracks`, `photos`, `user_agent`.

## External services, deliberately

- **Map tiles:** `tile.openstreetmap.org` only, rate-limited and cached to disk.
- **Aircraft photos:** the PlaneSpotters.net public photo API. The `photos`
  key gates it, and turning it on requires a `user_agent` carrying a contact
  email or URL, per their terms; photos are memory-only, credited, never
  cached to disk. The shipped contact is this repo itself —
  `user_agent = ads-b-viewer/0.1 (+https://github.com/secretmoonbase-dev/ads-b-viewer)` —
  so any API question arrives as a repo issue.
- **Receiver:** the status source is a local file path or a localhost URL
  only — anything else is rejected at startup by design.

## License

MIT — see [LICENSE](LICENSE).
