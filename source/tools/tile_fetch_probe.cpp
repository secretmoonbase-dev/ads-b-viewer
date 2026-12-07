// tile_fetch_probe.cpp - tool: prove the tile_fetch slice end to end against
// the ratified endpoint (Decision 0008) in its Decision 0011 shape. Build
// the z12 home 768x768 ring with the pure tile_ring, start all sixteen
// transfers through a tile_pump schedule (burst 8, cap 4 — the main loop's
// documented numbers), then spin the pump until everything has reported
// back. Nothing in this program may block on a transfer: every spin slice
// does a bounded pump() and drains completions. A warm pass must find all
// sixteen cached with zero transfers started.
// Usage: tile_fetch_probe <dir> (dir is created; use a scratch dir, the
// probe writes real tiles there).

#include "projection.hpp"
#include "tile_fetch.hpp"
#include "tile_pump.hpp"
#include "tile_ring.hpp"

#include <chrono>
#include <cstdio>
#include <filesystem>
#include <thread>
#include <vector>

namespace {

	// Plan 02 fixture home; ratifications 0006 (window, zoom bounds) and
	// 0008 (endpoint policy: descriptive User-Agent) with 0011's pump
	// numbers (rate 1/s, burst 8, cap 4).
	const double home_lat = 37.21;
	const double home_lon = -93.29;
	const char* const ua = "ads-b-viewer/0.1 (tile pump probe)";

}

int main(int argc, char** argv) {
	if (argc != 2) {
		std::fprintf(stderr, "tile_fetch_probe: expected one cache dir argument\n");
		return 1;
	}

	const std::vector<projection::TileIndex> ring =
	tile_ring::select(home_lat, home_lon, 12, 768, 768);
	std::printf("tile_fetch_probe: %d ring tiles, %s, pump 1/s + burst 8, cap 4\n",
	static_cast<int>(ring.size()), ua);

	tile_fetch::Fetcher fetcher(argv[1], 512, ua);
	tile_pump::Pump schedule({.rate_per_s = 1.0, .start_burst = 8.0,
	.max_inflight = 4});

	const auto t0 = std::chrono::steady_clock::now();
	auto since_start = [t0] {
		return std::chrono::duration_cast<std::chrono::milliseconds>(
		std::chrono::steady_clock::now() - t0).count();
	};

	int landed = 0;
	int failed = 0;
	bool ok = true;
	int slices = 0;
	int max_flying = 0; // measured, not the documented cap
	// Slice shape is main.cpp's: replan against the live cache first (a fresh
	// pump is idle until the plan exists), then admit, drive, drain. One
	// slice body serves the cold spin and the self-heal spin.
	auto requeue_and_drive = [&] {
		++slices;
		const std::vector<projection::TileIndex> have(
		fetcher.have().begin(), fetcher.have().end());
		schedule.requeue(tile_ring::missing(ring, have), {12, 986, 1591});
		for (const projection::TileIndex& tile : schedule.admit(since_start())) {
			const auto started = fetcher.start(tile);
			if (!started) {
				std::fprintf(stderr, "tile_fetch_probe: %s\n",
				started.error().c_str());
				ok = false;
			}
			else if (*started == tile_fetch::Start::already_cached) {
				++landed; // landed between plan and admission
				schedule.landed(tile);
			}
		}
		max_flying = fetcher.inflight() > max_flying ? fetcher.inflight() : max_flying;
		if (max_flying > 4) {
			std::fprintf(stderr, "tile_fetch_probe: %d transfers flying, expected "
			"at most 4 (the pump's cap)\n", max_flying);
			ok = false;
		}
		fetcher.pump(4);
		while (const auto done = fetcher.completion()) {
			if (done->result) {
				++landed;
				schedule.landed(done->tile);
			}
			else {
				std::fprintf(stderr, "tile_fetch_probe: %s\n",
				done->result.error().c_str());
				++failed;
				schedule.failed(done->tile);
				ok = false;
			}
		}
	};
	do {
		requeue_and_drive();
		if (ok && !schedule.idle()) {
			// The event loop's own slice; the probe just runs without events.
			std::this_thread::sleep_for(std::chrono::milliseconds(50));
		}
	} while (ok && !schedule.idle());
	const auto cold_ms = std::chrono::duration_cast<std::chrono::milliseconds>(
	std::chrono::steady_clock::now() - t0).count();
	const int cold_landed = landed; // the self-heal spin adds its own landing
	const int cold_slices = slices;

	// Warm pass: every ring tile is a cache hit, and starting one would be
	// a transfer this probe never asked for.
	int warm_hits = 0;
	if (ok) {
		for (const projection::TileIndex& tile : ring) {
			if (fetcher.cached(tile)) {
				++warm_hits;
			}
		}
	}

	// Self-heal pass: a cache file deleted behind the app's back (manual
	// cleanup, a half-cleared cache) must drop out of the index the first
	// time it is looked at, so the next replan re-fetches it — the vanished
	// file can't sit in the index printing an error on every repaint.
	bool healed = false;
	if (ok && !ring.empty()) {
		const projection::TileIndex gone = ring.front();
		const auto path = fetcher.cached(gone);
		if (!path) {
			std::fprintf(stderr, "tile_fetch_probe: self-heal setup: %s\n",
			path.error().c_str());
			ok = false;
		}
		else if (std::filesystem::remove(*path) == 0) {
			std::fprintf(stderr, "tile_fetch_probe: self-heal setup: no file at %s\n",
			path->string().c_str());
			ok = false;
		}
		else if (fetcher.cached(gone)) {
			std::fprintf(stderr, "tile_fetch_probe: %d/%d/%d still cached after its "
			"file was deleted (expected the index to drop it)\n",
			gone.z, gone.x, gone.y);
			ok = false;
		}
		// The deleted tile must read as a miss and come back through the pump.
		while (ok && !fetcher.have().contains(gone)) {
			requeue_and_drive();
			if (schedule.idle()) {
				break; // the pump gave up while the tile is still missing
			}
		}
		healed = ok && fetcher.cached(gone).has_value();
		if (!healed) {
			std::fprintf(stderr, "tile_fetch_probe: the deleted tile was never "
			"re-fetched\n");
			ok = false;
		}
	}

	std::printf("tile_fetch_probe: cold spin %d/%zu landed (%d failed) in %lld ms "
	"over %d slices, max %d concurrent\n",
	cold_landed, ring.size(), failed, static_cast<long long>(cold_ms),
	cold_slices, max_flying);
	std::printf("tile_fetch_probe: warm pass %d/%zu cache hits, %d still flying\n",
	warm_hits, ring.size(), fetcher.inflight());
	std::printf("tile_fetch_probe: self-heal %s\n",
	healed ? "deleted tile re-fetched through the pump" : "not proven");
	if (ok) {
		std::printf("tile_fetch_probe: all checks passed\n");
	}
	// The pass condition is the cache state, not the transfer count: a run
	// into an already-warm dir fetched nothing and still passes. In a fresh
	// scratch dir, landed == ring size is what produced that state.
	return ok && failed == 0 && healed &&
	warm_hits == static_cast<int>(ring.size()) && fetcher.inflight() == 0 ? 0 : 1;
}
