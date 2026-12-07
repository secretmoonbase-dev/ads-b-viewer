// test_plane_panel.cpp - the stats card's geometry and tap rules
// (Issue 11, Decision 0015; Issue 12's geometry v2: the photo slot and
// its QR toggle, the letterbox fit, the QR fit). Pure module; drawing is
// chrome's, picking is plane_pick's - this test hands hits in as plain
// optional strings.
#include "check.hpp"
#include "plane_panel.hpp"

using check::report;

int main() {
	// Layout, photos on, worked example for a 1280x800 window: the card
	// hangs right-aligned below the gear/chip row at 988,56 (12 px
	// margin, 8 px gaps, 280 px wide). Stack from the top: 6 px strip,
	// 8 px pad, 26 px header, 6 px gap, a 264x176 photo (420x280 scales
	// in exactly), 2 px to the 16 px credit, 6 px to the grid - five
	// rows of 22 px on a 24 px pitch, half-cells 130 wide with a 4 px
	// gutter - and an 8 px bottom pad: 372 tall.
	const auto l = plane_panel::layout_for(1280, 800, true);
	report(l.panel.x == 988 && l.panel.y == 56 && l.panel.w == 280 &&
	l.panel.h == 372, "the photos-on card hangs right-aligned below the gear row");
	report(l.strip.x == 988 && l.strip.y == 56 && l.strip.w == 280 &&
	l.strip.h == 6, "the band strip is flush with the card top");
	report(l.header.x == 996 && l.header.y == 70 && l.header.w == 264 &&
	l.header.h == 26, "the header sits inside the pad, under the strip");
	report(l.photo.x == 996 && l.photo.y == 102 && l.photo.w == 264 &&
	l.photo.h == 176, "the photo slot spans the inner width, 420x280 to scale");
	report(l.credit.x == 996 && l.credit.y == 280 && l.credit.w == 264 &&
	l.credit.h == 16, "the credit strip rides 2 px under the photo");
	report(l.alt.x == 996 && l.alt.y == 302 && l.alt.w == 130 &&
	l.alt.h == 22, "the grid starts 6 px under the credit, left half-cell");
	report(l.spd.x == 1130 && l.spd.y == 302, "the right half-cell sits across the gutter");
	report(l.hdg.y == 326 && l.squawk.y == 326, "second row follows the 24 px pitch");
	report(l.nic.y == 350 && l.fix.y == 350, "third row: NIC and FIX");
	report(l.hex.y == 374 && l.track.y == 374, "fourth row: HEX and TRK");
	report(l.pos.x == 996 && l.pos.y == 398 && l.pos.w == 264 &&
	l.pos.h == 22 && l.pos.y + l.pos.h + 8 == l.panel.y + l.panel.h,
	"the full-width POS row closes the grid, leaving the bottom pad");
	report(l.panel.y + l.panel.h <= 800, "the card fits the window it lays out");

	// Layout, photos off: the photo and credit rects collapse to empty
	// (a zero-width rect never contains), the grid slides up under the
	// header, and the card gives back 200 px of height.
	const auto bare = plane_panel::layout_for(1280, 800, false);
	report(bare.panel.h == 172 && bare.panel.y + bare.panel.h == 228,
	"the photos-off card is 172 tall");
	report(bare.photo.w == 0 && bare.credit.w == 0 &&
	!toggle_panel::contains(bare.photo, 1100, 110) &&
	!toggle_panel::contains(bare.credit, 1100, 110),
	"the collapsed photo and credit rects never contain");
	report(bare.alt.y == 102 && bare.pos.y == 198 &&
	bare.pos.y + bare.pos.h + 8 == bare.panel.y + bare.panel.h,
	"the grid slides up under the header with photos off");

	// Selection from nothing: a hit selects (Decision 0015: tap a plane,
	// its card opens).
	plane_panel::Panel p;
	const auto sel = plane_panel::tap(p, l, std::string{"AAL123"}, 300, 400);
	report(sel == plane_panel::Tap::select && p.selected == "AAL123",
	"a hit opens the card with that identity");

	// Tap another plane: the card switches to it.
	const auto sw = plane_panel::tap(p, l, std::string{"BAW456"}, 310, 410);
	report(sw == plane_panel::Tap::select && p.selected == "BAW456",
	"a hit on another plane switches the selection");

	// A tap inside the open card, outside the photo slot, is inert even
	// over a plane beneath it - a plane under the card is never re-picked
	// through it. (The header strip: inside the panel, clear of the photo.)
	const auto inside = plane_panel::tap(p, l, std::string{"AAL123"}, 1100, 75);
	report(inside == plane_panel::Tap::none && p.selected == "BAW456",
	"the open card's non-photo interior stays inert");
	report(toggle_panel::contains(l.panel, 1100, 75) &&
	!toggle_panel::contains(l.photo, 1100, 75),
	"the inert tap really is inside the panel and off the photo");
	// The far half-open edge belongs to the map, not to the card.
	const auto edge = plane_panel::tap(p, l, std::string{"AAL123"}, 987, 200);
	report(edge == plane_panel::Tap::select && p.selected == "AAL123",
	"a tap just left of the card picks through the map");

	// The photo slot (Issue 12): a tap there toggles the QR link-back in
	// place - the selection is kept, and a plane under the slot is not
	// re-picked or deselected even when the hit says so. Toggle twice,
	// back to the photo.
	const int px = l.photo.x + l.photo.w / 2;
	const int py = l.photo.y + l.photo.h / 2;
	const auto qr_on = plane_panel::tap(p, l, std::string{"AAL123"}, px, py);
	report(qr_on == plane_panel::Tap::photo && p.qr_visible &&
	p.selected == "AAL123", "the photo tap shows the QR, selection kept");
	const auto qr_off = plane_panel::tap(p, l, std::string{"AAL123"}, px, py);
	report(qr_off == plane_panel::Tap::photo && !p.qr_visible,
	"a second photo tap brings the photo back");

	// A new selection starts on the photo, not the QR; deselecting and
	// dismissing clear the QR state with the selection.
	p.qr_visible = true;
	const auto switched = plane_panel::tap(p, l, std::string{"FFT321"}, 300, 400);
	report(switched == plane_panel::Tap::select && p.selected == "FFT321" &&
	!p.qr_visible, "switching selection resets the QR");
	const auto gone2 = plane_panel::tap(p, l, std::string{"FFT321"}, 300, 400);
	report(gone2 == plane_panel::Tap::deselect && !p.selected && !p.qr_visible,
	"the same plane under a second tap closes the card and its QR");
	p.selected = "UAE789";
	p.qr_visible = true;
	const auto gone = plane_panel::tap(p, l, std::nullopt, 500, 500);
	report(gone == plane_panel::Tap::dismiss && !p.selected && !p.qr_visible,
	"a hitless tap dismisses the open card, QR state and all");

	// Closed card: a hitless tap changes nothing, and the un-drawn rect
	// is not a shield - the photo place selects like any other point,
	// QR branch only answers to an open card.
	const auto quiet = plane_panel::tap(p, l, std::nullopt, px, py);
	report(quiet == plane_panel::Tap::none && !p.selected,
	"a hitless tap with the card closed is inert");
	const auto through = plane_panel::tap(p, l, std::string{"GHI789"}, px, py);
	report(through == plane_panel::Tap::select && p.selected == "GHI789",
	"a closed card never shields a plane under its photo place");

	// Photos off: the photo place is plain interior again - inert inside
	// an open card, no QR branch to reach.
	plane_panel::Panel b;
	b.selected = "ZZZ";
	const auto old_spot = plane_panel::tap(b, bare, std::nullopt, px, py);
	report(old_spot == plane_panel::Tap::none && b.selected == "ZZZ" &&
	!b.qr_visible, "with photos off the photo place is plain interior");

	// close() clears identity and QR together (the gear-close branch).
	b.qr_visible = true;
	plane_panel::close(b);
	report(!b.selected && !b.qr_visible, "close empties the panel: identity and QR");

	// fit_box (Issue 12 letterbox): the nominal 420x280 thumbnail fills
	// the slot exactly; off-size sources scale on one axis and center on
	// the other; a degenerate source fits nowhere.
	const auto exact = plane_panel::fit_box(420, 280, l.photo);
	report(exact.x == 996 && exact.y == 102 && exact.w == 264 &&
	exact.h == 176, "the nominal thumbnail fills the slot exactly");
	const auto wide = plane_panel::fit_box(500, 250, l.photo);
	report(wide.w == 264 && wide.h == 132 && wide.x == 996 && wide.y == 124,
	"a 2:1 source letterboxes top and bottom, centered");
	const auto tall = plane_panel::fit_box(200, 400, l.photo);
	report(tall.w == 88 && tall.h == 176 && tall.x == 1084 && tall.y == 102,
	"a portrait source letterboxes left and right, centered");
	report(plane_panel::fit_box(0, 100, l.photo).w == 0,
	"a degenerate source fits nowhere");

	// qr_fit (Issue 12): a 33-module matrix (a typical photo-page link)
	// takes 4 px modules in the 264x176 slot - 41 with the quiet zone,
	// 176/41 = 4 - and the module-plus-quiet square centers in the slot.
	const auto q = plane_panel::qr_fit(33, l.photo);
	report(q.module_px == 4 && q.square.w == 164 && q.square.h == 164 &&
	q.square.x == 1046 && q.square.y == 108,
	"a 33-module QR centers at 4 px per module, quiet zone counted");
	// A longer link still lands above the chrome degrade line (2 px):
	// 41 modules + quiet = 49 across, 176/49 = 3 px modules.
	const auto long_link = plane_panel::qr_fit(41, l.photo);
	report(long_link.module_px == 3 && long_link.square.w == 147,
	"a long link's QR still keeps scannable 3 px modules");
	// No room at all: an empty square, module 0 - chrome degrades visibly.
	const auto cramped = plane_panel::qr_fit(33, plane_panel::Rect{0, 0, 40, 40});
	report(cramped.module_px == 0 && cramped.square.w == 0,
	"a QR that cannot fit reports no modules, not a smeared one");

	return check::summary("test_plane_panel");
}
