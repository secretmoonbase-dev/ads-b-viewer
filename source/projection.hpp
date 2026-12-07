#pragma once

#include "projection/tile_index.hpp"

#include <utility>

namespace projection {

	// Contract: zoom is an integer OSM level 0..19 (validated by
	// viewer_config, not here); tiles are 256 px squares.

	// One world pixel: (0,0) is the top-left of the whole Web Mercator
	// world; x grows east, y grows south.
	struct WorldPixel {
		double x = 0.0;
		double y = 0.0;
	};

	// A position on the window surface, from its top-left corner.
	struct ScreenPixel {
		double x = 0.0;
		double y = 0.0;
	};

	// The tile edge in px and the latitude clamp (degrees).
	constexpr double tile_px = 256.0;
	constexpr double max_lat_deg = 85.0511;

	// lat/lon (degrees) -> world pixel at zoom level z.
	// lat is clamped to +/-max_lat_deg before projection.
	WorldPixel to_world(double lat, double lon, int zoom);

	// world pixel -> {lat, lon} in degrees; round-trips with to_world.
	std::pair<double, double> to_latlon(const WorldPixel& px, int zoom);

	// lat/lon -> tile index at zoom z.
	TileIndex to_tile(double lat, double lon, int zoom);

	// world pixel -> screen pixel, placing anchor at the window centre.
	ScreenPixel to_screen(const WorldPixel& px,
	const WorldPixel& anchor, int window_w, int window_h);

}
