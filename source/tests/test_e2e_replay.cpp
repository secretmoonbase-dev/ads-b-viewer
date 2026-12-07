// test_e2e_replay.cpp - the spec's end-to-end seam (story 28): recorded
// JSONL fed through the replay adapter runs ingest -> track store exactly as
// live polling would — same parse path, captured pace, final track state
// asserted at exit. No network, no receiver, no SDL. The pace sleeps are real
// (edge fixture spans 4.2 s, live fixture 5.0 s), so this binary is the slow
// one by design. Run from the project root (make test).
#include "check.hpp"
#include "ingest.hpp"
#include "ingest_adapter.hpp"
#include "track_store.hpp"

#include <algorithm>
#include <cstdio>
#include <fstream>
#include <string>
#include <vector>

namespace {

	using check::report;

	// Prior art: test_viewer_config's message-content checks.
	bool want_error(const std::string& err, std::string_view part1, std::string_view part2) {
		return err.find(part1) != std::string_view::npos && err.find(part2) != std::string_view::npos;
	}

	const track_store::Entry* find(const track_store::Store& store, const std::string& id) {
		const auto& map = store.entries();
		const auto it = map.find(id);
		return it == map.end() ? nullptr : &it->second;
	}

	// Feed a replay into one store, collecting every loss announcement.
	struct Feed {
		track_store::Store store;
		std::vector<std::string> dropped;
		std::vector<std::string> errors;   // store refusals, should stay empty
		explicit Feed(int unheard_secs) : store(unheard_secs) {}
	};

	void feed(Feed& f, const ingest::Snapshot& snapshot) {
		const auto dropped = f.store.update(snapshot);
		if (dropped) {
			f.dropped.insert(f.dropped.end(), dropped->begin(), dropped->end());
		}
		else {
			f.errors.push_back(dropped.error());
		}
	}

}

int main() {
	// Story 2: the boundary check is ingest_adapter's, not curl's — a file
	// path or a localhost URL passes, anything else is rejected with a
	// message saying what was expected. No request is made either way.
	{
		const std::vector<std::string> accepted = {
			"/run/readsb/aircraft.json",
			"http://localhost:8080/data/aircraft.json",
			"http://127.0.0.1:8080/data/aircraft.json",
		};
		bool ok = true;
		for (const std::string& source : accepted) {
			const auto checked = ingest_adapter::check_status_source(source);
			ok = ok && checked && *checked == source;
		}
		report(ok, "file paths and localhost status sources pass the boundary check");

		const auto rejected = ingest_adapter::check_status_source("http://readsb.example.com/aircraft.json");
		report(!rejected && want_error(rejected.error(), "localhost", "expected"),
		"non-localhost status_url rejected with what was expected");
		const auto weird = ingest_adapter::check_status_source("ftp://localhost/aircraft.json");
		report(!weird, "a non-HTTP scheme is rejected too");
		report(!ingest_adapter::check_status_source(""), "an empty status_url is rejected");
	}

	// The hand-built edge fixture: a new radar id arrives, one goes absent
	// across the loss window (window 2 s), a same-callsign-different-radar-id
	// flight lands, and a truncated line must fail fast. 4.2 s of pace.
	Feed edge(2);
	const auto edge_result = ingest_adapter::replay(
	"fixtures/replay/edge-cases.jsonl", [&](const ingest::Snapshot& s) { feed(edge, s); });
	report(!edge_result && want_error(edge_result.error(), "replay line 6", "expected"),
	"truncated JSONL line rejected fast, naming the line");
	report(edge.errors.empty(), "the store never refused the fixture timeline");

	const track_store::Entry* a = find(edge.store, "AAA11");
	const track_store::Entry* b = find(edge.store, "BB222");
	const track_store::Entry* c = find(edge.store, "CC333");
	report(a != nullptr && a->track.size() == 5 && a->track.front().lat == 37.2000 &&
	a->track.back().lat == 37.2020 && a->state.alt_ft == 2500 &&
	a->state.track_deg == 90.0,
	"arriving flight kept a five-point track with its newest state");
	report(b == nullptr, "the absent flight aged out of the 2 s loss window");
	report(std::count(edge.dropped.begin(), edge.dropped.end(), "BB222") == 1,
	"loss is announced once, by update");
	report(c != nullptr && c->track.size() == 1 && c->state.callsign == "EDGE01" &&
	c->state.identity == "CC333", "same-callsign flight is keyed by its own radar id");
	report(find(edge.store, "EDGE01") == nullptr,
	"a callsign reused by a later flight never merges tracks");

	// The live-recorded fixture (2026-11-01, traffic over the receiver): real
	// readsb payloads through the same path. 5.0 s of pace. These two flights
	// held one fix through all four rewrites, so the store's dedupe rule
	// (0010 cadence: only a changed position is a new point) leaves each a
	// one-point trail — while the moving AAA11 above grew five. Dedupe at
	// replay equals dedupe live is exactly what "replay is the live path" means.
	Feed live(10);
	const auto live_result = ingest_adapter::replay(
	"fixtures/snapshots/2026-11-01/dev-replay.jsonl", [&](const ingest::Snapshot& s) { feed(live, s); });
	report(static_cast<bool>(live_result), "live-recorded fixture replays without error");
	const track_store::Entry* asa = find(live.store, "a5bb1b");
	const track_store::Entry* aal = find(live.store, "ad5480");
	report(asa != nullptr && asa->track.size() == 1 && asa->state.callsign == "ASA516" &&
	asa->state.alt_ft == 33000 && asa->state.track_deg == 145.13 &&
	asa->track.front().lat == 37.395493 &&
	aal != nullptr && aal->track.size() == 1 && aal->state.callsign == "AAL640",
	"real traffic ends keyed and trimmed, with rewrite cadence deduped to one point");
	report(live.errors.empty(), "no store refusals on the live fixture");

	// The record half of the seam: snapshots teed as JSONL and replayed back
	// must arrive identical — --record feeds --replay, --replay is --record's
	// contract. Scratch file lives under build/ (generated, never committed).
	{
		// The envelope counter rides the same round-trip: present on two
		// snapshots, absent on the third (older recorded files replay
		// counter-less, and absence must survive the record line).
		ingest::Snapshot s1;
		s1.now_secs = 200.0;
		s1.messages = 500;
		// The Issue 12 fields (gs, t, squawk) ride the same round trip:
		// present on s1/s2, absent on the ghost.
		s1.aircraft = {{"AB12CD", "ROUND1", ingest::identity_of("AB12CD", "ROUND1"),
		1200, 95.5, 271.5, "C172", "1200", 37.1, -93.3, 8, 0.5}};
		ingest::Snapshot s2;
		s2.now_secs = 200.1;
		s2.messages = 501;
		s2.aircraft = {{"AB12CD", "ROUND1", ingest::identity_of("AB12CD", "ROUND1"),
		1210, 96.25, 272.0, "C172", "1200", 37.1005, -93.3, 8, 0.1}};
		ingest::Snapshot s3;
		s3.now_secs = 200.2;
		s3.aircraft = {{"", "GHOST", ingest::identity_of("", "GHOST"),
		std::nullopt, std::nullopt, std::nullopt, std::string{}, std::nullopt,
		std::nullopt, std::nullopt, -1, -1.0}};

		const std::string scratch = "build/e2e_roundtrip.jsonl";
		std::remove(scratch.c_str());
		bool ok = true;
		for (const ingest::Snapshot& s : {s1, s2, s3}) {
			ok = ok && static_cast<bool>(ingest_adapter::record(scratch, s));
		}
		int lines = 0;
		if (ok) {
			std::ifstream in(scratch);
			std::string line;
			while (std::getline(in, line)) {
				if (!line.empty()) {
					++lines;
				}
			}
		}
		report(ok && lines == 3, "record appends one JSONL line per snapshot");

		std::vector<ingest::Snapshot> back;
		const auto round = ingest_adapter::replay(scratch, [&](const ingest::Snapshot& s) { back.push_back(s); });
		const bool same = round && back.size() == 3 &&
		back[0].now_secs == s1.now_secs && back[1].now_secs == s2.now_secs &&
		back[0].messages == 500 && back[1].messages == 501 &&
		!back[2].messages.has_value() &&
		back[0].aircraft.size() == 1 && back[0].aircraft[0].radar_id == "AB12CD" &&
		back[0].aircraft[0].callsign == "ROUND1" && back[0].aircraft[0].alt_ft == 1200 &&
		back[0].aircraft[0].track_deg == 271.5 && back[0].aircraft[0].lat == 37.1 &&
		back[1].aircraft[0].alt_ft == 1210 &&
		back[2].aircraft.size() == 1 && back[2].aircraft[0].radar_id.empty() &&
		back[2].aircraft[0].callsign == "GHOST" && !back[2].aircraft[0].alt_ft.has_value();
		report(same, "recorded snapshots replay back identical");
	}

	return check::summary("test_e2e_replay");
}
