#include "projection.hpp"

#include <algorithm>
#include <cmath>
#include <numbers>
#include <utility>

namespace projection {

	// World edge length in px at zoom level z: 2^z tiles of 256 px.
	double world_px(int zoom) {
		return tile_px * std::ldexp(1.0, zoom);
	}

	// Degrees -> radians, with the Mercator latitude clamp applied.
	double clamped_lat_rad(double lat_deg) {
		const double clamped = std::clamp(lat_deg, -max_lat_deg, max_lat_deg);
		return clamped * std::numbers::pi / 180.0;
	}

	// Web Mercator forward projection.
	WorldPixel to_world(double lat, double lon, int zoom) {
		const double size = world_px(zoom);
		const double rad = clamped_lat_rad(lat);
		const double y_frac = 0.5 -
		std::log(std::tan(std::numbers::pi / 4.0 + rad / 2.0)) /
		(2.0 * std::numbers::pi);
		WorldPixel out;
		out.x = (lon + 180.0) / 360.0 * size;
		out.y = y_frac * size;
		return out;
	}

	// Inverse projection: the Gauss gudermannian undoes the Mercator y.
	std::pair<double, double> to_latlon(const WorldPixel& px, int zoom) {
		const double size = world_px(zoom);
		const double u = std::numbers::pi * (1.0 - 2.0 * px.y / size);
		const double lat_rad = std::atan(std::sinh(u));
		const double lon_deg = px.x / size * 360.0 - 180.0;
		const double lat_deg = lat_rad * 180.0 / std::numbers::pi;
		return {lat_deg, lon_deg};
	}

	// Tile index: whole-tile floor of the world pixel, clamped to the map.
	TileIndex to_tile(double lat, double lon, int zoom) {
		const WorldPixel px = to_world(lat, lon, zoom);
		const int last = std::ldexp(1, zoom) - 1;
		TileIndex out;
		out.z = zoom;
		out.x = std::clamp(static_cast<int>(std::floor(px.x / tile_px)), 0, last);
		out.y = std::clamp(static_cast<int>(std::floor(px.y / tile_px)), 0, last);
		return out;
	}

	// World -> screen: the anchor world pixel sits at the window centre.
	ScreenPixel to_screen(const WorldPixel& px,
	const WorldPixel& anchor, int window_w, int window_h)
	{
		ScreenPixel out;
		out.x = px.x - anchor.x + window_w / 2.0;
		out.y = px.y - anchor.y + window_h / 2.0;
		return out;
	}

}
