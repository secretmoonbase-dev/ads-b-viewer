// test_color_band.cpp - the AGL color band table seam (stories 16-17): a
// discrete config band table parses into ascending half-open AGL bands, maps
// an AGL in feet to its band color, and hands back the neutral color when no
// band covers. Run from the project root (make test).
#include "check.hpp"
#include "color_band.hpp"

namespace {

	using check::report;
	using color_band::Color;

	bool same(const Color& a, const Color& b) {
		return a.r == b.r && a.g == b.g && a.b == b.b;
	}

	const Color blue{0x4A, 0x90, 0xD9};
	const Color green{0x50, 0xC8, 0x78};
	const Color amber{0xFF, 0xD2, 0x3F};

}

int main() {
	// A ratified band table parses into bands with exact ends and colors.
	// 18000:= is the open top band: everything at or above 18000 ft.
	const auto table = color_band::parse_table(
	"0:8000=#4A90D9,8000:18000=#50C878,18000:=#FFD23F");
	report(static_cast<bool>(table), "band table parses");
	if (table) {
		const bool shape = table->size() == 3 &&
		(*table)[0].lo_ft == 0 && (*table)[0].hi_ft == 8000 &&
		same((*table)[0].color, blue) &&
		(*table)[1].lo_ft == 8000 && (*table)[1].hi_ft == 18000 &&
		same((*table)[1].color, green) &&
		(*table)[2].lo_ft == 18000 &&
		same((*table)[2].color, amber);
		report(shape, "bands carry exact ends and colors");

		// Lookup is half-open [lo, hi): the lo belongs to the band, the hi
		// belongs to the next one. Story 16: read height off the ground.
		report(same(color_band::color_for(*table, 0.0), blue),
		"agl at a band's lo takes that band");
		report(same(color_band::color_for(*table, 7999.9), blue) &&
		same(color_band::color_for(*table, 8000.0), green),
		"agl reaching a band's hi moves to the next band");
		report(same(color_band::color_for(*table, 18000.0), amber) &&
		same(color_band::color_for(*table, 60000.0), amber),
		"open top band covers everything at or above its lo");

		// Story 17's off-switch color and uncovered AGL: one neutral answer.
		report(same(color_band::color_for(*table, -1.0),
		color_band::neutral_rgb),
		"agl below every band falls back to neutral");
	}

	// An open bottom band ":hi=" covers arbitrarily low agl, below ground too.
	const auto low = color_band::parse_table(":1000=#101010,1000:=#202020");
	report(low && same(color_band::color_for(*low, -999999.0),
	Color{0x10, 0x10, 0x10}), "open bottom band covers arbitrarily low agl");

	// AGL is altitude above ground level (Glossary): alt - ground_elev_ft.
	report(color_band::agl_ft(33800, 115.0) == 33685.0,
	"agl_ft subtracts the config ground elevation");

	// A band table is a table: at least one band, each hi above its lo, bands
	// ascending without overlap. Story 16's "read height off the ground as a
	// color" only holds if the bands partition the sky.
	auto want_error = [](const std::string& err, std::string_view part1,
	std::string_view part2)
	{
		return err.find(part1) != std::string::npos &&
		err.find(part2) != std::string::npos;
	};
	const auto empty = color_band::parse_table("");
	report(!empty && want_error(empty.error(), "at least one band", "got ''"),
	"empty band table refused, naming the expectation");
	const auto inverted = color_band::parse_table("5000:0=#AABBCC");
	report(!inverted && want_error(inverted.error(), "5000:0", "above its lo"),
	"band with hi below its lo refused, naming the band");
	const auto crossed = color_band::parse_table(
	"0:10000=#AABBCC,5000:20000=#DDDDDD");
	report(!crossed && want_error(crossed.error(), "5000:20000", "overlap"),
	"overlapping bands refused, naming the offender");
	const auto out_of_order = color_band::parse_table("18000:=#AABBCC,0:18000=#DDDDDD");
	report(!out_of_order && want_error(out_of_order.error(), "0:18000", "overlap"),
	"out-of-order bands refused, naming the offender");
	// Touching ends are the norm, not an overlap: 8000 is one band's hi and
	// the next band's lo (the parse test above relies on it).
	const auto contiguous = color_band::parse_table("0:8000=#AABBCC,8000:=#DDDDDD");
	report(static_cast<bool>(contiguous), "bands that touch at an end are accepted");

	// Each malformed part names its own failure (rule 4: reject with a message
	// that says what was expected): delimiters, feet integers, hex color.
	const auto no_eq = color_band::parse_table("0:5000");
	report(!no_eq && want_error(no_eq.error(), "0:5000", "missing '='"),
	"band without '=' says the '=' is missing");
	const auto no_colon = color_band::parse_table("0500=#AABBCC");
	report(!no_colon && want_error(no_colon.error(), "expected", "missing ':'"),
	"band without ':' says the ':' is missing");
	const auto junk_lo = color_band::parse_table("abc:5000=#AABBCC");
	report(!junk_lo && want_error(junk_lo.error(), "abc:5000", "integer"),
	"non-integer lo names the integer expectation");
	const auto junk_hi = color_band::parse_table("0:5000x=#AABBCC");
	report(!junk_hi && want_error(junk_hi.error(), "5000x", "integer"),
	"non-integer hi names the integer expectation");
	const auto no_hash = color_band::parse_table("0:5000=4A90D9");
	report(!no_hash && want_error(no_hash.error(), "4A90D9", "hex"),
	"color without '#' names the hex color expectation");
	const auto bad_hex = color_band::parse_table("0:5000=#4A90ZZ");
	report(!bad_hex && want_error(bad_hex.error(), "4A90ZZ", "hex"),
	"non-hex digits name the hex color expectation");

	return check::summary("test_color_band");
}
