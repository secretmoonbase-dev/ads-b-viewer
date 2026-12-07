#include "toggle_panel.hpp"

namespace toggle_panel {

	namespace {

		inline constexpr int margin_px = 12;
		inline constexpr int gear_px = 36;
		inline constexpr int gap_px = 8;
		inline constexpr int panel_w_px = 220;
		inline constexpr int row_h_px = 44;
		// Panel body: 8 px padding top and bottom, one 8 px gap around each
		// of the three rows: 8 + 44 + 8 + 44 + 8 + 44 + 8 = 164.
		inline constexpr int panel_h_px = 3 * row_h_px + 4 * gap_px;

	}

	bool contains(const Rect& r, int x, int y) {
		return x >= r.x && x < r.x + r.w && y >= r.y && y < r.y + r.h;
	}

	Layout layout_for(int window_w, int window_h) {
		(void)window_h; // the chrome hangs from the top edge; height is not used
		const int gear_x = window_w - margin_px - gear_px;
		const int panel_x = window_w - margin_px - panel_w_px;
		const int panel_y = margin_px + gear_px + gap_px;
		return Layout{
		Rect{gear_x, margin_px, gear_px, gear_px},
		Rect{panel_x, panel_y, panel_w_px, panel_h_px},
		Rect{panel_x + gap_px, panel_y + gap_px, panel_w_px - 2 * gap_px, row_h_px},
		Rect{panel_x + gap_px, panel_y + gap_px * 2 + row_h_px,
		panel_w_px - 2 * gap_px, row_h_px},
		Rect{panel_x + gap_px, panel_y + gap_px * 3 + 2 * row_h_px,
		panel_w_px - 2 * gap_px, row_h_px}};
	}

	Tap tap(Panel& p, const Layout& l, int x, int y) {
		if (contains(l.gear, x, y)) {
			p.open = !p.open;
			return Tap::gear;
		}
		if (!p.open) {
			return Tap::none; // hidden rows are not hit targets
		}
		if (contains(l.tracks_row, x, y)) {
			p.tracks = !p.tracks;
			return Tap::tracks;
		}
		if (contains(l.labels_row, x, y)) {
			p.labels = !p.labels;
			return Tap::labels;
		}
		if (contains(l.photos_row, x, y)) {
			p.photos = !p.photos;
			return Tap::photos;
		}
		if (contains(l.panel, x, y)) {
			return Tap::none; // panel dead space: padding and edges, inert
		}
		p.open = false;
		return Tap::dismiss;
	}

}
