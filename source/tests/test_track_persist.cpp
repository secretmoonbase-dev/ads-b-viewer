// test_track_persist.cpp - the reboot seam (story 26): a track store saved
// atomically to a flat file and loaded back keeps identity, state, track
// points and last-heard, so loss aging continues across a reboot; a corrupt
// file is refused with an actionable message and left in place for manual
// review. Scratch files live under build/ (generated, never committed).
// Run from the project root (make test).
#include "check.hpp"
#include "ingest.hpp"
#include "track_persist.hpp"
#include "track_store.hpp"

#include <cstdio>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

namespace {

	using check::report;

	// Prior art: test_viewer_config's message-content checks.
	bool want_error(const std::string& err, std::string_view part1, std::string_view part2) {
		return err.find(part1) != std::string_view::npos && err.find(part2) != std::string_view::npos;
	}

	// All test times and offsets are exact binary doubles (halves and
	// quarters), so round-trip comparisons against literals are exact —
	// the same rule the e2e replay fixture checks use.
	ingest::Aircraft plane(std::string_view hex, std::string_view flight,
	int alt_ft, double track_deg, double lat, double lon, double seen_secs)
	{
		ingest::Aircraft a;
		a.radar_id = hex;
		a.callsign = flight;
		a.identity = ingest::identity_of(a.radar_id, a.callsign);
		a.alt_ft = alt_ft;
		a.track_deg = track_deg;
		a.lat = lat;
		a.lon = lon;
		a.nic = 8;
		a.seen_secs = seen_secs;
		return a;
	}

	// Two snapshots, window 120: AAA11 moves (two points), BB222 holds one
	// fix. AAA11 also carries the Issue 12 fields (gs/t/squawk) — in both
	// snapshots, so the newest state rehydrates non-absent; BB222 keeps
	// them absent, so both directions of the presence rule are on disk.
	track_store::Store live_store() {
		track_store::Store store(120);
		ingest::Snapshot s1;
		s1.now_secs = 500.0;
		s1.aircraft = {plane("AAA11", "EDGE01", 3500, 90.0, 37.20, -93.28, 0.25),
		plane("BB222", "EDGE02", 3000, 270.0, 37.21, -93.29, 0.25)};
		s1.aircraft[0].ground_speed_kt = 120.5;
		s1.aircraft[0].type_designator = "C172";
		s1.aircraft[0].squawk = "1200";
		ingest::Snapshot s2;
		s2.now_secs = 501.0;
		s2.aircraft = {plane("AAA11", "EDGE01", 3510, 91.5, 37.201, -93.28, 0.5)};
		s2.aircraft[0].ground_speed_kt = 121.25;
		s2.aircraft[0].type_designator = "C172";
		s2.aircraft[0].squawk = "1200";
		store.update(s1);
		store.update(s2);
		return store;
	}

}

int main() {
	const std::string scratch = "build/track_persist.jsonl";
	std::remove(scratch.c_str());
	std::remove((scratch + ".tmp").c_str());
	std::remove((scratch + ".corrupt").c_str());

	// A save is atomic (temp + rename): after it the state file exists and no
	// .tmp leftover can be mistaken for state.
	const auto saved = track_persist::save(live_store(), scratch);
	report(static_cast<bool>(saved), "save reports success on a writable path");
	report(std::filesystem::exists(scratch) && !std::filesystem::exists(scratch + ".tmp"),
	"save leaves the state file and no .tmp leftover");

	// Round trip: identity, newest state, every point and last-heard survive.
	auto loaded = track_persist::load(120, scratch);   // not const: aging runs on it
	report(static_cast<bool>(loaded), "load reads the saved state back");
	if (loaded) {
		const auto& map = loaded->entries();
		const bool a_ok = map.count("AAA11") == 1 &&
		map.at("AAA11").track.size() == 2 &&
		map.at("AAA11").track[0].lat == 37.20 && map.at("AAA11").track[0].lon == -93.28 &&
		map.at("AAA11").track[0].at_secs == 500.0 &&
		map.at("AAA11").track[1].lat == 37.201 && map.at("AAA11").track[1].at_secs == 501.0 &&
		map.at("AAA11").state.alt_ft == 3510 && map.at("AAA11").state.track_deg == 91.5 &&
		map.at("AAA11").state.callsign == "EDGE01" &&
		map.at("AAA11").state.ground_speed_kt == 121.25 &&
		map.at("AAA11").state.type_designator == "C172" &&
		map.at("AAA11").state.squawk == "1200" &&
		map.at("AAA11").last_heard_secs == 500.5;
		const bool b_ok = map.count("BB222") == 1 && map.at("BB222").track.size() == 1 &&
		map.at("BB222").state.alt_ft == 3000 && map.at("BB222").last_heard_secs == 499.75 &&
		!map.at("BB222").state.ground_speed_kt &&
		map.at("BB222").state.type_designator.empty() &&
		!map.at("BB222").state.squawk;
		report(a_ok && b_ok && map.size() == 2,
		"loaded store keeps identity, state, both tracks and last-heard exactly");

		// Reboot is the point: persisted last-heard ages out on the first
		// snapshot past the window, announced exactly like a live loss.
		ingest::Snapshot later;
		later.now_secs = 621.5;   // AAA11 unheard 121 s, BB222 unheard 121.75 s
		const auto dropped = loaded->update(later);
		const std::vector<std::string> expected = {"AAA11", "BB222"};
		report(dropped && dropped->size() == 2 && *dropped == expected &&
		loaded->entries().empty(),
		"persisted last-heard continues loss aging across the reboot");
	}

	// A file that has never existed is a first run, not a failure.
	const auto fresh = track_persist::load(120, "build/track_persist-absent.jsonl");
	report(fresh && fresh->entries().empty(), "a missing state file loads as an empty store");

	// Old-shape lines (files saved before Issue 12, no gs/t/squawk keys)
	// rehydrate with absence: the new keys are additive-optional.
	const std::string old_shape = "build/track_persist-oldshape.jsonl";
	{
		std::ofstream out(old_shape, std::ios::trunc);
		out << R"({"identity":"OLD01","last_heard":500.0,"aircraft":{"hex":"OLD01","alt_baro":4000,"seen":0.5},"points":[]})" << '\n';
	}
	const auto aged_in = track_persist::load(120, old_shape);
	report(aged_in && aged_in->entries().size() == 1 &&
	!aged_in->entries().at("OLD01").state.ground_speed_kt &&
	aged_in->entries().at("OLD01").state.type_designator.empty() &&
	!aged_in->entries().at("OLD01").state.squawk,
	"pre-Issue-12 state lines rehydrate with the new fields absent");
	std::remove(old_shape.c_str());

	// Parked, never resumed: a corrupt line is refused naming line and
	// expectation; the bytes stay put and the load fails the same way again —
	// a human reviews, the viewer never half-resumes. Real state lines plus a
	// truncated one: the refusal must point at line 3, not shout about line 1.
	track_persist::save(live_store(), scratch + ".corrupt");
	{
		std::ofstream out(scratch + ".corrupt", std::ios::app);
		out << "{\"identity\":\"BROKEN\"\n";   // truncated JSON
	}
	const auto parked = track_persist::load(120, scratch + ".corrupt");
	report(!parked && want_error(parked.error(), "line 3", "expected"),
	"corrupt state line refused, naming the line and the expectation");
	const auto parked_again = track_persist::load(120, scratch + ".corrupt");
	report(!parked_again && std::filesystem::exists(scratch + ".corrupt"),
	"corrupt state stays on disk for manual review, the refusal repeats");

	return check::summary("test_track_persist");
}
