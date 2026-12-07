#include "track_persist.hpp"

#include <cstdio>
#include <cstddef>
#include <expected>
#include <fstream>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include <nlohmann/json.hpp>

namespace track_persist {

	namespace {

		// Line shape (flat-file decision 0004): one JSON object per identity —
		// "identity", "last_heard", "aircraft" (ingest::to_line's presence
		// rules: absence is omitted, never null) and "points" (oldest first).
		nlohmann::json aircraft_to_json(const ingest::Aircraft& aircraft) {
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
				entry["squawk"] = *aircraft.squawk;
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
			return entry;
		}

		// Fail-fast wording (ingest precedent): name the offender, state the
		// expectation, show what arrived.
		std::string at(std::size_t line_no) {
			return "track state line " + std::to_string(line_no);
		}

		std::string got(const nlohmann::json& value) {
			return value.is_object() || value.is_array() ? std::string(value.type_name()) : value.dump();
		}

		std::expected<double, std::string> want_number(const nlohmann::json& owner,
		std::string_view key, const std::string& where)
		{
			if (!owner.contains(key)) {
				return std::unexpected(where + ": expected '" + std::string(key) + "' to be present");
			}
			const nlohmann::json& value = owner.at(key);
			if (!value.is_number()) {
				return std::unexpected(where + ": expected '" + std::string(key) +
				"' to be a number, got " + got(value));
			}
			return value.get<double>();
		}

		std::expected<std::optional<double>, std::string> want_opt_number(const nlohmann::json& owner,
		std::string_view key, const std::string& where)
		{
			if (!owner.contains(key)) {
				return std::optional<double>{};   // absence is absence
			}
			const nlohmann::json& value = owner.at(key);
			if (!value.is_number()) {
				return std::unexpected(where + ": expected '" + std::string(key) +
				"' to be a number, got " + got(value));
			}
			return std::optional<double>{value.get<double>()};
		}

		std::expected<std::optional<int>, std::string> want_opt_integer(const nlohmann::json& owner,
		std::string_view key, const std::string& where)
		{
			if (!owner.contains(key)) {
				return std::optional<int>{};
			}
			const nlohmann::json& value = owner.at(key);
			if (!value.is_number_integer()) {
				return std::unexpected(where + ": expected '" + std::string(key) +
				"' to be an integer, got " + got(value));
			}
			return std::optional<int>{value.get<int>()};
		}

		std::expected<std::string, std::string> want_opt_text(const nlohmann::json& owner,
		std::string_view key, const std::string& where)
		{
			if (!owner.contains(key)) {
				return std::string{};
			}
			const nlohmann::json& value = owner.at(key);
			if (!value.is_string()) {
				return std::unexpected(where + ": expected '" + std::string(key) +
				"' to be a string, got " + got(value));
			}
			return value.get<std::string>();
		}

		// A saved squawk is ingest's normalized digit string by construction;
		// load reads it back verbatim (old files simply omit the key).
		std::expected<std::optional<std::string>, std::string> want_opt_squawk(
		const nlohmann::json& owner, std::string_view key, const std::string& where)
		{
			if (!owner.contains(key)) {
				return std::optional<std::string>{};
			}
			const nlohmann::json& value = owner.at(key);
			if (!value.is_string()) {
				return std::unexpected(where + ": expected '" + std::string(key) +
				"' to be a string, got " + got(value));
			}
			return std::optional<std::string>{value.get<std::string>()};
		}

		std::expected<ingest::Aircraft, std::string> aircraft_from_json(
		const nlohmann::json& entry, const std::string& where)
		{
			if (!entry.is_object()) {
				return std::unexpected(where + ": expected 'aircraft' to be an object, got " + got(entry));
			}
			ingest::Aircraft aircraft;
			auto radar_id = want_opt_text(entry, "hex", where);
			if (!radar_id) {
				return std::unexpected(radar_id.error());
			}
			auto callsign = want_opt_text(entry, "flight", where);
			if (!callsign) {
				return std::unexpected(callsign.error());
			}
			aircraft.radar_id = std::move(*radar_id);
			aircraft.callsign = std::move(*callsign);
			aircraft.identity = ingest::identity_of(aircraft.radar_id, aircraft.callsign);
			if (aircraft.identity.empty()) {
				return std::unexpected(where +
				": expected 'aircraft' to carry 'hex' or 'flight', got neither");
			}
			auto alt_ft = want_opt_integer(entry, "alt_baro", where);
			if (!alt_ft) {
				return std::unexpected(alt_ft.error());
			}
			aircraft.alt_ft = *alt_ft;
			auto track_deg = want_opt_number(entry, "track", where);
			if (!track_deg) {
				return std::unexpected(track_deg.error());
			}
			aircraft.track_deg = *track_deg;
			auto ground_speed_kt = want_opt_number(entry, "gs", where);
			if (!ground_speed_kt) {
				return std::unexpected(ground_speed_kt.error());
			}
			aircraft.ground_speed_kt = *ground_speed_kt;
			auto type_designator = want_opt_text(entry, "t", where);
			if (!type_designator) {
				return std::unexpected(type_designator.error());
			}
			aircraft.type_designator = std::move(*type_designator);
			auto squawk = want_opt_squawk(entry, "squawk", where);
			if (!squawk) {
				return std::unexpected(squawk.error());
			}
			aircraft.squawk = std::move(*squawk);
			auto lat = want_opt_number(entry, "lat", where);
			if (!lat) {
				return std::unexpected(lat.error());
			}
			aircraft.lat = *lat;
			auto lon = want_opt_number(entry, "lon", where);
			if (!lon) {
				return std::unexpected(lon.error());
			}
			aircraft.lon = *lon;
			auto nic = want_opt_integer(entry, "nic", where);
			if (!nic) {
				return std::unexpected(nic.error());
			}
			aircraft.nic = nic->value_or(-1);
			auto seen = want_opt_number(entry, "seen", where);
			if (!seen) {
				return std::unexpected(seen.error());
			}
			aircraft.seen_secs = seen->value_or(-1.0);
			return aircraft;
		}

	}

	std::expected<void, std::string> save(const track_store::Store& store, const std::string& path) {
		// Atomic write (0004): temp, flush, rename. A torn save can never be
		// mistaken for state, so a failed rename deletes the temp and says so.
		const std::string temp = path + ".tmp";
		std::ofstream out(temp, std::ios::trunc);
		if (!out) {
			return std::unexpected("track_persist: cannot write temp file \"" + temp +
			"\" (expected a writable state dir)");
		}
		for (const auto& [identity, entry] : store.entries()) {
			nlohmann::json payload;
			payload["identity"] = identity;
			payload["last_heard"] = entry.last_heard_secs;
			payload["aircraft"] = aircraft_to_json(entry.state);
			nlohmann::json points = nlohmann::json::array();
			for (const track_store::Point& point : entry.track) {
				points.push_back({{"lat", point.lat}, {"lon", point.lon}, {"at", point.at_secs}});
			}
			payload["points"] = std::move(points);
			out << payload.dump() << '\n';
		}
		out.flush();
		out.close();
		if (!out || std::rename(temp.c_str(), path.c_str()) != 0) {
			std::remove(temp.c_str());
			return std::unexpected("track_persist: saving \"" + path + "\" failed (expected a writable state dir)");
		}
		return {};
	}

	std::expected<track_store::Store, std::string> load(int unheard_secs, const std::string& path) {
		track_store::Store store(unheard_secs);
		std::ifstream in(path);
		if (!in) {
			return store;   // no file yet: a first run, not a failure (written down)
		}
		std::string line;
		std::size_t line_no = 0;
		while (std::getline(in, line)) {
			++line_no;
			if (line.empty()) {
				continue;   // a trailing newline carries no entry
			}
			const std::string where = at(line_no);
			const nlohmann::json entry = nlohmann::json::parse(line, nullptr, false);
			if (entry.is_discarded() || !entry.is_object()) {
				// Parked, never resumed: refuse fast, leave the bytes for review.
				return std::unexpected(where + ": expected a JSON object; got unparseable text");
			}
			auto identity = want_opt_text(entry, "identity", where);
			if (!identity) {
				return std::unexpected(identity.error());
			}
			if (identity->empty()) {
				return std::unexpected(where + ": expected 'identity' to be a non-empty string");
			}
			if (!entry.contains("aircraft") || !entry.contains("points")) {
				return std::unexpected(where + ": expected 'aircraft' and 'points' to be present");
			}
			auto last_heard = want_number(entry, "last_heard", where);
			if (!last_heard) {
				return std::unexpected(last_heard.error());
			}
			const auto aircraft = aircraft_from_json(entry.at("aircraft"), where);
			if (!aircraft) {
				return std::unexpected(aircraft.error());
			}
			if (!entry.at("points").is_array()) {
				return std::unexpected(where + ": expected 'points' to be an array, got " +
				got(entry.at("points")));
			}
			std::vector<track_store::Point> points;
			std::size_t point_no = 0;
			for (const nlohmann::json& point : entry.at("points")) {
				++point_no;
				const std::string at_point = where + " point " + std::to_string(point_no);
				if (!point.is_object()) {
					return std::unexpected(at_point + ": expected an object, got " + got(point));
				}
				auto lat = want_number(point, "lat", at_point);
				if (!lat) {
					return std::unexpected(lat.error());
				}
				auto lon = want_number(point, "lon", at_point);
				if (!lon) {
					return std::unexpected(lon.error());
				}
				auto at_secs = want_number(point, "at", at_point);
				if (!at_secs) {
					return std::unexpected(at_secs.error());
				}
				points.push_back({*lat, *lon, *at_secs});
			}
			store.restore(*identity, *aircraft, points, *last_heard);
		}
		return store;
	}

}
