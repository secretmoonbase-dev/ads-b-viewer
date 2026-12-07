#include "viewport.hpp"

#include "projection.hpp"

#include <algorithm>
#include <cmath>
#include <utility>

namespace viewport {

	void pan_by_pixels(State& v, double dx_px, double dy_px) {
		const projection::WorldPixel anchor =
		projection::to_world(v.anchor_lat, v.anchor_lon, v.zoom);
		const std::pair<double, double> moved = projection::to_latlon(
		{anchor.x - dx_px, anchor.y - dy_px}, v.zoom);
		v.anchor_lat = moved.first;
		v.anchor_lon = moved.second;
	}

	void zoom_to(State& v, int zoom) {
		v.zoom = std::clamp(zoom, v.zoom_min, v.zoom_max);
	}

	void zoom_by_steps(State& v, int steps) {
		zoom_to(v, v.zoom + steps);
	}

	void zoom_about(State& v, int steps, double focus_x_px, double focus_y_px) {
		const int target = std::clamp(v.zoom + steps, v.zoom_min, v.zoom_max);
		if (target == v.zoom) {
			return; // clamped: no level changes, so no point needs to move
		}
		// projection's contract: a point's screen offset from the window
		// centre equals its world-pixel offset from the anchor, and world
		// pixels scale by 2^steps per level. The focus point sits at
		// anchor + focus_offset in old-zoom world pixels; at the new zoom it
		// is scale * (anchor + focus_offset), and it must keep the same
		// screen offset — so the anchor becomes scale * (anchor + offset)
		// - offset. Focus at the centre (offset 0) leaves the anchor at the
		// same lat/lon, exactly zoom_by_steps.
		const projection::WorldPixel anchor =
		projection::to_world(v.anchor_lat, v.anchor_lon, v.zoom);
		const double scale = std::pow(2.0, static_cast<double>(target - v.zoom));
		const double focus_dx = focus_x_px - static_cast<double>(v.window_w) / 2.0;
		const double focus_dy = focus_y_px - static_cast<double>(v.window_h) / 2.0;
		const std::pair<double, double> moved = projection::to_latlon(
		{scale * (anchor.x + focus_dx) - focus_dx,
		scale * (anchor.y + focus_dy) - focus_dy}, target);
		v.anchor_lat = moved.first;
		v.anchor_lon = moved.second;
		v.zoom = target;
	}

	std::pair<double, double> commit_recenter(const State& v) {
		return {v.anchor_lat, v.anchor_lon};
	}

	bool in_viewport(const State& v, double lat, double lon) {
		const projection::WorldPixel anchor =
		projection::to_world(v.anchor_lat, v.anchor_lon, v.zoom);
		const projection::ScreenPixel px = projection::to_screen(
		projection::to_world(lat, lon, v.zoom), anchor, v.window_w, v.window_h);
		return px.x >= 0.0 && px.x < v.window_w &&
		px.y >= 0.0 && px.y < v.window_h;
	}

}
