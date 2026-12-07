// status_bar.cpp - the chip's numbers and geometry. std::format and integer
// arithmetic only; the one OS call is localtime_r for the clock text, fed by
// a snapshot's "now" and nothing else - the module never reads a wall clock
// or a steady clock (Decision 0014: replayed files show their recorded time).
#include "status_bar.hpp"

#include <array>
#include <ctime>
#include <format>
#include <string_view>

namespace status_bar {

	namespace {

		// The chip's own chrome constants, px: inner text padding, and the gap
		// to the gear - toggle_panel's documented 8 px gap, so chip and gear
		// read as one row of chrome (Decision 0014).
		constexpr int chip_pad_px = 8;
		constexpr int gear_to_chip_gap_px = 8;

		// Placeholder texts shown before the first accepted snapshot - the
		// bar is never blank, and every placeholder says what is missing.
		constexpr const char* clock_placeholder = "-- --- --:--:--";
		constexpr const char* rate_placeholder = "-- msg/s";
		constexpr const char* freshest_placeholder = "no fix data";

		// Month abbreviations for the clock's "DMMMYY" date (owner's format,
		// e.g. "8Nov26") - explicit table, no locale or chrono calendar code.
		constexpr std::array<std::string_view, 12> month_names = {"Jan", "Feb",
		"Mar", "Apr", "May", "Jun", "Jul", "Aug", "Sep", "Oct", "Nov", "Dec"};

	}

	Msg_rate sample(const Msg_rate& prev, const ingest::Snapshot& next) {
		// State out always describes `next`, measured or not: the counter and
		// "now" rebaseline on every accepted snapshot, so a reset or a torn
		// stretch poisons exactly one pair, not the run.
		Msg_rate now{.messages = next.messages, .now_secs = next.now_secs};
		if (prev.messages && next.messages && prev.now_secs &&
		next.now_secs > *prev.now_secs && *next.messages >= *prev.messages) {
			// Whole-message delta over a strictly positive time delta. Equal
			// counters measure a true 0.0; a reset (cur < prev) stays unknown
			// rather than reporting a negative rate; same-"now" is refused
			// above, so this division is never by zero.
			const double dm = static_cast<double>(*next.messages - *prev.messages);
			const double dt = next.now_secs - *prev.now_secs;
			now.per_s = dm / dt;
		}
		return now;
	}

	Stats stats_of(const track_store::Store& store, const viewport::State& view,
	const Msg_rate& rate) {
		Stats stats{.clock_text = clock_placeholder,
		.aircraft_text = "0/0", .rate_text = rate_placeholder,
		.freshest_text = freshest_placeholder};

		if (rate.now_secs) {
			// Snapshot seconds -> local wall time, rendered field by field:
			// explicit numbers, no chrono timezone machinery. localtime_r
			// (POSIX) is the reentrant form; this app is single-threaded
			// here, but the reentrant call is the cheap, correct one.
			const std::time_t when = static_cast<std::time_t>(*rate.now_secs);
			std::tm local{};
			localtime_r(&when, &local);
			stats.clock_text = std::format("{}{}{:02} {:02}:{:02}:{:02}",
			local.tm_mday, month_names[local.tm_mon],
			(local.tm_year + 1900) % 100,
			local.tm_hour, local.tm_min, local.tm_sec);
		}

		int in_view = 0;
		int with_position = 0;
		double freshest_secs = -1.0; // -1 = none seen yet, the Aircraft convention
		for (const auto& slot : store.entries()) {
			const ingest::Aircraft& state = slot.second.state;
			if (state.lat && state.lon) {
				++with_position;
				if (viewport::in_viewport(view, *state.lat, *state.lon)) {
					++in_view;
				}
			}
			if (state.seen_secs >= 0.0 &&
			(freshest_secs < 0.0 || state.seen_secs < freshest_secs)) {
				freshest_secs = state.seen_secs;
			}
		}
		stats.aircraft_text = std::format("{}/{}", in_view, with_position);
		if (freshest_secs >= 0.0) {
			stats.freshest_text = std::format("{:.1f} s", freshest_secs);
		}

		if (rate.per_s) {
			stats.rate_text = std::format("{:.1f} msg/s", *rate.per_s);
		}
		return stats;
	}

	std::string range_label(const color_band::Band& band) {
		// A half-open band [lo, hi): a closed pair reads "lo-hi ft"; an open
		// top says every altitude at or above, an open bottom says every
		// altitude below. Both-open is the degenerate "all altitudes" band -
		// legal in the table, labelled plainly.
		if (band.lo_ft == color_band::open_lo_ft &&
		band.hi_ft == color_band::open_hi_ft) {
			return "all ft";
		}
		if (band.lo_ft == color_band::open_lo_ft) {
			return std::format("<{} ft", band.hi_ft);
		}
		if (band.hi_ft == color_band::open_hi_ft) {
			return std::format("{}+ ft", band.lo_ft);
		}
		return std::format("{}-{} ft", band.lo_ft, band.hi_ft);
	}

	Chip chip_box(const std::vector<int>& text_w, int gap_px,
	const toggle_panel::Rect& gear) {
		// The bar grows leftward from its fixed right edge, so the gear's
		// position never moves no matter how wide the texts get (the fit
		// budget in the header says it always stays inside a ratified
		// window at 14 px text).
		Chip chip;
		int width = 0;
		if (!text_w.empty()) {
			width = 2 * chip_pad_px;
			for (const int w : text_w) {
				width += w;
			}
			width += gap_px * (static_cast<int>(text_w.size()) - 1);
		}
		const int right = gear.x - gear_to_chip_gap_px;
		chip.box = {.x = right - width, .y = gear.y, .w = width, .h = gear.h};
		int x = chip.box.x + chip_pad_px;
		for (const int w : text_w) {
			chip.text_x.push_back(x);
			x += w + gap_px;
		}
		return chip;
	}

}
