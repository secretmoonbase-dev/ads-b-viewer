#pragma once

// status_bar - the map's heartbeat text (Issue 06): counts, rate, clock,
// fix age, and the chip geometry that holds them beside the gear. Pure:
// strings and rectangles out of store + viewport + rate state - std::format
// only, no SDL, no clock reads, no I/O. Drawing the chip is chrome's;
// advancing the rate state is the loop's. Time enters only as a snapshot's
// "now" (Decision 0014): replayed files show their recorded time, honest.

#include "color_band.hpp"
#include "ingest.hpp"
#include "toggle_panel.hpp"
#include "track_store.hpp"
#include "viewport.hpp"

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace status_bar {

	// The message-rate state, carried from snapshot to snapshot: the newest
	// accepted snapshot's cumulative counter and time, plus the rate that
	// pair measured. std::nullopt means "not measurable" and the chip shows
	// "-- msg/s" - never a 0/s lie for a torn, unchanged or counter-less
	// stretch. sample is pure state in / state out; the caller keeps the
	// result. Rules, all deliberate:
	// - counter present in both snapshots and time strictly moved:
	//   rate = delta messages / delta seconds (a true 0.0 is honest).
	// - counter reset (readsb restart, cur < prev): rate unknown for this
	//   pair, and the new value rebaselines the next one.
	// - same-"now" rewrite (delta seconds <= 0): rate unknown - never
	//   divide by zero.
	// - counter absent on either side (pre-counter recorded files, 0010):
	//   rate unknown, rebaseline from whatever arrives.
	struct Msg_rate {
		std::optional<std::int64_t> messages; // cumulative counter, newest accepted
		std::optional<double> now_secs;       // that snapshot's "now"
		std::optional<double> per_s;          // measured rate; nullopt = unknown
	};

	Msg_rate sample(const Msg_rate& prev, const ingest::Snapshot& next);

	// The chip's four texts, recomputed from live state whenever asked -
	// counts follow every pan, the clock and rate only move with accepted
	// snapshots. Before the first snapshot everything is a placeholder:
	// "-- --- --:--:--", "0/0", "-- msg/s", "no fix data".
	struct Stats {
		std::string clock_text;    // "DMMMYY HH:MM:SS" of the newest snapshot ("8Nov26 16:11:32")
		std::string aircraft_text; // "in/total": with a position, in the viewport / with a position
		std::string rate_text;     // "N.N msg/s" or "-- msg/s"
		std::string freshest_text; // newest fix age "N.N s", or "no fix data"
	};

	Stats stats_of(const track_store::Store& store, const viewport::State& view,
	const Msg_rate& rate);

	// One band's legend line: "lo-hi ft"; an open end reads "<hi ft" or
	// "lo+ ft" (>= reads as "+": pure ASCII, every font has it).
	std::string range_label(const color_band::Band& band);

	// The gap between the chip's texts (Decision 0014): chrome rasterizes
	// each text and calls chip_box with this same constant and those measured
	// widths, so the drawn positions and the geometry agree by construction.
	inline constexpr int chip_text_gap_px = 12;

	// The chip's geometry (Decision 0014): a bar of height gear.h whose right
	// edge sits 8 px left of the gear, on the gear's row - y 12..48 in every
	// ratified layout, clear of the panel that starts at y 56. Inside, the
	// texts sit left-to-right at their measured widths with gaps between.
	// Chip width = pad + widths + gaps + pad; at 14 px text it budgets
	// ~400 px, so the left edge stays well inside any ratified window - no
	// clipping rule, written down.
	struct Chip {
		toggle_panel::Rect box;   // the drawn bar
		std::vector<int> text_x;  // left x of each text, chip_box's input order
	};

	Chip chip_box(const std::vector<int>& text_w, int gap_px,
	const toggle_panel::Rect& gear);

}
