#include "check.hpp"
#include "tile_fill.hpp"

#include <optional>
#include <set>

namespace {

	using check::report;
	using projection::TileIndex;

	// Worked example: parent z3 (3,3,1). Its z4 children are x in {6,7},
	// y in {2,3}; each covers a 128px square of the parent at
	// ((x - 6) * 128, (y - 2) * 128). These expectations are worked out by
	// hand from the z/x/y quadtree, not recomputed the way the code does.
	const TileIndex parent{3, 3, 1};
	const std::set<TileIndex> have_parent{parent};

	bool fills(const std::optional<tile_fill::Fill>& fill, const TileIndex& ancestor,
	int src_x, int src_y, int src_side)
	{
		return fill && fill->ancestor == ancestor && fill->src_x == src_x &&
		fill->src_y == src_y && fill->src_side == src_side;
	}

}

int main() {
	// Each quadrant of a cached parent fills its child.
	report(fills(tile_fill::nearest_fill({4, 6, 2}, have_parent, 1), parent, 0, 0, 128),
	"parent top-left quadrant fills child");
	report(fills(tile_fill::nearest_fill({4, 7, 2}, have_parent, 1), parent, 128, 0, 128),
	"parent top-right quadrant fills child");
	report(fills(tile_fill::nearest_fill({4, 6, 3}, have_parent, 1), parent, 0, 128, 128),
	"parent bottom-left quadrant fills child");
	report(fills(tile_fill::nearest_fill({4, 7, 3}, have_parent, 1), parent, 128, 128, 128),
	"parent bottom-right quadrant fills child");

	// A cached grandparent fills too: child (4,6,2) sits at offset (2,2) of
	// grandparent (2,1,0)'s 4x4 child block, so a 64px square at (128,128).
	const std::set<TileIndex> have_grand{{2, 1, 0}};
	report(fills(tile_fill::nearest_fill({4, 6, 2}, have_grand, 2), {2, 1, 0},
	128, 128, 64), "grandparent fills grandchild");
	report(!tile_fill::nearest_fill({4, 6, 2}, have_grand, 1),
	"a two-level ancestor misses when the cap is one");

	// The ratified cap (3 levels, Decision 0011) fills positively, not just
	// negatively: (4,6,2)'s z1 ancestor is (1,0,0), whose 8x8 z4 block puts
	// the hole at child (6,2) — a 256>>3 = 32px square at (6*32, 2*32).
	const std::set<TileIndex> have_great{{1, 0, 0}};
	report(fills(tile_fill::nearest_fill({4, 6, 2}, have_great, 3), {1, 0, 0},
	192, 64, 32), "three levels up fills at the cap");
	report(!tile_fill::nearest_fill({4, 6, 2}, have_great, 2),
	"the third level up is past a two-level cap");

	// Nearest ancestor wins when several are cached.
	const std::set<TileIndex> have_both{{3, 3, 1}, {2, 1, 0}};
	report(fills(tile_fill::nearest_fill({4, 7, 3}, have_both, 2), {3, 3, 1},
	128, 128, 128), "nearest cached ancestor chosen");

	// Nothing cached on the path up: no fill. (4,0,0)'s ancestors are
	// (3,0,0), (2,0,0), (1,0,0) — none of them the cached parent.
	report(!tile_fill::nearest_fill({4, 0, 0}, {parent}, 3), "no ancestor on the path, no fill");

	// max_up bounds how coarse an ancestor may serve: (1,1,1) is not an
	// ancestor of (4,6,2) at all (6 >> 3 == 0), and levels past zoom 0 do
	// not exist.
	report(!tile_fill::nearest_fill({4, 6, 2}, {{1, 1, 1}}, 3),
	"max_up caps the climb");
	report(!tile_fill::nearest_fill({0, 0, 0}, {{1, 1, 1}}, 3), "zoom 0 has no ancestors");

	return check::summary("test_tile_fill");
}
