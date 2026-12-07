// test_toggle_panel.cpp - the in-app chrome seam (stories 31, 32): exactly one
// gear-icon panel holding exactly the tracks, labels and photos toggles
// (photos joined 2026-11-15, owner request). Layout and tap handling are pure
// here; drawing the chrome is chrome's job.
// Run from the project root (make test).
#include "check.hpp"
#include "toggle_panel.hpp"

using check::report;

int main() {
	// Layout, worked example for a 1280x800 window (documented constants:
	// 12 px margin, 36 px gear, 8 px gaps, 220 px panel, 44 px rows).
	// Gear in the top-right corner; panel hangs below it, right-aligned.
	const auto l = toggle_panel::layout_for(1280, 800);
	report(l.gear.x == 1232 && l.gear.y == 12 && l.gear.w == 36 && l.gear.h == 36,
	"gear sits in the top-right corner");
	report(l.panel.x == 1048 && l.panel.y == 56 &&
	l.panel.w == 220 && l.panel.h == 164, "panel hangs below the gear");
	report(l.tracks_row.x == 1056 && l.tracks_row.y == 64 &&
	l.tracks_row.w == 204 && l.tracks_row.h == 44, "tracks row is the panel's first row");
	report(l.labels_row.x == 1056 && l.labels_row.y == 116 &&
	l.labels_row.w == 204 && l.labels_row.h == 44, "labels row is the panel's second row");
	report(l.photos_row.x == 1056 && l.photos_row.y == 168 &&
	l.photos_row.w == 204 && l.photos_row.h == 44, "photos row is the panel's third row");
	// There are exactly three rows - the panel holds exactly the three toggles.
	// (Struct shape is the guarantee: no fourth row member exists.)

	// Rectangles are half-open: the far edge belongs to the next rect.
	report(toggle_panel::contains(l.gear, 1232, 12), "rect contains its near corner");
	report(toggle_panel::contains(l.gear, 1267, 47), "rect contains its last pixel");
	report(!toggle_panel::contains(l.gear, 1268, 12), "rect excludes its far x edge");
	report(!toggle_panel::contains(l.gear, 1232, 48), "rect excludes its far y edge");

	// Tapping the gear opens the panel; tapping it again closes it.
	toggle_panel::Panel p{false, true, true};
	const auto opened = toggle_panel::tap(p, l, 1250, 30);
	report(opened == toggle_panel::Tap::gear && p.open, "gear tap opens the panel");
	const auto closed = toggle_panel::tap(p, l, 1250, 30);
	report(closed == toggle_panel::Tap::gear && !p.open, "gear tap closes the panel");

	// While open, a row tap flips only its own flag and keeps the panel open
	// (story 32: switches drive the map live).
	p.open = true;
	p.tracks = true;
	p.labels = true;
	const auto flipped = toggle_panel::tap(p, l, 1100, 80);
	report(flipped == toggle_panel::Tap::tracks &&
	!p.tracks && p.labels && p.open, "tracks row flips only tracks");
	const auto labels_flip = toggle_panel::tap(p, l, 1100, 130);
	report(labels_flip == toggle_panel::Tap::labels &&
	!p.tracks && !p.labels && p.open, "labels row flips only labels");
	const auto photos_flip = toggle_panel::tap(p, l, 1100, 190);
	report(photos_flip == toggle_panel::Tap::photos &&
	!p.tracks && !p.labels && p.photos && p.open, "photos row flips only photos");

	// A tap on the panel's dead space (not a row) leaves everything alone.
	const auto dead = toggle_panel::tap(p, l, 1050, 58);
	report(dead == toggle_panel::Tap::none && p.open && !p.tracks && !p.labels,
	"panel dead space changes nothing");

	// A tap outside gear and panel dismisses an open panel (story 31: the
	// menu is transient chrome, not a second window).
	const auto dismissed = toggle_panel::tap(p, l, 400, 400);
	report(dismissed == toggle_panel::Tap::dismiss && !p.open,
	"tap outside the chrome dismisses the open panel");

	// While closed, taps anywhere but the gear do nothing - hidden rows are
	// not live hit targets, and the flags survive untouched.
	p.tracks = true;
	const auto idle = toggle_panel::tap(p, l, 1100, 80);
	report(idle == toggle_panel::Tap::none && !p.open && p.tracks,
	"closed panel: row taps are inert");
	const auto idle2 = toggle_panel::tap(p, l, 400, 400);
	report(idle2 == toggle_panel::Tap::none && !p.open && p.tracks,
	"closed panel: outside taps are inert");

	return check::summary("test_toggle_panel");
}
