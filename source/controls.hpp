#pragma once

#include "plane_panel.hpp"
#include "toggle_panel.hpp"
#include "viewport.hpp"

#include <SDL2/SDL.h>
#include <functional>
#include <map>
#include <optional>
#include <string>
#include <utility>

namespace controls {

	// SDL event -> viewport/panel moves (Decision 0006's controls): wheel
	// zoom, left-drag pan with drag-recenter on release, tap on gear and
	// panel rows, two-finger pinch zoom and drag. Issue 11 adds the touch
	// tap and its adjudication: a sized finger tap (Decision 0015's
	// bounds) goes through the same tap_at funnel as the mouse click,
	// where the gear panel's and the stats sidebar's states are composed
	// — one panel at a time, both directions. The identity under the tap
	// comes from a caller-supplied hitter (set_plane_hitter); this module
	// never projects or reads the store itself. It changes state and
	// announces the kind of change; it never renders or fetches.
	//
	// Touch input is frame-batched (Pi panel finding, 2026-11-01): the panel
	// emits far more finger events per second than the loop paints frames,
	// and per-event map moves made the view chase the backlog — still moving
	// after the finger stopped, zoom steps scattered across frames. So a
	// frame drives the controls as begin_frame() -> handle() per queued
	// event -> end_frame(): finger events only update the finger table, and
	// end_frame applies each frame's accumulated pan and pinch to the
	// viewport exactly once. A finger pressed mid-frame contributes from its
	// press position; one lifted mid-frame contributes up to its lift — no
	// motion is lost, none double-applied. The caller must batch this way —
	// handle() without begin/end_frame never moves the map for touch.
	class Controls {
	public:
		enum class Result { inert, changed, recentre, quit };

		Controls(viewport::State& view, toggle_panel::Panel& panel,
		plane_panel::Panel& selection);

		// The plane under a tap, as an identity: main wires this to
		// plane_pick with the store and the viewport's anchor; unset,
		// taps simply never find a plane (the gear panel keeps working).
		void set_plane_hitter(
		std::function<std::optional<std::string>(int x, int y)> hitter);

		// Touch tap duration bound, ms (Decision 0015, amended 2026-11-08
		// by owner request): a press longer than this is a pan, never a
		// tap. viewer_config's touch_tap_ms (50..1000) is the only
		// boundary that supplies it in the app - no re-check here, the
		// projection precedent; unset, the documented default below rules
		// (the tests lean on it). The travel bound (15 px) stays a code
		// constant: the owner's tuning is about time, not distance.
		static constexpr Uint32 default_touch_tap_ms = 200;
		void set_touch_tap_ms(int ms);

		// Snapshots the live finger positions and spread as this frame's
		// baseline. Call once per frame, before handling that frame's events.
		void begin_frame();

		// Consumes one event. Quit, taps, drag-recentre and mouse drags
		// answer immediately; finger motion is pure state (Result::inert)
		// until end_frame applies it.
		Result handle(const SDL_Event& e);

		// Applies this frame's touch pan and pinch zoom to the viewport,
		// once: pan follows the fingers' centroid, and each zoom step anchors
		// at that same midpoint (Decision 0013), so the map point between
		// the fingertips stays there. Result::changed when the frame moved or
		// zoomed the map.
		Result end_frame();

	private:
		struct MouseDrag {
			bool down = false;
			bool moved = false;
			int origin_x = 0;
			int origin_y = 0;
			int last_x = 0;
			int last_y = 0;
		};

		using FingerPos = std::pair<double, double>;         // window px
		using FingerTable = std::map<int, FingerPos>;        // by SDL finger id

		// Press bookkeeping for touch tap sizing (Decision 0015): the
		// press point and the event's own timestamp - struct fields, not
		// SDL clock calls, so the purity contract holds. tap_ok goes
		// false the moment a second finger joins: a pinch is never a tap.
		struct FingerPress {
			FingerPos at{0.0, 0.0};
			Uint32 down_ms = 0;
			bool tap_ok = true;
		};

		// Normalized fingertip (SDL's 0..1) in window pixels.
		FingerPos finger_px(const SDL_Event& e) const;

		Result tap_at(int x, int y);

		// Widest pair distance among the live fingers; 0 while under two.
		double spread() const;

		// Midpoint of the live fingertips: for two fingers their midpoint,
		// for more their centroid — the pinch's zoom anchor (Decision 0013)
		// and the pan's pivot already agree on this point.
		FingerPos pinch_midpoint() const;

		// True when no finger lifted since begin_frame — a mid-frame lift
		// ends this frame's pinch (a joining finger instead rebaselines the
		// spread at its press, so it never fakes a jump).
		bool same_fingers() const;

		viewport::State& view_;
		toggle_panel::Panel& panel_;
		plane_panel::Panel& sel_;
		std::function<std::optional<std::string>(int x, int y)> plane_hitter_;
		MouseDrag drag_;
		FingerTable fingers_;    // live fingertips
		FingerTable frame_begin_; // this frame's baseline per finger
		FingerTable released_;   // lifted mid-frame, position at the lift
		std::map<int, FingerPress> presses_; // per finger, since its press
		double frame_spread_ = 0.0;                             // current pinch baseline
		// Whole pinch_zoom_step_px units zoom at end_frame; the remainder
		// carries over, so a continuous pinch zooms at a steady rate.
		double pinch_acc_ = 0.0;
		Uint32 touch_tap_ms_ = default_touch_tap_ms;
		bool touch_moved_ = false;
		bool frame_open_ = false; // begin/handle/end misuse aborts (see .cpp)
	};

}
