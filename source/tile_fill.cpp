#include "tile_fill.hpp"

#include "projection.hpp"

namespace tile_fill {

	std::optional<Fill> nearest_fill(const projection::TileIndex& tile,
	const std::set<projection::TileIndex>& have, int max_up)
	{
		// Climb the quadtree one level at a time; the first cached level is
		// the nearest ancestor. up <= tile.z keeps the climb above zoom 0.
		for (int up = 1; up <= max_up && up <= tile.z; ++up) {
			const projection::TileIndex ancestor{tile.z - up,
			tile.x >> up, tile.y >> up};
			if (have.contains(ancestor)) {
				// The hole's quadrant within the ancestor: which of the
				// 2^up x 2^up child block it sits in, times the sub-square
				// side.
				const int side = static_cast<int>(projection::tile_px) >> up;
				const int off_x = tile.x - (ancestor.x << up);
				const int off_y = tile.y - (ancestor.y << up);
				return Fill{ancestor, off_x * side, off_y * side, side};
			}
		}
		return std::nullopt;
	}

}
