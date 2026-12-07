#pragma once

#include <vector>

namespace plane_glyph {

	// The aircraft icon (story 15): one airplane silhouette as a closed
	// polygon outline, rotated to its heading. Pure geometry — the renderer
	// fills and strokes it; nothing here knows about windows or SDL.

	struct Point {
		double x = 0.0;
		double y = 0.0;
	};

	// The icon box edge the renderer and the label placement both use, px.
	inline constexpr int icon_px = 20;

	// Outline vertices, clockwise, closed by edge wrap (first follows last),
	// in icon-box local coordinates: (0,0) is the box's top-left, y grows
	// down the screen. Heading is compass — degrees clockwise from north,
	// 0 = nose up on the north-up map, 90 = nose east. Rotation is about the
	// box center (size/2, size/2). Fractional sizes are fine; the outline
	// scales exactly with size_px.
	std::vector<Point> outline(int size_px, double heading_deg);

}
