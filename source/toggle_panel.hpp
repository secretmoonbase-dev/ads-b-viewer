#pragma once

namespace toggle_panel {

	// The single in-app chrome (story 31): one gear-icon button that opens
	// a panel holding exactly three toggles - tracks, labels and photos
	// (the Issue 12 card's photo slot, owner request 2026-11-15). Pure
	// layout and tap handling; drawing the chrome is chrome's job.

	struct Rect {
		int x = 0;
		int y = 0;
		int w = 0;
		int h = 0;
	};

	// Half-open hit rule: the pixel at x == r.x + r.w (or y + h) belongs to
	// whatever is beyond this rect, never to it.
	bool contains(const Rect& r, int x, int y);

	// Documented chrome constants, px: 12 px window margin, 36 px gear
	// button, 8 px gaps, 220 px panel, 44 px rows.
	struct Layout {
		Rect gear;        // top-right corner
		Rect panel;       // hangs below the gear, right-aligned
		Rect tracks_row;  // first row
		Rect labels_row;  // second row
		Rect photos_row;  // third row
	};

	// The chrome geometry for a window of (window_w, window_h) px. The window
	// size is an input, never state - panel layout follows the viewport.
	Layout layout_for(int window_w, int window_h);

	// Panel state: which chrome is showing and where the switches sit.
	// Main seeds the flags from config (Decision 0004); taps drive them live.
	// photos is the live card-slot flag: the photo chain, chrome's slot and
	// the tap rules' carve all follow it once the loop has run (the loop
	// also keeps config's kv word in step, writing the file on a tap).
	struct Panel {
		bool open = false;
		bool tracks = false;
		bool labels = false;
		bool photos = false;
	};

	// What a tap did - the announced event (tell, don't ask): gear flips the
	// panel open/closed; a row tap flips only its own flag and keeps the
	// panel open; a tap outside gear and panel dismisses an open panel; a tap
	// on panel dead space or (while closed) anywhere but the gear is inert.
	enum class Tap { none, gear, tracks, labels, photos, dismiss };

	Tap tap(Panel& p, const Layout& l, int x, int y);

}
