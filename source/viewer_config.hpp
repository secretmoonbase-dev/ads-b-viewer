#pragma once

#include "color_band.hpp"

#include <expected>
#include <map>
#include <string>

namespace viewer_config {

	struct ViewerConfig {
		// Home anchor + AGL baseline.
		double lat = 0.0;
		double lon = 0.0;
		double ground_elev_ft = 0.0;
		// Window size in px.
		int width = 0;
		int height = 0;
		// Zoom levels: integer OSM z, min <= default <= max.
		int zoom_min = 0;
		int zoom_max = 0;
		int zoom_default = 0;
		// Loss window: absent from status snapshots this many seconds => drop.
		int track_unheard_secs = 0;
		// Touch tap sizing (Issue 11, Decision 0015 as amended 2026-11-08 by
		// owner request): a finger press longer than this is a pan, never a
		// tap. The travel bound stays a documented code constant (15 px).
		int touch_tap_ms = 0;
		// Tile cache: count cap and fetch rate cap.
		int tile_cache_max = 0;
		double tile_rate_per_s = 0.0;
		// Status source (localhost-rooted URL) and fetch identity.
		std::string status_url;
		std::string user_agent;
		// Toggle panel flags.
		bool coloring = false;
		bool labels = false;
		bool tracks = false;
		// Aircraft photos in the stats card (Issue 12, Decision 0016): when
		// on, user_agent must carry a contact email or URL — planespotters
		// refuses requests without one; validated together below.
		bool photos = false;
		// AGL color bands, typed by color_band (story 19: the key landed with
		// the color module). Required even when coloring is off — the schema
		// stays closed and uniform (Decision 0004); the renderer just ignores
		// it then and paints neutral_rgb.
		color_band::Table color_bands;
		// Callsign label font (story 19: the key landed with the label
		// module). Absolute path — render_glue opens it and reports if the
		// file is not a readable font.
		std::string font_path;
	};

	// Turn the flat kv map from config_kv into typed config. Every key in the
	// ratified schema is required; unknown keys are rejected. On failure the
	// message names the offending key and says what was expected.
	std::expected<ViewerConfig, std::string> validate(
	const std::map<std::string, std::string>& kv);

}
