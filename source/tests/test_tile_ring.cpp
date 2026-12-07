#include "check.hpp"
#include "projection.hpp"
#include "tile_ring.hpp"

#include <vector>

namespace {

	using check::report;
	using Tile = projection::TileIndex;

	// The Plan 02 fixture home (independent source: the vault's recorded z12
	// home tile 986/1591 at world px 986.678 / 1591.288), and the fixture's
	// nine downloaded tiles 985..987 x 1590..1592.
	const double home_lat = 37.21;
	const double home_lon = -93.29;

	std::vector<Tile> home_ring_768(int zoom) {
		return tile_ring::select(home_lat, home_lon, zoom, 768, 768);
	}

}

int main() {
	// The tile ring covering the viewport (Glossary): a 768x768 window centred
	// on the home anchor at z12 spans tile coords 985.178..988.178 x
	// 1589.788..1592.788 — columns 985..988, rows 1589..1592, sixteen tiles
	// row-major from the top-left. (Half-window 384 px = 1.5 tiles.)
	{
		const std::vector<Tile> want = {
			{12, 985, 1589}, {12, 986, 1589}, {12, 987, 1589}, {12, 988, 1589},
			{12, 985, 1590}, {12, 986, 1590}, {12, 987, 1590}, {12, 988, 1590},
			{12, 985, 1591}, {12, 986, 1591}, {12, 987, 1591}, {12, 988, 1591},
			{12, 985, 1592}, {12, 986, 1592}, {12, 987, 1592}, {12, 988, 1592},
		};
		report(home_ring_768(12) == want, "z12 home fixture: 16 tiles, row-major, top-left first");
	}

	// The fetch plan (story 13): ring tiles the cache already holds are not
	// fetched; the rest are listed in ring order. Holding the nine fixture
	// tiles, seven stay missing: the y=1589 row and the x=988 column.
	{
		std::vector<Tile> have;
		for (int y = 1590; y <= 1592; ++y) {
			for (int x = 985; x <= 987; ++x) {
				have.push_back({12, x, y});
			}
		}
		const std::vector<Tile> want = {
			{12, 985, 1589}, {12, 986, 1589}, {12, 987, 1589}, {12, 988, 1589},
			{12, 988, 1590}, {12, 988, 1591}, {12, 988, 1592},
		};
		report(tile_ring::missing(home_ring_768(12), have) == want,
		"fetch plan: cached tiles skipped, the rest in ring order");
	}

	// Ring covers the viewport at every clamped zoom level (story 6): checked
	// through the projection round-trip — the ring starts at the top-left
	// pixel's tile, ends at the bottom-right pixel's tile, is contiguous and
	// gapless, and adds no margin beyond them.
	{
		bool ok = true;
		for (int z = 10; z <= 16 && ok; ++z) {
			const std::vector<Tile> ring = home_ring_768(z);
			const projection::WorldPixel centre = projection::to_world(home_lat, home_lon, z);
			const auto tl = projection::to_latlon({centre.x - 384.0, centre.y - 384.0}, z);
			const auto br = projection::to_latlon({centre.x + 383.0, centre.y + 383.0}, z);
			const Tile first = projection::to_tile(tl.first, tl.second, z);
			const Tile last = projection::to_tile(br.first, br.second, z);
			const std::size_t span = (static_cast<std::size_t>(last.x - first.x) + 1) *
			(static_cast<std::size_t>(last.y - first.y) + 1);
			ok = ring.size() == span && ring.front() == first && ring.back() == last;
			report(ok, "ring covers the viewport at every clamped zoom level");
		}
	}

	// A non-square window gets the same treatment (the dev default is 1280x800).
	{
		const std::vector<Tile> ring = tile_ring::select(home_lat, home_lon, 12, 1280, 800);
		const projection::WorldPixel centre = projection::to_world(home_lat, home_lon, 12);
		const auto tl = projection::to_latlon({centre.x - 640.0, centre.y - 400.0}, 12);
		const auto br = projection::to_latlon({centre.x + 639.0, centre.y + 399.0}, 12);
		const Tile first = projection::to_tile(tl.first, tl.second, 12);
		const Tile last = projection::to_tile(br.first, br.second, 12);
		report(ring.front() == first && ring.back() == last &&
		ring.size() == (static_cast<std::size_t>(last.x - first.x) + 1) *
		(static_cast<std::size_t>(last.y - first.y) + 1),
		"ring covers a 1280x800 viewport exactly");
	}

	// Tile indices are clamped to the z bounds, not wrapped: at z10 the home
	// viewport reaches west to tile 245, well inside 0..1023. (Antimeridian
	// wrap is out of scope — written down in tile_ring.hpp.)
	{
		const std::vector<Tile> ring = home_ring_768(10);
		bool in_bounds = true;
		for (const Tile& t : ring) {
			in_bounds = in_bounds && t.x >= 0 && t.x <= (1 << 10) - 1 &&
			t.y >= 0 && t.y <= (1 << 10) - 1;
		}
		report(in_bounds && ring.front().x == 245, "z10 ring: tiles stay inside the level bounds");
	}

	return check::summary("test_tile_ring");
}
