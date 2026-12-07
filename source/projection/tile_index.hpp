#pragma once

namespace projection {

	// One tile in the z/x/y scheme: x counts east, y counts south. Shared by
	// every map-area module (projection, tile_ring, tile_fetch, render_glue);
	// the comparison operators are tile identity, not ordering policy.
	struct TileIndex {
		int z = 0;
		int x = 0;
		int y = 0;

		bool operator==(const TileIndex&) const = default;
		bool operator<(const TileIndex& other) const {
			if (z != other.z) {
				return z < other.z;
			}
			if (x != other.x) {
				return x < other.x;
			}
			return y < other.y;
		}
	};

}
