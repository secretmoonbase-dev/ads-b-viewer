// fixture_render.cpp - tool: blit nine OSM PNGs (985..987 x, 1590..1592 y)
// from a tile dir into a 768x768 canvas, outline the home ring pixel (430, 330)
// in red, and save the canvas as a BMP. Paths come from argv — run from the
// repo root, or name them: fixture_render [tile-dir] [out.bmp].
//
// Note on the SDL2 spelling: this installed SDL2 (headers report 2.32.10 but
// export only the classic surface API) has no SDL_CreateSurface,
// SDL_GetDefaultSurfaceFormat, SDL_SetRenderer, SDL_RenderRect, or
// SDL_DestroySurface. The classic equivalents are used, same semantics:
// SDL_CreateRGBSurface (default 32-bit format), SDL_CreateSoftwareRenderer,
// SDL_RenderDrawRectF (SDL_FRect outline), SDL_FreeSurface.

#include <SDL2/SDL.h>
#include <SDL2/SDL_image.h>
#include <cstdio>

namespace fixture_render {

constexpr int tile_px = 256;
constexpr int grid_n = 3;

// Blit tile (985+i, 1590+j) onto the canvas at its 256 px slot; the tile
// surface is always released. Returns false with an actionable message.
bool blit_tile(SDL_Surface* canvas, int i, int j, const char* tile_dir) {
	char path[128];
	std::snprintf(path, sizeof(path), "%s%d_%d.png", tile_dir, 985 + i, 1590 + j);

	SDL_Surface* tile = IMG_Load(path);
	if (tile == nullptr) {
		std::fprintf(stderr, "blit_tile: no tile PNG at %s (expected an OSM tile there): %s\n",
			path, SDL_GetError());
		return false;
	}

	SDL_Rect dst = {i * tile_px, j * tile_px, tile->w, tile->h};
	if (SDL_BlitSurface(tile, nullptr, canvas, &dst) != 0) {
		std::fprintf(stderr, "blit_tile: compositing %s onto the canvas failed: %s\n",
			path, SDL_GetError());
		SDL_FreeSurface(tile);
		return false;
	}
	SDL_FreeSurface(tile);
	return true;
}

// Outline the 11x11 red marker box on the ring pixel at 430/330.
bool draw_home(SDL_Renderer* renderer) {
	if (SDL_SetRenderDrawColor(renderer, 255, 0, 0, 255) != 0) {
		std::fprintf(stderr, "draw_home: setting red draw color failed: %s\n",
			SDL_GetError());
		return false;
	}

	// Ring pixel (430, 330) sits on the mid-edges of this box's border.
	SDL_FRect marker = {425.0f, 325.0f, 11.0f, 11.0f};
	if (SDL_RenderDrawRectF(renderer, &marker) != 0) {
		std::fprintf(stderr, "draw_home: outlining the home marker failed: %s\n",
			SDL_GetError());
		return false;
	}
	return true;
}

bool save_canvas(SDL_Surface* canvas, const char* out_bmp) {
	if (SDL_SaveBMP(canvas, out_bmp) != 0) {
		std::fprintf(stderr, "save_canvas: writing %s failed: %s\n",
			out_bmp, SDL_GetError());
		return false;
	}
	return true;
}

}  // namespace fixture_render

int main(int argc, char** argv) {
	const char* const tile_dir = argc > 1 ? argv[1] : "fixtures/tiles/12/";
	const char* const out_bmp = argc > 2 ? argv[2] : "fixtures/stitched.bmp";

	if (SDL_Init(SDL_INIT_VIDEO) != 0) {
		std::fprintf(stderr, "fixture_render: SDL_Init failed: %s\n", SDL_GetError());
		return 1;
	}

	// SDL_CreateSurface(768, 768, SDL_GetDefaultSurfaceFormat()) - absent here
	SDL_Surface* canvas = SDL_CreateRGBSurface(0, 768, 768, 32, 0, 0, 0, 0);
	if (canvas == nullptr) {
		std::fprintf(stderr, "fixture_render: creating the 768x768 canvas failed: %s\n", SDL_GetError());
		SDL_Quit();
		return 1;
	}

	bool ok = true;
	for (int j = 0; j < fixture_render::grid_n && ok; ++j) {
		for (int i = 0; i < fixture_render::grid_n; ++i) {
			ok = fixture_render::blit_tile(canvas, i, j, tile_dir);
			if (!ok) {
				break;
			}
		}
	}

	if (ok) {
		// SDL_SetRenderer(canvas) - absent here
		SDL_Renderer* renderer = SDL_CreateSoftwareRenderer(canvas);
		if (renderer == nullptr) {
			std::fprintf(stderr, "fixture_render: no software renderer on the canvas: %s\n", SDL_GetError());
			ok = false;
		}
		else {
			ok = fixture_render::draw_home(renderer) &&
				fixture_render::save_canvas(canvas, out_bmp);
			SDL_DestroyRenderer(renderer);
		}
	}

	SDL_FreeSurface(canvas);
	// SDL_DestroySurface(canvas) - absent here
	SDL_Quit();
	return ok ? 0 : 1;
}
