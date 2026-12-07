// test_plane_glyph.cpp - the aircraft icon seam (story 15): one airplane
// silhouette outline, rotated to heading. The glyph lives in icon-box local
// coordinates; placing it on the window is render_glue's job.
// Run from the project root (make test).
#include "check.hpp"
#include "plane_glyph.hpp"

#include <cmath>
#include <vector>

namespace {

	using check::report;

	constexpr double eps = 1e-6;

	bool near_pt(const plane_glyph::Point& got, double x, double y) {
		return std::abs(got.x - x) <= eps && std::abs(got.y - y) <= eps;
	}

	// Worked example, independent of the implementation: the canonical
	// silhouette in the 20 px icon box (origin top-left, y down), nose up,
	// listed clockwise from the nose. Symmetric about x = 10.
	const std::vector<plane_glyph::Point> canonical_20 = {
		{10.0, 0.8}, {11.2, 7.2}, {19.2, 10.0}, {19.2, 11.6},
		{11.2, 12.4}, {11.2, 14.8}, {14.4, 16.8}, {14.4, 18.0},
		{10.0, 19.2}, {5.6, 18.0}, {5.6, 16.8}, {8.8, 14.8},
		{8.8, 12.4}, {0.8, 11.6}, {0.8, 10.0}, {8.8, 7.2},
	};

}

int main() {
	// Canonical heading 0: the nose points north (up on a north-up map).
	const auto nose_up = plane_glyph::outline(20, 0.0);
	bool exact = nose_up.size() == canonical_20.size();
	for (std::size_t i = 0; exact && i < canonical_20.size(); ++i) {
		exact = near_pt(nose_up[i], canonical_20[i].x, canonical_20[i].y);
	}
	report(exact, "heading 0 is the worked 16-vertex 20 px silhouette");

	// The silhouette is symmetric about the icon's vertical centerline:
	// mirrored vertex pairs sum to the box width and share their y.
	bool symmetric = nose_up.size() == 16;
	for (int i = 1; symmetric && i <= 7; ++i) {
		const auto& right = nose_up[i];
		const auto& left = nose_up[16 - i];
		symmetric = std::abs(right.x + left.x - 20.0) <= eps &&
		std::abs(right.y - left.y) <= eps;
	}
	report(symmetric, "glyph is mirror-symmetric");

	// Heading is compass: 90 = east = the nose at the box's right mid-edge.
	// Worked: nose (10, 0.8) about center (10, 10) -> (19.2, 10).
	const auto east = plane_glyph::outline(20, 90.0);
	report(east.size() == 16 && near_pt(east[0], 19.2, 10.0),
	"heading 90 points the nose east");
	// 180 = south (nose at the bottom mid-edge), 270 = west (left mid-edge).
	const auto south = plane_glyph::outline(20, 180.0);
	report(south.size() == 16 && near_pt(south[0], 10.0, 19.2),
	"heading 180 points the nose south");
	const auto west = plane_glyph::outline(20, 270.0);
	report(west.size() == 16 && near_pt(west[0], 0.8, 10.0),
	"heading 270 points the nose west");

	// 45° Northeast, worked by hand: nose offset (0, -9.2) rotated 45° ->
	// (10 + 9.2*sin45, 10 - 9.2*cos45) = (16.505382, 3.494618).
	const auto northeast = plane_glyph::outline(20, 45.0);
	report(northeast.size() == 16 &&
	near_pt(northeast[0], 16.505382, 3.494618), "heading 45 points the nose northeast");

	// A whole turn lands where it started.
	const auto full = plane_glyph::outline(20, 360.0);
	bool same_as_zero = full.size() == 16;
	for (std::size_t i = 0; same_as_zero && i < 16; ++i) {
		same_as_zero = near_pt(full[i], canonical_20[i].x, canonical_20[i].y);
	}
	report(same_as_zero, "heading 360 is heading 0");

	// Scaling: the glyph is defined in icon-box fractions, so 40 px is
	// exactly twice the 20 px outline at the same heading.
	const auto big = plane_glyph::outline(40, 0.0);
	bool doubled = big.size() == 16;
	for (std::size_t i = 0; doubled && i < 16; ++i) {
		doubled = near_pt(big[i], canonical_20[i].x * 2.0, canonical_20[i].y * 2.0);
	}
	report(doubled, "size 40 is exactly size 20 doubled");

	// The documented icon size the renderer and the label box both use.
	report(plane_glyph::icon_px == 20, "default icon size is 20 px");

	return check::summary("test_plane_glyph");
}
