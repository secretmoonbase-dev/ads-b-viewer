// render_probe.cpp - tool: proves render_glue end-to-end with pixel counts,
// the Plan 02 fixture pattern (SDL glue is not unit-tested - spec's testing
// decisions). A 768x768 canvas is built from the nine fixtures/tiles/12 PNGs
// via tile_fetch's cache seam (the fixture dir IS a cache dir layout), the
// home ring pixel (430, 330) is asserted to land at the window centre, a
// polyline is drawn through it, a red airplane glyph is filled there, a
// callsign label lands below the icon, and the gear panel renders. Headless
// proof: SDL_VIDEODRIVER=dummy. Exit 0 only when every check holds; the
// canvas is saved to build/render_probe.bmp for the operator's eye.
#include "chrome.hpp"
#include "render_glue.hpp"

#include "color_band.hpp"
#include "font_stb.hpp"
#include "ingest.hpp"
#include "label.hpp"
#include "map_paint.hpp"
#include "plane_glyph.hpp"
#include "plane_panel.hpp"
#include "projection.hpp"
#include "status_bar.hpp"
#include "tile_fetch.hpp"
#include "toggle_panel.hpp"
#include "track_store.hpp"
#include "viewport.hpp"

#include <SDL2/SDL.h>
#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

namespace {

	int failures = 0;

	void check(bool ok, const char* what) {
		std::printf("%s %s\n", ok ? "ok" : "FAIL", what);
		if (!ok) {
			++failures;
		}
	}

	// Canvas words are ARGB8888 (the probe's own format): 0xAARRGGBB.
	// The tile PNG blits converts on the way in, so tiles are only checked
	// for being tile-ink vs. background, never for an exact word.
	unsigned int pixel_at(const SDL_Surface* canvas, int x, int y) {
		return *reinterpret_cast<const unsigned int*>(
		static_cast<const unsigned char*>(canvas->pixels) +
		static_cast<std::size_t>(y) * canvas->pitch +
		static_cast<std::size_t>(x) * canvas->format->BytesPerPixel);
	}

	bool pixel_is(const SDL_Surface* canvas, int x, int y, unsigned int argb) {
		return pixel_at(canvas, x, y) == argb;
	}

	// Canvas pixels exactly equal to argb inside the rect [x0,x0+w) x
	// [y0,y0+h).
	int count_argb(const SDL_Surface* canvas, int x0, int y0, int w, int h,
	unsigned int argb)
	{
		int n = 0;
		for (int y = y0; y < y0 + h; ++y) {
			for (int x = x0; x < x0 + w; ++x) {
				n += pixel_is(canvas, x, y, argb) ? 1 : 0;
			}
		}
		return n;
	}

	// Tile-ink: any fully opaque canvas word that is not the map background.
	// background_argb() carries an alpha byte; only the RGB half is compared.
	bool is_tile_ink(const SDL_Surface* canvas, int x, int y) {
		const unsigned int p = pixel_at(canvas, x, y);
		const unsigned int alpha = (p >> 24) & 0xFFu;
		return alpha == 255u &&
		(p & 0x00FFFFFFu) != (render_glue::background_argb() & 0x00FFFFFFu);
	}

	// The home anchor that puts the Plan 02 ring pixel (430, 330) - world
	// pixel (986*256 + 174, 1591*256 + 74), inside tile (986, 1591) - at the
	// centre of a 768x768 window. Independent worked numbers from Plan 02.
	viewport::State home_state() {
		const projection::WorldPixel home_world{986.0 * 256.0 + 174.0,
		1591.0 * 256.0 + 74.0};
		const auto [lat, lon] = projection::to_latlon(home_world, 12);
		viewport::State v;
		v.anchor_lat = lat;
		v.anchor_lon = lon;
		v.zoom = 12;
		v.zoom_min = 10;
		v.zoom_max = 16;
		v.window_w = 768;
		v.window_h = 768;
		return v;
	}

}

int main() {
	if (SDL_Init(SDL_INIT_VIDEO) != 0) {
		std::fprintf(stderr, "render_probe: SDL_Init failed: %s\n", SDL_GetError());
		return 1;
	}

	const viewport::State v = home_state();

	// The projection contract the whole render pass leans on: the home ring
	// pixel lands dead centre.
	const projection::ScreenPixel home_px = projection::to_screen(
	projection::to_world(v.anchor_lat, v.anchor_lon, v.zoom),
	projection::to_world(v.anchor_lat, v.anchor_lon, v.zoom),
	v.window_w, v.window_h);
	check(std::abs(home_px.x - 384.0) < 0.5 && std::abs(home_px.y - 384.0) < 0.5,
	"home anchor projects to the window centre (384, 384)");
	check(viewport::in_viewport(v, v.anchor_lat, v.anchor_lon),
	"the anchor point is in view");

	const auto canvas = render_glue::Canvas::create(768, 768);
	if (!canvas) {
		std::fprintf(stderr, "render_probe: %s\n", canvas.error().c_str());
		return 1;
	}

	// Tiles through the fetcher's cache seam: fixtures/tiles is laid out
	// exactly like a cache dir, so all nine opens index as disk hits and the
	// probe touches no network (Decision 0011: Fetcher is pure cache, no rate).
	tile_fetch::Fetcher fetcher("fixtures/tiles", 512, "ads-b-viewer render_probe");
	map_paint::draw_tiles(canvas->surface(), v, fetcher);
	check(is_tile_ink(canvas->surface(), 10, 10),
	"tile (985, 1590) blits ink at canvas (10, 10)");
	check(is_tile_ink(canvas->surface(), 640, 640),
	"tile (987, 1592) blits ink at canvas (640, 640)");

	// Overscale fill, the path every exact-only test missed: the Pi panel's
	// redeploy (2026-11-01) printed "Blit combination not supported" for
	// every fill because IMG_Load hands back INDEX8 palette tiles and SDL
	// refuses to scale a palette source. The home ring is exactly covered by
	// fixtures, so a second viewport - anchor one tile east, 1024x1024 -
	// makes holes the z12 fixtures can't answer: column 989 and row 1593,
	// whose z11 parents 494_796 and 493_796 ARE fixtures, while (985, 1593)
	// has no cached ancestor (492_796 is not one) and must stay background.
	// Worked numbers: anchor world (986*256+174+256, 1591*256+74);
	// to_screen maps tile corner (989, 1592) to (850, 694) - its 256 square
	// clipped to x 850..1023 - and (987, 1593) to (338, 950) clipped to
	// y 950..1023; the unfilled (985, 1593) lands at x 0..81, y 950..1023
	// (both clipped). Sampled rects sit inside those with margin.
	viewport::State wide = home_state();
	{
		const projection::WorldPixel wide_world{986.0 * 256.0 + 174.0 + 256.0,
		1591.0 * 256.0 + 74.0};
		const auto [lat, lon] = projection::to_latlon(wide_world, 12);
		wide.anchor_lat = lat;
		wide.anchor_lon = lon;
		wide.window_w = 1024;
		wide.window_h = 1024;
	}
	auto count_ink = [](SDL_Surface* surface, int x0, int y0, int w, int h) {
		int n = 0;
		for (int y = y0; y < y0 + h; ++y) {
			for (int x = x0; x < x0 + w; ++x) {
				n += is_tile_ink(surface, x, y) ? 1 : 0;
			}
		}
		return n;
	};
	const auto wide_canvas = render_glue::Canvas::create(1024, 1024);
	if (!wide_canvas) {
		std::fprintf(stderr, "render_probe: %s\n", wide_canvas.error().c_str());
		++failures;
	}
	else {
		map_paint::draw_tiles(wide_canvas->surface(), wide, fetcher);
		check(count_ink(wide_canvas->surface(), 870, 710, 140, 230) > 1000,
		"hole z12/989/1592 paints ink from ancestor z11/494_796 (scaled fill)");
		check(count_ink(wide_canvas->surface(), 350, 960, 230, 55) > 1000,
		"hole z12/987/1593 paints ink from ancestor z11/493_796 (scaled fill)");
		check(!is_tile_ink(wide_canvas->surface(), 40, 970)
		&& !is_tile_ink(wide_canvas->surface(), 40, 1010),
		"a hole with no cached ancestor (z12/985/1593) stays background");
	}

	// A three-point track through the centre; segment 2 joins exactly on the
	// centre pixel, so the polyline must paint slate pixels there whatever
	// the join geometry.
	track_store::Store store(120);
	{
		ingest::Aircraft ac;
		ac.radar_id = "ABC123";
		ac.callsign = "EDGE01";
		ac.identity = ingest::identity_of(ac.radar_id, ac.callsign);
		ac.lat = v.anchor_lat;
		ac.lon = v.anchor_lon;
		projection::WorldPixel left_world = projection::to_world(v.anchor_lat,
		v.anchor_lon, v.zoom);
		left_world.x -= 300.0;
		left_world.y -= 100.0;
		const auto [lat_l, lon_l] = projection::to_latlon(left_world, v.zoom);
		store.restore(ac.identity, ac,
		{{lat_l, lon_l, 0.0}, {v.anchor_lat, v.anchor_lon, 1.0},
		{v.anchor_lat, v.anchor_lon, 2.0}}, 2.0);
	}
	// The polyline blends slate over tiles at 60..220 alpha, so no exact
	// word is expected; the geometry contract is instead: the zero-length
	// final segment makes the join pixel dead centre, so that pixel must
	// change, and the five pixels of its column along the line too.
	const unsigned int centre_before = pixel_at(canvas->surface(), 384, 384);
	render_glue::draw_tracks(canvas->renderer(), v, store.entries().at("ABC123"));
	check(pixel_at(canvas->surface(), 384, 384) != centre_before,
	"the track polyline paints the centre join pixel");

	// A filled glyph, nose east, dead centre: its centre pixel must be the
	// band red, and a span along the fuselage east of centre too.
	const color_band::Color red{0xFF, 0x00, 0x00};
	render_glue::draw_plane(canvas->surface(), v, v.anchor_lat, v.anchor_lon,
	90.0, red);
	const unsigned int red_argb = 0xFFFF0000u; // A=FF R=FF G=00 B=00
	check(pixel_is(canvas->surface(), 384, 384, red_argb),
	"glyph centre pixel is band red");
	check(pixel_is(canvas->surface(), 390, 384, red_argb),
	"glyph fuselage reaches east of centre at heading 90");
	check(!pixel_is(canvas->surface(), 384, 368, red_argb),
	"glyph ink stays inside the 20 px icon box");

	// The callsign label below the icon, tinted ink, via font_stb.
	const auto font = font_stb::load("/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf",
	render_glue::label_font_px);
	if (!font) {
		std::fprintf(stderr, "render_probe: font load failed: %s\n",
		font.error().c_str());
		return 1;
	}
	const label::Box icon{374, 374, plane_glyph::icon_px, plane_glyph::icon_px};
	render_glue::draw_label(canvas->surface(), *font, "EDGE01", icon);
	const label::Box text_box = label::center_below(icon,
	font_stb::text_width(*font, "EDGE01"),
	font_stb::rasterize(*font, "EDGE01").h);
	const unsigned int ink_argb = (255u << 24) |
	(render_glue::ink_rgb.r << 16) | (render_glue::ink_rgb.g << 8) |
	render_glue::ink_rgb.b;
	const int label_ink_pixels = count_argb(canvas->surface(), text_box.x,
	text_box.y, text_box.w, text_box.h, ink_argb);
	check(label_ink_pixels > 20,
	"label glyph paints ink pixels inside its centered box");

	// The stats chip and the legend (Issue 06, Decision 0014). Drawn here —
	// before any draw_panel — so the gear and panel rects are still empty of
	// chrome ink and a zero count there proves the no-overlap rule spatially
	// (the rects are disjoint from the chip, whatever order a frame draws in).
	// The chip box is recomputed exactly the way draw_status_bar computes it:
	// widths measured in the same font, the same gap constant — so the rect
	// counted below IS the rect drawn.
	const toggle_panel::Layout layout = toggle_panel::layout_for(v.window_w,
	v.window_h);
	const status_bar::Stats stats = status_bar::stats_of(store, v,
	status_bar::Msg_rate{.messages = 1000, .now_secs = 1793514897.0,
	.per_s = 6.0});
	const std::string chip_texts[4] = {stats.clock_text, stats.aircraft_text,
	stats.rate_text, stats.freshest_text};
	std::vector<int> chip_widths;
	for (const std::string& text : chip_texts) {
		chip_widths.push_back(font_stb::rasterize(*font, text).w);
	}
	const status_bar::Chip chip = status_bar::chip_box(chip_widths,
	status_bar::chip_text_gap_px, layout.gear);
	chrome::draw_status_bar(canvas->surface(), canvas->renderer(), *font,
	layout, stats);
	check(count_argb(canvas->surface(), chip.box.x, chip.box.y, chip.box.w,
	chip.box.h, ink_argb) > 20,
	"the stats chip paints ink text inside its measured box");

	// The legend: a two-band table; at 768 px both rows fit well clear of the
	// bottom margin. The first swatch's centre pixel is that band's exact
	// color: the table was drawn from its own colors, not just text.
	const color_band::Table legend_bands{
	{0, 8000, {0x40, 0xC0, 0x60}},
	{8000, color_band::open_hi_ft, {0xE0, 0x40, 0x40}}};
	chrome::draw_legend(canvas->surface(), canvas->renderer(), *font,
	legend_bands, v.window_h);
	check(pixel_is(canvas->surface(), 27, 22,
	(255u << 24) | (0x40u << 16) | (0xC0u << 8) | 0x60u),
	"the legend swatch paints its band color at the top-left row");

	// The no-overlap rule (Decision 0014), proven before chrome draws its own
	// ink: not one exact-ink word from chip or legend lands in either rect.
	check(count_argb(canvas->surface(), layout.gear.x, layout.gear.y,
	layout.gear.w, layout.gear.h, ink_argb) == 0,
	"chip and legend leave the gear rect ink-free");
	check(count_argb(canvas->surface(), layout.panel.x, layout.panel.y,
	layout.panel.w, layout.panel.h, ink_argb) == 0,
	"chip and legend leave the panel rect ink-free");

	// The toggle panel chrome: gear always, rows only when open.
	toggle_panel::Panel panel;
	panel.open = false;
	panel.tracks = true;
	panel.labels = false;
	panel.photos = true; // all three rows in the open-panel ink counts
	chrome::draw_panel(canvas->surface(), canvas->renderer(), *font,
	layout, panel);
	const int gear_ink = count_argb(canvas->surface(), layout.gear.x,
	layout.gear.y, layout.gear.w, layout.gear.h, ink_argb);
	check(gear_ink > 20, "gear icon paints chrome ink in its rect");
	panel.open = true;
	chrome::draw_panel(canvas->surface(), canvas->renderer(), *font,
	layout, panel);
	const int panel_ink = count_argb(canvas->surface(), layout.panel.x,
	layout.panel.y, layout.panel.w, layout.panel.h, ink_argb);
	check(panel_ink > gear_ink, "opening the panel adds chrome ink below the gear");

	// The selection ring (Issue 11, Decision 0015), drawn around the glyph
	// already dead centre: amber words form the ring, and the glyph's own
	// centre pixel stays red - the ring surrounds, never covers.
	chrome::draw_highlight(canvas->renderer(), v, v.anchor_lat,
	v.anchor_lon);
	const unsigned int amber_argb = (255u << 24) |
	(render_glue::highlight_rgb.r << 16) |
	(render_glue::highlight_rgb.g << 8) | render_glue::highlight_rgb.b;
	check(count_argb(canvas->surface(), 369, 369, 31, 31, amber_argb) > 100,
	"the selection ring paints amber pixels around the glyph");
	check(pixel_is(canvas->surface(), 384, 384, red_argb),
	"the ring leaves the glyph's centre pixel its own color");

	// The stats card (Issue 12's dark redesign): photos-on 280x372 at
	// (476,56) on this 768 px canvas. The strip's centre pixel is the
	// exact band word - the color passed in, not recomputed; the card's
	// navy word sits over the tiles already drawn there, because the fill
	// is opaque; the empty photo slot is placeholder grey for this first
	// pass (a canned QR state is checked after it, redrawn over the
	// same rect); and the POS
	// cell's light words can only have come from the card's own value
	// text. The gear/chip/panel ink counts above ran before this draw and
	// stay exactly where they were - the card's texts are card_text and
	// card_muted words, never the ink word, by design.
	const plane_panel::Layout side = plane_panel::layout_for(v.window_w,
	v.window_h, true);
	check(side.panel.x == 476 && side.panel.y == 56 && side.panel.w == 280 &&
	side.panel.h == 372, "the card lays out inside the 768 px canvas");
	const color_band::Color card_band = legend_bands[0].color;
	chrome::draw_plane_panel(canvas->surface(), canvas->renderer(),
	*font, side, "ABC123", store.entries().at("ABC123"), card_band,
	chrome::PhotoSlot{}, false);
	auto rgb_word = [](color_band::Color c) {
		return (255u << 24) | (static_cast<unsigned int>(c.r) << 16) |
		(static_cast<unsigned int>(c.g) << 8) | static_cast<unsigned int>(c.b);
	};
	check(pixel_is(canvas->surface(), side.strip.x + side.strip.w / 2,
	side.strip.y + side.strip.h / 2, rgb_word(card_band)),
	"the card's top strip paints the passed band color exactly");
	check(count_argb(canvas->surface(), side.panel.x, side.panel.y,
	side.panel.w, side.panel.h, rgb_word(chrome::card_rgb)) > 20000,
	"the navy card fills its rect opaque over the tiles");
	check(count_argb(canvas->surface(), side.photo.x, side.photo.y,
	side.photo.w, side.photo.h, rgb_word(chrome::placeholder_rgb)) > 40000,
	"the empty photo slot reads placeholder grey");
	check(count_argb(canvas->surface(), side.pos.x, side.pos.y,
	side.pos.w, side.pos.h, rgb_word(chrome::card_text_rgb)) > 5,
	"the card paints light value text in the POS cell");

	// The QR link-back (Decision 0016): redraw the same card over the
	// first with a canned slot and qr_visible - pure encode and qr_fit
	// paths, no network anywhere in this check. The real-shape link is
	// ~100 chars: QR version 6, 41 modules, and qr_fit's 4-module quiet
	// zone puts it at 3 px/module - white square ~147 px, its dark half
	// the modules. Those words can only be chrome's QR pixels. The
	// canvas saved below now shows the QR card state.
	chrome::PhotoSlot qr_slot;
	qr_slot.radar_id = "a5bb1b";
	qr_slot.meta = plane_photo::Meta{
	"https://t.plnspttrs.net/13323/1992138_085aac3f9d_280.jpg",
	"https://www.planespotters.net/photo/1992138/"
	"n469as-alaska-airlines-boeing-737-990er-wl?utm_source=api",
	"Jay Huang"};
	chrome::draw_plane_panel(canvas->surface(), canvas->renderer(),
	*font, side, "ABC123", store.entries().at("ABC123"), card_band,
	qr_slot, true);
	check(count_argb(canvas->surface(), side.photo.x, side.photo.y,
	side.photo.w, side.photo.h, 0xFFFFFFFFu) > 10000,
	"the QR paints its quiet-zone square white over the photo slot");
	check(count_argb(canvas->surface(), side.photo.x, side.photo.y,
	side.photo.w, side.photo.h, 0xFF000000u) > 5000,
	"the QR paints dark modules inside the slot");
	check(count_argb(canvas->surface(), side.credit.x, side.credit.y,
	side.credit.w, side.credit.h,
	rgb_word(chrome::card_muted_rgb)) > 5,
	"a cached credit paints visibly beside the link cue");

	if (SDL_SaveBMP(canvas->surface(), "build/render_probe.bmp") != 0) {
		std::fprintf(stderr, "render_probe: writing build/render_probe.bmp failed: %s\n",
		SDL_GetError());
		++failures;
	}

	// The live app's real composition target (the black-screen report's
	// seam): Window::open's GetWindowSurface + software renderer +
	// UpdateWindowSurface. The dummy driver runs exactly the calls main
	// makes; expected words are mapped through the window's own pixel
	// format, whatever the backend chose, not assumed.
	auto window = render_glue::Window::open("render_probe", 768, 768,
	render_glue::Window::Mode::windowed);
	if (!window) {
		std::fprintf(stderr, "render_probe: %s\n", window.error().c_str());
		++failures;
	}
	else {
		map_paint::draw_tiles(window->surface(), v, fetcher);
		chrome::draw_panel(window->surface(), window->renderer(), *font,
		layout, panel);
		window->present();
		SDL_Surface* ws = window->surface();
		const bool packed4 = ws->format->BytesPerPixel == 4;
		check(packed4, "the window surface is 32 bpp");
		const Uint32 w_ink = SDL_MapRGBA(ws->format, render_glue::ink_rgb.r,
		render_glue::ink_rgb.g, render_glue::ink_rgb.b, 255);
		const Uint32 w_bg = SDL_MapRGBA(ws->format,
		render_glue::background_rgb.r, render_glue::background_rgb.g,
		render_glue::background_rgb.b, 255);
		const int win_gear_ink = packed4
		? count_argb(ws, layout.gear.x, layout.gear.y, layout.gear.w,
		layout.gear.h, w_ink)
		: 0;
		check(win_gear_ink > 20,
		"the window's software renderer paints gear chrome ink");
		// The 4x4 fixture ring covers the whole 768 window (tiles 985..988
		// land at x -46..978): a FillRect-equal word at (10, 10) would mean
		// the tile blit never reached the window surface.
		check(packed4 && pixel_at(ws, 10, 10) != w_bg,
		"tile ink reaches the window surface");
		// The Pi's exact seam: a fill blitting into the *window* surface
		// (GetWindowSurface + UpdateWindowSurface), not just the offscreen
		// canvas - that is where the panel reported every fill failing.
		auto wide_window = render_glue::Window::open("render_probe_wide",
		1024, 1024, render_glue::Window::Mode::windowed);
		if (!wide_window) {
			std::fprintf(stderr, "render_probe: wide window: %s\n",
			wide_window.error().c_str());
			++failures;
		}
		else {
			map_paint::draw_tiles(wide_window->surface(), wide, fetcher);
			// Window words are mapped, not assumed: the fill left every
			// pixel in the hole at the background word on the Pi.
			const Uint32 wide_bg = SDL_MapRGBA(wide_window->surface()->format,
			render_glue::background_rgb.r, render_glue::background_rgb.g,
			render_glue::background_rgb.b, 255);
			int wide_fill = 0;
			for (int y = 710; y < 940; ++y) {
				for (int x = 870; x < 1010; ++x) {
					wide_fill += pixel_at(wide_window->surface(), x, y)
					!= wide_bg ? 1 : 0;
				}
			}
			check(wide_fill > 1000,
			"the window surface paints the scaled fill too (the Pi seam)");
		}
		if (SDL_SaveBMP(ws, "build/render_probe_window.bmp") != 0) {
			std::fprintf(stderr, "render_probe: writing build/render_probe_window.bmp failed: %s\n",
			SDL_GetError());
			++failures;
		}
	}

	SDL_Quit();
	if (failures != 0) {
		std::printf("render_probe: %d check(s) failed\n", failures);
		return 1;
	}
	std::printf("render_probe: all checks passed (canvas: build/render_probe.bmp)\n");
	return 0;
}
