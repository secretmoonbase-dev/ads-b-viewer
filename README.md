# ads-b-viewer

A graphical front end viewer for ADS-B data: a real map of the location this device runs
at, zoomable in and out; aircraft shown as icons that can be colored by height off the
ground; recorded flight paths drawn on the map. Built for a touchscreen kiosk (pan, pinch
zoom, tap-a-plane-for-stats card with photo) but it runs on any SDL2 desktop.

## Layout

- `source/` — all C++23 code; unit tests in `source/tests/`, vendored deps in
  `source/third_party/` (nlohmann/json, stb_truetype, Nayuki qrcodegen), small live
  check tools in `source/tools/`
- `fixtures/` — recorded receiver snapshots and edge-case JSONL, used as replay test input

## Build and run

Prerequisites: g++ 13 or newer (C++23), and the SDL2 + libcurl dev packages — on
Debian/Ubuntu: `libsdl2-dev libsdl2-image-dev libcurl-openssl-dev`.

    make test   # build and run the whole unit-test suite (pure core: no network, no display)
    make probe  # live-check harnesses: tile fetch, render, photo chain
    make app    # build build/ads-b-viewer

    ./build/ads-b-viewer [--fullscreen] [--record file.jsonl | --replay file.jsonl]

## Config

`~/.config/ads-b-viewer/config.kv` — one `key = value` per line. **No config yet? The
viewer warns on stderr and boots on built-in defaults** (Decision 0017): the map site
comes from the receiver's own position in `/etc/default/readsb` when it names one,
else a Minneapolis, MN stand-in. Once the file exists it is strict — every key is
required, and a malformed or missing one refuses startup naming what was expected.
Keys: `lat`, `lon`, `ground_elev_ft`, `status_url` (readsb snapshot: a file path or a
localhost URL), `width`, `height`, `zoom_min`, `zoom_max`, `zoom_default`,
`track_unheard_secs`, `touch_tap_ms`, `tile_cache_max`, `tile_rate_per_s`, `font_path`,
`color_bands`, `coloring`, `labels`, `tracks`, `photos`, `user_agent`.

## External services, deliberately

- **Map tiles:** `tile.openstreetmap.org` only, rate-limited (Decision 0008).
- **Aircraft photos:** `api.planespotters.net` (Decision 0016) — the `photos` key gates it,
  and turning it on requires a `user_agent` carrying a contact email or URL, per their
  terms; photos are memory-only, credited, never cached to disk. The shipped contact is
  this repo itself — `user_agent = ads-b-viewer/0.1 (+https://github.com/secretmoonbase-dev/ads-b-viewer)` —
  so any API question arrives as a repo issue.
- **Receiver:** the status source is a local file path or a localhost URL only
  (Decision 0010) — anything else is rejected at startup by design.

## Raspberry Pi kiosk card

Every push to `main` bakes a ready-to-flash card and publishes it as the repo's
latest release: grab **`ads-b-viewer-pi.img.xz`** from
[the latest release](https://github.com/secretmoonbase-dev/ads-b-viewer/releases/latest)
(in Imager: OS → "Raspberry Pi OS (other)" → *Use custom*), write it to an SD
card, boot the Pi with a panel attached. The card logs into the console, starts
labwc, and opens the viewer fullscreen — no config on the card: it boots on
built-in defaults (Decision 0017), and the first pan-then-lift writes your home
position. Live aircraft need your own receiver stack (readsb/tar1090); the
viewer finds `/run/readsb/aircraft.json` with no config at all. Baking details:
`tools/pi-image/`.

## License

MIT — see [LICENSE](LICENSE).
