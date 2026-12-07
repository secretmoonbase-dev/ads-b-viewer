#pragma once

#include <utility>

namespace viewport {

	// North-up viewport state (Glossary): the anchor lat/lon at the window
	// centre and the integer zoom level, with the clamp bounds copied from
	// viewer_config. Window size rides along for the renderers that cull by
	// it; pan and zoom never touch it — anchor + zoom are viewport state,
	// never map state (story 8, the 0006 orthogonality check).
	struct State {
		double anchor_lat = 0.0;
		double anchor_lon = 0.0;
		int zoom = 0;
		int zoom_min = 0;
		int zoom_max = 0;
		int window_w = 0;
		int window_h = 0;
	};

	// Drag pan (story 7): the map content follows the cursor, so dragging the
	// window (dx, dy) px moves the anchor (dx, dy) px the other way in world
	// space at the current zoom.
	void pan_by_pixels(State& v, double dx_px, double dy_px);

	// Wheel zoom (stories 5, 6): steps of one level or an explicit
	// level, clamped to zoom_min..zoom_max; the anchor stays where it is.
	void zoom_by_steps(State& v, int steps);
	void zoom_to(State& v, int zoom);

	// Pinch zoom anchored at the fingertips (Decision 0013): steps the zoom
	// like zoom_by_steps — same clamp, same whole levels — but the map point
	// under the focus pixel (window px) stays under it: the view recentres
	// toward the focus as it scales. A focus at the window centre is exactly
	// zoom_by_steps, so the wheel contract above is untouched.
	void zoom_about(State& v, int steps, double focus_x_px, double focus_y_px);

	// Drag-recenter (story 9): on release the viewport announces {lat, lon} —
	// the anchor the config writer persists as the new home.
	std::pair<double, double> commit_recenter(const State& v);

	// Display-only culling (story 30): a position is in view when its screen
	// pixel lands in the half-open window [0, window_w) x [0, window_h).
	// Recording never consults this — off-screen aircraft keep recording;
	// only the render pass asks.
	bool in_viewport(const State& v, double lat, double lon);

}
