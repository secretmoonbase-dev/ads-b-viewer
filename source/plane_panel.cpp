// plane_panel.cpp - stats card geometry and tap rules (Issue 11,
// Decision 0015; Issue 12 geometry v2). Pure: rects from window size and
// the photos flag, selection and QR state from taps; no SDL, no store, no
// pixels - those live at the seams around this module.
#include "plane_panel.hpp"

#include <algorithm>
#include <cmath>

namespace plane_panel {

	namespace {

		inline constexpr int margin_px = 12; // shared with toggle_panel
		inline constexpr int gear_px = 36;   // the top row it hangs below
		inline constexpr int gap_px = 8;     // shared with toggle_panel
		inline constexpr int panel_w_px = 280;
		inline constexpr int pad_px = 8;
		// The Issue 12 stack, top to bottom (layout_for comments the math):
		inline constexpr int strip_h_px = 6;      // band-color accent, flush top
		inline constexpr int header_h_px = 26;
		inline constexpr int photo_w_px = 264;    // panel_w - 2*pad: the inner width
		inline constexpr int photo_h_px = 176;    // 420x280 scales in exactly
		inline constexpr int credit_h_px = 16;
		inline constexpr int photo_gap_px = 6;    // header -> photo
		inline constexpr int credit_gap_px = 2;   // photo -> credit
		inline constexpr int grid_gap_px = 6;     // credit (or header) -> grid
		inline constexpr int row_h_px = 22;
		inline constexpr int row_pitch_px = 24;   // label above value in 22, 2 to spare
		inline constexpr int stat_rows = 5;       // 4 half-cell pairs + full-width POS
		inline constexpr int cell_w_px = 130;
		inline constexpr int gutter_px = 4;       // 130 + 4 + 130 = the inner 264
		inline constexpr int in_w_px = panel_w_px - 2 * pad_px; // 264
		inline constexpr int grid_h_px =
		(stat_rows - 1) * row_pitch_px + row_h_px; // 4*24 + 22 = 118
		// photos on: 6 + 8 + 26 + 6 + 176 + 2 + 16 + 6 + 118 + 8 = 372
		inline constexpr int panel_h_photos_px = strip_h_px + pad_px +
		header_h_px + photo_gap_px + photo_h_px + credit_gap_px +
		credit_h_px + grid_gap_px + grid_h_px + pad_px;
		// photos off: 6 + 8 + 26 + 6 + 118 + 8 = 172
		inline constexpr int panel_h_bare_px = strip_h_px + pad_px +
		header_h_px + grid_gap_px + grid_h_px + pad_px;

	}

	Layout layout_for(int window_w, int window_h, bool photos) {
		(void)window_h; // hangs from the top edge, like the gear's panel
		const int x = window_w - margin_px - panel_w_px;
		const int y = margin_px + gear_px + gap_px;
		Layout l;
		l.photos = photos;
		l.panel = Rect{x, y, panel_w_px, photos ? panel_h_photos_px : panel_h_bare_px};
		l.strip = Rect{x, y, panel_w_px, strip_h_px};
		l.header = Rect{x + pad_px, y + strip_h_px + pad_px, in_w_px, header_h_px};
		const int header_bottom = y + strip_h_px + pad_px + header_h_px;
		if (photos) {
			l.photo = Rect{x + pad_px, header_bottom + photo_gap_px,
			photo_w_px, photo_h_px};
			l.credit = Rect{x + pad_px, l.photo.y + photo_h_px + credit_gap_px,
			in_w_px, credit_h_px};
		}
		else {
			l.photo = Rect{x + pad_px, header_bottom, 0, 0}; // never contains
			l.credit = Rect{x + pad_px, header_bottom, 0, 0};
		}
		const int grid_y = (photos ? l.credit.y + credit_h_px : header_bottom) +
		grid_gap_px;
		const int lx = x + pad_px;
		const int rx = x + pad_px + cell_w_px + gutter_px;
		l.alt = Rect{lx, grid_y, cell_w_px, row_h_px};
		l.spd = Rect{rx, grid_y, cell_w_px, row_h_px};
		l.hdg = Rect{lx, grid_y + row_pitch_px, cell_w_px, row_h_px};
		l.squawk = Rect{rx, grid_y + row_pitch_px, cell_w_px, row_h_px};
		l.nic = Rect{lx, grid_y + 2 * row_pitch_px, cell_w_px, row_h_px};
		l.fix = Rect{rx, grid_y + 2 * row_pitch_px, cell_w_px, row_h_px};
		l.hex = Rect{lx, grid_y + 3 * row_pitch_px, cell_w_px, row_h_px};
		l.track = Rect{rx, grid_y + 3 * row_pitch_px, cell_w_px, row_h_px};
		l.pos = Rect{lx, grid_y + 4 * row_pitch_px, in_w_px, row_h_px};
		return l;
	}

	Rect fit_box(int src_w, int src_h, const Rect& box) {
		if (src_w <= 0 || src_h <= 0 || box.w <= 0 || box.h <= 0) {
			return Rect{box.x, box.y, 0, 0}; // degenerate source: no box to fill
		}
		// The one scale that fits both ways, applied to both axes so the
		// aspect holds; the rounded px are clamped back inside the slot
		// against rounding noise.
		const double scale = std::min(static_cast<double>(box.w) / src_w,
		static_cast<double>(box.h) / src_h);
		const int w = std::clamp(static_cast<int>(std::lround(scale * src_w)),
		1, box.w);
		const int h = std::clamp(static_cast<int>(std::lround(scale * src_h)),
		1, box.h);
		return Rect{box.x + (box.w - w) / 2, box.y + (box.h - h) / 2, w, h};
	}

	Qr_box qr_fit(int qr_modules, const Rect& photo) {
		const int side = qr_modules + 8; // the quiet zone, 4 modules per side
		const int module_px = std::min(photo.h / side, photo.w / side);
		if (module_px < 1) {
			return Qr_box{Rect{photo.x, photo.y, 0, 0}, 0}; // no room at all
		}
		const int square_px = module_px * side;
		return Qr_box{Rect{photo.x + (photo.w - square_px) / 2,
		photo.y + (photo.h - square_px) / 2, square_px, square_px}, module_px};
	}

	Tap tap(Panel& p, const Layout& l, const std::optional<std::string>& hit,
	int x, int y)
	{
		if (p.selected && toggle_panel::contains(l.panel, x, y)) {
			// The photo slot answers inside the card - the QR link-back
			// toggle (Issue 12) - and it toggles whatever is drawn there,
			// photo or placeholder, so the affordance never depends on a
			// fetch having landed. The rest of the interior stays inert:
			// a plane under the card is never re-picked through it.
			if (l.photos && toggle_panel::contains(l.photo, x, y)) {
				p.qr_visible = !p.qr_visible;
				return Tap::photo;
			}
			return Tap::none;
		}
		if (hit) {
			if (p.selected == *hit) {
				close(p);
				return Tap::deselect;
			}
			p.selected = *hit;
			p.qr_visible = false; // a fresh card starts on the photo, not the QR
			return Tap::select;
		}
		if (p.selected) {
			close(p);
			return Tap::dismiss;
		}
		return Tap::none;
	}

	void close(Panel& p) {
		p.selected.reset();
		p.qr_visible = false;
	}

}
