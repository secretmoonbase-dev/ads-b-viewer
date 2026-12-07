#pragma once

#include "plane_glyph.hpp"
#include "projection.hpp"
#include "track_store.hpp"
#include "viewport.hpp"

#include <optional>
#include <string>

namespace plane_pick {

	// The hit test behind tapping an aircraft (Issue 11, Decision 0015):
	// store and viewport in, tapped identity out. Pure - and the screen
	// position comes from the very formula every painter uses
	// (to_world/to_screen about the anchor), so the glyph the finger lands
	// on is the glyph that gets picked. No culling: an off-window plane
	// projects off-window and simply never comes near the tap.

	// The anchor's world pixel is the caller's map_paint::anchor_world(view)
	// handed across the seam: one definition for every painter, but
	// map_paint is SDL shell and unit tests never link SDL (spec's testing
	// decisions), so pick cannot call it itself.

	// A tap belongs to the nearest icon center within this radius: the
	// 20 px glyph plus finger slack (Decision 0015). Entries without a
	// position are nowhere on screen, so they can never be hit; equal
	// distances keep the lexicographically first identity (entries iterate
	// by identity).
	inline constexpr int hit_radius_px = plane_glyph::icon_px + 4;

	std::optional<std::string> pick(const track_store::Store& store,
	const viewport::State& view, projection::WorldPixel anchor, int x, int y);

}
