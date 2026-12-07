#include "track_store.hpp"

#include <string>

namespace track_store {

	namespace {

		// Decision 0010: last-heard is "now - seen"; a missing "seen" (-1) means
		// heard at the snapshot time.
		double heard_at(const ingest::Aircraft& aircraft, double now_secs) {
			return now_secs - (aircraft.seen_secs < 0.0 ? 0.0 : aircraft.seen_secs);
		}

	}

	Store::Store(int unheard_secs) : unheard_secs_(unheard_secs) {}

	std::expected<std::vector<std::string>, std::string> Store::update(
	const ingest::Snapshot& snapshot)
	{
		// Snapshot times only move forward. An out-of-order "now" — a lagging
		// file read, a replay line, a producer clock step — would age out live
		// aircraft or spare unheard ones, so it is refused, once and latched:
		// the store stops guessing and every later update says the same thing.
		if (failed_ || (last_now_secs_ && snapshot.now_secs < *last_now_secs_)) {
			failed_ = true;
			return std::unexpected(refused_message(snapshot.now_secs));
		}
		last_now_secs_ = snapshot.now_secs;
		for (const ingest::Aircraft& aircraft : snapshot.aircraft) {
			Entry& entry = entries_[aircraft.identity];
			entry.state = aircraft;
			entry.last_heard_secs = heard_at(aircraft, snapshot.now_secs);
			record(entry.track, aircraft, snapshot.now_secs);
		}
		return age_out(snapshot.now_secs);
	}

	std::string Store::refused_message(double got_secs) const {
		// Fail-fast wording (ingest precedent): name the offender, state the
		// expectation, show what arrived. A refusal always follows an accepted
		// snapshot, so last_now_secs_ holds the previous time here.
		return "track_store: expected snapshot 'now' >= " +
		std::to_string(*last_now_secs_) + " (the previous snapshot's time), got " +
		std::to_string(got_secs);
	}

	std::vector<std::string> Store::age_out(double at_secs) {
		std::vector<std::string> lost;
		for (auto it = entries_.begin(); it != entries_.end();) {
			// Strictly greater: unheard for exactly the window is still inside
			// it (0005's wording reads like >=; the boundary is written down).
			const double unheard_for = at_secs - it->second.last_heard_secs;
			if (unheard_for > static_cast<double>(unheard_secs_)) {
				lost.push_back(it->first);
				it = entries_.erase(it);
			}
			else {
				++it;
			}
		}
		return lost;
	}

	void Store::record(std::vector<Point>& track, const ingest::Aircraft& aircraft,
	double at_secs)
	{
		if (!aircraft.lat || !aircraft.lon) {
			return;
		}
		// Written-down rule (0010's rewrite cadence; 0005 only says "recorded
		// position sequence"): readsb rewrites the snapshot ~1/s, so the same
		// last-known position arrives again and again — only a changed position
		// is a new point. Compared with the newest point only, exact doubles, so
		// a flight crossing an earlier coordinate records it again.
		if (!track.empty()) {
			const Point& newest = track.back();
			if (newest.lat == *aircraft.lat && newest.lon == *aircraft.lon) {
				return;
			}
		}
		// Runaway guard: the trail holds the newest max_track_points positions.
		if (track.size() >= max_track_points) {
			track.erase(track.begin());
		}
		track.push_back({*aircraft.lat, *aircraft.lon, at_secs});
	}

	void Store::restore(const std::string& identity, const ingest::Aircraft& state,
	const std::vector<Point>& track, double last_heard_secs)
	{
		entries_[identity] = Entry{state, track, last_heard_secs};
	}

	const std::map<std::string, Entry>& Store::entries() const {
		return entries_;
	}

}
