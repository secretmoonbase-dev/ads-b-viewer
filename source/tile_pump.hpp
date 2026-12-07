#pragma once

#include "projection/tile_index.hpp"

#include <cstdint>
#include <vector>

namespace tile_pump {

	// The scheduling half of Decision 0011: which tile transfers may start,
	// and when. A centre-out miss queue, token-bucket admission (config
	// rate plus a bounded start burst, bankable no further), and a hard
	// cap on concurrent transfers. Decisions only — the transfers
	// themselves are tile_fetch's, and time enters admit() as
	// milliseconds since the pump started, so this module stays pure.
	struct Limits {
		double rate_per_s = 0.0;  // the validated viewer_config value (0 < r <= 60)
		double start_burst = 0.0; // documented constant: extra tokens the bucket
			// starts with and may never bank past rate_per_s + start_burst
		int max_inflight = 0;     // documented constant: concurrent transfers allowed
	};

	class Pump {
	public:
		explicit Pump(const Limits& limits);

		// Replan (startup, zoom, pan): the fetch plan from tile_ring::missing
		// becomes the queue, sorted centre-out by tile distance to 'centre'
		// (ties keep the given ring order — stable). Tiles already flying
		// are not re-queued; tiles failed this session never come back;
		// tiles no longer missing are dropped.
		void requeue(const std::vector<projection::TileIndex>& missing,
		const projection::TileIndex& centre);

		// Admit (token bucket): now_ms is ms since pump start, monotonic.
		// Tokens refill at rate_per_s for the elapsed time, capped at
		// rate_per_s + start_burst. Returns the queue-head tiles to start
		// now — one token each, at most enough to fill the inflight cap.
		// Admitted tiles count as flying from this call; the shell reports
		// each one back with landed() or failed().
		std::vector<projection::TileIndex> admit(std::int64_t now_ms);

		// Completion bookkeeping, reported by the shell: a tile landed (its
		// PNG is in the cache now) or failed (dropped for the session — one
		// bad tile is background, no retry churn).
		void landed(const projection::TileIndex& tile);
		void failed(const projection::TileIndex& tile);

		int inflight() const; // admitted, not yet reported back
		int waiting() const;  // queued tiles not yet admitted
		bool idle() const;    // nothing flying and nothing waiting

	private:
		static bool holds(const std::vector<projection::TileIndex>& tiles,
		const projection::TileIndex& tile);

		Limits limits_;
		std::vector<projection::TileIndex> queue_;  // admission order, front next
		std::vector<projection::TileIndex> flying_; // admitted, awaiting report
		std::vector<projection::TileIndex> failed_; // session-silenced, replan-immune
		std::int64_t last_refill_ms_ = 0;
		double tokens_ = 0.0; // starts full at rate_per_s + start_burst
	};

}
