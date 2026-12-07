#pragma once

// chrome - the on-screen chrome draws: the gear button and its panel, the
// stats chip, the altitude legend, the stats card, the selection ring
// (Decision 0015: overlays, not windows). These were render_glue's draws;
// [[Design/Module Size Guards]] named this extraction and Issue 12's card
// redesign is the change that pays it. SDL shell like render_glue - never
// linked into make test; source/tools/render_probe proves them with pixel
// counts. The palette words are render_glue's documented constants.

#include "render_glue.hpp"

#include "font_stb.hpp"
#include "plane_panel.hpp"
#include "plane_photo.hpp"
#include "status_bar.hpp"
#include "toggle_panel.hpp"
#include "track_store.hpp"
#include "viewport.hpp"

#include <SDL2/SDL.h>
#include <expected>
#include <optional>
#include <string>
#include <utility>

namespace chrome {

	// The dark stats card's palette (Issue 12, the tar1090-style card):
	// documented words, like render_glue's - the probe counts exact pixels,
	// so these are the same constants it expects. The card fills opaque so
	// its words survive whatever tile was underneath; the strip is the
	// aircraft's own band color, passed in, never a color of its own.
	inline constexpr color_band::Color card_rgb{0x14, 0x1C, 0x2A};
	inline constexpr color_band::Color card_outline_rgb{0x2C, 0x38, 0x4A};
	inline constexpr color_band::Color card_text_rgb{0xF2, 0xF4, 0xF8};
	inline constexpr color_band::Color card_muted_rgb{0x9A, 0xA6, 0xB4};
	inline constexpr color_band::Color placeholder_rgb{0x39, 0x44, 0x52};

	// Shared glyph helpers - the single definitions (the anchor_world
	// precedent: exported, not duplicated). render_glue::draw_label blits
	// through these too, so one file owns ink and one owns blit-then-free.

	// A blank ARGB8888 surface of the given size, or nullptr with the SDL
	// message on stderr. Fresh surfaces are fully transparent, which is
	// why every glyph blit uses SDL_BLENDMODE_BLEND.
	SDL_Surface* blank_surface(int w, int h, const char* what);

	// One font_stb Image as a blended glyph surface in a given color:
	// coverage becomes the color's alpha, exactly as the seam hands it
	// over. ink_surface is the render_glue::ink_rgb call of it - the
	// labels and old chrome words stay exactly where they were.
	SDL_Surface* text_surface(const font_stb::Image& image,
	color_band::Color color, const char* what);
	SDL_Surface* ink_surface(const font_stb::Image& image, const char* what);

	// Blit a glyph blended onto the canvas (SDL may clip it), then free it -
	// the seam's ownership rule: the caller made it, blit_glyph ends it.
	void blit_glyph(SDL_Surface* canvas, SDL_Surface* glyph, int x, int y);

	// A 24-segment circle outline; SDL has no circle, so it is spelled out.
	void stroke_circle(SDL_Renderer* renderer, double cx, double cy,
	double radius);

	// The photo the card displays (Issue 12, Decision 0016): fetched JPEG
	// bytes turned into an ARGB8888 surface, converted once at decode -
	// the Issue 09 lesson, never a conversion per paint. Move-only: the
	// slot holds exactly one, and replacing or resetting the slot ends
	// the old surface. make_photo_view is that decode boundary, so the
	// event loop can hand over bytes and stay pixel-blind.
	struct PhotoView {
		SDL_Surface* surface = nullptr; // ours; the view ends it
		PhotoView() = default;
		explicit PhotoView(SDL_Surface* made) : surface(made) {}
		PhotoView(PhotoView&& other) noexcept
		: surface(std::exchange(other.surface, nullptr)) {}
		PhotoView& operator=(PhotoView&& other) noexcept;
		~PhotoView();
		PhotoView(const PhotoView&) = delete;
		PhotoView& operator=(const PhotoView&) = delete;
	};

	// The card's photo slot (main owns it; the event loop fills it):
	// whose bytes these are, what the API answered (the visible credit
	// and the QR's link), and the decoded image - an empty view is the
	// placeholder. The ToS lifetime is code here: these bytes live only
	// while the card shows them; main frees the slot at the top of any
	// frame whose selection no longer matches.
	struct PhotoSlot {
		std::optional<std::string> radar_id; // whose photo this is
		std::optional<plane_photo::Meta> meta; // credit + link verbatim
		PhotoView view;                      // empty = placeholder
	};

	// Decode JPEG bytes held in memory into a view: SDL_RWFromConstMem,
	// IMG_Load_RW, one SDL_ConvertSurface - and no disk anywhere, which
	// is the ToS (Decision 0016), not an optimization. Failure names what
	// the bytes were expected to be.
	std::expected<PhotoView, std::string> make_photo_view(const std::string& jpeg);

	// The gear chrome (story 31): the gear button always; an open panel of
	// two rows - "Tracks" and "Labels" - each with its state painted "on"
	// or "off". Row rectangles come from toggle_panel's layout.
	void draw_panel(SDL_Surface* canvas, SDL_Renderer* renderer,
	const font_stb::Font& font, const toggle_panel::Layout& layout,
	const toggle_panel::Panel& panel);

	// The stats chip (Issue 06, Decision 0014): text widths measured with
	// the same font the texts rasterize in, geometry from status_bar's
	// chip_box (right edge 8 px left of layout.gear, on the gear's row),
	// then a background_rgb pad so the texts read over any tile, an ink
	// hairline, and the four texts ink-blitted at the chip's positions.
	// Drawn after draw_panel every frame, panel open or closed. The pad is
	// background and the outline is not a full-alpha ink word, so chip
	// pixels never land inside the gear or panel rects - the probe counts
	// those rects to prove it.
	void draw_status_bar(SDL_Surface* canvas, SDL_Renderer* renderer,
	const font_stb::Font& font, const toggle_panel::Layout& layout,
	const status_bar::Stats& stats);

	// The selection ring (Issue 11, Decision 0015): two 1 px amber circles
	// at 14 and 15 px - a two-px ring clearing the 20 px glyph box - about
	// the selected aircraft's screen pixel. Drawn right after that glyph's
	// draw_plane, so the layer order keeps it above the icon.
	void draw_highlight(SDL_Renderer* renderer, const viewport::State& v,
	double lat, double lon);

	// The stats card (Issue 11, Decision 0015; Issue 12's dark tar1090-
	// style redesign): the plane_panel layout's navy card with an outline
	// one shade lighter, a band-color strip flush at its top - the same
	// color the aircraft's icon wears, passed in, never recomputed here -
	// a light callsign header (the identity when there is no callsign)
	// with the type designator muted at the header's right, the photo
	// slot (the decoded photo blitted through plane_panel::fit_box, the
	// placeholder grey while none shows, or the QR link-back when
	// qr_visible - the same rect either way), the credit/cue strip
	// (photographer left when there is one, the link cue right - both
	// Decision 0016 requirements, so they are drawn, not optional), and
	// the stat grid: muted labels, light values, "--" for absent (0014's
	// precedent), never a glyph the host font may not own ("deg", never
	// a degree sign). The QR itself is encoded per paint through the pure
	// qrcode seam (cheap at these sizes); below 2 px/module or an
	// unencodable link it degrades visibly to the link's host, never a
	// hidden or unscannable blob. Text blits are clipped to the card
	// rect, and the store entry is read straight here, so re-drawing
	// every frame keeps the values live. Which entry (the selected
	// identity still being present) is main's call, like the legend's.
	void draw_plane_panel(SDL_Surface* canvas, SDL_Renderer* renderer,
	const font_stb::Font& font, const plane_panel::Layout& layout,
	const std::string& identity, const track_store::Entry& entry,
	color_band::Color band, const PhotoSlot& photo, bool qr_visible);

	// The altitude color legend (Issue 06): top-left corner, one row per
	// band in table order - a light pad, the band's own color as a filled
	// swatch, and status_bar::range_label as ink text. Whether to draw it
	// at all (coloring on) is main's call; this function never re-reads
	// config. window_h is an input, never state: rows past the bottom
	// margin are dropped rather than clipped.
	void draw_legend(SDL_Surface* canvas, SDL_Renderer* renderer,
	const font_stb::Font& font, const color_band::Table& bands,
	int window_h);

}
