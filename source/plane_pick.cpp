// plane_pick.cpp - nearest-icon-center hit test (Issue 11, Decision 0015).
// Pure: it reads entries through the store's lookup interface and projects
// with the painters' own formula; it never renders, fetches or culls.
#include "plane_pick.hpp"

#include <cmath>

namespace plane_pick {

	std::optional<std::string> pick(const track_store::Store& store,
	const viewport::State& view, projection::WorldPixel anchor, int x, int y)
	{
		std::optional<std::string> best;
		double best_dist = 0.0;
		for (const auto& [identity, entry] : store.entries()) {
			if (!entry.state.lat || !entry.state.lon) {
				continue; // no position: nowhere on screen, never hit
			}
			const projection::ScreenPixel at = projection::to_screen(
			projection::to_world(*entry.state.lat, *entry.state.lon,
			view.zoom), anchor, view.window_w, view.window_h);
			const double dist = std::hypot(at.x - static_cast<double>(x),
			at.y - static_cast<double>(y));
			if (dist > static_cast<double>(hit_radius_px)) {
				continue;
			}
			// Strict < keeps the first identity at an equal distance: the
			// map iterates by identity, so the winner is the
			// lexicographically first one.
			if (!best || dist < best_dist) {
				best = identity;
				best_dist = dist;
			}
		}
		return best;
	}

}
