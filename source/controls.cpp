// controls.cpp - SDL event -> viewport/panel moves, frame-batched (see
// controls.hpp for the begin/handle/end contract and why touch is batched).
// One tap_at funnel decides what a tap means: gear panel first, then the
// stats sidebar with the caller's hitter (Issue 11, Decision 0015). Pure
// apart from the SDL event structs it reads: no SDL runtime calls, so
// tests feed hand-built SDL_Event structs. It never renders or fetches.
#include "controls.hpp"

#include <algorithm>
#include <cassert>
#include <cmath>

namespace controls {

	namespace {

		// A press that travels more than this many px is a drag (pan plus the
		// story 9 recenter), not a tap.
		constexpr int drag_threshold_px = 4;

		// Touch tap travel bound (Decision 0015): a finger press that
		// travels farther than this is a pan and never a tap. A tap's
		// residual pan (at most this many px, applied by end_frame) is
		// accepted jitter at the threshold - written down in 0015, not
		// fought. The duration bound beside it is config's touch_tap_ms,
		// set through set_touch_tap_ms (owner tuning knob, 2026-11-08).
		constexpr double touch_tap_max_px = 15.0;

		// Pi panel (Decision 0006): this much pinch spread change equals one
		// zoom step.
		constexpr double pinch_zoom_step_px = 60.0;

	}

	Controls::Controls(viewport::State& view, toggle_panel::Panel& panel,
	plane_panel::Panel& selection)
	: view_(view), panel_(panel), sel_(selection)
	{}

	void Controls::set_plane_hitter(
		std::function<std::optional<std::string>(int x, int y)> hitter)
	{
		plane_hitter_ = std::move(hitter);
	}

	void Controls::set_touch_tap_ms(int ms) {
		// viewer_config validated 50..1000 before this call (the schema
		// boundary); tests pass their own small numbers directly.
		touch_tap_ms_ = static_cast<Uint32>(ms);
	}

	void Controls::begin_frame() {
		frame_open_ = true;
		frame_begin_ = fingers_;
		frame_spread_ = spread();
		released_.clear();
	}

	Controls::Result Controls::handle(const SDL_Event& e) {
		// The begin/handle/end batching is the contract (see controls.hpp):
		// a handle outside a frame would silently move nothing for touch —
		// exactly the Pi bug — so misuse aborts instead.
		assert(frame_open_ && "controls: handle() requires begin_frame() first");
		switch (e.type) {
		case SDL_QUIT:
			return Result::quit;
		case SDL_MOUSEWHEEL:
			if (e.wheel.y == 0) {
				return Result::inert;
			}
			viewport::zoom_by_steps(view_, e.wheel.y > 0 ? 1 : -1);
			return Result::changed;
		case SDL_MOUSEBUTTONDOWN:
			if (e.button.button == SDL_BUTTON_LEFT) {
				drag_ = {.down = true, .origin_x = e.button.x,
				.origin_y = e.button.y, .last_x = e.button.x,
				.last_y = e.button.y};
			}
			return Result::inert;
		case SDL_MOUSEMOTION:
			if (!drag_.down) {
				return Result::inert;
			}
			viewport::pan_by_pixels(view_, e.motion.x - drag_.last_x,
			e.motion.y - drag_.last_y);
			drag_.last_x = e.motion.x;
			drag_.last_y = e.motion.y;
			if (std::abs(e.motion.x - drag_.origin_x) > drag_threshold_px ||
			std::abs(e.motion.y - drag_.origin_y) > drag_threshold_px) {
				drag_.moved = true;
			}
			return Result::changed;
		case SDL_MOUSEBUTTONUP:
			if (e.button.button != SDL_BUTTON_LEFT || !drag_.down) {
				return Result::inert;
			}
			drag_.down = false;
			if (drag_.moved) {
				return Result::recentre;
			}
			return tap_at(e.button.x, e.button.y);
		case SDL_FINGERDOWN: {
			const FingerPos press = finger_px(e);
			fingers_[e.tfinger.fingerId] = press;
			frame_begin_[e.tfinger.fingerId] = press; // same-frame motion starts here
			frame_spread_ = spread();                  // the pinch rebaselines now;
			// a re-press of a lifted finger re-baselines it: its pre-lift leg
			// is already in released_, but one leg per finger per frame is the
			// rule — the newer press is the leg the frame counts.
			presses_[e.tfinger.fingerId] = FingerPress{
			.at = press, .down_ms = e.tfinger.timestamp};
			if (fingers_.size() >= 2) {
				// A pinch is never a tap: with a second finger down, no
				// press in the gesture (this one included) may tap.
				for (auto& [id, p] : presses_) {
					p.tap_ok = false;
				}
			}
			return Result::inert;
		}
		case SDL_FINGERMOTION: {
			const auto it = fingers_.find(e.tfinger.fingerId);
			if (it == fingers_.end()) {
				return Result::inert; // motion of an unknown finger: nothing this frame did
			}
			it->second = finger_px(e);
			touch_moved_ = true;
			return Result::inert; // end_frame applies it to the map, once
		}
		case SDL_FINGERUP: {
			// SDL reports the final position in the UP event itself, so the
			// travel between the last motion event and the lift is kept.
			const FingerPos lift = finger_px(e);
			const auto it = fingers_.find(e.tfinger.fingerId);
			if (it != fingers_.end()) {
				released_[e.tfinger.fingerId] = lift; // end_frame counts up to here
				fingers_.erase(it);
			}
			frame_spread_ = spread(); // leaving is not spread change either
			const auto pit = presses_.find(e.tfinger.fingerId);
			const bool sized_tap = pit != presses_.end() && pit->second.tap_ok
			&& fingers_.empty() // the whole gesture was this one finger
			&& std::hypot(lift.first - pit->second.at.first,
			lift.second - pit->second.at.second) <= touch_tap_max_px
			&& e.tfinger.timestamp - pit->second.down_ms <= touch_tap_ms_;
			if (pit != presses_.end()) {
				presses_.erase(pit);
			}
			// The tap verdict comes before the pan bookkeeping: a sized
			// tap is a tap, not a pan - it must not trigger the recenter
			// write-back (Decision 0015). Its residual pan, at most the
			// tap threshold, stays applied by end_frame - accepted jitter,
			// written down in 0015.
			if (sized_tap) {
				touch_moved_ = false;
				return tap_at(static_cast<int>(std::lround(lift.first)),
				static_cast<int>(std::lround(lift.second)));
			}
			// same_fingers() will end this frame's pinch; the carried
			// remainder survives for the next two-finger frame.
			if (fingers_.empty() && touch_moved_) {
				touch_moved_ = false;
				return Result::recentre;
			}
			return Result::inert;
		}
		default:
			return Result::inert;
		}
	}

	Controls::Result Controls::end_frame() {
		assert(frame_open_ && "controls: end_frame() requires begin_frame() first");
		frame_open_ = false; // a second end_frame without begin would re-apply the batch
		// Pan once per frame: the average total move of the fingers down at
		// begin_frame or pressed during it — one finger pans exactly, two pan
		// by their centroid (Decision 0006). A finger pressed mid-frame counts
		// from its press; one lifted mid-frame counts up to its lift.
		double dx_px = 0.0;
		double dy_px = 0.0;
		int common = 0;
		for (const auto& [id, was] : frame_begin_) {
			auto now = fingers_.find(id);
			if (now == fingers_.end()) {
				now = released_.find(id);
			}
			if (now == released_.end()) {
				continue; // never saw this finger this frame
			}
			dx_px += now->second.first - was.first;
			dy_px += now->second.second - was.second;
			++common;
		}
		bool applied = false;
		if (common > 0 && (dx_px != 0.0 || dy_px != 0.0)) {
			viewport::pan_by_pixels(view_, dx_px / static_cast<double>(common),
			dy_px / static_cast<double>(common));
			applied = true;
		}
		// Pinch once per frame: the whole frame's spread change goes to the
		// accumulator and whole steps apply now; the remainder carries to a
		// later frame. A joining finger rebaselines (see FINGERDOWN), so only
		// spread change after it lands counts. A mid-frame lift ends the
		// pinch: the frame pans up to the lift but never zooms, so a
		// one-handed fling can't masquerade as a pinch. Each step zooms about
		// the fingertips' midpoint (Decision 0013): the old window-centre
		// anchor scaled the map around a point the fingers weren't on, so an
		// off-centre squeeze slid the content out from under them (Issue 10).
		if (fingers_.size() >= 2 && same_fingers()) {
			pinch_acc_ += spread() - frame_spread_;
			const FingerPos mid = pinch_midpoint();
			while (pinch_acc_ >= pinch_zoom_step_px) {
				viewport::zoom_about(view_, 1, mid.first, mid.second);
				pinch_acc_ -= pinch_zoom_step_px;
				applied = true;
			}
			while (pinch_acc_ <= -pinch_zoom_step_px) {
				viewport::zoom_about(view_, -1, mid.first, mid.second);
				pinch_acc_ += pinch_zoom_step_px;
				applied = true;
			}
		}
		return applied ? Result::changed : Result::inert;
	}

	Controls::FingerPos Controls::finger_px(const SDL_Event& e) const {
		// SDL reports fingertips normalized 0..1 across the window.
		return {e.tfinger.x * view_.window_w, e.tfinger.y * view_.window_h};
	}

	// The one adjudication seam (Decision 0015): the gear panel answers
	// first - its gear closes the sidebar, its rows and dead space never
	// reach the picker - then the sidebar's own rules, with the identity
	// the caller's hitter finds under the tap. One panel at a time, in
	// both directions: a selection closes the settings panel.
	Controls::Result Controls::tap_at(int x, int y) {
		const toggle_panel::Layout chrome =
		toggle_panel::layout_for(view_.window_w, view_.window_h);
		switch (toggle_panel::tap(panel_, chrome, x, y)) {
		case toggle_panel::Tap::gear:
			plane_panel::close(sel_); // the gear opens over any card, QR state and all
			return Result::changed;
		case toggle_panel::Tap::tracks:
		case toggle_panel::Tap::labels:
		case toggle_panel::Tap::photos:
			return Result::changed; // rows live inside the settings panel:
			// an open settings panel means no sidebar (the gear cleared it)
		case toggle_panel::Tap::none:
			if (panel_.open && toggle_panel::contains(chrome.panel, x, y)) {
				return Result::inert; // settings dead space: no picking through it
			}
			break; // dismissed or hidden: the map below answers
		case toggle_panel::Tap::dismiss:
			break; // settings just closed; a plane there may still be picked
		}
		const plane_panel::Layout sidebar = plane_panel::layout_for(
		view_.window_w, view_.window_h, panel_.photos); // the carve follows
		// the panel's live flag - chrome draws its slot from the same one
		const std::optional<std::string> hit =
		plane_hitter_ ? plane_hitter_(x, y) : std::nullopt;
		switch (plane_panel::tap(sel_, sidebar, hit, x, y)) {
		case plane_panel::Tap::select:
			panel_.open = false; // one panel at a time, the other direction
			return Result::changed;
		case plane_panel::Tap::photo:
			return Result::changed; // the QR link-back toggled in place (Issue 12)
		case plane_panel::Tap::deselect:
		case plane_panel::Tap::dismiss:
			return Result::changed;
		case plane_panel::Tap::none:
			return Result::inert;
		}
		return Result::inert;
	}

	Controls::FingerPos Controls::pinch_midpoint() const {
		// Centroid of the live fingertips: with two fingers (the normal
		// pinch) this is exactly their midpoint.
		double x = 0.0;
		double y = 0.0;
		for (const auto& [id, pos] : fingers_) {
			x += pos.first;
			y += pos.second;
		}
		const double n = static_cast<double>(fingers_.size());
		return {x / n, y / n};
	}

	bool Controls::same_fingers() const {
		if (fingers_.size() != frame_begin_.size()) {
			return false;
		}
		for (const auto& [id, pos] : fingers_) {
			if (frame_begin_.find(id) == frame_begin_.end()) {
				return false;
			}
		}
		return true;
	}

	double Controls::spread() const {
		if (fingers_.size() < 2) {
			return 0.0;
		}
		double widest = 0.0;
		for (const auto& [id_a, a] : fingers_) {
			for (const auto& [id_b, b] : fingers_) {
				if (id_a >= id_b) {
					continue;
				}
				widest = std::max(widest, std::hypot(a.first - b.first,
				a.second - b.second));
			}
		}
		return widest;
	}

}
