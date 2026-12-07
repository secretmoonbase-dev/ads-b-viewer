#pragma once

#include "projection/tile_index.hpp"

#include <curl/curl.h>
#include <curl/multi.h>
#include <deque>
#include <expected>
#include <filesystem>
#include <list>
#include <map>
#include <optional>
#include <set>
#include <string>

namespace tile_fetch {

	// Thin I/O shell (Decision 0008's ratified endpoint, Decision 0011's
	// multi pump): transfers run through libcurl multi and only progress
	// inside pump() — nothing here sleeps or blocks on the network. Rate
	// enforcement lives in tile_pump; this module keeps the cache: the
	// disk index, the LRU cap, the atomic writes.
	// Contract: zoom/tile indices are the validated viewer_config/projection
	// contract. Not linked into make test — no network in unit tests;
	// proven by source/tools/tile_fetch_probe against the live endpoint.

	// The outcome of start(): the transfer is flying, or the tile landed
	// since the plan was made and no socket was touched.
	enum class Start { started, already_cached };

	class Fetcher {
	public:
		// Open the cache dir and index the tiles already on disk: tiles
		// fetched before a reboot are cached tiles again (crash recovery).
		Fetcher(std::filesystem::path cache_dir, int cache_max,
		std::string user_agent);
		~Fetcher();
		Fetcher(const Fetcher&) = delete;
		Fetcher& operator=(const Fetcher&) = delete;

		// Cache membership, for planning: tile_fill climbs it, the event
		// loop diffs the ring against it.
		const std::set<projection::TileIndex>& have() const;

		// Cache hit: the PNG path, no request, and the tile moves to the
		// fresh end of the LRU (it was just drawn). Miss names the tile and
		// says the fetch is the pump's job — an honest boundary, not a shrug.
		std::expected<std::filesystem::path, std::string> cached(
		const projection::TileIndex& tile);

		// Begin one transfer, already flying when it returns started;
		// already_cached means the tile landed since the plan was made and
		// no socket was touched. Failure names the tile.
		std::expected<Start, std::string> start(const projection::TileIndex& tile);

		// Drive every flying transfer up to max_rounds rounds (perform +
		// fdset + a zero-timeout select slice), collecting completions.
		// Returns having completed nothing if there is nothing flying;
		// callers drain completions with completion().
		void pump(int max_rounds);

		// One finished transfer, in arrival order: the tile and either its
		// PNG now in the cache or the message naming what was expected.
		struct Completion {
			projection::TileIndex tile;
			std::expected<void, std::string> result;
		};
		std::optional<Completion> completion();

		int inflight() const; // transfers started, not yet completed

	private:
		struct Transfer {
			projection::TileIndex tile;
			std::string body;
		};

		std::filesystem::path path_of(const projection::TileIndex& tile) const;
		void index_disk();                    // the <z>/<x>_<y>.png layout
		std::expected<void, std::string> store(const Transfer& transfer);
			// atomic write + LRU + have
		void drain();                         // CURLMSG_DONE -> completions_
		void drop(CURL* easy);                // remove from multi, cleanup
		void evict_to_cap();

		std::filesystem::path cache_dir_;
		int cache_max_ = 0;
		std::string user_agent_;
		// Recency, least-used first: front is the eviction victim;
		// have_ mirrors it for membership.
		std::list<projection::TileIndex> lru_;
		std::set<projection::TileIndex> have_;
		std::map<CURL*, Transfer> transfers_; // multi-owned handles, our data
		std::deque<Completion> completions_;
		CURLM* multi_ = nullptr;
	};

}
