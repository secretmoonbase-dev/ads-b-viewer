#include "tile_ring.hpp"

#include "projection.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <vector>

namespace tile_ring {

	namespace {

		// Pixel centres covered by a window edge: centre_px = first_px + 0.5,
		// last_px - 0.5 — the tile grid the renderer actually blits (pixel
		// (wx, wy) of the window sits on tile pixel (wx mod 256, wy mod 256)).
		int first_tile(double window_first_px, double tile_px) {
			return static_cast<int>(std::floor((window_first_px + 0.5) / tile_px));
		}

		int last_tile(double window_last_px, double tile_px) {
			return static_cast<int>(std::floor((window_last_px - 0.5) / tile_px));
		}

	}

	std::vector<projection::TileIndex> select(
	double anchor_lat, double anchor_lon, int zoom, int window_w, int window_h)
	{
		const projection::WorldPixel centre = projection::to_world(anchor_lat, anchor_lon, zoom);
		const int last = (1 << zoom) - 1;   // zoom is 0..19 by viewer_config contract

		const int x0 = std::clamp(first_tile(centre.x - window_w / 2.0, projection::tile_px), 0, last);
		const int x1 = std::clamp(last_tile(centre.x + window_w / 2.0 - 1.0, projection::tile_px), 0, last);
		const int y0 = std::clamp(first_tile(centre.y - window_h / 2.0, projection::tile_px), 0, last);
		const int y1 = std::clamp(last_tile(centre.y + window_h / 2.0 - 1.0, projection::tile_px), 0, last);

		std::vector<projection::TileIndex> ring;
		ring.reserve(static_cast<std::size_t>(x1 - x0 + 1) * static_cast<std::size_t>(y1 - y0 + 1));
		for (int y = y0; y <= y1; ++y) {
			for (int x = x0; x <= x1; ++x) {
				ring.push_back({zoom, x, y});
			}
		}
		return ring;
	}

	std::vector<projection::TileIndex> missing(
	const std::vector<projection::TileIndex>& ring,
	const std::vector<projection::TileIndex>& have)
	{
		std::vector<projection::TileIndex> plan;
		for (const projection::TileIndex& tile : ring) {
			if (std::find(have.begin(), have.end(), tile) == have.end()) {
				plan.push_back(tile);
			}
		}
		return plan;
	}

}
