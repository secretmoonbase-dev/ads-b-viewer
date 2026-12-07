#include "check.hpp"
#include "projection.hpp"
#include "viewport.hpp"

#include <cmath>
#include <utility>

namespace {

	using check::report;

	// Plan 02 fixture home; the config defaults ratified in 0006.
	const double home_lat = 37.21;
	const double home_lon = -93.29;

	viewport::State home_view() {
		viewport::State v;
		v.anchor_lat = home_lat;
		v.anchor_lon = home_lon;
		v.zoom = 12;
		v.zoom_min = 10;
		v.zoom_max = 16;
		v.window_w = 768;
		v.window_h = 768;
		return v;
	}

	// Longitude is linear in world x: at zoom z one tile (256 px) spans
	// 360/2^z degrees — an independent fact the pan tests assert against.
	double lon_per_tile(int zoom) {
		return 360.0 / static_cast<double>(1 << zoom);
	}

	// A point a known number of screen px from the anchor, built through
	// projection's proven round-trip (test_projection's 1e-9 prior art), so
	// in_viewport is asked about an exact offset, never a hand-typed lat/lon.
	std::pair<double, double> offset_point(const viewport::State& v,
	double dx_px, double dy_px)
	{
		const auto anchor = projection::to_world(v.anchor_lat, v.anchor_lon, v.zoom);
		return projection::to_latlon(
		projection::WorldPixel{anchor.x + dx_px, anchor.y + dy_px}, v.zoom);
	}

}

int main() {
	// Drag-pan (story 7): the map content follows the cursor, so dragging one
	// tile-width east moves the home anchor exactly one tile west in longitude
	// and leaves the latitude untouched (world y unchanged).
	{
		viewport::State v = home_view();
		viewport::pan_by_pixels(v, 256.0, 0.0);
		report(std::fabs(v.anchor_lon - (home_lon - lon_per_tile(12))) < 1e-9,
		"dragging east pans the anchor west by the drag distance");
		// The projection round-trip in pan carries Mercator-transcendent rounding
		// (test_projection's 1e-9 tolerance is the prior art); the *state* fact is
		// that latitude never changed by more than that.
		report(std::fabs(v.anchor_lat - home_lat) < 1e-9,
		"a horizontal drag leaves latitude alone");
	}

	// Vertical pan follows the same rule: dragging south (screen down) lifts
	// the anchor north — world y decreases — and the anchor round-trips.
	{
		viewport::State v = home_view();
		viewport::pan_by_pixels(v, 0.0, 128.0);
		report(v.anchor_lat > home_lat, "dragging the map south moves the anchor north");
		viewport::pan_by_pixels(v, 0.0, -128.0);
		report(std::fabs(v.anchor_lat - home_lat) < 1e-9 &&
		std::fabs(v.anchor_lon - home_lon) < 1e-9,
		"a pan and its reverse restore the anchor");
	}

	// Zoom clamps to the config bounds (story 6): no zoom can break the tile
	// ring or the projection, from either direction, and zoom leaves the
	// anchor where it is.
	{
		viewport::State v = home_view();
		viewport::zoom_by_steps(v, 4);
		report(v.zoom == 16, "zoom clamps at zoom_max");
		viewport::zoom_by_steps(v, 1);
		report(v.zoom == 16, "zoom stays pinned at zoom_max");
		viewport::zoom_by_steps(v, -10);
		report(v.zoom == 10, "zoom clamps at zoom_min");
		viewport::zoom_by_steps(v, -1);
		report(v.zoom == 10, "zoom stays pinned at zoom_min");
		report(v.anchor_lat == home_lat && v.anchor_lon == home_lon,
		"zooming keeps the anchor — zoom is viewport state, not map state");
	}

	// Pinch zoom anchored at the fingertips (Decision 0013): zoom_about
	// steps the zoom but keeps the world point under a screen focus pixel
	// exactly there. The pin point is built as an exact 200x150 px offset
	// of the centre at z12 (768x768 window -> focus pixel (584, 534)).
	{
		viewport::State v = home_view();
		const auto pin = offset_point(v, 200.0, 150.0);
		viewport::zoom_about(v, 1, 584.0, 534.0);
		report(v.zoom == 13, "zoom_about steps the zoom");
		const auto anchor13 = projection::to_world(v.anchor_lat, v.anchor_lon, 13);
		const auto pin13 = projection::to_world(pin.first, pin.second, 13);
		report(std::fabs(pin13.x - anchor13.x - 200.0) < 1e-6 &&
		std::fabs(pin13.y - anchor13.y - 150.0) < 1e-6,
		"the map point under the focus is still 200x150 px off-centre at z13");
		viewport::zoom_about(v, -1, 584.0, 534.0);
		report(std::fabs(v.anchor_lat - home_lat) < 1e-9 &&
		std::fabs(v.anchor_lon - home_lon) < 1e-9,
		"zoom-in and zoom-out about the same focus round-trip the anchor");
	}

	// The wheel keeps its centre anchor: zoom_about at the window centre
	// is zoom_by_steps, and a clamped zoom_about never moves the anchor.
	{
		viewport::State v = home_view();
		viewport::zoom_about(v, 2, 384.0, 384.0);
		report(v.zoom == 14 && std::fabs(v.anchor_lat - home_lat) < 1e-9 &&
		std::fabs(v.anchor_lon - home_lon) < 1e-9,
		"zoom_about about the centre keeps the anchor where zoom_by_steps does");
		viewport::zoom_to(v, 16);
		viewport::zoom_about(v, 1, 500.0, 300.0);
		report(v.zoom == 16 && std::fabs(v.anchor_lat - home_lat) < 1e-9,
		"zoom_about clamps at zoom_max and leaves the anchor alone");
	}

	// The controls accumulator steps one level at a time: two one-step
	// zooms about a focus equal one two-step zoom about the same focus.
	{
		viewport::State a = home_view(), b = home_view();
		viewport::zoom_about(a, 1, 584.0, 534.0);
		viewport::zoom_about(a, 1, 584.0, 534.0);
		viewport::zoom_about(b, 2, 584.0, 534.0);
		report(a.zoom == 14 && b.zoom == 14 &&
		std::fabs(a.anchor_lat - b.anchor_lat) < 1e-9 &&
		std::fabs(a.anchor_lon - b.anchor_lon) < 1e-9,
		"one-step zooms about a focus compose into a multi-step zoom");
	}

	// Zoom changes the ground distance a drag covers: the same 256 px drag at
	// z13 pans half a z12 tile.
	{
		viewport::State v = home_view();
		viewport::zoom_to(v, 13);
		report(v.zoom == 13, "zoom_to lands inside the bounds");
		viewport::pan_by_pixels(v, 256.0, 0.0);
		report(std::fabs(v.anchor_lon - (home_lon - lon_per_tile(13))) < 1e-9,
		"the same drag pans half as many degrees at z13");
	}

	// Drag-recenter (story 9): on release the viewport announces the anchor
	// the config writer must persist — the new home.
	{
		viewport::State v = home_view();
		viewport::pan_by_pixels(v, -300.0, 200.0);
		const std::pair<double, double> home = viewport::commit_recenter(v);
		report(home.first == v.anchor_lat && home.second == v.anchor_lon,
		"recenter announces the current anchor to the config writer");
	}

	// Display-only culling (story 30): a lat/lon is inside the viewport when
	// its screen pixel lands in the half-open window [0, w) x [0, h). Test
	// points are built as exact screen-pixel offsets of the anchor through
	// projection's proven round-trip; the home view is 768x768, so the anchor
	// sits at screen (384, 384).
	{
		viewport::State v = home_view();
		report(viewport::in_viewport(v, home_lat, home_lon), "the anchor is in view");
		// 384 px east of the anchor lands exactly on the right window edge -
		// half-open means out. 383 px is still inside.
		report(!viewport::in_viewport(v, offset_point(v, 384.0, 0.0).first,
		offset_point(v, 384.0, 0.0).second), "the right window edge is out of view");
		report(viewport::in_viewport(v, offset_point(v, 383.0, 0.0).first,
		offset_point(v, 383.0, 0.0).second), "one pixel left of the edge is in view");
		// Same on the bottom edge and the negative edges.
		report(!viewport::in_viewport(v, offset_point(v, 0.0, 384.0).first,
		offset_point(v, 0.0, 384.0).second), "the bottom window edge is out of view");
		report(viewport::in_viewport(v, offset_point(v, -384.0, 0.0).first,
		offset_point(v, -384.0, 0.0).second), "the left window edge (x=0) is in view");
		report(!viewport::in_viewport(v, offset_point(v, -385.0, 0.0).first,
		offset_point(v, -385.0, 0.0).second), "one pixel past the left edge is out");
		// Culling is viewport state, not world state: panning carries the
		// window along, so a fixed lat/lon enters view as the anchor moves.
		const auto far_east = offset_point(v, 500.0, 0.0);
		report(!viewport::in_viewport(v, far_east.first, far_east.second),
		"500 px east of the anchor is out of view");
		viewport::pan_by_pixels(v, -500.0, 0.0); // drags west: the anchor pans 500 px east
		report(viewport::in_viewport(v, far_east.first, far_east.second),
		"panning the anchor east brings the same lat/lon into view");
		// Zoom culls too: the same point goes off-screen at higher zoom
		// (its screen offset doubles per level) and back on at lower zoom.
		viewport::State z = home_view();
		const auto near_east = offset_point(z, 300.0, 0.0);
		report(viewport::in_viewport(z, near_east.first, near_east.second),
		"300 px east is in view at z12");
		viewport::zoom_to(z, 13);
		report(!viewport::in_viewport(z, near_east.first, near_east.second),
		"the same point is 600 px east at z13: out of view");
		viewport::zoom_to(z, 11);
		report(viewport::in_viewport(z, near_east.first, near_east.second),
		"and 150 px east at z11: back in view");
	}

	// Zoom is viewport state (story 8): every pan stays inside the window
	// contract — pan and zoom mutate anchor and zoom only, never window size.
	{
		viewport::State v = home_view();
		viewport::pan_by_pixels(v, 517.0, -431.0);
		viewport::zoom_by_steps(v, 2);
		report(v.window_w == 768 && v.window_h == 768 && v.zoom == 14 &&
		v.zoom_min == 10 && v.zoom_max == 16,
		"pan and zoom touch only anchor and zoom level");
	}

	return check::summary("test_viewport");
}
