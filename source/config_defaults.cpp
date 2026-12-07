// config_defaults.cpp - the Decision 0017 first-run table. Pure data: the
// guard test validates it against viewer_config::validate, so a schema key
// added later fails the suite until the table names it too.
#include "config_defaults.hpp"

#include <format>

namespace config_defaults {

std::map<std::string, std::string> table() {
	return {
		{"color_bands", "0:8000=#4A90D9,8000:18000=#50C878,18000:=#FFD23F"},
		{"coloring", "on"},
		{"font_path", "/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf"},
		{"ground_elev_ft", "0"},
		{"height", "800"},
		{"labels", "on"},
		{"lat", std::format("{:.17g}", standin_lat)},
		{"lon", std::format("{:.17g}", standin_lon)},
		{"photos", "on"}, // the 0016 pair: on travels with the shipped contact UA below
		{"status_url", "/run/readsb/aircraft.json"}, // 0010's stack path
		{"tile_cache_max", "512"},
		{"tile_rate_per_s", "1"}, // 0008's ratified courtesy default
		{"touch_tap_ms", "200"},
		{"tracks", "on"},
		{"track_unheard_secs", "120"},
		{"user_agent", "ads-b-viewer/0.1 (+https://github.com/secretmoonbase-dev/ads-b-viewer)"},
		{"width", "1280"},
		{"zoom_default", "12"},
		{"zoom_max", "16"},
		{"zoom_min", "8"}, // 0014's widening: heard planes at range must fit
	};
}

std::map<std::string, std::string> first_run_table(std::optional<receiver_site::Site> site) {
	auto kv = table();
	if (site) {
		kv["lat"] = std::format("{:.17g}", site->lat);
		kv["lon"] = std::format("{:.17g}", site->lon);
	}
	return kv;
}

}  // namespace config_defaults
