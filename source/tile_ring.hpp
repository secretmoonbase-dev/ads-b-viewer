#pragma once

#include "projection.hpp"

#include <vector>

namespace tile_ring {

	// The tile ring covering the viewport (Glossary): window size in px, the
	// anchor at its centre, zoom z. Row-major, top-left first.
	//
	// Coverage uses pixel centres: a tile belongs to the viewport when the
	// centre of one of its pixels lies inside the window — the same grid the
	// renderer blits onto, so the ring is exactly what gets drawn. Indices are
	// clamped to the level bounds 0..2^z-1; the antimeridian never wraps
	// (written-down scope limit, settled with the tile policy).
	std::vector<projection::TileIndex> select(
	double anchor_lat, double anchor_lon, int zoom, int window_w, int window_h);

	// The fetch plan (): ring tiles not in 'have', in ring order.
	std::vector<projection::TileIndex> missing(
	const std::vector<projection::TileIndex>& ring,
	const std::vector<projection::TileIndex>& have);

}
