#include "render_glue.hpp"

#include "chrome.hpp"
#include "map_paint.hpp"
#include "plane_glyph.hpp"
#include "projection.hpp"

#include <SDL2/SDL.h>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

namespace render_glue {

	namespace {

		// ARGB8888 (SDL_PIXELFORMAT_ARGB8888) words read as 0xAARRGGBB:
		// Rmask 0x00FF0000, Gmask 0x0000FF00, Bmask 0x000000FF - the byte
		// order SDL_MapRGBA and the software renderer produce on this host.
		unsigned int argb_of(const color_band::Color& color, int alpha) {
			return (static_cast<unsigned int>(alpha & 0xFF) << 24) |
			(static_cast<unsigned int>(color.r) << 16) |
			(static_cast<unsigned int>(color.g) << 8) |
			static_cast<unsigned int>(color.b);
		}

		// Even-odd scanline fill of a closed polygon into a locked 32 bpp
		// surface: one sample at each pixel centre, spans between crossing
		// pairs. A span covers a pixel when its centre lies inside.
		void fill_polygon(SDL_Surface* surface,
		const std::vector<plane_glyph::Point>& outline, color_band::Color color)
		{
			if (SDL_LockSurface(surface) != 0) {
				std::fprintf(stderr, "render_glue: locking the fill surface failed: %s\n",
				SDL_GetError());
				return;
			}
			const Uint32 ink = SDL_MapRGBA(surface->format, color.r, color.g,
			color.b, 255);
			const std::size_t stride = static_cast<std::size_t>(surface->pitch) / 4;
			const std::size_t n = outline.size();
			for (int row = 0; row < surface->h; ++row) {
				const double yc = row + 0.5;
				std::vector<double> crossings;
				for (std::size_t i = 0; i < n; ++i) {
					const plane_glyph::Point& a = outline[i];
					const plane_glyph::Point& b = outline[(i + 1) % n];
					// Half-open on the upper end: a shared vertex counts once.
					if ((a.y <= yc && b.y > yc) || (b.y <= yc && a.y > yc)) {
						const double t = (yc - a.y) / (b.y - a.y);
						crossings.push_back(a.x + t * (b.x - a.x));
					}
				}
				std::sort(crossings.begin(), crossings.end());
				Uint32* base = static_cast<Uint32*>(surface->pixels) +
				static_cast<std::size_t>(row) * stride;
				for (std::size_t i = 0; i + 1 < crossings.size(); i += 2) {
					int x0 = static_cast<int>(std::ceil(crossings[i] - 0.5));
					int x1 = static_cast<int>(std::floor(crossings[i + 1] - 0.5));
					x0 = std::max(x0, 0);
					x1 = std::min(x1, surface->w - 1);
					for (int x = x0; x <= x1; ++x) {
						base[x] = ink;
					}
				}
			}
			SDL_UnlockSurface(surface);
		}

	}

	// The one map->screen derivation (exported, chrome::draw_highlight shares
	// it): the anchor's world pixel is map_paint's single derivation, shared,
	// never re-implemented.
	projection::ScreenPixel screen_of(const viewport::State& v, double lat,
	double lon)
	{
		return projection::to_screen(projection::to_world(lat, lon, v.zoom),
		map_paint::anchor_world(v), v.window_w, v.window_h);
	}

	unsigned int background_argb() {
		return argb_of(background_rgb, 255);
	}

	unsigned int track_argb(int alpha) {
		return argb_of(color_band::neutral_rgb, alpha);
	}

	Canvas Canvas::move_from(SDL_Surface* surface, SDL_Renderer* renderer) {
		Canvas canvas;
		canvas.surface_ = surface;
		canvas.renderer_ = renderer;
		return canvas;
	}

	std::expected<Canvas, std::string> Canvas::create(int w, int h) {
		if (w <= 0 || h <= 0) {
			return std::unexpected("expected a positive canvas size, got " +
			std::to_string(w) + "x" + std::to_string(h));
		}
		SDL_Surface* surface = SDL_CreateRGBSurfaceWithFormat(0, w, h, 32,
		SDL_PIXELFORMAT_ARGB8888);
		if (surface == nullptr) {
			return std::unexpected("canvas surface failed: " +
			std::string(SDL_GetError()));
		}
		SDL_Renderer* renderer = SDL_CreateSoftwareRenderer(surface);
		if (renderer == nullptr) {
			SDL_FreeSurface(surface);
			return std::unexpected("canvas renderer failed: " +
			std::string(SDL_GetError()));
		}
		return Canvas::move_from(surface, renderer);
	}

	Canvas::Canvas(Canvas&& other)
	: surface_(other.surface_), renderer_(other.renderer())
	{
		other.surface_ = nullptr;
		other.renderer_ = nullptr;
	}

	Canvas::~Canvas() {
		if (renderer_ != nullptr) {
			SDL_DestroyRenderer(renderer_);
		}
		if (surface_ != nullptr) {
			SDL_FreeSurface(surface_);
		}
	}

	SDL_Surface* Canvas::surface() const { return surface_; }
	SDL_Renderer* Canvas::renderer() const { return renderer_; }

	std::expected<Window, std::string> Window::open(const std::string& title,
	int w, int h, Mode mode)
	{
		Window window;
		const Uint32 flags = mode == Mode::fullscreen_desktop
		? SDL_WINDOW_FULLSCREEN_DESKTOP : 0;
		window.window_ = SDL_CreateWindow(title.c_str(), SDL_WINDOWPOS_CENTERED,
		SDL_WINDOWPOS_CENTERED, w, h, flags);
		if (window.window_ == nullptr) {
			return std::unexpected("SDL_CreateWindow failed: " +
			std::string(SDL_GetError()));
		}
		// The window surface belongs to the window (classic API): use it,
		// never free it; the software renderer composes onto it in memory.
		window.surface_ = SDL_GetWindowSurface(window.window_);
		if (window.surface_ == nullptr) {
			SDL_DestroyWindow(window.window_);
			return std::unexpected("SDL_GetWindowSurface failed: " +
			std::string(SDL_GetError()));
		}
		window.renderer_ = SDL_CreateSoftwareRenderer(window.surface_);
		if (window.renderer_ == nullptr) {
			SDL_DestroyWindow(window.window_);
			return std::unexpected("window renderer failed: " +
			std::string(SDL_GetError()));
		}
		return window;
	}

	Window::Window(Window&& other)
	: window_(other.window_), surface_(other.surface_), renderer_(other.renderer())
	{
		other.window_ = nullptr;
		other.surface_ = nullptr;
		other.renderer_ = nullptr;
	}

	Window::~Window() {
		if (renderer_ != nullptr) {
			SDL_DestroyRenderer(renderer_);
		}
		if (window_ != nullptr) {
			SDL_DestroyWindow(window_);
		}
	}

	SDL_Surface* Window::surface() const { return surface_; }
	SDL_Renderer* Window::renderer() const { return renderer_; }

	int Window::width() const {
		int w = 0;
		int h = 0;
		SDL_GetWindowSize(window_, &w, &h);
		return w;
	}

	int Window::height() const {
		int w = 0;
		int h = 0;
		SDL_GetWindowSize(window_, &w, &h);
		return h;
	}

	void Window::present() {
		if (SDL_UpdateWindowSurface(window_) != 0) {
			std::fprintf(stderr, "render_glue: SDL_UpdateWindowSurface failed: %s\n",
			SDL_GetError());
		}
	}

	// draw_tiles lives in map_paint (guard payment, Issue 06): this file is
	// the Window/chrome shell, the tile painter is its own module.

	void draw_tracks(SDL_Renderer* renderer, const viewport::State& v,
	const track_store::Entry& entry)
	{
		const std::vector<track_store::Point>& track = entry.track;
		if (track.size() < 2) {
			return;
		}
		const int segments = static_cast<int>(track.size()) - 1;
		SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_BLEND);
		for (int i = 0; i < segments; ++i) {
			const projection::ScreenPixel a = screen_of(v, track[i].lat,
			track[i].lon);
			const projection::ScreenPixel b = screen_of(v, track[i + 1].lat,
			track[i + 1].lon);
			// Oldest segment at tail_alpha, newest at head_alpha, linear.
			const double t = segments == 1 ? 1.0
			: static_cast<double>(i) / static_cast<double>(segments - 1);
			const int alpha = track_tail_alpha + static_cast<int>(std::lround(
			t * (track_head_alpha - track_tail_alpha)));
			SDL_SetRenderDrawColor(renderer, color_band::neutral_rgb.r,
			color_band::neutral_rgb.g, color_band::neutral_rgb.b,
			static_cast<unsigned char>(alpha));
			SDL_RenderDrawLineF(renderer, a.x, a.y, b.x, b.y);
		}
	}

	void draw_plane(SDL_Surface* canvas, const viewport::State& v,
	double lat, double lon, double heading_deg, color_band::Color color)
	{
		const projection::ScreenPixel at = screen_of(v, lat, lon);
		SDL_Surface* glyph = chrome::blank_surface(plane_glyph::icon_px,
		plane_glyph::icon_px, "icon");
		if (glyph == nullptr) {
			return;
		}
		fill_polygon(glyph, plane_glyph::outline(plane_glyph::icon_px,
		heading_deg), color);
		SDL_Rect dst{static_cast<int>(std::lround(at.x)) -
		plane_glyph::icon_px / 2,
		static_cast<int>(std::lround(at.y)) - plane_glyph::icon_px / 2,
		plane_glyph::icon_px, plane_glyph::icon_px}; // SDL may clip it
		// The blank rest of the icon surface is transparent; blending keeps
		// the tiles under the icon box intact.
		SDL_SetSurfaceBlendMode(glyph, SDL_BLENDMODE_BLEND);
		if (SDL_BlitSurface(glyph, nullptr, canvas, &dst) != 0) {
			std::fprintf(stderr, "render_glue: blitting an icon failed: %s\n",
			SDL_GetError());
		}
		SDL_FreeSurface(glyph);
	}

	// draw_highlight moved to chrome (guard payment, Issue 12).

	void draw_label(SDL_Surface* canvas, const font_stb::Font& font,
	const std::string& text, const label::Box& icon_box)
	{
		const font_stb::Image image = font_stb::rasterize(font, text);
		if (image.w <= 0 || image.h <= 0) {
			return;
		}
		const label::Box box = label::center_below(icon_box, image.w, image.h);
		SDL_Surface* glyph = chrome::ink_surface(image, "label");
		if (glyph != nullptr) {
			chrome::blit_glyph(canvas, glyph, box.x, box.y);
		}
	}

	// draw_panel, draw_plane_panel, draw_status_bar and draw_legend moved
	// to chrome (guard payment, Issue 12; [[Design/Module Size Guards]]).

}
