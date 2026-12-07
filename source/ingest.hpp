#pragma once

#include <cstdint>
#include <expected>
#include <optional>
#include <string>
#include <vector>

namespace ingest {

	// One aircraft from a status snapshot (0010: readsb schema —
	// "hex" radar id, "flight" callsign, "alt_baro" ft, "gs" ground
	// speed kt, "track" deg, "t" ICAO type designator, "squawk"
	// transponder code, "lat"/"lon" + "nic" trust, "seen" seconds —
	// the last three parsed since Issue 12; gs sits in every capture
	// since 2026-11-01, t and squawk arrive when readsb has decoded
	// them). Presence of optional keys is preserved as absence; the
	// parser never guesses. "DLT"/"unknown"/"n/a" on alt_baro/track/gs
	// means "no value" upstream and lands as absence here, written
	// down. squawk normalizes to a 4-digit string (readsb emits it
	// as "0700" or 700 depending on producer; leading zeros carry the
	// code, so the digit string is the value). "t" is the designator;
	// "type" is readsb's address class, a different key, never read.
	struct Aircraft {
		std::string radar_id;                 // "hex"; empty when absent
		std::string callsign;                 // "flight" trimmed; empty when absent/blank
		std::string identity;                 // radar_id if present, else callsign
		std::optional<int> alt_ft;            // "alt_baro" in ft
		std::optional<double> ground_speed_kt; // "gs": ground speed, knots
		std::optional<double> track_deg;      // "track": course, icon rotation input
		std::string type_designator;          // "t"; empty when absent
		std::optional<std::string> squawk;    // 4-digit string when present
		std::optional<double> lat;            // position when present
		std::optional<double> lon;
		int nic = -1;                         // position trust class; -1 = absent
		double seen_secs = -1.0;              // seconds since last fix; -1 = absent
	};

	// One status snapshot: the ingest unit. "now" is epoch seconds.
	// "messages" is the receiver's cumulative counter (0010 envelope);
	// presence is optional, but when present it is a strict integer.
	// It feeds the status bar's msg/s rate (Issue 06); recorded files
	// from before it existed replay counter-less — nullopt, not zero.
	struct Snapshot {
		double now_secs = 0.0;
		std::optional<std::int64_t> messages; // cumulative counter; nullopt = absent
		std::vector<Aircraft> aircraft;
	};

	// Turn one snapshot payload into validated aircraft state. Bytes in,
	// state out; on failure the message names what was expected (fail-fast).
	// Pure: no I/O anywhere in this path.
	std::expected<Snapshot, std::string> parse(std::string_view snapshot_json);

	// One JSONL record line: compact snapshot payload + its "now" epoch.
	std::string to_line(const Snapshot& snapshot);

	// Trim trailing space padding from readsb's 8-char flight labels.
	std::string trim_flight(std::string_view flight);

	// The identity rule in one place (0005): the radar id keys; the callsign is
	// the fallback when no radar id arrived. Anything building Aircraft by hand
	// — tests, replay, adapters — calls this instead of re-deriving the rule.
	std::string identity_of(std::string_view radar_id, std::string_view callsign);

}
