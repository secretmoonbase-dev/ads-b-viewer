#pragma once

#include <string>

namespace label {

	// Callsign labels below aircraft icons (story 18). Text selection and
	// placement are pure here; rasterizing the glyphs with vendored
	// stb_truetype lives in font_stb, beside SDL.

	// Text: the callsign with readsb's space padding trimmed; the radar id
	// when there is no callsign. Empty only when the aircraft carries neither,
	// which ingest already refuses.
	std::string text_of(const std::string& callsign, const std::string& radar_id);

	struct Box {
		int x = 0;
		int y = 0;
		int w = 0;
		int h = 0;
	};

	// Fixed gap between an icon's bottom edge and the label's top edge, px.
	inline constexpr int gap_px = 4;

	// The label box of size (text_w, text_h) centered horizontally on the
	// icon and hung gap_px below it. Integer centering truncates toward the
	// icon's left at odd widths — one pixel, written down.
	Box center_below(const Box& icon, int text_w, int text_h);

}
