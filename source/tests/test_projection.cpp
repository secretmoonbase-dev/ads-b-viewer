#include "check.hpp"
#include "projection.hpp"

#include <cmath>
#include <utility>

using namespace projection;

namespace {

	using check::report;

	bool near(double a, double b, double tol) {
		return std::fabs(a - b) <= tol;
	}

	bool near_px(const auto& a, const auto& b, double tol) {
		return near(a.x, b.x, tol) && near(a.y, b.y, tol);
	}

}

int main() {
	// Spec anchor: lon 0 lat 0 at zoom 5 is (4096, 4096).
	const WorldPixel origin5 = projection::to_world(0.0, 0.0, 5);
	report(near_px(origin5, WorldPixel{4096.0, 4096.0}, 1e-9),
	"lon0 lat0 at zoom 5 -> 4096,4096");

	// Inverse round-trips within 1e-6 px (and degrees) over samples.
	const double pts[][2] = {
		{0.0, 0.0}, {51.472, -0.009}, {-33.86, 151.21},
		{64.98, -23.52}, {33.86, -118.35}, {-60.0, 90.0},
	};
	const int zooms[] = {0, 3, 10, 19};
	for (const double& pt : {0.0, 1.0, 2.0, 3.0, 4.0, 5.0}) {
		const int i = static_cast<int>(pt);
		for (int z : zooms) {
			const WorldPixel px = projection::to_world(
			pts[i][0], pts[i][1], z);
			const auto [lat, lon] = projection::to_latlon(px, z);
			const WorldPixel again = projection::to_world(lat, lon, z);
			report(near_px(px, again, 1e-6), "pixel round-trip");
			report(near(lat, pts[i][0], 1e-9) &&
			near(lon, pts[i][1], 1e-9), "degree round-trip");
		}
	}

	// Latitude clamp: poles project onto the 85.0511 degree lines.
	report(near_px(projection::to_world(90.0, 0.0, 5),
	projection::to_world(85.0511, 0.0, 5), 0.0),
	"lat 90 clamps to the north line");
	report(near_px(projection::to_world(-100.0, 0.0, 5),
	projection::to_world(-85.0511, 0.0, 5), 0.0),
	"lat -100 clamps to the south line");

	// Tile indices: lon0 lat0 is the centre. At zoom 3 that is tile 4/4;
	// the 8/8 tile of the ratified example lands one level deeper.
	const TileIndex mid3 = projection::to_tile(0.0, 0.0, 3);
	report(mid3.z == 3 && mid3.x == 4 && mid3.y == 4,
	"lon0 lat0 at zoom 3 -> tile 3/4/4");
	const TileIndex mid4 = projection::to_tile(0.0, 0.0, 4);
	report(mid4.z == 4 && mid4.x == 8 && mid4.y == 8,
	"lon0 lat0 at zoom 4 -> tile 4/8/8");

	// A non-centre point: tile floor matches the world pixel floor.
	const WorldPixel la = projection::to_world(33.86, -118.35, 10);
	const TileIndex la_tile = projection::to_tile(33.86, -118.35, 10);
	report(la_tile.x == static_cast<int>(std::floor(la.x / 256.0)) &&
	la_tile.y == static_cast<int>(std::floor(la.y / 256.0)),
	"tile is the 256 px floor of the world pixel");

	// Screen: anchor sits at the window centre, offsets are rigid.
	const WorldPixel anchor{1000.0, 1000.0};
	const ScreenPixel centre = projection::to_screen(anchor,
	anchor, 800, 600);
	report(near_px(centre, ScreenPixel{400.0, 300.0}, 1e-9),
	"anchor lands at the window centre");
	WorldPixel east{anchor.x + 100.0, anchor.y};
	const ScreenPixel east_screen = projection::to_screen(east,
	anchor, 800, 600);
	report(near_px(east_screen, ScreenPixel{500.0, 300.0}, 1e-9),
	"100 px east in world is 100 px east on screen");

	return check::summary("test_projection");
}
