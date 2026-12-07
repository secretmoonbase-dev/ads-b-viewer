// chrome.cpp - the chrome draws, moved verbatim out of render_glue.cpp by
// the extraction its size guard named ([[Design/Module Size Guards]]);
// Issue 12's card redesign is the change that pays it. Same behavior, same
// palette (render_glue's documented words), same probe-checked pixels;
// only the stderr prefix names the new home.
#include "chrome.hpp"

#include "projection.hpp"
#include "qrcode.hpp"

#include <SDL2/SDL_image.h>
#include <cmath>
#include <cstdio>
#include <numbers>
#include <string>
#include <vector>

namespace chrome {

	namespace {

		// "https://www.planespotters.net/photo/..." -> "www.planespotters.net":
		// the degraded QR's visible word (Decision 0016's link back stays
		// obvious even when the pixels cannot carry a scannable code).
		std::string link_host(const std::string& url) {
			const auto scheme = url.find("://");
			const std::size_t start = scheme == std::string::npos
			? 0 : scheme + 3;
			const auto slash = url.find('/', start);
			return url.substr(start, slash == std::string::npos
			? std::string::npos : slash - start);
		}

	}

	PhotoView& PhotoView::operator=(PhotoView&& other) noexcept {
		if (this != &other) {
			if (surface != nullptr) {
				SDL_FreeSurface(surface);
			}
			surface = std::exchange(other.surface, nullptr);
		}
		return *this;
	}

	PhotoView::~PhotoView() {
		if (surface != nullptr) {
			SDL_FreeSurface(surface);
		}
	}

	std::expected<PhotoView, std::string> make_photo_view(const std::string& jpeg)
	{
		if (jpeg.empty()) {
			return std::unexpected("photo decode: expected JPEG bytes, got "
			"an empty body");
		}
		// Idempotent and cheap; the loader is what SDL_image's own docs
		// call a prerequisite, so ask once at the boundary rather than
		// assuming main initialized it.
		if (IMG_Init(IMG_INIT_JPG) == 0) {
			return std::unexpected("photo decode: SDL_image opened no JPEG "
			"loader: " + std::string(IMG_GetError()));
		}
		SDL_RWops* rw = SDL_RWFromConstMem(jpeg.data(),
		static_cast<int>(jpeg.size()));
		if (rw == nullptr) {
			return std::unexpected("photo decode: SDL could not wrap the "
			"bytes in memory: " + std::string(SDL_GetError()));
		}
		// The 1: IMG_Load_RW owns the rw whether it succeeds or fails -
		// a second free here would be a double free.
		SDL_Surface* decoded = IMG_Load_RW(rw, 1);
		if (decoded == nullptr) {
			return std::unexpected("photo decode: the bytes are not a "
			"readable JPEG: " + std::string(IMG_GetError()));
		}
		// One conversion, at decode, into the format every other chrome
		// surface already uses (blank_surface) - the Issue 09 lesson:
		// per-paint conversion is what crawled the Pi. The photo's bytes
		// never touch disk (Decision 0016's binding term).
		static SDL_PixelFormat* argb = SDL_AllocFormat(SDL_PIXELFORMAT_ARGB8888);
		if (argb == nullptr) {
			SDL_FreeSurface(decoded);
			return std::unexpected("photo decode: SDL could not name the "
			"ARGB8888 format: " + std::string(SDL_GetError()));
		}
		SDL_Surface* converted = SDL_ConvertSurface(decoded, argb, 0);
		SDL_FreeSurface(decoded);
		if (converted == nullptr) {
			return std::unexpected("photo decode: SDL could not convert the "
			"JPEG to ARGB8888: " + std::string(SDL_GetError()));
		}
		return PhotoView{converted};
	}

	SDL_Surface* blank_surface(int w, int h, const char* what) {
		SDL_Surface* surface = SDL_CreateRGBSurfaceWithFormat(0, w, h, 32,
		SDL_PIXELFORMAT_ARGB8888);
		if (surface == nullptr) {
			std::fprintf(stderr, "chrome: creating the %s surface failed: %s\n",
			what, SDL_GetError());
		}
		return surface;
	}

	SDL_Surface* text_surface(const font_stb::Image& image,
	color_band::Color color, const char* what)
	{
		SDL_Surface* surface = blank_surface(image.w, image.h, what);
		if (surface == nullptr) {
			return nullptr;
		}
		if (SDL_LockSurface(surface) != 0) {
			std::fprintf(stderr, "chrome: locking the %s surface failed: %s\n",
			what, SDL_GetError());
			SDL_FreeSurface(surface);
			return nullptr;
		}
		const std::size_t stride = static_cast<std::size_t>(surface->pitch) / 4;
		for (int row = 0; row < image.h; ++row) {
			Uint32* base = static_cast<Uint32*>(surface->pixels) +
			static_cast<std::size_t>(row) * stride;
			for (int col = 0; col < image.w; ++col) {
				const unsigned char coverage = image.coverage[
				static_cast<std::size_t>(row) * image.w + col];
				base[col] = SDL_MapRGBA(surface->format, color.r, color.g,
				color.b, coverage);
			}
		}
		SDL_UnlockSurface(surface);
		return surface;
	}

	SDL_Surface* ink_surface(const font_stb::Image& image, const char* what) {
		return text_surface(image, render_glue::ink_rgb, what);
	}

	void blit_glyph(SDL_Surface* canvas, SDL_Surface* glyph, int x, int y) {
		SDL_Rect dst{x, y, glyph->w, glyph->h}; // SDL may clip it
		SDL_SetSurfaceBlendMode(glyph, SDL_BLENDMODE_BLEND);
		if (SDL_BlitSurface(glyph, nullptr, canvas, &dst) != 0) {
			std::fprintf(stderr, "chrome: blitting text failed: %s\n",
			SDL_GetError());
		}
		SDL_FreeSurface(glyph);
	}

	void stroke_circle(SDL_Renderer* renderer, double cx, double cy,
	double radius)
	{
		constexpr int segments = 24;
		SDL_FPoint points[segments + 1];
		for (int i = 0; i <= segments; ++i) {
			const double angle = 2.0 * std::numbers::pi *
			static_cast<double>(i) / static_cast<double>(segments);
			points[i].x = static_cast<float>(cx + radius * std::cos(angle));
			points[i].y = static_cast<float>(cy + radius * std::sin(angle));
		}
		SDL_RenderDrawLinesF(renderer, points, segments + 1);
	}

	void draw_panel(SDL_Surface* canvas, SDL_Renderer* renderer,
	const font_stb::Font& font, const toggle_panel::Layout& layout,
	const toggle_panel::Panel& panel)
	{
		SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_BLEND);
		const unsigned char ink_a = 255;

		// Gear button: a light pad so it reads over any tile, an outlined
		// 36 px square, two circles and eight teeth.
		SDL_SetRenderDrawColor(renderer, 0xFF, 0xFF, 0xFF, 200);
		const SDL_FRect gear_pad{static_cast<float>(layout.gear.x),
		static_cast<float>(layout.gear.y),
		static_cast<float>(layout.gear.w), static_cast<float>(layout.gear.h)};
		SDL_RenderFillRectF(renderer, &gear_pad);
		SDL_SetRenderDrawColor(renderer, render_glue::ink_rgb.r,
		render_glue::ink_rgb.g, render_glue::ink_rgb.b, ink_a);
		SDL_RenderDrawRectF(renderer, &gear_pad);
		const double gx = layout.gear.x + layout.gear.w / 2.0;
		const double gy = layout.gear.y + layout.gear.h / 2.0;
		stroke_circle(renderer, gx, gy, 8.0);
		stroke_circle(renderer, gx, gy, 3.0);
		for (int tooth = 0; tooth < 8; ++tooth) {
			const double angle = 2.0 * std::numbers::pi *
			(static_cast<double>(tooth) + 0.5) / 8.0;
			SDL_RenderDrawLineF(renderer,
			gx + 8.0 * std::cos(angle), gy + 8.0 * std::sin(angle),
			gx + 11.0 * std::cos(angle), gy + 11.0 * std::sin(angle));
		}

		if (!panel.open) {
			return;
		}

		// Panel: a near-opposite light card with an ink outline, rows in
		// layout order, each row "Name on/off" plus a state chip.
		const SDL_FRect card{static_cast<float>(layout.panel.x),
		static_cast<float>(layout.panel.y),
		static_cast<float>(layout.panel.w), static_cast<float>(layout.panel.h)};
		SDL_SetRenderDrawColor(renderer, 0xFF, 0xFF, 0xFF, 235);
		SDL_RenderFillRectF(renderer, &card);
		SDL_SetRenderDrawColor(renderer, render_glue::ink_rgb.r,
		render_glue::ink_rgb.g, render_glue::ink_rgb.b, ink_a);
		SDL_RenderDrawRectF(renderer, &card);

		const toggle_panel::Rect rows[3] = {layout.tracks_row, layout.labels_row,
		layout.photos_row};
		const char* names[3] = {"Tracks", "Labels", "Photos"};
		const bool states[3] = {panel.tracks, panel.labels, panel.photos};
		for (int row = 0; row < 3; ++row) {
			const toggle_panel::Rect& r = rows[row];
			const std::string text = std::string(names[row]) +
			(states[row] ? " on" : " off");
			const font_stb::Image image = font_stb::rasterize(font, text);
			if (image.w > 0 && image.h > 0) {
				SDL_Surface* glyph = ink_surface(image, "row text");
				if (glyph != nullptr) {
					blit_glyph(canvas, glyph, r.x + 10, r.y + (r.h - image.h) / 2);
				}
			}
			// State chip: filled ink when on, outline only when off.
			const SDL_FRect chip{static_cast<float>(r.x + r.w - 28),
			static_cast<float>(r.y + (r.h - 16) / 2), 16.0f, 16.0f};
			if (states[row]) {
				SDL_RenderFillRectF(renderer, &chip);
			}
			else {
				SDL_RenderDrawRectF(renderer, &chip);
			}
		}
	}

	void draw_plane_panel(SDL_Surface* canvas, SDL_Renderer* renderer,
	const font_stb::Font& font, const plane_panel::Layout& layout,
	const std::string& identity, const track_store::Entry& entry,
	color_band::Color band, const PhotoSlot& photo, bool qr_visible)
	{
		SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_BLEND);

		// The card: opaque navy, outline one shade lighter (Issue 12's
		// dark card; Decision 0015's overlay-not-window rule holds). Its
		// texts are card_text/card_muted words, never the ink word, so
		// the probe's gear/chip/panel ink counts stay exactly where they
		// were.
		const SDL_FRect card{static_cast<float>(layout.panel.x),
		static_cast<float>(layout.panel.y),
		static_cast<float>(layout.panel.w), static_cast<float>(layout.panel.h)};
		SDL_SetRenderDrawColor(renderer, card_rgb.r, card_rgb.g, card_rgb.b, 255);
		SDL_RenderFillRectF(renderer, &card);
		SDL_SetRenderDrawColor(renderer, card_outline_rgb.r,
		card_outline_rgb.g, card_outline_rgb.b, 255);
		SDL_RenderDrawRectF(renderer, &card);

		// The band-color strip flush with the card's top: the aircraft's
		// own altitude color - main computed it on the icon's path, so
		// card and glyph always agree. A thin accent, never text on a
		// band: the yellow band would break the light text's contrast.
		const SDL_FRect strip{static_cast<float>(layout.strip.x),
		static_cast<float>(layout.strip.y),
		static_cast<float>(layout.strip.w), static_cast<float>(layout.strip.h)};
		SDL_SetRenderDrawColor(renderer, band.r, band.g, band.b, 255);
		SDL_RenderFillRectF(renderer, &strip);

		// The photo slot, three states (Issue 12, Decision 0016): the
		// decoded photo blitted through the pure fit_box letterbox, the
		// placeholder grey while nothing shows, or - tap on the slot -
		// the QR link-back over the same rect. The blit is plain
		// SDL_BlitScaled with no conversion here: make_photo_view did the
		// one conversion at decode (Issue 09's lesson). The QR encodes
		// per paint through the pure seam - cheap at these sizes - and
		// its placement and quiet zone come from plane_panel::qr_fit.
		// The tap that toggles the QR answers over the placeholder too
		// (plane_panel::tap), so the card never depends on a fetch having
		// landed to behave the same.
		bool qr_pixels = false;
		if (layout.photos) {
			if (qr_visible && photo.meta) {
				const auto bitmap = qrcode::encode(photo.meta->link);
				const plane_panel::Qr_box fit = bitmap
				? plane_panel::qr_fit(bitmap->size, layout.photo)
				: plane_panel::Qr_box{};
				if (bitmap && fit.module_px >= 2) {
					qr_pixels = true;
					// White quiet-zone square, then the dark modules -
					// the printed link verbatim (Decision 0016's link
					// back), scannable per qr_fit's own gate.
					const SDL_FRect square{
					static_cast<float>(fit.square.x),
					static_cast<float>(fit.square.y),
					static_cast<float>(fit.square.w),
					static_cast<float>(fit.square.h)};
					SDL_SetRenderDrawColor(renderer, 0xFF, 0xFF, 0xFF, 255);
					SDL_RenderFillRectF(renderer, &square);
					SDL_SetRenderDrawColor(renderer, 0x00, 0x00, 0x00, 255);
					for (int row = 0; row < bitmap->size; ++row) {
						for (int col = 0; col < bitmap->size; ++col) {
							if (!bitmap->dark[static_cast<std::size_t>(row)
							* bitmap->size + col])
							{
								continue; // the white square already stands
							}
							const SDL_FRect module{
							static_cast<float>(fit.square.x + (col + 4)
							* fit.module_px),
							static_cast<float>(fit.square.y + (row + 4)
							* fit.module_px),
							static_cast<float>(fit.module_px),
							static_cast<float>(fit.module_px)};
							SDL_RenderFillRectF(renderer, &module);
						}
					}
				}
			}
			else if (photo.view.surface != nullptr) {
				const plane_panel::Rect box = plane_panel::fit_box(
				photo.view.surface->w, photo.view.surface->h, layout.photo);
				const SDL_Rect src{0, 0, photo.view.surface->w,
				photo.view.surface->h};
				SDL_Rect dst{box.x, box.y, box.w, box.h}; // SDL may clip it
				SDL_SetSurfaceBlendMode(photo.view.surface, SDL_BLENDMODE_NONE);
				if (SDL_BlitScaled(photo.view.surface, &src, canvas, &dst) != 0) {
					std::fprintf(stderr, "chrome: blitting the photo failed: %s\n",
					SDL_GetError());
				}
			}
			if (!qr_pixels && photo.view.surface == nullptr) {
				// Placeholder grey: the box says where the photo goes;
				// the slot text below says why nothing is there.
				const SDL_FRect slot{static_cast<float>(layout.photo.x),
				static_cast<float>(layout.photo.y),
				static_cast<float>(layout.photo.w),
				static_cast<float>(layout.photo.h)};
				SDL_SetRenderDrawColor(renderer, placeholder_rgb.r,
				placeholder_rgb.g, placeholder_rgb.b, 255);
				SDL_RenderFillRectF(renderer, &slot);
			}
		}

		// Text lands inside the card only: a value wider than its cell
		// must not bleed over the map to the card's left. The clip covers
		// the blits and is cleared before returning, so later chrome is
		// whole.
		const SDL_Rect clip{layout.panel.x, layout.panel.y, layout.panel.w,
		layout.panel.h};
		SDL_SetClipRect(canvas, &clip);

		// Header: the callsign when there is one, the identity when there
		// is not - label::text_of's preference, shared - light at the
		// left, and the type designator muted at the right, "--" when
		// absent, so the callsign reads first.
		auto blit_text = [&](const font_stb::Image& image,
		color_band::Color color, int x, int y, const char* what)
		{
			if (image.w <= 0 || image.h <= 0) {
				return; // an unrenderable text drops its slot, not the card
			}
			if (SDL_Surface* glyph = text_surface(image, color, what)) {
				blit_glyph(canvas, glyph, x, y);
			}
		};
		const font_stb::Image header = font_stb::rasterize(font,
		entry.state.callsign.empty() ? identity : entry.state.callsign);
		blit_text(header, card_text_rgb, layout.header.x,
		layout.header.y + (layout.header.h - header.h) / 2, "card header");
		const font_stb::Image type_image = font_stb::rasterize(font,
		entry.state.type_designator.empty() ? "--" : entry.state.type_designator);
		blit_text(type_image, card_muted_rgb,
		layout.header.x + layout.header.w - type_image.w,
		layout.header.y + (layout.header.h - type_image.h) / 2, "card type");

		if (layout.photos) {
			// Slot text: what an empty slot means, centered - no image
			// yet, no link to show the QR of, or a link too long to scan
			// at these pixels (then its host, visibly - Decision 0016's
			// link back never goes silently unquoted).
			const char* slot_text = nullptr;
			std::string degrade;
			if (!qr_pixels && photo.view.surface == nullptr) {
				if (qr_visible) {
					slot_text = photo.meta ? nullptr : "no link";
					if (photo.meta) {
						degrade = link_host(photo.meta->link);
					}
				}
				else {
					slot_text = "no photo";
				}
			}
			if (slot_text != nullptr || !degrade.empty()) {
				const font_stb::Image text = font_stb::rasterize(font,
				slot_text != nullptr ? slot_text : degrade);
				blit_text(text, card_muted_rgb,
				layout.photo.x + (layout.photo.w - text.w) / 2,
				layout.photo.y + (layout.photo.h - text.h) / 2,
				"card photo slot text");
			}
			// Credit strip: the photographer at the left (the ToS's
			// visible credit), the link cue at the right edge (the
			// obvious affordance). Shorter once the affordance has
			// shown itself beside a real credit.
			if (photo.meta && !photo.meta->photographer.empty()) {
				const std::string by = "Photo by " + photo.meta->photographer;
				const font_stb::Image image = font_stb::rasterize(font, by);
				blit_text(image, card_muted_rgb, layout.credit.x,
				layout.credit.y + (layout.credit.h - image.h) / 2,
				"card credit");
			}
			const font_stb::Image cue = font_stb::rasterize(font,
			photo.meta ? "tap for link" : "tap the photo for a link");
			blit_text(cue, card_muted_rgb,
			layout.credit.x + layout.credit.w - cue.w,
			layout.credit.y + (layout.credit.h - cue.h) / 2, "card link cue");
		}

		// The stat grid: one cell per rect, label muted and value light
		// on a 6 px space - every field the record holds, "--" for absent
		// (0014's word), "deg" never a degree sign (the glyph rule).
		const ingest::Aircraft& state = entry.state;
		char value[64];
		auto cell = [&](const plane_panel::Rect& where, const char* label,
		const std::string& shown)
		{
			const font_stb::Image name = font_stb::rasterize(font, label);
			const font_stb::Image seen = font_stb::rasterize(font, shown);
			blit_text(name, card_muted_rgb, where.x,
			where.y + (where.h - name.h) / 2, "card stat label");
			blit_text(seen, card_text_rgb, where.x + name.w + 6,
			where.y + (where.h - seen.h) / 2, "card stat value");
		};
		cell(layout.alt, "ALT",
		state.alt_ft ? std::to_string(*state.alt_ft) + " ft" : "--");
		if (state.ground_speed_kt) {
			std::snprintf(value, sizeof value, "%.0f kt",
			*state.ground_speed_kt);
			cell(layout.spd, "SPD", value);
		}
		else {
			cell(layout.spd, "SPD", "--");
		}
		if (state.track_deg) {
			std::snprintf(value, sizeof value, "%.1f deg", *state.track_deg);
			cell(layout.hdg, "HDG", value);
		}
		else {
			cell(layout.hdg, "HDG", "--");
		}
		cell(layout.squawk, "SQUAWK", state.squawk ? *state.squawk : "--");
		cell(layout.nic, "NIC", state.nic >= 0 ? std::to_string(state.nic) : "--");
		if (state.seen_secs >= 0.0) {
			std::snprintf(value, sizeof value, "%.1f s", state.seen_secs);
			cell(layout.fix, "FIX", value);
		}
		else {
			cell(layout.fix, "FIX", "no fix");
		}
		cell(layout.hex, "HEX", state.radar_id.empty() ? "--" : state.radar_id);
		std::snprintf(value, sizeof value, "%zu pts", entry.track.size());
		cell(layout.track, "TRK", value); // 0005's cap makes 4 digits the widest
		if (state.lat && state.lon) {
			std::snprintf(value, sizeof value, "%.5f, %.5f", *state.lat,
			*state.lon);
			cell(layout.pos, "POS", value);
		}
		else {
			cell(layout.pos, "POS", "--");
		}
		SDL_SetClipRect(canvas, nullptr);
	}

	void draw_status_bar(SDL_Surface* canvas, SDL_Renderer* renderer,
	const font_stb::Font& font, const toggle_panel::Layout& layout,
	const status_bar::Stats& stats) {
		// The four texts, rasterized once; their widths are the geometry
		// input, so chip_box is called with the same numbers that get
		// blitted - no second width guess anywhere.
		const std::string texts[4] = {stats.clock_text, stats.aircraft_text,
		stats.rate_text, stats.freshest_text};
		std::vector<font_stb::Image> images;
		std::vector<int> widths;
		for (const std::string& text : texts) {
			font_stb::Image image = font_stb::rasterize(font, text);
			if (image.w <= 0 || image.h <= 0) {
				continue; // an unrenderable text drops its slot, not the chip
			}
			images.push_back(std::move(image));
			widths.push_back(images.back().w);
		}
		if (images.empty()) {
			return;
		}
		const status_bar::Chip chip = status_bar::chip_box(widths,
		status_bar::chip_text_gap_px, layout.gear);

		// The pad: opaque background_rgb so the texts read over any tile.
		// Deliberately not the ink word, and outside the gear rect by
		// chip_box's own rule, so chrome ink counts never move.
		SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_BLEND);
		const SDL_FRect pad{static_cast<float>(chip.box.x),
		static_cast<float>(chip.box.y),
		static_cast<float>(chip.box.w), static_cast<float>(chip.box.h)};
		SDL_SetRenderDrawColor(renderer, render_glue::background_rgb.r,
		render_glue::background_rgb.g, render_glue::background_rgb.b, 255);
		SDL_RenderFillRectF(renderer, &pad);
		// The hairline is ink-colored but one shade off the label ink, so
		// exact-ink-word counts (the probe's) see it as a border, not text.
		SDL_SetRenderDrawColor(renderer, 0x50, 0x5A, 0x64, 255);
		SDL_RenderDrawRectF(renderer, &pad);

		// Texts vertically centered in the bar, at chip_box's measured slots.
		for (std::size_t i = 0; i < images.size(); ++i) {
			const font_stb::Image& image = images[i];
			SDL_Surface* glyph = ink_surface(image, "chip text");
			if (glyph != nullptr) {
				blit_glyph(canvas, glyph, chip.text_x[i],
				chip.box.y + (chip.box.h - image.h) / 2);
			}
		}
	}

	void draw_legend(SDL_Surface* canvas, SDL_Renderer* renderer,
	const font_stb::Font& font, const color_band::Table& bands, int window_h) {
		// Top-left corner chrome, following toggle_panel's documented 12 px
		// margin. One row per band in table order; a row that would hang
		// past the bottom margin is dropped, never clipped (a legend cut
		// mid-glyph is the "reads as broken" case the corner avoids).
		constexpr int margin_px = 12;
		constexpr int row_h_px = 22;
		constexpr int row_gap_px = 4;
		constexpr int swatch_px = 14;

		SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_BLEND);
		int row_y = margin_px;
		for (const color_band::Band& band : bands) {
			if (row_y + row_h_px > window_h - margin_px) {
				break;
			}
			const std::string text = status_bar::range_label(band);
			const font_stb::Image image = font_stb::rasterize(font, text);
			const int text_w = image.w > 0 ? image.w : 0;
			const int pad_w = swatch_px + 8 + text_w + 8;

			// A light pad so the row reads over tiles (the gear pad's trick).
			const SDL_FRect pad{static_cast<float>(margin_px),
			static_cast<float>(row_y), static_cast<float>(pad_w),
			static_cast<float>(row_h_px)};
			SDL_SetRenderDrawColor(renderer, 0xFF, 0xFF, 0xFF, 200);
			SDL_RenderFillRectF(renderer, &pad);
			// The band's own color, swatched, with an ink outline so a pale
			// band still has an edge over the white pad.
			const SDL_FRect swatch{static_cast<float>(margin_px + 8),
			static_cast<float>(row_y + (row_h_px - swatch_px) / 2),
			static_cast<float>(swatch_px), static_cast<float>(swatch_px)};
			SDL_SetRenderDrawColor(renderer, band.color.r, band.color.g,
			band.color.b, 255);
			SDL_RenderFillRectF(renderer, &swatch);
			SDL_SetRenderDrawColor(renderer, render_glue::ink_rgb.r,
			render_glue::ink_rgb.g, render_glue::ink_rgb.b, 255);
			SDL_RenderDrawRectF(renderer, &swatch);
			if (image.w > 0 && image.h > 0) {
				SDL_Surface* glyph = ink_surface(image, "legend text");
				if (glyph != nullptr) {
					blit_glyph(canvas, glyph, margin_px + 8 + swatch_px + 8,
					row_y + (row_h_px - image.h) / 2);
				}
			}
			row_y += row_h_px + row_gap_px;
		}
	}

	void draw_highlight(SDL_Renderer* renderer, const viewport::State& v,
	double lat, double lon)
	{
		const projection::ScreenPixel at = render_glue::screen_of(v, lat, lon);
		SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_BLEND);
		SDL_SetRenderDrawColor(renderer, render_glue::highlight_rgb.r,
		render_glue::highlight_rgb.g, render_glue::highlight_rgb.b, 255);
		// Two 1 px strokes a px apart: the ring reads two px wide, and a
		// 14 px radius clears the 20 px glyph box's corners' neighborhood.
		stroke_circle(renderer, at.x, at.y, 14.0);
		stroke_circle(renderer, at.x, at.y, 15.0);
	}

}
