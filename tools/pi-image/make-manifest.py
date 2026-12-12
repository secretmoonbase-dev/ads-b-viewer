#!/usr/bin/env python3
# make-manifest.py — one concern: fill the Imager custom-repository manifest
# (os.json template) with this bake's numbers, and verify what it wrote
# against the artifact before the release step can publish it. The static
# shape (name, description, url, devices, init_format) lives in the
# template as reviewable text; this script substitutes the placeholders,
# then re-reads the output and asserts it — a manifest that contradicts
# the image fails the bake, not someone's Imager. Field names, the
# os_list key and the device ids follow upstream's own live list
# (downloads.raspberrypi.com/os_list_imagingutility_v4.json, verified
# 2026-12-11); devices are the upstream id strings, not invented ones.
import argparse
import json
import re
import sys

SUPPORTED_DEVICES = {"pi3-64bit", "pi4-64bit", "pi5-64bit"}
ASSET_SUFFIX = "releases/latest/download/ads-b-viewer-pi.img.xz"


def fail(message):
	raise SystemExit(f"make-manifest.py: {message}")


def substitute(value, values):
	if isinstance(value, dict):
		return {k: substitute(v, values) for k, v in value.items()}
	if isinstance(value, list):
		return [substitute(v, values) for v in value]
	if isinstance(value, str) and value in values:
		return values[value]
	if isinstance(value, str) and value.startswith("__") and value.endswith("__"):
		fail(f"template placeholder {value} has no value from the bake")
	return value


def main():
	parser = argparse.ArgumentParser(description="fill + gate the Imager os.json manifest")
	parser.add_argument("template")
	parser.add_argument("out")
	parser.add_argument("--extract-sha256", required=True)
	parser.add_argument("--extract-size", required=True, type=int)
	parser.add_argument("--download-size", required=True, type=int)
	parser.add_argument("--release-date", required=True)
	args = parser.parse_args()

	if not re.fullmatch(r"[0-9a-f]{64}", args.extract_sha256):
		fail(f"extract sha256 is not 64 lowercase hex: {args.extract_sha256!r}")
	if not re.fullmatch(r"\d{4}-\d{2}-\d{2}", args.release_date):
		fail(f"release date is not YYYY-MM-DD: {args.release_date!r}")

	with open(args.template) as f:
		manifest = json.load(f)
	manifest = substitute(manifest, {
		"__EXTRACT_SIZE__": args.extract_size,
		"__EXTRACT_SHA256__": args.extract_sha256,
		"__DOWNLOAD_SIZE__": args.download_size,
		"__RELEASE_DATE__": args.release_date,
	})

	if set(manifest) != {"os_list"}:
		fail(f"manifest top level must hold exactly os_list, found: {sorted(manifest)}")
	entries = manifest["os_list"]
	if len(entries) != 1:
		fail(f"exactly one OS entry expected, found {len(entries)}")
	entry = entries[0]
	if entry.get("init_format") != "cloudinit":
		fail(f"init_format must be cloudinit (the base is cloud-init; the gear keys off it), found {entry.get('init_format')!r}")
	if set(entry.get("devices", [])) != SUPPORTED_DEVICES:
		fail(f"devices must be the upstream id strings {sorted(SUPPORTED_DEVICES)}, found {entry.get('devices')!r}")
	if not entry.get("url", "").endswith(ASSET_SUFFIX):
		fail(f"url must name the rolling-release asset ({ASSET_SUFFIX}), found {entry.get('url')!r}")

	with open(args.out, "w") as f:
		json.dump(manifest, f, indent=2)
		f.write("\n")

	# Re-read the written file: what ships is what gets asserted.
	with open(args.out) as f:
		written = json.load(f)["os_list"][0]
	for key, expected in (
		("extract_sha256", args.extract_sha256),
		("extract_size", args.extract_size),
		("image_download_size", args.download_size),
		("release_date", args.release_date),
	):
		if written.get(key) != expected:
			fail(f"written manifest {key} is {written.get(key)!r}, the bake artifact says {expected!r}")
	sizes = (args.extract_size, args.download_size)
	if sizes[1] <= 0 or sizes[0] <= sizes[1]:
		fail(f"sizes implausible: uncompressed {sizes[0]} vs download {sizes[1]}")
	print(f"make-manifest.py: {args.out} gates green (extract {args.extract_size} B, sha {args.extract_sha256[:12]}…, download {args.download_size} B, released {args.release_date})")


if __name__ == "__main__":
	main()
