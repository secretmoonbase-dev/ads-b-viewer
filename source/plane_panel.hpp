#pragma once

#include "toggle_panel.hpp"

#include <optional>
#include <string>

namespace plane_panel {

	// The stats card for one tapped aircraft (Issue 11, Decision 0015;
	// redesigned by Issue 12 as the dark tar1090-style card): pure
	// geometry and tap rules, same split as toggle_panel - drawing the
	// card is chrome's job (draw_plane_panel). One panel at a time with
	// the gear panel: that cross-panel policy is composed where both
	// states meet (Controls::tap_at); this module knows only its own rects.

	using Rect = toggle_panel::Rect; // shares the half-open contains rule

	// The selection is an identity, not a borrowed entry (Decision 0015):
	// the card re-reads the store's entry every frame, so its values are
	// live; when the loss window drops the identity (Decision 0005) the
	// card just stops drawing, and a re-spawned identity re-shows it.
	// Presence of a value is what "the card is open" means. qr_visible
	// (Issue 12, Decision 0016): tapping the photo slot toggles the QR
	// link-back to the photo page; every selection change resets it.
	struct Panel {
		std::optional<std::string> selected;
		bool qr_visible = false;
	};

	// The card's rects, laid out from documented chrome constants (see
	// layout_for). Issue 12 geometry: a 280 px card hanging below the
	// gear/stats-chip row (Decision 0014) with a band-color strip flush
	// at its top, a callsign+type header, the photo slot (also the QR
	// slot), a credit strip, and a stat grid - three label/value half-
	// pairs, a fourth pair, and a full-width position row. With photos
	// off the photo and credit rects are empty (a zero-width rect never
	// contains, per toggle_panel's rule) and the grid slides up.
	struct Layout {
		bool photos = false;
		Rect panel;
		Rect strip;   // band-color accent strip, flush with the card top
		Rect header;  // callsign (or the identity), plus the type designator
		Rect photo;   // photo slot - also the QR slot; empty when photos is off
		Rect credit;  // photographer credit strip; empty when photos is off
		// Stat grid cells: half-width pairs (left/right), then full-width.
		Rect alt, spd, hdg, squawk, nic, fix, hex, track, pos;
	};

	// Geometry for a window of (window_w, window_h) px and the photos
	// flag - inputs, never state, like toggle_panel's. Right-aligned over
	// the map: 12 px margin and 8 px gaps shared with the gear chrome,
	// 280 px wide, top edge at margin + gear(36) + gap(8) = 56. The
	// stack: 6 px strip flush at the card top, 8 px pad, 26 px header,
	// 6 px gap, a 264×176 photo (the planespotters thumbnail_large ratio
	// 420×280 scales exactly into it), 2 px gap, 16 px credit, 6 px gap,
	// then the grid - five rows of 22 px on a 24 px pitch, half-cells
	// 130 px with a 4 px gutter - closed by an 8 px bottom pad: photos
	// on 372 px tall, photos off (photo and credit gone, grid at the
	// header's bottom + 6) 172.
	Layout layout_for(int window_w, int window_h, bool photos);

	// Letterbox fit (Issue 12): the biggest same-aspect box for an
	// (src_w, src_h) image inside box, centered - chrome blits inside it
	// and the rest of the photo slot stays card navy. Real thumbnail
	// sizes vary from the nominal 420×280, so this is a pure rule, not a
	// constant. A degenerate source yields an empty box.
	Rect fit_box(int src_w, int src_h, const Rect& box);

	// QR placement (Issue 12): how big a module (px) a qr_modules-wide
	// matrix can be inside the photo slot with a 4-module quiet zone per
	// side, and the centered square holding module and quiet zone
	// together. module_px < 2 means the link is too long to scan there -
	// chrome degrades visibly, since the link-back must stay obvious
	// (Decision 0016).
	struct Qr_box {
		Rect square; // module grid plus quiet zone
		int module_px = 0;
	};
	Qr_box qr_fit(int qr_modules, const Rect& photo);

	// What a tap does beside the card (tell, don't ask): a tap inside an
	// open card is inert - a plane under it is never re-picked through
	// it - except a tap on the photo slot, which toggles the QR link-
	// back (photos on only; the placeholder slot toggles too, so the
	// affordance never depends on a fetch having succeeded). A hit equal
	// to the selection deselects, a different hit selects; a tap with no
	// hit dismisses an open card; everything else is inert. select,
	// deselect and dismiss reset qr_visible. hit is the identity picked
	// at (x, y), or nullopt for no plane there. The caller applies the
	// one-panel-at-a-time close of the gear panel.
	enum class Tap { none, photo, select, deselect, dismiss };

	Tap tap(Panel& p, const Layout& l, const std::optional<std::string>& hit,
	int x, int y);

	// Closes the card outright (identity and QR state): the gear tap's
	// one-panel-at-a-time close, and any caller clearing the selection
	// outside the tap rules.
	void close(Panel& p);

}
