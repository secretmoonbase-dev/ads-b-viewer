#pragma once

#include "ingest.hpp"

#include <expected>
#include <map>
#include <optional>
#include <string>
#include <vector>

namespace track_store {

	// One recorded position on a track. "at_secs" is the snapshot time the
	// position arrived at; lat/lon is domain state, so a track survives any
	// pan or zoom (rendering projects it, 0005).
	struct Point {
		double lat = 0.0;
		double lon = 0.0;
		double at_secs = 0.0;
	};

	// What the store knows about one identity: its newest state (the icon
	// input), its polyline oldest-first (the track input — the tail fade is a
	// matter of where the renderer starts), and when it was last heard. The
	// identity itself is the map key and is stored once (0005).
	struct Entry {
		ingest::Aircraft state;
		std::vector<Point> track;
		double last_heard_secs = 0.0;
	};

	// Runaway-length guard (0005): a documented implementation constant, not a
	// config knob. A stuck radar id sheds its oldest points instead of growing.
	constexpr std::size_t max_track_points = 1000;

	// Aircraft state in, tracks out. Recording is viewport-independent: this
	// module never sees a viewport, so off-screen aircraft keep recording and
	// the viewport only ever culls rendering.
	class Store {
	public:
		// Loss window from config (track_unheard_secs), whole seconds: last heard
		// strictly more than this many seconds before a snapshot's time => plane
		// and track dropped. "Unheard for exactly the window" is still inside it
		// — written down, since 0005's wording reads like >=.
		// The int is config's type: no widening at the seam. unheard_secs is a
		// positive window by contract — viewer_config validates 1..86400 and is
		// the only boundary that builds a Store from config (projection precedent).
		explicit Store(int unheard_secs);

		// Feed one status snapshot: record positions, refresh last-heard, and
		// announce (return, sorted) the identities the loss window just dropped.
		// Snapshot times must not go backwards: an out-of-order "now" would age
		// out live aircraft or spare unheard ones, so the store refuses it,
		// latches the refusal, and every later update repeats the same message.
		std::expected<std::vector<std::string>, std::string> update(
		const ingest::Snapshot& snapshot);

		// Rehydration (story 26): the persistence wrapper hands back saved
		// entries exactly as they were — identity, state, track, last-heard.
		// It seeds state only; loss aging starts at the next update, and the
		// out-of-order latch stays untouched (no snapshot has been read yet).
		void restore(const std::string& identity, const ingest::Aircraft& state,
		const std::vector<Point>& track, double last_heard_secs);

		// Every live identity, keyed for lookup: the render pass reads both
		// state and track from the same entry. Lookup only — loss is announced by
		// update(), never diffed out of this map.
		const std::map<std::string, Entry>& entries() const;

	private:
		void record(std::vector<Point>& track, const ingest::Aircraft& aircraft,
		double at_secs);
		std::vector<std::string> age_out(double at_secs);
		std::string refused_message(double got_secs) const;

		int unheard_secs_ = 0;
		std::optional<double> last_now_secs_;   // no snapshot read yet = absence
		bool failed_ = false;
		std::map<std::string, Entry> entries_;
	};

}
