// test_plane_pick.cpp - the tapped-aircraft hit test (Issue 11, Decision
// 0015): nearest icon center within 24 px, position-less entries unhittable,
// ties break lexicographically. The anchor handed to pick is the test's own
// to_world of the viewport's anchor - the same single derivation the app
// passes in through map_paint::anchor_world (SDL shell, so not linked here).
#include "check.hpp"
#include "ingest.hpp"
#include "plane_pick.hpp"
#include "projection.hpp"
#include "track_store.hpp"
#include "viewport.hpp"

using check::report;

namespace {

	viewport::State make_view() {
		return viewport::State{.anchor_lat = 37.5, .anchor_lon = -93.0,
		.zoom = 12, .zoom_min = 10, .zoom_max = 16, .window_w = 1000,
		.window_h = 800};
	}

	ingest::Aircraft positioned(double lat, double lon) {
		ingest::Aircraft a;
		a.lat = lat;
		a.lon = lon;
		return a;
	}

	// The lat/lon that projects to screen pixel (sx, sy) for make_view with
	// the given anchor: the exact inverse of the painter's formula.
	std::pair<double, double> at_screen(const projection::WorldPixel& anchor,
	int zoom, double sx, double sy)
	{
		return projection::to_latlon(projection::WorldPixel{
		anchor.x + (sx - 500.0), anchor.y + (sy - 400.0)}, zoom);
	}

}

int main() {
	const viewport::State view = make_view();
	const projection::WorldPixel anchor =
	projection::to_world(view.anchor_lat, view.anchor_lon, view.zoom);

	// The anchor's own position projects to the window centre: tapping
	// there hits it; 24 px away is the documented edge of the radius.
	track_store::Store store(60);
	store.restore("AAA", positioned(view.anchor_lat, view.anchor_lon), {}, 0.0);
	const auto centre = plane_pick::pick(store, view, anchor, 500, 400);
	report(centre && *centre == "AAA", "a tap on the glyph picks it");
	report(plane_pick::pick(store, view, anchor, 524, 400).has_value(),
	"the radius edge (24 px) still hits");
	report(!plane_pick::pick(store, view, anchor, 525, 400).has_value(),
	"one px past the radius (25 px) hits nothing");

	// Nearest center wins between overlapping glyphs.
	const auto [lat_b, lon_b] = at_screen(anchor, view.zoom, 508.0, 406.0);
	store.restore("BBB", positioned(lat_b, lon_b), {}, 0.0); // ~10 px off centre
	const auto nearer_a = plane_pick::pick(store, view, anchor, 504, 403);
	report(nearer_a && *nearer_a == "AAA", "the nearer center wins");
	const auto nearer_b = plane_pick::pick(store, view, anchor, 507, 405);
	report(nearer_b && *nearer_b == "BBB", "a tap nearer the other glyph switches");

	// Equal distance: the lexicographically first identity wins.
	track_store::Store twin(60);
	twin.restore("TIE_B", positioned(view.anchor_lat, view.anchor_lon), {}, 0.0);
	twin.restore("TIE_A", positioned(view.anchor_lat, view.anchor_lon), {}, 0.0);
	const auto tie = plane_pick::pick(twin, view, anchor, 500, 400);
	report(tie && *tie == "TIE_A", "an exact tie breaks lexicographically");

	// No position: nowhere on screen, unhittable even dead centre.
	track_store::Store blind(60);
	blind.restore("NOP", ingest::Aircraft{}, {}, 0.0);
	report(!plane_pick::pick(blind, view, anchor, 500, 400).has_value(),
	"a position-less entry is never hit");

	// Off-window stays unhittable: stored, projected away, no culling needed.
	const auto [far_lat, far_lon] = at_screen(anchor, view.zoom, 1500.0, 400.0);
	store.restore("FAR", positioned(far_lat, far_lon), {}, 0.0);
	report(plane_pick::pick(store, view, anchor, 500, 400) &&
	*plane_pick::pick(store, view, anchor, 500, 400) == "AAA",
	"an off-window plane does not steal a distant tap");

	return check::summary("plane_pick");
}
