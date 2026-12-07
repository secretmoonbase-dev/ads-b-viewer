// main.cpp - the entry glue (spec's "main glue"): read config fail-fast,
// open the window, restore the store, hand the running pieces to
// event_loop::run. Thin glue only: parse -> call domain -> serialize. Every
// rule lives in the modules; nothing here is unit-tested (SDL/libcurl glue -
// the spec's testing decisions). Proof: make probe's render_probe pixel
// checks on the Plan 02 fixtures, plus make test's replay seam for the
// ingest -> store pipeline this loop drives.
#include "chrome.hpp"
#include "color_band.hpp"
#include "config_defaults.hpp"
#include "config_kv.hpp"
#include "controls.hpp"
#include "event_loop.hpp"
#include "font_stb.hpp"
#include "ingest.hpp"
#include "ingest_adapter.hpp"
#include "label.hpp"
#include "map_paint.hpp"
#include "plane_glyph.hpp"
#include "plane_panel.hpp"
#include "plane_photo.hpp"
#include "plane_photo_fetch.hpp"
#include "plane_pick.hpp"
#include "projection.hpp"
#include "receiver_site.hpp"
#include "render_glue.hpp"
#include "status_bar.hpp"
#include "tile_fetch.hpp"
#include "tile_pump.hpp"
#include "toggle_panel.hpp"
#include "track_persist.hpp"
#include "track_store.hpp"
#include "viewport.hpp"
#include "viewer_config.hpp"

#include <SDL2/SDL.h>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <expected>
#include <filesystem>
#include <format>
#include <map>
#include <optional>
#include <string>

namespace {

	const char* const app_slug = "ads-b-viewer";

	// Decision 0004's XDG homes with the documented $HOME fallback; an
	// empty path means the env named no home and startup says so.
	std::filesystem::path env_or(const char* env_var,
	const std::string& fallback_rel)
	{
		const char* raw = std::getenv(env_var);
		if (raw != nullptr && *raw != '\0') {
			return std::filesystem::path(raw);
		}
		const char* home = std::getenv("HOME");
		if (home == nullptr || *home == '\0') {
			return {};
		}
		return std::filesystem::path(home) / fallback_rel;
	}

	// CLI shape (stories 27-28): --record and --replay, exclusive, each
	// with exactly one path. --fullscreen (the Pi kiosk, 2026-11-01): the
	// window opens borderless at the desktop's own size — a decorated
	// Wayland toplevel gives the panel a title bar it does not need.
	// Anything else is refused with what was expected.
	struct Options {
		std::string record_path;
		std::string replay_path;
		bool fullscreen = false;
	};

	std::expected<Options, std::string> parse_args(int argc, char** argv) {
		Options options;
		for (int i = 1; i < argc; ++i) {
			const std::string flag = argv[i];
			if (flag == "--fullscreen") {
				options.fullscreen = true;
			}
			else if (flag == "--record" || flag == "--replay") {
				std::string& slot = flag == "--record" ? options.record_path
				: options.replay_path;
				if (i + 1 == argc || argv[i + 1][0] == '-') {
					return std::unexpected(flag +
					" needs a file path, got end of arguments");
				}
				slot = argv[++i];
			}
			else {
				return std::unexpected("unknown argument '" + flag +
					"' — expected --record <file>, --replay <file> or "
					"--fullscreen");
			}
		}
		if (!options.record_path.empty() && !options.replay_path.empty()) {
			return std::unexpected("--record and --replay are exclusive: "
			"expected one or neither");
		}
		return options;
	}

	// One composited frame: tiles, then tracks, then icons, then labels,
	// then chrome (each layer above the last), then present. Culling is a
	// render-pass concern only (story 30): the store recorded regardless.
	// The stats chip is chrome too — drawn every frame, open panel or not
	// (Decision 0014); the legend joins only when coloring is on, since the
	// band colors only exist on screen then. The selected plane gets its
	// ring right after its glyph, and the stats sidebar — when the selected
	// identity is still in the store — closes the frame's chrome (Issue 11).
	// The photo slot rides along (Issue 12, Decision 0016): its bytes live
	// only while the card shows them, and this first act of every frame is
	// what ends them.
	void render_frame(render_glue::Window& window,
	const viewer_config::ViewerConfig& cfg, const viewport::State& view,
	const track_store::Store& store, const font_stb::Font& font,
	tile_fetch::Fetcher& tiles, const toggle_panel::Panel& panel,
	const status_bar::Stats& stats, const plane_panel::Panel& sel,
	chrome::PhotoSlot& photo)
	{
		// Free at the paint top: a slot whose aircraft is no longer the
		// selected one — selection changed, the identity dropped out of
		// the store, or the card closed — ends its image before anything
		// draws. ToS memory-only lifetime, as code.
		std::optional<std::string> shown; // the card's aircraft, if any
		if (sel.selected) {
			const auto found = store.entries().find(*sel.selected);
			if (found != store.entries().end() &&
			!found->second.state.radar_id.empty())
			{
				shown = found->second.state.radar_id;
			}
		}
		if (photo.radar_id != shown) {
			photo = chrome::PhotoSlot{};
		}

		map_paint::draw_tiles(window.surface(), view, tiles);
		for (const auto& slot : store.entries()) {
			const track_store::Entry& entry = slot.second;
			if (!entry.state.lat || !entry.state.lon ||
			!viewport::in_viewport(view, *entry.state.lat, *entry.state.lon))
			{
				continue; // no position, or off window: stored, not rendered
			}
			if (panel.tracks) {
				render_glue::draw_tracks(window.renderer(), view, entry);
			}
		}
		for (const auto& slot : store.entries()) {
			const track_store::Entry& entry = slot.second;
			if (!entry.state.lat || !entry.state.lon ||
			!viewport::in_viewport(view, *entry.state.lat, *entry.state.lon))
			{
				continue;
			}
			// Story 17: coloring off, or no altitude in, means neutral.
			color_band::Color color = color_band::neutral_rgb;
			if (cfg.coloring && entry.state.alt_ft) {
				color = color_band::color_for(cfg.color_bands,
				color_band::agl_ft(*entry.state.alt_ft, cfg.ground_elev_ft));
			}
			// A missing heading arrives as 0.0: nose up, north on the map
			// (written down on render_glue's contract).
			const double heading = entry.state.track_deg
			? *entry.state.track_deg : 0.0;
			render_glue::draw_plane(window.surface(), view, *entry.state.lat,
			*entry.state.lon, heading, color);
			if (sel.selected && slot.first == *sel.selected) {
				// The ring right after its glyph: the layer order keeps it
				// above the icon and below the chrome (Issue 11).
				chrome::draw_highlight(window.renderer(), view,
				*entry.state.lat, *entry.state.lon);
			}
			if (panel.labels) {
				const projection::ScreenPixel at = projection::to_screen(
				projection::to_world(*entry.state.lat, *entry.state.lon,
				view.zoom),
				projection::to_world(view.anchor_lat, view.anchor_lon,
				view.zoom), view.window_w, view.window_h);
				const label::Box icon{static_cast<int>(std::lround(at.x)) -
				plane_glyph::icon_px / 2, static_cast<int>(std::lround(at.y)) -
				plane_glyph::icon_px / 2, plane_glyph::icon_px,
				plane_glyph::icon_px};
				render_glue::draw_label(window.surface(), font,
				label::text_of(entry.state.callsign, entry.state.radar_id),
				icon);
			}
		}
		const toggle_panel::Layout gear_layout = toggle_panel::layout_for(
		view.window_w, view.window_h);
		chrome::draw_panel(window.surface(), window.renderer(), font,
		gear_layout, panel);
		chrome::draw_status_bar(window.surface(), window.renderer(), font,
		gear_layout, stats);
		if (cfg.coloring) {
			chrome::draw_legend(window.surface(), window.renderer(), font,
			cfg.color_bands, view.window_h);
		}
		if (sel.selected) {
			// Selection keyed by identity (Decision 0015): a plane the loss
			// window dropped stops drawing the sidebar; a re-spawned
			// identity shows it again. Values come from the live entry, so
			// every frame's repaint keeps them current.
			const auto found = store.entries().find(*sel.selected);
			if (found != store.entries().end()) {
				// The card's strip color is the icon's color rule, same
				// path, so card and glyph always agree (Issue 12): neutral
				// when coloring is off or the fix carries no altitude.
				color_band::Color band = color_band::neutral_rgb;
				if (cfg.coloring && found->second.state.alt_ft) {
					band = color_band::color_for(cfg.color_bands,
					color_band::agl_ft(*found->second.state.alt_ft,
					cfg.ground_elev_ft));
				}
				chrome::draw_plane_panel(window.surface(),
				window.renderer(), font,
				plane_panel::layout_for(view.window_w, view.window_h,
				panel.photos),
				found->first, found->second, band, photo, sel.qr_visible);
			}
		}
		window.present();
	}

}
int main(int argc, char** argv) {
	// Fail-fast order (story 2, 4): CLI, config, status source — every
	// boundary before SDL, with a message naming what was expected. The
	// one soft boundary: a *missing* config file is Decision 0017's
	// echoed-defaults case, not a refusal.
	const auto options = parse_args(argc, argv);
	if (!options) {
		std::fprintf(stderr, "ads-b-viewer: %s\n", options.error().c_str());
		return 1;
	}
	const std::filesystem::path config_file =
	env_or("XDG_CONFIG_HOME", ".config") / app_slug / "config.kv";
	const std::filesystem::path state_file =
	env_or("XDG_DATA_HOME", ".local/share") / app_slug / "tracks.jsonl";
	const std::filesystem::path tiles_dir =
	env_or("XDG_CACHE_HOME", ".cache") / app_slug / "tiles";
	if (config_file.empty() || state_file.empty() || tiles_dir.empty()) {
		std::fprintf(stderr, "ads-b-viewer: expected $XDG_CONFIG_HOME, "
		"$XDG_DATA_HOME, $XDG_CACHE_HOME or $HOME to name them\n");
		return 1;
	}
	std::map<std::string, std::string> kv;
	if (const bool present = std::filesystem::exists(config_file); present) {
		auto loaded = config_kv::load(config_file);
		if (!loaded) {
			std::fprintf(stderr, "ads-b-viewer: %s\n", loaded.error().c_str());
			return 1;
		}
		kv = std::move(*loaded);
	}
	else {
		// First run (Decision 0017): echo the miss, boot on built-in
		// defaults; the receiver's own site leads where the stack writes
		// one, the Minneapolis stand-in otherwise.
		const auto site = receiver_site::read(config_defaults::receiver_args_path);
		kv = config_defaults::first_run_table(site);
		const std::string note = site
		? std::format("site taken from {} ({:.6f}, {:.6f})",
			config_defaults::receiver_args_path, site->lat, site->lon)
		: std::format("no receiver site named — stand-in Minneapolis MN ({}, {}); "
			"write lat/lon/ground_elev_ft for your site",
			config_defaults::standin_lat, config_defaults::standin_lon);
		std::fprintf(stderr, "ads-b-viewer: config file missing at '%s' — %s; "
		"starting on built-in defaults (Decision 0017)\n", config_file.c_str(), note.c_str());
	}
	auto cfg = viewer_config::validate(kv);
	if (!cfg) {
		std::fprintf(stderr, "ads-b-viewer: %s\n", cfg.error().c_str());
		return 1;
	}
	const auto source = ingest_adapter::check_status_source(cfg->status_url);
	if (!source) {
		std::fprintf(stderr, "ads-b-viewer: %s\n", source.error().c_str());
		return 1;
	}

	if (SDL_Init(SDL_INIT_VIDEO) != 0) {
		std::fprintf(stderr, "ads-b-viewer: SDL_Init failed: %s\n",
		SDL_GetError());
		return 1;
	}
	// config.font_path is validated absolute; whether the file is really a
	// font is this boundary's check (Decision 0004).
	const auto font = font_stb::load(cfg->font_path, render_glue::label_font_px);
	if (!font) {
		std::fprintf(stderr, "ads-b-viewer: %s\n", font.error().c_str());
		SDL_Quit();
		return 1;
	}
	const render_glue::Window::Mode mode = options->fullscreen
	? render_glue::Window::Mode::fullscreen_desktop
	: render_glue::Window::Mode::windowed;
	auto window = render_glue::Window::open("ads-b-viewer", cfg->width,
	cfg->height, mode);
	if (!window) {
		std::fprintf(stderr, "ads-b-viewer: %s\n", window.error().c_str());
		SDL_Quit();
		return 1;
	}

	// The viewport follows the window that actually opened: --fullscreen
	// hands the desktop's real size to the map, so finger normalization and
	// panel layout work in real pixels, not the config's wish.
	viewport::State view{.anchor_lat = cfg->lat, .anchor_lon = cfg->lon,
	.zoom = cfg->zoom_default, .zoom_min = cfg->zoom_min,
	.zoom_max = cfg->zoom_max, .window_w = window->width(),
	.window_h = window->height()};
	// Reboot restores trails (story 26); a corrupt file is parked for
	// manual review, so startup refuses it rather than half-resuming.
	auto store = track_persist::load(cfg->track_unheard_secs,
	state_file.string());
	if (!store) {
		std::fprintf(stderr, "ads-b-viewer: %s\n", store.error().c_str());
		SDL_Quit();
		return 1;
	}
	toggle_panel::Panel panel{.open = false, .tracks = cfg->tracks,
	.labels = cfg->labels, .photos = cfg->photos};
	plane_panel::Panel sel; // the tapped identity (Issue 11, Decision 0015)
	tile_fetch::Fetcher tiles(tiles_dir, cfg->tile_cache_max, cfg->user_agent);
	// Decision 0011: the rate is the pump's job; the fetcher only transfers.
	// The burst and inflight cap are event_loop's documented constants.
	tile_pump::Pump schedule({.rate_per_s = cfg->tile_rate_per_s,
	.start_burst = event_loop::pump_start_burst,
	.max_inflight = event_loop::pump_max_inflight});
	// The photo chain (Issue 12, Decision 0016): the JSON answers get a
	// TTL cache, the image bytes get only chrome's display slot (freed at
	// the paint top when the card moves on - the ToS lifetime), and the
	// User-Agent is the validated one carrying the contact the API asks
	// for. The event loop drives it while the settings panel's photos
	// flag is on - the row tap flips it live, and the loop rewrites the
	// config's word with it (owner request, 2026-11-15).
	plane_photo::Cache photo_cache;
	plane_photo_fetch::Fetcher photo_fetcher(cfg->user_agent);
	chrome::PhotoSlot photo_slot;
	controls::Controls controls(view, panel, sel);
	// The tap's picking seam (Issue 11): window px in, identity out. The
	// anchor world pixel is map_paint's single derivation, so the tap lands
	// on exactly the glyph the frame drew.
	controls.set_plane_hitter([&](int x, int y) {
		return plane_pick::pick(*store, view, map_paint::anchor_world(view),
		x, y);
	});
	// The tap duration knob (Decision 0015 amended): the owner tunes
	// touch_tap_ms in config; the schema validated its range already.
	controls.set_touch_tap_ms(cfg->touch_tap_ms);
	// The chip's rate state (Decision 0014): only feed advances it, so a
	// torn or unchanged poll shows "-- msg/s" rather than a 0/s lie. The
	// four texts are recomputed at every paint, so in/total follows each
	// pan and zoom frame-by-frame.
	status_bar::Msg_rate rate;
	auto paint = [&] {
		render_frame(*window, *cfg, view, *store, *font, tiles, panel,
		status_bar::stats_of(*store, view, rate), sel, photo_slot);
	};

	// One snapshot in: the same feed whether it came from poll, file-read
	// or replay (0003: dev data never forks the ingest path). Returns
	// false when the store latches a refusal, which ends the loop.
	auto feed = [&](const ingest::Snapshot& snapshot) -> bool {
		const auto dropped = store->update(snapshot);
		if (!dropped) {
			std::fprintf(stderr, "ads-b-viewer: %s\n", dropped.error().c_str());
			return false;
		}
		for (const std::string& identity : *dropped) {
			std::fprintf(stderr, "ads-b-viewer: %s unheard for %d s — "
			"plane and track dropped\n", identity.c_str(),
			cfg->track_unheard_secs);
		}
		if (!options->record_path.empty()) {
			const auto recorded = ingest_adapter::record(options->record_path,
			snapshot);
			if (!recorded) {
				std::fprintf(stderr, "ads-b-viewer: record: %s\n",
				recorded.error().c_str());
			}
		}
		// Accepted snapshot: the rate pair advances here and nowhere else.
		rate = status_bar::sample(rate, snapshot);
		paint();
		return true;
	};

	// Decision 0011: the window shows the map — cache and background —
	// before a single tile transfer has finished.
	paint();

	bool replay_ok = true;
	if (!options->replay_path.empty()) {
		// Story 28: the same parse path, at the captured pace. A closed
		// window stops the rendering; the file plays to its last line. A
		// refusal the store latched mid-replay stops later snapshots the
		// same way, and the run below never starts.
		const auto played = ingest_adapter::replay(options->replay_path,
		[&](const ingest::Snapshot& snapshot) {
			if (replay_ok) {
				replay_ok = feed(snapshot);
			}
		});
		if (!played) {
			std::fprintf(stderr, "ads-b-viewer: replay: %s\n",
			played.error().c_str());
			replay_ok = false;
		}
	}

	// The loop itself lives in event_loop (guard payment, Issue 06): event
	// or poll deadline, then the tile pump, then the frame the pump asks
	// for. The pump runs whatever the deadline branch did — frames never
	// wait on tiles, tiles never wait on frames. After a replay the status
	// branch stays silent (live_poll false) and the window stays up for
	// inspection.
	event_loop::Deps deps{.cfg = *cfg, .view = view, .store = *store,
	.tiles = tiles, .controls = controls, .panel = panel, .sel = sel,
	.schedule = schedule,
	.photo_cache = photo_cache, .photo_fetcher = photo_fetcher,
	.photo_slot = photo_slot, .kv = kv,
	.source = *source, .live_poll = options->replay_path.empty(),
	.config_file = config_file, .state_file = state_file,
	.feed = feed, .paint = paint};
	if (replay_ok) {
		event_loop::run(deps);
	}

	event_loop::save_tracks(*store, state_file); // clean exit: trails survive the reboot
	SDL_Quit();
	return 0;
}
