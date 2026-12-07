// receiver_site.cpp - Decision 0017's site lookup: a pure token scan over
// readsb's EnvironmentFile text plus the thin file read around it.
#include "receiver_site.hpp"

#include <charconv>
#include <fstream>
#include <sstream>
#include <string>

namespace receiver_site {
namespace {

	// Strip attached quote characters (the stack wraps the whole option
	// string; the flag token can sit against the opening quote).
	std::string trim_quotes(const std::string& token) {
		const std::size_t begin = token.find_first_not_of("\"'");
		if (begin == std::string::npos) {
			return "";
		}
		const std::size_t end = token.find_last_not_of("\"'");
		return token.substr(begin, end - begin + 1);
	}

	// Whole-token double within [lo, hi]: any trailing text rejects.
	bool parse_bounded(const std::string& text, double lo, double hi, double& out) {
		double value = 0.0;
		const auto answer = std::from_chars(text.data(), text.data() + text.size(), value);
		if (answer.ec != std::errc{} || answer.ptr != text.data() + text.size()) {
			return false;
		}
		if (value < lo || value > hi) {
			return false;
		}
		out = value;
		return true;
	}

	// A flag token may carry a prefix (DECODER_OPTIONS="--lat) — suffix
	// match; values are numeric and can never end with a flag.
	bool is_lat(const std::string& token) { return token.ends_with("--lat"); }
	bool is_lon(const std::string& token) { return token.ends_with("--lon"); }

}  // namespace

std::optional<Site> parse(std::string_view text) {
	std::istringstream stream{std::string(text)};
	std::string token;
	std::string held; // "--lat" or "--lon", awaiting its value token
	double lat = 0.0;
	double lon = 0.0;
	bool have_lat = false;
	bool have_lon = false;
	while (stream >> token) {
		const std::string clean = trim_quotes(token);
		if (!held.empty() && !is_lat(clean) && !is_lon(clean)) {
			double value = 0.0;
			const bool ok = held == "--lat" ? parse_bounded(clean, -90.0, 90.0, value)
				: parse_bounded(clean, -180.0, 180.0, value);
			if (ok) {
				if (held == "--lat") {
					lat = value;
					have_lat = true;
				}
				else {
					lon = value;
					have_lon = true;
				}
				if (have_lat && have_lon) {
					return Site{.lat = lat, .lon = lon};
				}
			}
			held.clear();
			continue;
		}
		if (is_lat(clean)) {
			held = "--lat";
		}
		else if (is_lon(clean)) {
			held = "--lon";
		}
	}
	return std::nullopt;
}

std::optional<Site> read(const std::filesystem::path& path) {
	std::ifstream file{path};
	if (!file) {
		return std::nullopt;
	}
	std::ostringstream buffer;
	buffer << file.rdbuf();
	return parse(buffer.str());
}

}  // namespace receiver_site
