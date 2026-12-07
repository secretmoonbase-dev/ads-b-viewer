// map_paint.cpp - the tile painter (see map_paint.hpp for the contract).
// Extracted verbatim from render_glue.cpp's draw_tiles (guard payment,
// Issue 06): same blit logic, only the module name in the stderr messages
// changed. No SDL window knowledge here - a canvas surface is enough.
#include "map_paint.hpp"

#include "render_glue.hpp" // the documented palette (background_rgb)
#include "tile_fill.hpp"
#include "tile_ring.hpp"

#include <SDL2/SDL_image.h>
#include <cmath>
#include <cstdio>
#include <optional>
#include <vector>

namespace map_paint {

	projection::WorldPixel anchor_world(const viewport::State& v) {
		return projection::to_world(v.anchor_lat, v.anchor_lon, v.zoom);
	}

	void draw_tiles(SDL_Surface* canvas, const viewport::State& v,
	tile_fetch::Fetcher& fetcher) {
		SDL_FillRect(canvas, nullptr, SDL_MapRGBA(canvas->format,
		render_glue::background_rgb.r, render_glue::background_rgb.g,
		render_glue::background_rgb.b, 255));
		const projection::WorldPixel anchor = anchor_world(v);
		const std::vector<projection::TileIndex> ring = tile_ring::select(
		v.anchor_lat, v.anchor_lon, v.zoom, v.window_w, v.window_h);
		for (const projection::TileIndex& tile : ring) {
			// Cache hit paints exact; a hole paints its nearest cached
			// ancestor's matching source square scaled up. No ancestor:
			// the background already stands - the documented hole (0011).
			const bool exact = fetcher.have().contains(tile);
			const std::optional<tile_fill::Fill> fill = exact
			? std::nullopt
			: tile_fill::nearest_fill(tile, fetcher.have(), fill_max_up);
			if (!exact && !fill) {
				continue;
			}
			const projection::TileIndex source = exact ? tile : fill->ancestor;
			const auto path = fetcher.cached(source);
			if (!path) {
				// Indexed but unreadable stays background: the frame
				// survives, the message names the tile (story 29's spirit
				// at the map edge).
				std::fprintf(stderr, "map_paint: tile z%d/%d/%d: %s\n",
				tile.z, tile.x, tile.y, path.error().c_str());
				continue;
			}
			SDL_Surface* image = IMG_Load(path->string().c_str());
			if (image == nullptr) {
				std::fprintf(stderr, "map_paint: tile z%d/%d/%d PNG unreadable: %s\n",
				tile.z, tile.x, tile.y, IMG_GetError());
				continue;
			}
			const projection::ScreenPixel at = projection::to_screen(
			{static_cast<double>(tile.x) * projection::tile_px,
			static_cast<double>(tile.y) * projection::tile_px}, anchor,
			v.window_w, v.window_h);
			const SDL_Rect src{fill ? fill->src_x : 0, fill ? fill->src_y : 0,
			fill ? fill->src_side : image->w, fill ? fill->src_side : image->h};
			SDL_Rect dst{static_cast<int>(std::lround(at.x)), // SDL writes the clipped rect back
			static_cast<int>(std::lround(at.y)),
			fill ? static_cast<int>(projection::tile_px) : image->w,
			fill ? static_cast<int>(projection::tile_px) : image->h}; // SDL may clip it
			// Tiles are opaque: no blending, whatever the PNG claims.
			SDL_SetSurfaceBlendMode(image, SDL_BLENDMODE_NONE);
			// OSM tiles are palette PNGs: IMG_Load hands back INDEX8, and SDL
			// refuses to scale a palette source - every overscale fill on the
			// Pi panel failed "Blit combination not supported" (2026-11-01
			// redeploy). Exact 1:1 palette copies blit fine; a fill converts
			// its source square to the canvas format first, after which both
			// blits are plain same-format kinds.
			SDL_Surface* painted = image;
			SDL_Surface* converted = nullptr;
			if (fill != std::nullopt) {
				converted = SDL_ConvertSurface(image, canvas->format, 0);
				if (converted == nullptr) {
					std::fprintf(stderr, "map_paint: converting fill source z%d/%d/%d for hole z%d/%d/%d failed: %s\n",
					source.z, source.x, source.y, tile.z, tile.x, tile.y,
					SDL_GetError());
					SDL_FreeSurface(image);
					continue;
				}
				SDL_SetSurfaceBlendMode(converted, SDL_BLENDMODE_NONE);
				painted = converted;
			}
			// Exact hits blit 1:1; an overscale fill scales the ancestor's
			// source square up to the hole (SDL_BlitScaled, accepted 0011).
			const int blitted = fill != std::nullopt
			? SDL_BlitScaled(painted, &src, canvas, &dst)
			: SDL_BlitSurface(painted, nullptr, canvas, &dst);
			if (blitted != 0) {
				std::fprintf(stderr, "map_paint: blitting tile z%d/%d/%d failed: %s\n",
				tile.z, tile.x, tile.y, SDL_GetError());
			}
			SDL_FreeSurface(image);
			if (converted != nullptr) {
				SDL_FreeSurface(converted);
			}
		}
	}

}
