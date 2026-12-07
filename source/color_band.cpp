#include "color_band.hpp"

#include <charconv>
#include <expected>
#include <optional>
#include <string>
#include <string_view>

namespace color_band {

	namespace {

		// Spaces around items and band ends are the operator's formatting,
		// not data.
		std::string_view trim(std::string_view text) {
			while (!text.empty() && (text.front() == ' ' || text.front() == '\t')) {
				text.remove_prefix(1);
			}
			while (!text.empty() && (text.back() == ' ' || text.back() == '\t')) {
				text.remove_suffix(1);
			}
			return text;
		}

		// Whole-token feet: std::from_chars must consume the text entirely,
		// so "5000x" is rejected (viewer_config precedent).
		std::optional<int> feet_of(std::string_view text) {
			if (text.empty()) {
				return std::nullopt;
			}
			int out = 0;
			const char* first = text.data();
			const char* last = first + text.size();
			const auto result = std::from_chars(first, last, out);
			if (result.ec != std::errc{} || result.ptr != last) {
				return std::nullopt;
			}
			return out;
		}

		// '#RRGGBB': six hex digits, read digit by digit — explicit, no
		// implicit conversion tricks (rule 5).
		std::optional<Color> hex_of(std::string_view text) {
			if (text.size() != 7 || text.front() != '#') {
				return std::nullopt;
			}
			unsigned value = 0;
			for (std::size_t i = 1; i < 7; ++i) {
				const char c = text[i];
				unsigned digit = 0;
				if (c >= '0' && c <= '9') {
					digit = static_cast<unsigned>(c - '0');
				}
				else if (c >= 'a' && c <= 'f') {
					digit = static_cast<unsigned>(c - 'a') + 10U;
				}
				else if (c >= 'A' && c <= 'F') {
					digit = static_cast<unsigned>(c - 'A') + 10U;
				}
				else {
					return std::nullopt;
				}
				value = value * 16U + digit;
			}
			return Color{
			static_cast<unsigned char>(value >> 16),
			static_cast<unsigned char>((value >> 8) & 0xFFU),
			static_cast<unsigned char>(value & 0xFFU)};
		}

		// A blank end is an open end (header's sentinels), not a missing value.
		std::optional<int> end_of(std::string_view text, int open_value) {
			if (text.empty()) {
				return open_value;
			}
			return feet_of(text);
		}

		std::expected<Band, std::string> band_of(std::string_view item) {
			// Fail-fast wording (viewer_config precedent): name the offender,
			// state the expectation, quote what arrived — per failing part.
			const std::string where = "band table item '" + std::string(item) + "'";
			const std::size_t eq = item.find('=');
			const std::size_t colon = item.find(':');
			if (eq == std::string_view::npos) {
				return std::unexpected(where +
				": expected a band '<lo>:<hi>=#RRGGBB' (missing '=')");
			}
			if (colon == std::string_view::npos) {
				return std::unexpected(where +
				": expected a band '<lo>:<hi>=#RRGGBB' (missing ':')");
			}
			if (item.find('=', eq + 1) != std::string_view::npos ||
			item.find(':', colon + 1) != std::string_view::npos)
			{
				return std::unexpected(where +
				": expected a band '<lo>:<hi>=#RRGGBB' (exactly one ':' and one '=')");
			}
			const std::string_view lo_text = trim(item.substr(0, colon));
			const std::string_view hi_text = trim(item.substr(colon + 1, eq - colon - 1));
			const std::string_view color_text = trim(item.substr(eq + 1));
			const std::optional<int> lo = end_of(lo_text, open_lo_ft);
			if (!lo) {
				return std::unexpected(where +
				": expected lo to be an integer in feet, got '" + std::string(lo_text) + "'");
			}
			const std::optional<int> hi = end_of(hi_text, open_hi_ft);
			if (!hi) {
				return std::unexpected(where +
				": expected hi to be an integer in feet, got '" + std::string(hi_text) + "'");
			}
			const std::optional<Color> color = hex_of(color_text);
			if (!color) {
				return std::unexpected(where +
				": expected the color as hex '#RRGGBB', got '" + std::string(color_text) + "'");
			}
			// A closed range must run upward; open ends skip the check.
			if (*lo != open_lo_ft && *hi != open_hi_ft && *hi <= *lo) {
				return std::unexpected(where + ": expected hi above its lo");
			}
			return Band{*lo, *hi, *color};
		}

	}

	std::expected<Table, std::string> parse_table(std::string_view spec) {
		if (trim(spec).empty()) {
			return std::unexpected(
			"band table: expected at least one band, got ''");
		}
		Table table;
		std::size_t start = 0;
		while (true) {
			const std::size_t comma = spec.find(',', start);
			const std::string_view item = trim(spec.substr(start,
			comma == std::string_view::npos ? std::string_view::npos
			: comma - start));
			auto band = band_of(item);
			if (!band) {
				return std::unexpected(band.error());
			}
			// Bands partition the sky: ascending, and a lo may touch the
			// previous hi but never start below it.
			if (!table.empty() && band->lo_ft < table.back().hi_ft) {
				return std::unexpected("band table item '" + std::string(item) +
				"': expected bands ascending without overlap (lo >= previous hi)");
			}
			table.push_back(*band);
			if (comma == std::string_view::npos) {
				break;
			}
			start = comma + 1;
		}
		return table;
	}

	Color color_for(const Table& table, double agl) {
		for (const Band& band : table) {
			// Half-open [lo, hi): the lo belongs to this band, the hi to the
			// next one — written down in the header.
			if (static_cast<double>(band.lo_ft) <= agl &&
			agl < static_cast<double>(band.hi_ft))
			{
				return band.color;
			}
		}
		return neutral_rgb;
	}

	double agl_ft(int alt_ft, double ground_elev_ft) {
		return static_cast<double>(alt_ft) - ground_elev_ft;
	}

}
