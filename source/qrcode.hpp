#pragma once

// qrcode.hpp - QR encoding, pure (Issue 12, Decision 0016): text in, a
// module matrix out, for the stats card's photo-page link-back. The
// encoder itself is vendored upstream (source/third_party/nayuki, MIT);
// this module is the thin house seam: std::optional out, exceptions stop
// here, no SDL, no pixels. Chrome blits the bitmap; plane_panel::qr_fit
// sizes it and counts the quiet zone.

#include <optional>
#include <string>
#include <vector>

namespace qrcode {

	// The square module matrix, row-major: dark's (y * size + x) entry is
	// the module at column x, row y. No quiet zone - the layout's qr_fit
	// owns the 4-module border and the pixel scale.
	struct Bitmap {
		int size = 0;
		std::vector<bool> dark;
	};

	// Encode text at medium error correction with the smallest version
	// that fits (QR's own rule; encodeText picks the most compact mode).
	// nullopt when the text cannot be encoded at all - too long even for
	// version 40 - and the caller degrades visibly, never silently
	// truncates a link (Decision 0016's link back has to be honest).
	std::optional<Bitmap> encode(const std::string& text);

}
