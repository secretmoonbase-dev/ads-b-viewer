// test_config_defaults.cpp — Decision 0017's guard: the built-in first-run
// table must validate against the operator schema (defaults can never drift
// from it), and the receiver-site overlay must replace the stand-in cleanly.
#include "check.hpp"
#include "config_defaults.hpp"
#include "receiver_site.hpp"
#include "viewer_config.hpp"

using check::report;

int main() {
	const auto table = config_defaults::table();
	const auto typed = viewer_config::validate(table);
	report(typed.has_value(), "built-in table validates against the operator schema");
	if (typed) {
		report(typed->lat == config_defaults::standin_lat && typed->lon == config_defaults::standin_lon,
			"the table stands in at the ratified site");
		report(typed->photos && typed->user_agent.find("://") != std::string::npos,
			"photos ships on paired with a contact-carrying UA (0016)");
		report(typed->tile_rate_per_s == 1.0, "tile rate is 0008's ratified courtesy default");
		report(typed->zoom_min == 8, "zoom_min carries the 0014 widening");
		report(typed->status_url == "/run/readsb/aircraft.json", "status_url names 0010's stack path");
		report(typed->ground_elev_ft == 0.0, "ground elevation is 0 until the operator writes it");
	}

	const auto overlaid = viewer_config::validate(
		config_defaults::first_run_table(receiver_site::Site{.lat = 44.0, .lon = -92.0}));
	report(overlaid.has_value(), "the receiver-site overlay still validates");
	if (overlaid) {
		report(overlaid->lat == 44.0 && overlaid->lon == -92.0, "the overlay replaces the stand-in lat/lon");
		report(overlaid->ground_elev_ft == 0.0, "the overlay leaves ground_elev at 0");
	}

	return check::summary("config_defaults");
}
