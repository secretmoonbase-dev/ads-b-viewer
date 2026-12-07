#pragma once

#include "color_band.hpp"
#include "font_stb.hpp"
#include "label.hpp"
#include "projection.hpp"
#include "track_store.hpp"
#include "viewport.hpp"

#include <SDL2/SDL.h>
#include <expected>
#include <string>

namespace render_glue {

	// The SDL shell (Decision 0009): classic surface API only -
	// SDL_CreateRGBSurfaceWithFormat, SDL_BlitSurface, SDL_CreateSoftwareRenderer,
	// SDL_FreeSurface, IMG_Load. Not unit-tested (the spec's testing
	// decisions); source/tools/render_probe proves it with pixel counts on
	// the Plan 02 fixtures. SDL_Init/SDL_Quit belong to the entry point.
	//
	// A frame composes on one ARGB8888 surface: background, tile ring,
	// track polylines, filled glyph blits, label blits, gear chrome - then
	// the window copies it to screen (or the probe saves it as a BMP).

	// Documented palette (story 23's quiet family): the map-under-nothing
	// background (CSS gainsboro), the dark ink for labels and chrome, and
	// color_band::neutral_rgb as the track slate.
	inline constexpr color_band::Color background_rgb{0xD8, 0xD8, 0xDC};
	inline constexpr color_band::Color ink_rgb{0x2F, 0x3A, 0x45};

	// The selection ring (Issue 11): amber, the only amber on screen, so
	// the ringed glyph reads at a glance over any tile.
	inline constexpr color_band::Color highlight_rgb{0xC8, 0x8A, 0x00};

	// ARGB8888 words (0xAARRGGBB) of the palette: the probe counts exact
	// pixels, and these are the same constants it must expect.
	unsigned int background_argb();
	unsigned int track_argb(int alpha);

	// The label font height in px - a documented constant, not a config key
	// (Decision 0004's schema is closed; only font_path is configurable).
	inline constexpr int label_font_px = 14;

	// The tail fade (story 23): the oldest polyline segment at tail_alpha,
	// the newest at head_alpha, linear between.
	inline constexpr int track_tail_alpha = 60;
	inline constexpr int track_head_alpha = 220;

	// An off-screen ARGB8888 canvas with its own software renderer - the
	// probe's frame target, and the shape every draw function takes.
	class Canvas {
	public:
		static std::expected<Canvas, std::string> create(int w, int h);
		Canvas(const Canvas&) = delete;
		Canvas& operator=(const Canvas&) = delete;
		Canvas(Canvas&& other);
		Canvas& operator=(Canvas&&) = delete;
		~Canvas();

		SDL_Surface* surface() const;
		SDL_Renderer* renderer() const;

	private:
		Canvas() = default;
		static Canvas move_from(SDL_Surface* surface, SDL_Renderer* renderer);

		SDL_Surface* surface_ = nullptr;
		SDL_Renderer* renderer_ = nullptr;
	};

	// A window whose surface is composited in memory the same way, then
	// pushed with SDL_UpdateWindowSurface (the classic present).
	class Window {
	public:
		// windowed: a normal toplevel (dev-host inspection, the probe).
		// fullscreen_desktop: borderless at the desktop's own size — a
		// Wayland compositor puts no title bar on a fullscreen toplevel
		// (the Pi panel finding, 2026-11-01). (w, h) is then only the
		// request; width()/height() report the window that actually opened.
		enum class Mode { windowed, fullscreen_desktop };

		static std::expected<Window, std::string> open(const std::string& title,
		int w, int h, Mode mode);
		Window(const Window&) = delete;
		Window& operator=(const Window&) = delete;
		Window(Window&& other);
		Window& operator=(Window&&) = delete;
		~Window();

		SDL_Surface* surface() const;
		SDL_Renderer* renderer() const;
		int width() const;
		int height() const;
		void present();

	private:
		Window() = default;

		SDL_Window* window_ = nullptr;
		SDL_Surface* surface_ = nullptr;
		SDL_Renderer* renderer_ = nullptr;
	};

	// The map base moved to map_paint (guard payment, Issue 06 named the
	// split): call map_paint::draw_tiles before these layers; it fills the
	// background from this module's documented palette. The chrome draws
	// (gear, chip, legend, stats card, selection ring) are chrome's now -
	// the extraction [[Design/Module Size Guards]] named, paid by Issue 12.

	// map->screen pixels, the one derivation (screen_of uses
	// map_paint::anchor_world, its comment's "one definition, no drift"):
	// exported because both this module's tracks/glyph/label draws and
	// chrome's selection ring need the same numbers.
	projection::ScreenPixel screen_of(const viewport::State& v, double lat,
	double lon);

	// One track as a slate polyline, oldest-first, alpha fading from tail
	// to head. Off-window segments are left to SDL's clipping: culling is
	// an icon/label concern only (story 30).
	void draw_tracks(SDL_Renderer* renderer, const viewport::State& v,
	const track_store::Entry& entry);

	// One aircraft icon: the heading-rotated outline (plane_glyph) filled
	// even-odd by scanline into an opaque icon_px square, blit centred on
	// the aircraft's screen pixel. A missing heading arrives as 0.0 from
	// main - nose-up, written down there.
	void draw_plane(SDL_Surface* canvas, const viewport::State& v,
	double lat, double lon, double heading_deg, color_band::Color color);

	// One callsign label: font_stb rasterizes the text, coverage becomes
	// ink alpha, the glyph blit hangs centred below the icon box (label).
	void draw_label(SDL_Surface* canvas, const font_stb::Font& font,
	const std::string& text, const label::Box& icon_box);

}
