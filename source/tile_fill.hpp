#pragma once

#include "projection/tile_index.hpp"

#include <optional>
#include <set>

namespace tile_fill {

	// The overscale face of a map hole (Decision 0011): a cached ancestor
	// tile plus the source square inside it that the hole's area covers.
	// Source coordinates are px inside the ancestor tile — tiles are
	// projection::tile_px wide, so a climb of 'up' levels means the source
	// square is tile_px >> up on a side.
	struct Fill {
		projection::TileIndex ancestor;
		int src_x = 0;
		int src_y = 0;
		int src_side = 0;
	};

	// Nearest cached ancestor: climb zoom-1, zoom-2, ... zoom-max_up and
	// take the first hit in 'have'. No ancestor on the path — or a climb
	// that would pass zoom 0 — means no fill. max_up has no default: the
	// ratified climb cap (Decision 0011) is a call-site constant
	// (map_paint::fill_max_up), never a hidden one.
	std::optional<Fill> nearest_fill(const projection::TileIndex& tile,
	const std::set<projection::TileIndex>& have, int max_up);

}
