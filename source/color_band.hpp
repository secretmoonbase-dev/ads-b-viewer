#pragma once

#include <expected>
#include <limits>
#include <string>
#include <string_view>
#include <vector>

namespace color_band {

	// The AGL color band table (stories 16-17, Decision 0006): a discrete
	// config table mapping altitude above ground level — alt - ground_elev_ft,
	// the Glossary's AGL — to an icon color.

	// Config shape: comma-separated bands '<lo>:<hi>=#RRGGBB', feet integers.
	// A band is half-open [lo, hi); a blank end is open: '15000:' covers
	// everything at or above, ':1000' covers everything below. Open ends land
	// as the int min/max sentinels below.
	inline constexpr int open_lo_ft = std::numeric_limits<int>::min();
	inline constexpr int open_hi_ft = std::numeric_limits<int>::max();

	struct Color {
		unsigned char r = 0;
		unsigned char g = 0;
		unsigned char b = 0;
	};

	struct Band {
		int lo_ft = 0;
		int hi_ft = 0;   // open top: open_hi_ft
		Color color;
	};

	// Sorted ascending, no gaps required, no overlap: enforced by parse_table.
	using Table = std::vector<Band>;

	// Story 17: with coloring off — or with no altitude at all — icons take
	// this one neutral color (CSS slategray, the same quiet family as tracks).
	inline constexpr Color neutral_rgb{0x70, 0x80, 0x90};

	// Parse the config value into bands. On failure the message names the
	// offending band and states the expected shape.
	std::expected<Table, std::string> parse_table(std::string_view spec);

	// The color of an AGL in feet: the first band with lo <= agl < hi,
	// neutral_rgb when no band covers.
	Color color_for(const Table& table, double agl);

	// AGL (Glossary): altitude above ground level, in feet.
	double agl_ft(int alt_ft, double ground_elev_ft);

}
