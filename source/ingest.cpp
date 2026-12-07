#include "ingest.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <expected>
#include <optional>
#include <string>
#include <string_view>
#include <utility>

#include <nlohmann/json.hpp>

namespace ingest {

	namespace {

		const char* const no_value_markers = "DLT/unknown/n/a";

		// readsb's no-value literals land as absence, never as an error (0010).
		bool is_no_value(const nlohmann::json& value) {
			if (!value.is_string()) {
				return false;
			}
			const std::string text = value.get<std::string>();
			return text == "DLT" || text == "unknown" || text == "n/a";
		}

		// "got ..." wording: quote scalars (actionable), name containers.
		std::string got_text(const nlohmann::json& value) {
			if (value.is_object() || value.is_array()) {
				return std::string(value.type_name());
			}
			return value.dump();
		}

		// Shared error wording (viewer_config precedent): name the offender,
		// state the expectation, show what arrived.
		std::string field_error(std::size_t index, std::string_view key,
		const std::string& want, const nlohmann::json& value)
		{
			return "aircraft[" + std::to_string(index) + "]: expected '" +
			std::string(key) + "' " + want + ", got " + got_text(value);
		}

		// Optional number. Absent lands as nullopt; when allow_markers is set,
		// a no-value marker string lands as nullopt too; a number is the
		// value; anything else is a producer lie naming the offender.
		std::expected<std::optional<double>, std::string> optional_number(
		const nlohmann::json& entry, std::size_t index, std::string_view key,
		const std::string& want, bool allow_markers)
		{
			if (!entry.contains(key)) {
				return std::optional<double>{};
			}
			const nlohmann::json& value = entry.at(key);
			if (value.is_number()) {
				return std::optional<double>{value.get<double>()};
			}
			if (allow_markers && is_no_value(value)) {
				return std::optional<double>{};
			}
			return std::unexpected(field_error(index, key, want, value));
		}

		// Optional integer; same absence rules as optional_number.
		std::expected<std::optional<int>, std::string> optional_integer(
		const nlohmann::json& entry, std::size_t index, std::string_view key,
		const std::string& want, bool allow_markers)
		{
			if (!entry.contains(key)) {
				return std::optional<int>{};
			}
			const nlohmann::json& value = entry.at(key);
			if (value.is_number_integer()) {
				return std::optional<int>{value.get<int>()};
			}
			if (allow_markers && is_no_value(value)) {
				return std::optional<int>{};
			}
			return std::unexpected(field_error(index, key, want, value));
		}

		// Optional string. Absent and wrong type follow the same rules.
		std::expected<std::string, std::string> optional_text(
		const nlohmann::json& entry, std::size_t index, std::string_view key)
		{
			if (!entry.contains(key)) {
				return std::string{};
			}
			const nlohmann::json& value = entry.at(key);
			if (!value.is_string()) {
				return std::unexpected(field_error(index, key,
				"to be a string", value));
			}
			return value.get<std::string>();
		}

		// "squawk" (Issue 12): readsb emits the code as a string ("0700")
		// or an integer (700) depending on producer. The value is the
		// digit string: a digit string of at most 4 digits normalizes to
		// 4 digits (leading zeros carry the code, and the normalization
		// keeps to_line round-trips stable); an integer formats %04d.
		// A no-value marker is absence; anything else fails fast.
		std::expected<std::optional<std::string>, std::string> optional_squawk(
		const nlohmann::json& entry, std::size_t index)
		{
			if (!entry.contains("squawk")) {
				return std::optional<std::string>{};
			}
			const nlohmann::json& value = entry.at("squawk");
			if (is_no_value(value)) {
				return std::optional<std::string>{};
			}
			if (value.is_number_integer()) {
				const int code = value.get<int>();
				if (code < 0 || code > 7777) {
					return std::unexpected(field_error(index, "squawk",
					"to be a transponder code up to 7777", value));
				}
				char digits[8];
				std::snprintf(digits, sizeof digits, "%04d", code);
				return std::optional<std::string>{std::string(digits)};
			}
			const std::string want = "to be at most 4 digits or a no-value "
			"marker (" + std::string(no_value_markers) + ")";
			if (!value.is_string()) {
				return std::unexpected(field_error(index, "squawk", want, value));
			}
			const std::string text = value.get<std::string>();
			const bool digits_only = !text.empty() && std::all_of(
			text.begin(), text.end(), [](char c) { return c >= '0' && c <= '9'; });
			if (!digits_only || text.size() > 4) {
				return std::unexpected(field_error(index, "squawk", want, value));
			}
			return std::optional<std::string>{
			std::string(4 - text.size(), '0') + text};
		}

	}

	std::string trim_flight(std::string_view flight) {
		// readsb's "flight" is space-padded to 8 chars; trim both ends so a
		// blank label is absence, not a key that exists with a space (0010).
		const auto start = flight.find_first_not_of(' ');
		const auto stop = flight.find_last_not_of(' ');
		if (start == std::string_view::npos || stop == std::string_view::npos) {
			// all spaces or empty: blank label is absence.
			return {};
		}
		return std::string(flight.substr(start, stop - start + 1));
	}

	std::string identity_of(std::string_view radar_id, std::string_view callsign) {
		// radar id first, callsign only as fallback: the same callsign on two
		// radar ids is two aircraft, never one merged flight (0005).
		return radar_id.empty() ? std::string(callsign) : std::string(radar_id);
	}

	std::expected<Snapshot, std::string> parse(std::string_view snapshot_json) {
		// bytes in, state out: one parse attempt, no retry here (adapters
		// decide retry policy for torn files).
		const nlohmann::json j = nlohmann::json::parse(snapshot_json, nullptr, false);
		if (j.is_discarded()) {
			// malformed JSON: the snapshot unit is one JSON payload.
			return std::unexpected("snapshot: expected a JSON object; got unparseable text");
		}
		if (!j.is_object()) {
			// a snapshot payload is always an object; arrays/strings are not it.
			return std::unexpected("snapshot: expected a JSON object, got " + got_text(j));
		}
		// Unknown keys (type, alt_geom, rc, r_dst, ...) pass through untouched:
		// only the fields modeled in Snapshot/Aircraft are read.
		if (!j.contains("now")) {
			// "now" (epoch seconds) timestamps the snapshot; it is required.
			return std::unexpected("snapshot: expected 'now' (epoch seconds) to be present");
		}
		if (!j["now"].is_number()) {
			return std::unexpected("snapshot: expected 'now' to be a number, got " +
			got_text(j["now"]));
		}
		// the ingest unit is the array; a missing key is not an empty sky.
		if (!j.contains("aircraft")) {
			return std::unexpected("snapshot: expected 'aircraft' to be an array, got a missing key");
		}
		if (!j["aircraft"].is_array()) {
			return std::unexpected("snapshot: expected 'aircraft' to be an array, got " +
			got_text(j["aircraft"]));
		}

		// "messages": the receiver's cumulative counter, optional in the
		// envelope but strict when present — a non-integer is a producer lie.
		if (j.contains("messages") && !j["messages"].is_number_integer()) {
			return std::unexpected("snapshot: expected 'messages' to be an integer "
			"message counter, got " + got_text(j["messages"]));
		}

		Snapshot out;
		out.now_secs = j["now"].get<double>();
		if (j.contains("messages")) {
			out.messages = j["messages"].get<std::int64_t>();
		}
		const nlohmann::json& entries = j["aircraft"];
		out.aircraft.reserve(entries.size());
		for (std::size_t i = 0; i < entries.size(); ++i) {
			const nlohmann::json& entry = entries[i];
			if (!entry.is_object()) {
				return std::unexpected("aircraft[" + std::to_string(i) +
				"]: expected an object, got " + got_text(entry));
			}
			const std::string label = "aircraft[" + std::to_string(i) + "]";

			auto radar_id = optional_text(entry, i, "hex");
			if (!radar_id) {
				return std::unexpected(radar_id.error());
			}
			auto callsign = optional_text(entry, i, "flight");
			if (!callsign) {
				return std::unexpected(callsign.error());
			}
			callsign = trim_flight(*callsign);
			// radar id or callsign: an aircraft nobody can name is untrackable.
			if (radar_id->empty() && callsign->empty()) {
				return std::unexpected(label +
				": expected 'hex' or 'flight' to identify the aircraft, got neither");
			}

			// alt_baro: integer feet, or a no-value marker, or absent.
			auto alt_ft = optional_integer(entry, i, "alt_baro",
			std::string("to be an integer number of feet or a no-value marker (") +
			no_value_markers + ")", true);
			if (!alt_ft) {
				return std::unexpected(alt_ft.error());
			}
			// gs: ground speed in knots (Issue 12), or marker, or absent.
			// Every 2026-11-01 capture carries it; strictness matches alt.
			auto ground_speed_kt = optional_number(entry, i, "gs",
			std::string("to be a number (ground speed kt) or a no-value marker (") +
			no_value_markers + ")", true);
			if (!ground_speed_kt) {
				return std::unexpected(ground_speed_kt.error());
			}
			// track: course in degrees (icon rotation input), or marker, or absent.
			auto track_deg = optional_number(entry, i, "track",
			std::string("to be a number (degrees) or a no-value marker (") +
			no_value_markers + ")", true);
			if (!track_deg) {
				return std::unexpected(track_deg.error());
			}
			// t: ICAO type designator (Issue 12) — a string when readsb has
			// decoded BDS 6,0, a marker when it has not. "type" is readsb's
			// address class ("adsb_icao"), a different key, never read here.
			auto type_designator = optional_text(entry, i, "t");
			if (!type_designator) {
				return std::unexpected(type_designator.error());
			}
			if (*type_designator == "DLT" || *type_designator == "unknown" ||
			*type_designator == "n/a") {
				type_designator->clear(); // 0010's no-value wording applies here too
			}
			// squawk: the transponder code, string-or-integer, normalized
			// to a 4-digit string by the helper.
			auto squawk = optional_squawk(entry, i);
			if (!squawk) {
				return std::unexpected(squawk.error());
			}
			// lat/lon: a position is a pair; readsb emits them together.
			const bool has_lat = entry.contains("lat");
			const bool has_lon = entry.contains("lon");
			if (has_lat != has_lon) {
				return std::unexpected(label + ": expected 'lat' and 'lon' together "
				"(a position is a pair), got only '" + (has_lat ? "lat" : "lon") + "'");
			}
			auto lat = optional_number(entry, i, "lat", "to be a number", false);
			if (!lat) {
				return std::unexpected(lat.error());
			}
			auto lon = optional_number(entry, i, "lon", "to be a number", false);
			if (!lon) {
				return std::unexpected(lon.error());
			}
			// nic: position trust class; strict integer, no markers.
			auto nic = optional_integer(entry, i, "nic",
			"to be an integer trust class", false);
			if (!nic) {
				return std::unexpected(nic.error());
			}
			// seen: seconds since last fix; strict number, no markers.
			auto seen = optional_number(entry, i, "seen",
			"to be a number (seconds since last fix)", false);
			if (!seen) {
				return std::unexpected(seen.error());
			}

			Aircraft aircraft;
			aircraft.radar_id = std::move(*radar_id);
			aircraft.callsign = std::move(*callsign);
			aircraft.identity = identity_of(aircraft.radar_id, aircraft.callsign);
			aircraft.alt_ft = *alt_ft;
			aircraft.ground_speed_kt = *ground_speed_kt;
			aircraft.track_deg = *track_deg;
			aircraft.type_designator = std::move(*type_designator);
			aircraft.squawk = std::move(*squawk);
			aircraft.lat = *lat;
			aircraft.lon = *lon;
			aircraft.nic = nic->value_or(-1);
			aircraft.seen_secs = seen->value_or(-1.0);
			out.aircraft.push_back(std::move(aircraft));
		}
		return out;
	}

	std::string to_line(const Snapshot& snapshot) {
		// Compact one-line payload, re-parseable by parse() — the JSONL seam
		// for --record/--replay (0003/0010). Absent fields are omitted, never
		// emitted as null or no-value markers.
		nlohmann::json payload;
		payload["now"] = snapshot.now_secs;
		if (snapshot.messages) {
			payload["messages"] = *snapshot.messages;
		}
		nlohmann::json entries = nlohmann::json::array();
		for (const Aircraft& aircraft : snapshot.aircraft) {
			nlohmann::json entry;
			if (!aircraft.radar_id.empty()) {
				entry["hex"] = aircraft.radar_id;
			}
			if (!aircraft.callsign.empty()) {
				entry["flight"] = aircraft.callsign;
			}
			if (aircraft.alt_ft) {
				entry["alt_baro"] = *aircraft.alt_ft;
			}
			if (aircraft.track_deg) {
				entry["track"] = *aircraft.track_deg;
			}
			if (aircraft.ground_speed_kt) {
				entry["gs"] = *aircraft.ground_speed_kt;
			}
			if (!aircraft.type_designator.empty()) {
				entry["t"] = aircraft.type_designator;
			}
			if (aircraft.squawk) {
				entry["squawk"] = *aircraft.squawk; // already normalized digits
			}
			if (aircraft.lat && aircraft.lon) {
				entry["lat"] = *aircraft.lat;
				entry["lon"] = *aircraft.lon;
			}
			if (aircraft.nic >= 0) {
				entry["nic"] = aircraft.nic;
			}
			if (aircraft.seen_secs >= 0.0) {
				entry["seen"] = aircraft.seen_secs;
			}
			entries.push_back(std::move(entry));
		}
		payload["aircraft"] = std::move(entries);
		return payload.dump();
	}

}
