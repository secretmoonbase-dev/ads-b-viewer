#include "viewer_config.hpp"

#include <algorithm>
#include <array>
#include <charconv>
#include <cmath>
#include <expected>
#include <format>
#include <map>
#include <optional>
#include <string>
#include <string_view>

namespace viewer_config {

	namespace {

		// The ratified schema (Decision 0004): every key required, no others
		// accepted. Keep this list sorted for binary_search.
		const std::array<std::string_view, 20> schema_keys = {
			"color_bands", "coloring", "font_path", "ground_elev_ft", "height",
			"labels", "lat", "lon", "photos", "status_url", "tile_cache_max",
			"tile_rate_per_s", "touch_tap_ms", "track_unheard_secs", "tracks",
			"user_agent", "width", "zoom_default", "zoom_max", "zoom_min",
		};

		// Whole-token number parsing: std::from_chars must consume the value
		// entirely, so trailing junk ("42x") and empty values are rejected.
		std::optional<int> parse_int(std::string_view value) {
			if (value.empty()) {
				return std::nullopt;
			}
			int out = 0;
			const char* first = value.data();
			const char* last = first + value.size();
			const auto result = std::from_chars(first, last, out);
			if (result.ec != std::errc{} || result.ptr != last) {
				return std::nullopt;
			}
			return out;
		}

		std::optional<double> parse_num(std::string_view value) {
			if (value.empty()) {
				return std::nullopt;
			}
			double out = 0.0;
			const char* first = value.data();
			const char* last = first + value.size();
			const auto result = std::from_chars(first, last, out);
			if (result.ec != std::errc{} || result.ptr != last) {
				return std::nullopt;
			}
			if (!std::isfinite(out)) {
				return std::nullopt;
			}
			return out;
		}

		// Shared error wording: names the key, states the expectation, quotes
		// what was found.
		std::string got_message(std::string_view key, const std::string& want,
		const std::string& value)
		{
			return "key '" + std::string(key) + "': expected " + want +
			", got '" + value + "'";
		}

		// Whole-token integer within [lo, hi].
		std::expected<int, std::string> int_of(
		const std::map<std::string, std::string>& kv,
		std::string_view key, int lo, int hi)
		{
			const auto it = kv.find(std::string(key));
			const std::string value = (it == kv.end()) ? "" : it->second;
			const std::optional<int> parsed = parse_int(value);
			if (!parsed || *parsed < lo || *parsed > hi) {
				const std::string want = "an integer in [" +
				std::format("{}, {}", lo, hi) + "]";
				return std::unexpected(got_message(key, want, value));
			}
			return *parsed;
		}

		// Whole-token number within [lo, hi].
		std::expected<double, std::string> num_of(
		const std::map<std::string, std::string>& kv,
		std::string_view key, double lo, double hi)
		{
			const auto it = kv.find(std::string(key));
			const std::string value = (it == kv.end()) ? "" : it->second;
			const std::optional<double> parsed = parse_num(value);
			if (!parsed || *parsed < lo || *parsed > hi) {
				std::string want = "a number in [" +

				std::format("{}, {}", lo, hi) + "]";
				return std::unexpected(got_message(key, want, value));
			}
			return *parsed;
		}

		// Flag values are exactly 'on' or 'off'.
		std::expected<bool, std::string> flag_of(
		const std::map<std::string, std::string>& kv,
		std::string_view key)
		{
			const auto it = kv.find(std::string(key));
			const std::string value = (it == kv.end()) ? "" : it->second;
			if (value == "on") {
				return true;
			}
			if (value == "off") {
				return false;
			}
			return std::unexpected(got_message(key, "exactly 'on' or 'off'", value));
		}

		// Status source (Decision 0010 supersedes 0004's URL-only wording):
		// an absolute file path, or a localhost-rooted HTTP URL. Anything
		// else is refused, naming both accepted forms.
		std::expected<std::string, std::string> status_source_of(
		const std::map<std::string, std::string>& kv,
		std::string_view key)
		{
			const auto it = kv.find(std::string(key));
			const std::string value = (it == kv.end()) ? "" : it->second;
			const bool path_ok = !value.empty() && value.front() == '/';
			const bool url_ok =
			value.rfind("http://localhost", 0) == 0 ||
			value.rfind("http://127.0.0.1", 0) == 0;
			if (!path_ok && !url_ok) {
				return std::unexpected(got_message(key,
				"a path starting with '/' or a URL starting with "
				"'http://localhost' or 'http://127.0.0.1'",
				value));
			}
			return value;
		}

		// Free text that must not be blank (user_agent).
		std::expected<std::string, std::string> text_of(
		const std::map<std::string, std::string>& kv,
		std::string_view key)
		{
			const auto it = kv.find(std::string(key));
			const std::string value = (it == kv.end()) ? "" : it->second;
			if (value.empty()) {
				return std::unexpected(
				"key '" + std::string(key) + "': expected a non-empty value");
			}
			return value;
		}

		// Site altitude: any finite number; no range is ratified yet.
		std::expected<double, std::string> elev_of(
		const std::map<std::string, std::string>& kv,
		std::string_view key)
		{
			const auto it = kv.find(std::string(key));
			const std::string value = (it == kv.end()) ? "" : it->second;
			const std::optional<double> parsed = parse_num(value);
			if (!parsed) {
				return std::unexpected(got_message(key, "a number", value));
			}
			return *parsed;
		}

		// AGL band table (story 19): the value belongs to color_band's grammar;
		// parse there, prefix the key name for config-level wording.
		std::expected<color_band::Table, std::string> bands_of(
		const std::map<std::string, std::string>& kv,
		std::string_view key)
		{
			const auto it = kv.find(std::string(key));
			const std::string value = (it == kv.end()) ? "" : it->second;
			auto table = color_band::parse_table(value);
			if (!table) {
				return std::unexpected("key '" + std::string(key) + "': " +
				table.error());
			}
			return table;
		}

		// Label font (story 19): absolute path, non-blank — a jailed path the
		// renderer opens later; "is it actually a font" is the renderer's
		// boundary check, not the schema's.
		std::expected<std::string, std::string> font_of(
		const std::map<std::string, std::string>& kv,
		std::string_view key)
		{
			const auto it = kv.find(std::string(key));
			const std::string value = (it == kv.end()) ? "" : it->second;
			if (value.empty() || value.front() != '/') {
				return std::unexpected(
				got_message(key, "an absolute path to a font file", value));
			}
			return value;
		}

		// Tile fetch rate: strictly positive, at most 60 per second.
		std::expected<double, std::string> rate_of(
		const std::map<std::string, std::string>& kv,
		std::string_view key)
		{
			const auto it = kv.find(std::string(key));
			const std::string value = (it == kv.end()) ? "" : it->second;
			const std::optional<double> parsed = parse_num(value);
			if (!parsed || *parsed <= 0.0 || *parsed > 60.0) {
				return std::unexpected(got_message(key,
				"a number in (0, 60]", value));
			}
			return *parsed;
		}

	}

	std::expected<ViewerConfig, std::string> validate(
	const std::map<std::string, std::string>& kv)
	{
		// Unknown keys first: the schema is closed.
		for (const auto& entry : kv) {
			const bool known = std::binary_search(schema_keys.begin(),
			schema_keys.end(), entry.first);
			if (!known) {
				return std::unexpected("unknown key '" + entry.first +
				"' — expected only the ratified schema keys");
			}
		}
		// Every schema key must be present.
		for (std::string_view key : schema_keys) {
			if (!kv.contains(std::string(key))) {
				return std::unexpected("missing key '" + std::string(key) + "'");
			}
		}

		// Apply one extractor to one field; the message, if any, propagates up.
		auto set = [](auto& field, auto got) -> std::optional<std::string> {
			if (!got) {
				return std::move(got.error());
			}
			field = *std::move(got);
			return std::nullopt;
		};

		ViewerConfig out;

		if (auto e = set(out.lat, num_of(kv, "lat", -90.0, 90.0))) {
			return std::unexpected(*std::move(e));
		}
		if (auto e = set(out.lon, num_of(kv, "lon", -180.0, 180.0))) {
			return std::unexpected(*std::move(e));
		}
		if (auto e = set(out.ground_elev_ft, elev_of(kv, "ground_elev_ft"))) {
			return std::unexpected(*std::move(e));
		}
		if (auto e = set(out.width, int_of(kv, "width", 1, 8192))) {
			return std::unexpected(*std::move(e));
		}
		if (auto e = set(out.height, int_of(kv, "height", 1, 8192))) {
			return std::unexpected(*std::move(e));
		}
		if (auto e = set(out.zoom_min, int_of(kv, "zoom_min", 0, 19))) {
			return std::unexpected(*std::move(e));
		}
		if (auto e = set(out.zoom_max, int_of(kv, "zoom_max", 0, 19))) {
			return std::unexpected(*std::move(e));
		}
		if (auto e = set(out.zoom_default,
		int_of(kv, "zoom_default", 0, 19))) {
			return std::unexpected(*std::move(e));
		}
		if (auto e = set(out.track_unheard_secs,
		int_of(kv, "track_unheard_secs", 1, 86400))) {
			return std::unexpected(*std::move(e));
		}
		if (auto e = set(out.touch_tap_ms,
		int_of(kv, "touch_tap_ms", 50, 1000))) {
			return std::unexpected(*std::move(e));
		}
		if (auto e = set(out.tile_cache_max,
		int_of(kv, "tile_cache_max", 16, 65536))) {
			return std::unexpected(*std::move(e));
		}
		if (auto e = set(out.tile_rate_per_s,
		rate_of(kv, "tile_rate_per_s"))) {
			return std::unexpected(*std::move(e));
		}
		if (auto e = set(out.status_url, status_source_of(kv, "status_url"))) {
			return std::unexpected(*std::move(e));
		}
		if (auto e = set(out.user_agent, text_of(kv, "user_agent"))) {
			return std::unexpected(*std::move(e));
		}
		if (auto e = set(out.coloring, flag_of(kv, "coloring"))) {
			return std::unexpected(*std::move(e));
		}
		if (auto e = set(out.color_bands, bands_of(kv, "color_bands"))) {
			return std::unexpected(*std::move(e));
		}
		if (auto e = set(out.font_path, font_of(kv, "font_path"))) {
			return std::unexpected(*std::move(e));
		}
		if (auto e = set(out.labels, flag_of(kv, "labels"))) {
			return std::unexpected(*std::move(e));
		}
		if (auto e = set(out.tracks, flag_of(kv, "tracks"))) {
			return std::unexpected(*std::move(e));
		}
		if (auto e = set(out.photos, flag_of(kv, "photos"))) {
			return std::unexpected(*std::move(e));
		}
		if (!(out.zoom_min <= out.zoom_default &&
		out.zoom_default <= out.zoom_max)) {
			return std::unexpected(
			"keys 'zoom_min', 'zoom_default', 'zoom_max':"
			" expected zoom_min <= zoom_default <= zoom_max, got " +
			std::to_string(out.zoom_min) + ", " +
			std::to_string(out.zoom_default) + ", " +
			std::to_string(out.zoom_max));
		}
		// Decision 0016 cross-check: the photo API answers only to a
		// User-Agent carrying a contact email or URL — asking for photos
		// with a contact-less UA is a guaranteed 403, so it fails at startup.
		if (out.photos && out.user_agent.find('@') == std::string::npos &&
		out.user_agent.find("://") == std::string::npos) {
			return std::unexpected(
			"keys 'photos' and 'user_agent': expected user_agent to carry a "
			"contact email or URL for the photo API (Decision 0016), got \"" +
			out.user_agent + "\" — try ads-b-viewer/0.1 (+you@example.com)");
		}
		return out;
	}

}
