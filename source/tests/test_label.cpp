// test_label.cpp - the callsign label seam (story 18): label text selection
// (trimmed callsign, radar id fallback) and the label box placed below an
// icon. Glyph rasterizing lives in font_stb (stb_truetype), not here.
// Run from the project root (make test).
#include "check.hpp"
#include "label.hpp"

namespace {

	using check::report;

}

int main() {
	// readsb space-pads flight to 8 chars; padding is not part of the label.
	report(label::text_of("EDGE01  ", "") == "EDGE01",
	"padded callsign is trimmed");
	report(label::text_of("  SKEW1 ", "") == "SKEW1",
	"callsign padded on both ends is trimmed");
	report(label::text_of("", "AAA11") == "AAA11",
	"no callsign falls back to the radar id");
	report(label::text_of("        ", "BB222") == "BB222",
	"all-space callsign falls back to the radar id too");
	report(label::text_of("EDGE01", "AAA11") == "EDGE01",
	"callsign wins over radar id when both are present");

	// Story 18: the label hangs below the icon, centered on its column, at a
	// fixed gap. Worked example: 24x24 icon at (100, 100), 40x12 label =>
	// x = 100 + 12 - 20 = 92, y = 100 + 24 + 4 = 128.
	const label::Box icon{100, 100, 24, 24};
	const auto under = label::center_below(icon, 40, 12);
	report(under.x == 92 && under.y == 128 && under.w == 40 && under.h == 12,
	"label is centered below the icon at the fixed gap");
	// Odd widths truncate toward the icon's left, one pixel, per the header.
	const label::Box odd_icon{100, 100, 25, 25};
	const auto odd = label::center_below(odd_icon, 41, 11);
	report(odd.x == 92 && odd.y == 129 && odd.w == 41 && odd.h == 11,
	"odd-width centering truncates one pixel left, documented");

	return check::summary("test_label");
}
