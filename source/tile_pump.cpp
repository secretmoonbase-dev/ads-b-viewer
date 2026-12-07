#include "tile_pump.hpp"

#include <algorithm>
#include <cmath>
#include <cstdlib>

namespace tile_pump {

	namespace {

		// Centre-out rank: tile steps from the centre along x and y. Middle
		// edge tiles rank before corner tiles, so the visible middle of the
		// view lands first.
		int centre_distance(const projection::TileIndex& tile, const projection::TileIndex& centre) {
			return std::abs(tile.x - centre.x) + std::abs(tile.y - centre.y);
		}

	}

	Pump::Pump(const Limits& limits) : limits_(limits), tokens_(limits.rate_per_s + limits.start_burst) {
	}

	void Pump::requeue(const std::vector<projection::TileIndex>& missing,
	const projection::TileIndex& centre)
	{
		queue_.clear();
		for (const projection::TileIndex& tile : missing) {
			// Tiles already flying own their transfer; tiles failed this
			// session are background, not work. Neither gets re-queued.
			if (holds(flying_, tile) || holds(failed_, tile)) {
				continue;
			}
			queue_.push_back(tile);
		}
		std::stable_sort(queue_.begin(), queue_.end(), [&](const projection::TileIndex& a,
		const projection::TileIndex& b) {
			return centre_distance(a, centre) < centre_distance(b, centre);
		});
	}

	std::vector<projection::TileIndex> Pump::admit(std::int64_t now_ms) {
		// Refill first: the bucket earns at rate_per_s for real elapsed
		// time, but bank at most rate_per_s + start_burst — idle time buys
		// courtesy, not a credit card.
		const double cap = limits_.rate_per_s + limits_.start_burst;
		const double elapsed_s = static_cast<double>(now_ms - last_refill_ms_) / 1000.0;
		tokens_ = std::min(tokens_ + elapsed_s * limits_.rate_per_s, cap);
		last_refill_ms_ = now_ms;

		std::vector<projection::TileIndex> started;
		while (!queue_.empty() && tokens_ >= 1.0 &&
		static_cast<int>(flying_.size()) < limits_.max_inflight)
		{
			tokens_ -= 1.0;
			started.push_back(queue_.front());
			flying_.push_back(queue_.front());
			queue_.erase(queue_.begin());
		}
		return started;
	}

	void Pump::landed(const projection::TileIndex& tile) {
		const auto live = std::find(flying_.begin(), flying_.end(), tile);
		if (live != flying_.end()) {
			flying_.erase(live);
		}
	}

	void Pump::failed(const projection::TileIndex& tile) {
		landed(tile); // one flying slot freed, the usual way
		if (!holds(failed_, tile)) {
			failed_.push_back(tile);
		}
	}

	int Pump::inflight() const {
		return static_cast<int>(flying_.size());
	}

	int Pump::waiting() const {
		return static_cast<int>(queue_.size());
	}

	bool Pump::idle() const {
		return queue_.empty() && flying_.empty();
	}

	bool Pump::holds(const std::vector<projection::TileIndex>& tiles,
	const projection::TileIndex& tile)
	{
		return std::find(tiles.begin(), tiles.end(), tile) != tiles.end();
	}

}
