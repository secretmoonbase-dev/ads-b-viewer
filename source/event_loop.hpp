#pragma once

// event_loop - the one frame loop (Decision 0011's shell), extracted from
// main.cpp when the size guard named it (Issue 06's prep, Design/Module
// Size Guards.md). Glue, not domain: every decision belongs to the modules;
// this file sequences them and owns the loop's clock state. The header is
// SDL-free - controls::Controls is named, its SDL_Event consumption lives
// in the .cpp, so only the .cpp compiles against SDL.
#include "tile_fetch.hpp"
#include "tile_pump.hpp"
#include "ingest.hpp"
#include "track_store.hpp"
#include "viewport.hpp"
#include "viewer_config.hpp"

#include <filesystem>
#include <functional>
#include <map>
#include <string>

namespace chrome {
	struct PhotoSlot;
}

namespace controls {
	class Controls;
}

namespace plane_panel {
	struct Panel;
}

namespace plane_photo {
	class Cache;
}

namespace plane_photo_fetch {
	class Fetcher;
}

namespace toggle_panel {
	struct Panel;
}

namespace event_loop {

	// The pump's OSM courtesy constants (Decision 0011): admission runs at
	// the config rate plus this start burst - bankable no further - with at
	// most this many transfers concurrent. main builds the Pump with them;
	// the loop drives it. OSM courtesy lives here, not in tile_fetch.
	inline constexpr double pump_start_burst = 8.0;
	inline constexpr int pump_max_inflight = 4;

	// Everything run() touches, by reference (main owns the lifetimes): the
	// loop's collaborators, the two config paths its write-backs need, the
	// accepted status source, and main's closures - feed (one snapshot into
	// the store, record, repaint) and paint (one composited frame). The
	// photo half (Issue 12, Decision 0016) is the tapped identity's panel,
	// the JSON answer cache, the chain fetcher, and chrome's display slot
	// the completions fill; the loop drives it while the settings panel's
	// photos flag is on - the live state a row tap flips (owner request,
	// 2026-11-15), and the loop keeps the config's kv word in step with
	// the panel, rewriting the file on such a flip.
	struct Deps {
		viewer_config::ViewerConfig& cfg;
		viewport::State& view;
		track_store::Store& store;
		tile_fetch::Fetcher& tiles;
		controls::Controls& controls;
		toggle_panel::Panel& panel; // live tracks/labels/photos state
		plane_panel::Panel& sel;
		tile_pump::Pump& schedule;
		plane_photo::Cache& photo_cache;
		plane_photo_fetch::Fetcher& photo_fetcher;
		chrome::PhotoSlot& photo_slot;
		std::map<std::string, std::string>& kv;
		const std::string& source; // ingest_adapter::check_status_source's answer
		bool live_poll;            // false after a replay: the status branch stays silent
		std::filesystem::path config_file;
		std::filesystem::path state_file;
		std::function<bool(const ingest::Snapshot&)> feed;
		std::function<void()> paint;
	};

	// The loop, until quit or a store-latched refusal ends it.
	void run(Deps& deps);

	// Story 26: the state file lands atomically; a torn save can never
	// become it. Failure is reported, never silent. run() calls it on the
	// save cadence; main calls it at exit.
	void save_tracks(const track_store::Store& store,
	const std::filesystem::path& state_file);

}
