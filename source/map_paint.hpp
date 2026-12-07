#pragma once

#include "projection.hpp"
#include "tile_fetch.hpp"
#include "viewport.hpp"

#include <SDL2/SDL.h>

namespace map_paint {

	// The map base (Decision 0011): paint the whole canvas background, then
	// blit every ring tile from the fetcher's cache — never a fetch, never
	// a wait. A hole paints its nearest cached ancestor scaled up (tile_fill,
	// at most fill_max_up levels coarser); a hole with no cached ancestor
	// stays the background color. A cache file that cannot be read stays
	// background with the message on stderr - one bad tile never takes the
	// frame down.
	//
	// Split out of render_glue (Module Size Guards payment, Issue 06 named
	// it): render_glue is the Window shell and the draws, this is the world->tiles
	// painter. The palette stays render_glue's documented constants; the
	// map->screen pixel mapping (screen_of) stays render_glue's.

	// The documented tile_fill climb cap (Decision 0011); tile_fill takes
	// it as a call-site constant, never a hidden one.
	inline constexpr int fill_max_up = 3;

	// The anchor's world pixel: every map painter re-derives it from the
	// viewport instead of trusting a caller-held copy. render_glue's
	// screen_of uses this same derivation - one definition, no drift.
	projection::WorldPixel anchor_world(const viewport::State& v);

	void draw_tiles(SDL_Surface* canvas, const viewport::State& v,
	tile_fetch::Fetcher& fetcher);

}
