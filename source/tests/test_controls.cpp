// test_controls.cpp - the frame batching of controls (the Pi panel finding,
// 2026-11-01): finger events only fill the finger table; the viewport moves
// once per frame at end_frame, pinch zoom arrives in whole steps, a finger
// joining mid-frame never fakes a pinch, and nothing moves the map after
// the finger lifts. Plus the Issue 11 tap path (Decision 0015): the sized
// touch tap through the adjudication seam - select, switch, dismiss, and
// one panel at a time with the gear panel. controls.cpp is pure over the
// SDL event structs, so this test hand-builds them — make test stays free
// of the SDL runtime.
#include "check.hpp"
#include "controls.hpp"
#include "plane_panel.hpp"
#include "toggle_panel.hpp"
#include "viewport.hpp"

#include <SDL2/SDL.h>
#include <cmath>
#include <optional>
#include <string>

using check::report;

namespace {

	viewport::State make_view() {
		return viewport::State{.anchor_lat = 37.5, .anchor_lon = -93.0,
		.zoom = 12, .zoom_min = 10, .zoom_max = 16, .window_w = 1000,
		.window_h = 800};
	}

	SDL_Event touch(SDL_EventType type, SDL_TouchID id, double x, double y,
	Uint32 ts = 0)
	{
		SDL_Event e{};
		e.tfinger.type = type;
		e.tfinger.fingerId = id;
		e.tfinger.x = static_cast<float>(x);
		e.tfinger.y = static_cast<float>(y);
		e.tfinger.timestamp = ts;
		return e;
	}

	SDL_Event mouse(SDL_EventType type, int x, int y) {
		SDL_Event e{};
		e.button.type = type;
		e.button.button = SDL_BUTTON_LEFT;
		e.button.x = x;
		e.button.y = y;
		return e;
	}

	SDL_Event motion(int x, int y) {
		SDL_Event e{};
		e.motion.type = SDL_MOUSEMOTION;
		e.motion.x = x;
		e.motion.y = y;
		return e;
	}

	SDL_Event wheel(int steps) {
		SDL_Event e{};
		e.wheel.type = SDL_MOUSEWHEEL;
		e.wheel.y = static_cast<Sint16>(steps);
		return e;
	}

	bool same_anchor(const viewport::State& a, const viewport::State& b) {
		return std::abs(a.anchor_lat - b.anchor_lat) < 1e-9
		&& std::abs(a.anchor_lon - b.anchor_lon) < 1e-9;
	}

	// A batched frame pans the viewport exactly like one pan_by_pixels of
	// the finger's total travel — no more (backlog double-applied) and no
	// less (dropped events).
	void one_finger_pans_once() {
		viewport::State view = make_view();
		toggle_panel::Panel panel;
		plane_panel::Panel sel;
		controls::Controls c(view, panel, sel);

		c.begin_frame();
		report(c.handle(touch(SDL_FINGERDOWN, 1, 0.5, 0.5))
		== controls::Controls::Result::inert, "finger down is inert");
		report(c.handle(touch(SDL_FINGERMOTION, 1, 0.53, 0.5))
		== controls::Controls::Result::inert, "finger motion is inert until end_frame");
		report(c.handle(touch(SDL_FINGERMOTION, 1, 0.55, 0.5))
		== controls::Controls::Result::inert, "second motion still inert");
		report(view.zoom == 12, "finger events zoom nothing");
		report(c.end_frame() == controls::Controls::Result::changed,
		"end_frame applies the batch");

		viewport::State reference = make_view();
		viewport::pan_by_pixels(reference, 50.0, 0.0); // 0.5 -> 0.55 of 1000 px
		report(same_anchor(view, reference),
		"one finger pans exactly its total, applied once");

		c.begin_frame();
		report(c.end_frame() == controls::Controls::Result::inert,
		"a second end_frame with no new events does nothing");
		report(same_anchor(view, reference), "the map does not keep moving");
	}

	void pinch_zooms_in_whole_steps_at_frame_end() {
		viewport::State view = make_view();
		toggle_panel::Panel panel;
		plane_panel::Panel sel;
		controls::Controls c(view, panel, sel);

		c.begin_frame();
		c.handle(touch(SDL_FINGERDOWN, 1, 0.3, 0.5));
		c.handle(touch(SDL_FINGERDOWN, 2, 0.7, 0.5)); // spread 400 px
		// Seven widening pairs, +20 px spread each: 140 px total.
		for (int i = 1; i <= 7; ++i) {
			c.handle(touch(SDL_FINGERMOTION, 1, 0.3 - 0.01 * i, 0.5));
			c.handle(touch(SDL_FINGERMOTION, 2, 0.7 + 0.01 * i, 0.5));
		}
		report(view.zoom == 12, "no zoom during the frame's handle calls");
		report(c.end_frame() == controls::Controls::Result::changed,
		"end_frame applies the pinch");
		report(view.zoom == 14, "140 px of spread = two whole 60 px steps");

		c.begin_frame();
		report(c.end_frame() == controls::Controls::Result::inert,
		"the 20 px remainder carries without zooming");
		report(view.zoom == 14, "zoom unchanged across an idle frame");
	}

	// Decision 0013: the pinch zooms about its midpoint, so a symmetric
	// squeeze whose midpoint sits 200 px right of the window centre keeps
	// the map point under the fingertips. The old zoom_by_steps anchored at
	// the window centre and slid that point out from under the fingers —
	// the panel's "still a little wonky" (Issue 10).
	void the_pinch_zooms_about_its_midpoint() {
		viewport::State view = make_view(); // 1000x800: centre (500, 400)
		toggle_panel::Panel panel;
		plane_panel::Panel sel;
		controls::Controls c(view, panel, sel);

		c.begin_frame();
		c.handle(touch(SDL_FINGERDOWN, 1, 0.5, 0.5)); // (500, 400)
		c.handle(touch(SDL_FINGERDOWN, 2, 0.9, 0.5)); // (900, 400); midpoint (700, 400)
		// Symmetric widening: the centroid travels 0, so only the zoom moves.
		for (int i = 1; i <= 7; ++i) {
			c.handle(touch(SDL_FINGERMOTION, 1, 0.5 - 0.01 * i, 0.5));
			c.handle(touch(SDL_FINGERMOTION, 2, 0.9 + 0.01 * i, 0.5));
		}
		report(c.end_frame() == controls::Controls::Result::changed,
		"the off-centre squeeze applies its pinch");
		report(view.zoom == 14, "the squeeze still zooms its whole 60 px steps");
		viewport::State reference = make_view();
		viewport::zoom_about(reference, 1, 700.0, 400.0);
		viewport::zoom_about(reference, 1, 700.0, 400.0);
		report(same_anchor(view, reference),
		"the map point under the fingertips stayed under the fingertips");
	}

	void two_finger_centroid_pans_once() {
		viewport::State view = make_view();
		toggle_panel::Panel panel;
		plane_panel::Panel sel;
		controls::Controls c(view, panel, sel);

		c.begin_frame();
		c.handle(touch(SDL_FINGERDOWN, 1, 0.3, 0.5));
		c.handle(touch(SDL_FINGERDOWN, 2, 0.7, 0.5));
		// Both fingers travel +30 px right; the spread never changes.
		c.handle(touch(SDL_FINGERMOTION, 1, 0.33, 0.5));
		c.handle(touch(SDL_FINGERMOTION, 2, 0.73, 0.5));
		report(c.end_frame() == controls::Controls::Result::changed,
		"end_frame applies the centroid pan");
		viewport::State reference = make_view();
		viewport::pan_by_pixels(reference, 30.0, 0.0);
		report(same_anchor(view, reference),
		"two fingers pan their centroid total, not 2x it");
		report(view.zoom == 12, "constant spread zooms nothing");
	}

	void a_joining_finger_never_fakes_a_pinch() {
		viewport::State view = make_view();
		toggle_panel::Panel panel;
		plane_panel::Panel sel;
		controls::Controls c(view, panel, sel);

		c.begin_frame();
		c.handle(touch(SDL_FINGERDOWN, 1, 0.3, 0.5));
		c.handle(touch(SDL_FINGERDOWN, 2, 0.7, 0.5));
		// A third finger lands mid-frame far from the pair: the spread jumps
		// 400 -> 650 px, but the baseline rebaselines at the press, so no
		// pinch happened — and every finger down shares the pan average.
		c.handle(touch(SDL_FINGERDOWN, 3, 0.95, 0.5));
		c.handle(touch(SDL_FINGERMOTION, 1, 0.33, 0.5));
		c.handle(touch(SDL_FINGERMOTION, 2, 0.73, 0.5));
		report(c.end_frame() == controls::Controls::Result::changed,
		"the fingers down still pan");
		report(view.zoom == 12, "a spread jump from a joining finger zooms nothing");
		viewport::State reference = make_view();
		viewport::pan_by_pixels(reference, 20.0, 0.0); // (30 + 30 + 0) / 3
		report(same_anchor(view, reference),
		"the centroid averages every finger down, joined one included");
	}

	void nothing_moves_after_the_finger_lifts() {
		viewport::State view = make_view();
		toggle_panel::Panel panel;
		plane_panel::Panel sel;
		controls::Controls c(view, panel, sel);

		c.begin_frame();
		c.handle(touch(SDL_FINGERDOWN, 1, 0.5, 0.5));
		c.handle(touch(SDL_FINGERMOTION, 1, 0.55, 0.5));
		report(c.end_frame() == controls::Controls::Result::changed,
		"the dragged frame applies");
		const viewport::State after_drag = view;

		c.begin_frame();
		report(c.handle(touch(SDL_FINGERUP, 1, 0.55, 0.5))
		== controls::Controls::Result::recentre, "lift after a drag recentres");
		report(c.handle(touch(SDL_FINGERMOTION, 1, 0.6, 0.5))
		== controls::Controls::Result::inert, "stale motion of a lifted finger is inert");
		report(c.end_frame() == controls::Controls::Result::inert,
		"the frame after the lift applies nothing");
		report(same_anchor(view, after_drag), "the map stopped with the finger");
	}

	void wheel_and_drag_apply_immediately() {
		viewport::State view = make_view();
		toggle_panel::Panel panel;
		plane_panel::Panel sel;
		controls::Controls c(view, panel, sel);

		c.begin_frame();
		report(c.handle(wheel(1)) == controls::Controls::Result::changed,
		"wheel announces changed");
		report(view.zoom == 13, "wheel zooms now, not at end_frame");
		c.handle(mouse(SDL_MOUSEBUTTONDOWN, 500, 400));
		report(c.handle(motion(540, 400)) == controls::Controls::Result::changed,
		"drag motion announces changed");
		viewport::State reference = make_view();
		viewport::zoom_by_steps(reference, 1); // the wheel zoomed the view first
		viewport::pan_by_pixels(reference, 40.0, 0.0); // 40 px pan at zoom 13
		report(same_anchor(view, reference),
		"the drag has panned before end_frame, not batched by it");
		report(c.handle(mouse(SDL_MOUSEBUTTONUP, 540, 400))
		== controls::Controls::Result::recentre, "drag release announces recentre");
		report(c.end_frame() == controls::Controls::Result::inert,
		"mouse input leaves nothing for end_frame to apply");
	}

	void a_lift_counts_travel_up_to_the_lift() {
		viewport::State view = make_view();
		toggle_panel::Panel panel;
		plane_panel::Panel sel;
		controls::Controls c(view, panel, sel);

		c.begin_frame();
		c.handle(touch(SDL_FINGERDOWN, 1, 0.5, 0.5)); // press at 500 px
		c.handle(touch(SDL_FINGERMOTION, 1, 0.53, 0.5)); // last motion at 530 px
		report(c.handle(touch(SDL_FINGERUP, 1, 0.56, 0.5))
		== controls::Controls::Result::recentre, "the lifted drag recentres");
		report(c.end_frame() == controls::Controls::Result::changed,
		"the frame still applies the travel up to the lift");
		viewport::State reference = make_view();
		viewport::pan_by_pixels(reference, 60.0, 0.0); // press 500 -> lift 560
		report(same_anchor(view, reference),
		"the FINGERUP event's own position ends the leg, not the last motion event");
	}

	void a_mid_frame_lift_ends_the_pinch() {
		viewport::State view = make_view();
		toggle_panel::Panel panel;
		plane_panel::Panel sel;
		controls::Controls c(view, panel, sel);

		c.begin_frame();
		c.handle(touch(SDL_FINGERDOWN, 1, 0.3, 0.5));
		c.handle(touch(SDL_FINGERDOWN, 2, 0.7, 0.5)); // spread 400 px
		c.handle(touch(SDL_FINGERMOTION, 1, 0.25, 0.5));
		c.handle(touch(SDL_FINGERMOTION, 2, 0.75, 0.5)); // spread 500 px mid-frame
		c.handle(touch(SDL_FINGERUP, 2, 0.75, 0.5)); // lift mid-frame
		report(c.end_frame() == controls::Controls::Result::inert,
		"a frame with a lift zooms nothing");
		report(view.zoom == 12, "100 px of spread before the lift ends the pinch");
	}

	void the_pinch_remainder_carries_across_a_joining_finger() {
		viewport::State view = make_view();
		toggle_panel::Panel panel;
		plane_panel::Panel sel;
		controls::Controls c(view, panel, sel);

		c.begin_frame();
		c.handle(touch(SDL_FINGERDOWN, 1, 0.3, 0.5));
		c.handle(touch(SDL_FINGERDOWN, 2, 0.7, 0.5)); // spread 400 px
		c.handle(touch(SDL_FINGERMOTION, 1, 0.28, 0.5));
		c.handle(touch(SDL_FINGERMOTION, 2, 0.72, 0.5)); // spread 440 px
		report(c.end_frame() == controls::Controls::Result::inert,
		"40 px of spread carries without zooming");
		report(view.zoom == 12, "no whole step yet");

		c.begin_frame();
		c.handle(touch(SDL_FINGERDOWN, 3, 0.95, 0.5)); // rebaselines spread to 670 px
		c.handle(touch(SDL_FINGERMOTION, 1, 0.25, 0.5));
		c.handle(touch(SDL_FINGERMOTION, 2, 0.75, 0.5)); // spread 700 px: +30 now
		report(c.end_frame() == controls::Controls::Result::changed,
		"the carried 40 px combines with this frame's 30 px");
		report(view.zoom == 13, "the carried remainder earned its step");
	}

	void gear_tap_and_quit_pass_through() {
		viewport::State view = make_view();
		toggle_panel::Panel panel{.open = false, .tracks = true, .labels = true};
		plane_panel::Panel sel;
		controls::Controls c(view, panel, sel);

		const toggle_panel::Layout layout =
		toggle_panel::layout_for(1000, 800);
		const int gear_x = layout.gear.x + layout.gear.w / 2;
		const int gear_y = layout.gear.y + layout.gear.h / 2;
		c.begin_frame();
		c.handle(mouse(SDL_MOUSEBUTTONDOWN, gear_x, gear_y));
		report(c.handle(mouse(SDL_MOUSEBUTTONUP, gear_x, gear_y))
		== controls::Controls::Result::changed, "a gear tap announces changed");
		report(panel.open, "the gear tap opened the panel");
		SDL_Event quit{};
		quit.type = SDL_QUIT;
		report(c.handle(quit) == controls::Controls::Result::quit,
		"SDL_QUIT announces quit");
	}

	// Issue 11, Decision 0015: a sized finger tap - one finger, whole
	// gesture, <= 15 px travel, <= touch_tap_ms (default 200) - goes
	// through the same tap_at
	// funnel as a mouse click. The hitter stands in for plane_pick.
	void a_sized_finger_tap_selects_and_switches() {
		viewport::State view = make_view();
		toggle_panel::Panel panel;
		plane_panel::Panel sel;
		controls::Controls c(view, panel, sel);
		c.set_plane_hitter([](int x, int y) -> std::optional<std::string> {
			if (x == 500 && y == 400) {
				return std::optional<std::string>{"AAA"};
			}
			if (x == 300 && y == 400) {
				return std::optional<std::string>{"BBB"};
			}
			return std::nullopt; // the map elsewhere: no plane there
		});

		c.begin_frame();
		c.handle(touch(SDL_FINGERDOWN, 1, 0.5, 0.5, 1000));
		report(c.handle(touch(SDL_FINGERUP, 1, 0.5, 0.5, 1150))
		== controls::Controls::Result::changed, "a still 150 ms tap announces changed");
		report(sel.selected == "AAA", "the tap selected the plane under the finger");

		// Tap another plane: the sidebar switches to it, no close first.
		c.begin_frame();
		c.handle(touch(SDL_FINGERDOWN, 1, 0.3, 0.5, 2000));
		c.handle(touch(SDL_FINGERUP, 1, 0.3, 0.5, 2100));
		report(sel.selected == "BBB", "a tap on another plane switches the selection");

		// Tap the same identity again: the sidebar closes.
		c.begin_frame();
		c.handle(touch(SDL_FINGERDOWN, 1, 0.3, 0.5, 3000));
		c.handle(touch(SDL_FINGERUP, 1, 0.3, 0.5, 3100));
		report(!sel.selected, "a second tap on the same identity closes the sidebar");

		// Re-open on AAA, then tap empty map: dismissed.
		c.begin_frame();
		c.handle(touch(SDL_FINGERDOWN, 1, 0.5, 0.5, 4000));
		c.handle(touch(SDL_FINGERUP, 1, 0.5, 0.5, 4100));
		report(sel.selected == "AAA", "the sidebar reopened");
		c.begin_frame();
		c.handle(touch(SDL_FINGERDOWN, 1, 0.1, 0.1, 5000));
		report(c.handle(touch(SDL_FINGERUP, 1, 0.1, 0.1, 5100))
		== controls::Controls::Result::changed, "a hitless tap announces changed");
		report(!sel.selected, "a tap on empty map dismisses the sidebar");
	}

	// A press that misses either bound is a pan (or nothing), never a tap:
	// Decision 0015's sizing, and a two-finger gesture is never a tap at all.
	void an_undersized_gesture_is_never_a_tap() {
		viewport::State view = make_view();
		toggle_panel::Panel panel;
		plane_panel::Panel sel;
		controls::Controls c(view, panel, sel);
		c.set_plane_hitter([](int, int) {
			return std::optional<std::string>{"AAA"}; // a plane everywhere
		});

		c.begin_frame(); // too slow: 400 ms, perfectly still
		c.handle(touch(SDL_FINGERDOWN, 1, 0.5, 0.5, 0));
		report(c.handle(touch(SDL_FINGERUP, 1, 0.5, 0.5, 400))
		== controls::Controls::Result::inert, "a 400 ms press is not a tap");
		report(!sel.selected, "the slow press never selected");

		c.begin_frame(); // too far: 50 px between press and lift
		c.handle(touch(SDL_FINGERDOWN, 1, 0.5, 0.5, 0));
		report(c.handle(touch(SDL_FINGERUP, 1, 0.55, 0.5, 100))
		== controls::Controls::Result::inert, "a 50 px press is not a tap");
		report(!sel.selected, "the far press never selected");

		c.begin_frame(); // two fingers, each individually still and brief
		c.handle(touch(SDL_FINGERDOWN, 1, 0.5, 0.5, 0));
		c.handle(touch(SDL_FINGERDOWN, 2, 0.6, 0.5, 50));
		c.handle(touch(SDL_FINGERUP, 1, 0.5, 0.5, 100));
		c.handle(touch(SDL_FINGERUP, 2, 0.6, 0.5, 150));
		report(!sel.selected, "a two-finger gesture never taps, however still its fingers");

		// The owner's knob (Decision 0015 amended): the default 200 ms
		// rejects a 250 ms press; raise the bound and that press taps.
		c.begin_frame();
		c.handle(touch(SDL_FINGERDOWN, 1, 0.5, 0.5, 0));
		report(c.handle(touch(SDL_FINGERUP, 1, 0.5, 0.5, 250))
		== controls::Controls::Result::inert,
		"the 200 ms default rejects a 250 ms press");
		report(!sel.selected, "the 250 ms press never selected at the default");
		c.set_touch_tap_ms(500);
		c.begin_frame();
		c.handle(touch(SDL_FINGERDOWN, 1, 0.5, 0.5, 0));
		report(c.handle(touch(SDL_FINGERUP, 1, 0.5, 0.5, 250))
		== controls::Controls::Result::changed,
		"a raised bound makes the same press a tap");
		report(sel.selected == "AAA", "set_touch_tap_ms raises the duration bound");
	}

	// One panel at a time, both directions, and the settings panel's
	// footprint is never a picking window onto the map below it.
	void tap_rules_keep_one_panel_at_a_time() {
		viewport::State view = make_view();
		toggle_panel::Panel panel;
		plane_panel::Panel sel;
		controls::Controls c(view, panel, sel);
		int picks = 0;
		c.set_plane_hitter([&](int, int) {
			++picks;
			return std::optional<std::string>{"AAA"};
		});

		// Gear tap with the sidebar open: settings opens, sidebar closes.
		sel.selected = "AAA";
		const toggle_panel::Layout chrome = toggle_panel::layout_for(1000, 800);
		const int gx = chrome.gear.x + chrome.gear.w / 2;
		const int gy = chrome.gear.y + chrome.gear.h / 2;
		c.begin_frame();
		c.handle(mouse(SDL_MOUSEBUTTONDOWN, gx, gy));
		report(c.handle(mouse(SDL_MOUSEBUTTONUP, gx, gy))
		== controls::Controls::Result::changed, "a gear tap announces changed");
		report(panel.open && !sel.selected, "the gear opens over an open sidebar");
		report(picks == 0, "the gear tap never reaches the picker");

		// Tap a plane with settings open: the sidebar opens, settings closes.
		c.begin_frame();
		c.handle(mouse(SDL_MOUSEBUTTONDOWN, 300, 400));
		report(c.handle(mouse(SDL_MOUSEBUTTONUP, 300, 400))
		== controls::Controls::Result::changed, "a map tap announces changed");
		report(sel.selected == "AAA" && !panel.open,
		"picking a plane closes the settings panel");
		report(picks == 1, "the map tap went through the picker once");

		// Settings dead space (inside the panel, above the rows): inert,
		// and the picker is never consulted through it.
		panel.open = true;
		sel.selected.reset();
		const int dx = chrome.panel.x + 4; // panel y 56: two px in, above the
		const int dy = chrome.panel.y + 2; // tracks row that starts at 64
		c.begin_frame();
		c.handle(mouse(SDL_MOUSEBUTTONDOWN, dx, dy));
		report(c.handle(mouse(SDL_MOUSEBUTTONUP, dx, dy))
		== controls::Controls::Result::inert, "settings dead space stays inert");
		report(!sel.selected && picks == 1, "no picking through the settings panel");

		// The open sidebar's interior is inert even with a plane under it.
		panel.open = false;
		sel.selected = "ZZZ";
		const plane_panel::Layout side = plane_panel::layout_for(1000, 800,
		false);
		const int sx = side.panel.x + 100;
		const int sy = side.panel.y + 100;
		c.begin_frame();
		c.handle(mouse(SDL_MOUSEBUTTONDOWN, sx, sy));
		report(c.handle(mouse(SDL_MOUSEBUTTONUP, sx, sy))
		== controls::Controls::Result::inert, "the open sidebar's interior is inert");
		report(sel.selected == "ZZZ",
		"a plane under the sidebar is not re-picked through it");
	}

	// Issue 12: with photos on, a tap on the card's photo slot toggles the
	// QR link-back in place - changed, but no selection change and no
	// picking through the card. With photos off the same spot is plain
	// interior again (the carve follows the panel's live photos flag). The
	// gear's one-panel-at-a-time close takes the QR state with it.
	void a_photo_tap_toggles_the_qr_linkback() {
		viewport::State view = make_view();
		toggle_panel::Panel panel;
		plane_panel::Panel sel;
		controls::Controls c(view, panel, sel);
		int picks = 0;
		c.set_plane_hitter([&](int, int) {
			++picks;
			return std::optional<std::string>{"AAA"}; // a plane everywhere
		});
		panel.photos = true; // the settings row's flag, seeded like main does
		sel.selected = "AAA";
		const plane_panel::Layout side = plane_panel::layout_for(1000, 800,
		true);
		const int px = side.photo.x + side.photo.w / 2;
		const int py = side.photo.y + side.photo.h / 2;

		c.begin_frame();
		c.handle(mouse(SDL_MOUSEBUTTONDOWN, px, py));
		report(c.handle(mouse(SDL_MOUSEBUTTONUP, px, py))
		== controls::Controls::Result::changed, "the photo tap announces changed");
		report(sel.qr_visible && sel.selected == "AAA",
		"the photo tap toggled the QR in place, selection kept");
		// The hitter says "AAA" - the same identity, which outside the
		// photo carve would deselect. Inside the photo slot the QR toggle
		// adjudicates first: the picker's answer is consulted and ignored.
		report(picks == 1, "the photo carve outranks a hit that would deselect");

		c.begin_frame();
		c.handle(mouse(SDL_MOUSEBUTTONDOWN, px, py));
		c.handle(mouse(SDL_MOUSEBUTTONUP, px, py));
		report(!sel.qr_visible, "a second photo tap brings the photo back");

		// Photos off (a flag flip on the panel, as its row tap does): the
		// same coordinates are inside the card but not a photo slot -
		// inert, as any interior tap.
		panel.photos = false;
		c.begin_frame();
		c.handle(mouse(SDL_MOUSEBUTTONDOWN, px, py));
		report(c.handle(mouse(SDL_MOUSEBUTTONUP, px, py))
		== controls::Controls::Result::inert,
		"with photos off the photo slot's old place is plain interior");

		// The gear close clears the QR state with the selection (Issue 12
		// meeting Decision 0015's one-panel rule): reopen with QR showing,
		// tap the gear.
		panel.photos = true;
		sel.qr_visible = true;
		const toggle_panel::Layout gear = toggle_panel::layout_for(1000, 800);
		c.begin_frame();
		c.handle(mouse(SDL_MOUSEBUTTONDOWN, gear.gear.x + gear.gear.w / 2,
		gear.gear.y + gear.gear.h / 2));
		report(c.handle(mouse(SDL_MOUSEBUTTONUP, gear.gear.x + gear.gear.w / 2,
		gear.gear.y + gear.gear.h / 2))
		== controls::Controls::Result::changed, "the gear tap still announces changed");
		report(panel.open && !sel.selected && !sel.qr_visible,
		"the gear closes the card and its QR state together");
	}

}

int main() {
	one_finger_pans_once();
	pinch_zooms_in_whole_steps_at_frame_end();
	the_pinch_zooms_about_its_midpoint();
	two_finger_centroid_pans_once();
	a_joining_finger_never_fakes_a_pinch();
	nothing_moves_after_the_finger_lifts();
	wheel_and_drag_apply_immediately();
	a_lift_counts_travel_up_to_the_lift();
	a_mid_frame_lift_ends_the_pinch();
	the_pinch_remainder_carries_across_a_joining_finger();
	gear_tap_and_quit_pass_through();
	a_sized_finger_tap_selects_and_switches();
	an_undersized_gesture_is_never_a_tap();
	tap_rules_keep_one_panel_at_a_time();
	a_photo_tap_toggles_the_qr_linkback();
	return check::summary("test_controls");
}
