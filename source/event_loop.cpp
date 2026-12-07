// event_loop.cpp - the loop body main.cpp held (guard payment, Issue 06):
// three steps every iteration (Decision 0011) - event or poll deadline, then
// the tile pump, then the frame the pump asks for. Copied verbatim from
// main: the quit-before-end_frame rule and the recentre-and-still-running
// write-back gate are behavior, not accidents. Glue only; the frame itself
// and the snapshot feed are main's closures, handed in through Deps.
#include "event_loop.hpp"

#include "chrome.hpp"
#include "config_kv.hpp"
#include "controls.hpp"
#include "ingest_adapter.hpp"
#include "plane_panel.hpp"
#include "plane_photo_fetch.hpp"
#include "projection.hpp"
#include "tile_ring.hpp"
#include "toggle_panel.hpp"
#include "track_persist.hpp"
#include "viewport.hpp"

#include <SDL2/SDL.h>
#include <chrono>
#include <cstdio>
#include <filesystem>
#include <format>
#include <optional>
#include <vector>

namespace event_loop {

	namespace {

		using clock = std::chrono::steady_clock;

		// A documented pace, not a config key: readsb rewrites the snapshot
		// file every second (Decision 0010), so the live loop polls once per
		// second and slices its waits this small to stay responsive to input.
		constexpr double status_poll_secs = 1.0;
		constexpr int event_slice_ms = 50;

		// The multi session gets this many perform rounds per event slice;
		// the rate, start burst and inflight cap are the header's.
		constexpr int pump_rounds_per_tick = 4;

		// Tracks persist at exit and periodically while live (story 26): at
		// status_poll_secs pace this is about a minute between saves.
		constexpr int track_save_every_polls = 60;

		// Decision 0010: file-source polling watches mtime — an unchanged file
		// is re-parsed exactly once per change. A URL source has no mtime and
		// always polls; a file stat failure polls too, so poll() delivers the
		// fail-fast message.
		std::optional<std::filesystem::file_time_type> source_mtime(
		const std::string& source) {
			if (source.starts_with("http://") || source.starts_with("https://")) {
				return std::nullopt;
			}
			std::error_code ec;
			const auto when = std::filesystem::last_write_time(source, ec);
			if (ec) {
				return std::nullopt;
			}
			return when;
		}

		// Story 9: the drag-recenter write-back. viewport::commit_recenter
		// announces the anchor; the same kv map keeps every other key;
		// config_kv::save moves the bytes in by temp + rename. A failed write
		// is reported, not fatal — the live view keeps running.
		void write_home_back(std::map<std::string, std::string>& kv,
		const std::filesystem::path& config_file, viewer_config::ViewerConfig& cfg,
		const viewport::State& view) {
			const auto [lat, lon] = viewport::commit_recenter(view);
			cfg.lat = lat;
			cfg.lon = lon;
			kv["lat"] = std::format("{}", lat);
			kv["lon"] = std::format("{}", lon);
			const auto saved = config_kv::save(kv, config_file);
			if (!saved) {
				std::fprintf(stderr, "ads-b-viewer: recenter write-back: %s\n",
				saved.error().c_str());
			}
		}

	}

	void save_tracks(const track_store::Store& store,
	const std::filesystem::path& state_file) {
		const auto saved = track_persist::save(store, state_file.string());
		if (!saved) {
			std::fprintf(stderr, "ads-b-viewer: track save: %s\n",
			saved.error().c_str());
		}
	}

	void run(Deps& deps) {
		const auto pump_t0 = clock::now();
		bool running = true;
		auto next_poll = clock::now();
		std::optional<std::filesystem::file_time_type> last_mtime;
		int polls_since_save = 0;

		while (running) {
			bool repaint = false;

			// 1. The event slice: wait for the first event, then drain the rest
			// of the queue before anything paints. The Pi panel (2026-11-01)
			// emits far more finger events per second than the software paint
			// consumes; taking one event per frame left a backlog that kept
			// dragging the map after the finger stopped. The whole drained
			// batch goes through the controls' begin/end frame pair, which
			// applies each frame's accumulated touch moves to the viewport once.
			SDL_Event event;
			if (SDL_WaitEventTimeout(&event, event_slice_ms) != 0) {
				deps.controls.begin_frame();
				bool recentre = false;
				const auto dispatch = [&](const SDL_Event& e) {
					if (e.type == SDL_WINDOWEVENT &&
					e.window.event == SDL_WINDOWEVENT_SIZE_CHANGED &&
					e.window.data1 > 0 && e.window.data2 > 0) {
						// labwc configures a fullscreen toplevel asynchronously:
						// the viewport follows the size that actually landed, so
						// finger normalization and panel layout use real pixels.
						deps.view.window_w = e.window.data1;
						deps.view.window_h = e.window.data2;
						repaint = true;
						return;
					}
					const controls::Controls::Result result = deps.controls.handle(e);
					if (result == controls::Controls::Result::quit) {
						running = false;
					}
					else if (result == controls::Controls::Result::recentre) {
						// write-back waits for end_frame, so home gets the full pan
						recentre = true;
					}
					else if (result == controls::Controls::Result::changed) {
						repaint = true; // the pump below re-plans for the new view
					}
				};
				dispatch(event);
				while (running && SDL_PollEvent(&event) != 0) {
					dispatch(event);
				}
				// A quit in this batch stops before end_frame: quit is immediate,
				// the dead frame after it applies nothing.
				if (running && deps.controls.end_frame() == controls::Controls::Result::changed) {
					repaint = true;
				}
				if (recentre && running) {
					write_home_back(deps.kv, deps.config_file, deps.cfg, deps.view);
				}
				// The photos row tap (owner request, 2026-11-15): the panel
				// flag is the live state, the config file keeps the word. A
				// flip moves cfg and kv together (the write_home_back
				// precedent) and rewrites the file; off also ends the slot's
				// bytes at once - the ToS lifetime says they live only while
				// the card shows them, and an off card shows nothing.
				if (running) {
					const std::string want = deps.panel.photos ? "on" : "off";
					if (deps.kv["photos"] != want) {
						deps.cfg.photos = deps.panel.photos;
						deps.kv["photos"] = want;
						const auto saved = config_kv::save(deps.kv,
						deps.config_file);
						if (!saved) {
							std::fprintf(stderr,
							"ads-b-viewer: photos write-back: %s\n",
							saved.error().c_str());
						}
						if (!deps.panel.photos) {
							deps.photo_slot = chrome::PhotoSlot{};
						}
					}
				}
			}

			// 2. The status poll, when its second is due.
			if (running && deps.live_poll && clock::now() >= next_poll) {
				next_poll = clock::now() + std::chrono::duration_cast<
				clock::duration>(std::chrono::duration<double>(status_poll_secs));
				// Decision 0010: a file source is re-parsed only when its
				// mtime moved; a URL (or a file that cannot be stat'ed) polls.
				const auto mtime = source_mtime(deps.source);
				const bool unchanged = mtime && last_mtime && *mtime == *last_mtime;
				last_mtime = mtime;
				if (!unchanged) {
					if (++polls_since_save >= track_save_every_polls) {
						polls_since_save = 0;
						save_tracks(deps.store, deps.state_file);
					}
					const auto payload = ingest_adapter::poll(deps.source);
					if (!payload) {
						std::fprintf(stderr, "ads-b-viewer: status source: %s\n",
						payload.error().c_str());
					}
					else {
						const auto snapshot = ingest::parse(*payload);
						if (!snapshot) {
							// A torn read of a rewritten file is one bad poll,
							// not a dead app: the next poll gets the next rewrite.
							std::fprintf(stderr, "ads-b-viewer: status snapshot: %s\n",
							snapshot.error().c_str());
						}
						else {
							running = deps.feed(*snapshot);
						}
					}
				}
			}

			// 3. The tile pump: replan against the live cache (tiles flying or
			// failed this session stay out of the queue), admit what the token
			// bucket allows, drive the transfers, and repaint on every landing.
			if (running) {
				const std::vector<projection::TileIndex> ring = tile_ring::select(
				deps.view.anchor_lat, deps.view.anchor_lon, deps.view.zoom,
				deps.view.window_w, deps.view.window_h);
				deps.schedule.requeue(tile_ring::missing(ring,
				{deps.tiles.have().begin(), deps.tiles.have().end()}),
				projection::to_tile(deps.view.anchor_lat, deps.view.anchor_lon,
				deps.view.zoom));
				const auto since_start = std::chrono::duration_cast<
				std::chrono::milliseconds>(clock::now() - pump_t0).count();
				for (const projection::TileIndex& tile : deps.schedule.admit(since_start)) {
					const auto started = deps.tiles.start(tile);
					if (!started) {
						std::fprintf(stderr, "ads-b-viewer: tile pump: %s\n",
						started.error().c_str());
						deps.schedule.failed(tile);
					}
					else if (*started == tile_fetch::Start::already_cached) {
						// landed between plan and admission: it is a completion, so
						// it repaints like every other completion (Decision 0011).
						deps.schedule.landed(tile);
						repaint = true;
					}
				}
				deps.tiles.pump(pump_rounds_per_tick);
				while (const auto done = deps.tiles.completion()) {
					if (done->result) {
						deps.schedule.landed(done->tile);
					}
					else {
						// 0011: one bad tile is background for the session —
						// reported, never retried.
						std::fprintf(stderr, "ads-b-viewer: %s\n",
						done->result.error().c_str());
						deps.schedule.failed(done->tile);
					}
					repaint = true;
				}
			}

			// 4. The photo chain (Issue 12, Decision 0016; the gate is the
			// settings panel's live photos flag, flipped by its row tap): at most one
			// chain per aircraft, gated by the cache - a fresh answer asks
			// for nothing, and a fresh Meta whose bytes are not on screen
			// asks only for the image (the JSON question is already
			// answered inside its TTL - the API's one-question
			// arithmetic). Completions land in the cache always - the TTL
			// bookkeeping is per identity, not per selection - but in
			// chrome's slot only while the selection still matches, so a
			// tapped-away aircraft's late bytes never paint.
			if (running && deps.panel.photos) {
				const double now = std::chrono::duration<double>(
				clock::now().time_since_epoch()).count();
				std::optional<std::string> want; // what the card asks about
				if (deps.sel.selected) {
					const auto found = deps.store.entries().find(
					*deps.sel.selected);
					// A callsign-fallback identity has no address to ask
					// the photo API about: no radar_id, no chain.
					if (found != deps.store.entries().end() &&
					!found->second.state.radar_id.empty())
					{
						want = found->second.state.radar_id;
					}
				}

				while (const auto done = deps.photo_fetcher.completion()) {
					auto answer = std::move(done->answer);
					if (want && done->radar_id == *want) {
						// The slot claims the identity on every current
						// completion, good or bad: holding it is what
						// stops the request block below re-firing every
						// tick, and the card shows its placeholder
						// meanwhile.
						deps.photo_slot.radar_id = done->radar_id;
						if (!answer) {
							std::fprintf(stderr,
							"ads-b-viewer: photo for %s: %s\n",
							done->radar_id.c_str(), answer.error().c_str());
						}
						else if (answer->has_value()) {
							// Credit and QR link, verbatim from the answer.
							deps.photo_slot.meta = *answer;
							if (done->jpeg) {
								// Not const: the view moves out of it.
								auto view = chrome::make_photo_view(
								*done->jpeg);
								if (view) {
									deps.photo_slot.view = std::move(*view);
									repaint = true; // the photo stands in
								}
								else {
									// Bytes that are not an image:
									// reported, the placeholder stands,
									// and the valid Meta still carries
									// credit and QR.
									std::fprintf(stderr, "ads-b-viewer: %s\n",
									view.error().c_str());
								}
							}
						}
						// A valid no-photo answer carries no Meta and no
						// bytes: the placeholder with its cue is honest.
					}
					deps.photo_cache.put(done->radar_id, std::move(answer),
					now);
				}

				if (want && !deps.photo_fetcher.flying(*want)) {
					const auto look = deps.photo_cache.lookup(*want, now);
					if (look.fresh) {
						// A fresh Meta the card shows no bytes for: the
						// image-only chain, never the JSON again.
						if (look.answer && look.answer->has_value() &&
						deps.photo_slot.radar_id != *want)
						{
							const auto started = deps.photo_fetcher.start(
							*want, **look.answer);
							if (!started) {
								std::fprintf(stderr,
								"ads-b-viewer: photo image: %s\n",
								started.error().c_str());
							}
						}
					}
					else {
						const auto started = deps.photo_fetcher.start(*want);
						if (!started) {
							// No libcurl under it - flying() just ruled
							// out the in-flight belt - so this is real:
							// cache the failure and let its TTL be the
							// retry clock, never a tick-per-second storm.
							std::fprintf(stderr, "ads-b-viewer: photo: %s\n",
							started.error().c_str());
							deps.photo_cache.put(*want,
							std::expected<std::optional<plane_photo::Meta>,
							std::string>(std::unexpected(started.error())),
							now);
						}
					}
				}
				deps.photo_fetcher.pump(pump_rounds_per_tick);
			}

			if (running && repaint) {
				deps.paint();
			}
		}
	}

}
