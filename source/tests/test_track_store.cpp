#include "check.hpp"
#include "track_store.hpp"

#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace {

	using check::report;

	// Rejection assertion (ingest/viewer_config prior art): the message names
	// the offender and says what was expected.
	bool want_error(const std::string& err, std::string_view offender,
	std::string_view expectation)
	{
		return err.find(offender) != std::string::npos &&
		err.find(expectation) != std::string::npos;
	}

	// Snapshot builder: the readsb shape is already proven by test_ingest, so
	// these hand-built snapshots stay short and each case names itself. The
	// identity comes from ingest's rule, never re-derived here.
	ingest::Aircraft plane(std::string radar_id, std::string callsign,
	std::optional<double> lat = {}, std::optional<double> lon = {})
	{
		ingest::Aircraft ac;
		ac.radar_id = radar_id;
		ac.callsign = callsign;
		ac.identity = ingest::identity_of(radar_id, callsign);
		ac.lat = lat;
		ac.lon = lon;
		return ac;
	}

	ingest::Snapshot sky(double now, std::vector<ingest::Aircraft> aircraft) {
		// Counter absence spelled out: the store never reads it, but the
		// aggregate's middle member is explicit, never implicit.
		return ingest::Snapshot{now, std::nullopt, std::move(aircraft)};
	}

	const track_store::Entry* found(const track_store::Store& store, const std::string& identity) {
		const auto& entries = store.entries();
		const auto it = entries.find(identity);
		return it == entries.end() ? nullptr : &it->second;
	}

}

int main() {
	// A positioned aircraft becomes a track keyed by its radar id, holding the
	// position as recorded at the snapshot time, with the plane itself live.
	{
		track_store::Store store(120);
		const auto lost = store.update(sky(1000.0, {plane("a5bb1b", "ASA516", 37.21, -93.28)}));
		report(lost && lost->empty(), "a fresh aircraft loses nothing");
		report(store.entries().size() == 1, "the aircraft is held live");
		const track_store::Entry* entry = found(store, "a5bb1b");
		report(entry != nullptr, "track keyed by radar id");
		if (entry) {
			report(entry->state.callsign == "ASA516", "newest state is kept for the icon");
			report(entry->track.size() == 1, "one snapshot, one point");
			report(entry->last_heard_secs == 1000.0, "last-heard is the snapshot time");
			if (!entry->track.empty()) {
				const track_store::Point& p = entry->track[0];
				report(p.lat == 37.21 && p.lon == -93.28 && p.at_secs == 1000.0,
				"the point is the position at snapshot time");
			}
		}
	}

	// Identity keying, fed through the real parse path (0005): radar id keys,
	// callsign is the fallback, and the same callsign on two radar ids is two
	// tracks — never one merged trail.
	{
		track_store::Store store(120);
		const auto parsed = ingest::parse(R"({"now":1000.0,"aircraft":[
			{"hex":"a5bb1b","flight":"ASA516  ","lat":37.21,"lon":-93.28},
			{"hex":"ad5480","flight":"ASA516  ","lat":38.10,"lon":-92.10},
			{"flight":"N123  ","alt_baro":4000}]})");
		report(parsed.has_value(), "keying fixture parses");
		if (parsed) {
			store.update(*parsed);
			report(store.entries().size() == 3, "two radar ids + one callsign fallback = three keys");
			const track_store::Entry* first = found(store, "a5bb1b");
			const track_store::Entry* second = found(store, "ad5480");
			const track_store::Entry* fallback = found(store, "N123");
			report(first && second, "same callsign, different radar ids stay separate");
			if (first && second) {
				report(first->track.size() == 1 && first->track[0].lat == 37.21 &&
				second->track.size() == 1 && second->track[0].lat == 38.10,
				"neither flight absorbs the other's position");
			}
			report(fallback != nullptr, "callsign keys when the radar id is absent");
			report(fallback && fallback->track.empty(),
			"a heard-but-unpositioned aircraft holds an empty track");
		}
	}

	// Loss (0005): absent from snapshots for more than the window drops the
	// plane and its track together, and the drop is announced, not polled for.
	{
		track_store::Store store(120);
		store.update(sky(1000.0, {plane("a5bb1b", "ASA516", 37.21, -93.28)}));
		store.update(sky(1060.0, {plane("a5bb1b", "ASA516", 37.22, -93.27)}));

		const auto at_window = store.update(sky(1180.0, {}));
		report(at_window && at_window->empty(), "exactly unheard_secs is still inside the window");
		report(found(store, "a5bb1b") != nullptr, "the trail survives a gap at the boundary");

		const auto gone = store.update(sky(1181.0, {}));
		report(gone && *gone == std::vector<std::string>{"a5bb1b"},
		"loss is announced by identity");
		report(store.entries().empty(), "plane and track drop together");
	}

	// Last-heard is "now - seen" (Decision 0010): an aircraft still listed in
	// the snapshot but stale past the window ages out with its trail, and a
	// missing "seen" counts as heard now rather than unheard forever.
	{
		track_store::Store store(120);
		ingest::Aircraft stale = plane("ad5480", "AAL640", 37.30, -92.77);
		stale.seen_secs = 130.0;
		const auto lost = store.update(sky(1000.0, {stale}));
		report(lost && *lost == std::vector<std::string>{"ad5480"},
		"stale past the window ages out on arrival");
		report(store.entries().empty(), "a stale plane leaves its trail behind it");

		ingest::Aircraft fresh = plane("ad5480", "AAL640", 37.30, -92.77);
		fresh.seen_secs = 30.0;
		const auto revived_update = store.update(sky(1000.0, {fresh}));
		report(revived_update && revived_update->empty(), "heard 30s ago is inside the window");
		const track_store::Entry* revived = found(store, "ad5480");
		report(revived && revived->last_heard_secs == 970.0, "last-heard is now minus seen");

		ingest::Aircraft blind = plane("f00abc", "N44", 37.10, -93.10);
		blind.seen_secs = -1.0;
		store.update(sky(1000.0, {blind}));
		report(found(store, "f00abc") != nullptr, "absent seen counts as heard now");
	}

	// readsb rewrites its snapshot about once a second: the same position twice
	// is one point, and only movement extends the trail. Dedupe is against the
	// newest point, so a flight crossing an earlier coordinate records it again.
	{
		track_store::Store store(120);
		store.update(sky(1000.0, {plane("a5bb1b", "ASA516", 37.21, -93.28)}));
		store.update(sky(1001.0, {plane("a5bb1b", "ASA516", 37.21, -93.28)}));
		store.update(sky(1002.0, {plane("a5bb1b", "ASA516", 37.22, -93.28)}));
		store.update(sky(1003.0, {plane("a5bb1b", "ASA516", 37.21, -93.28)}));

		const track_store::Entry* entry = found(store, "a5bb1b");
		report(entry && entry->track.size() == 3,
		"the same position twice is not a second point");
		if (entry && entry->track.size() == 3) {
			report(entry->track[0].at_secs == 1000.0 &&
			entry->track[1].at_secs == 1002.0 &&
			entry->track[2].at_secs == 1003.0,
			"each recorded position keeps its own snapshot time");
		}
	}

	// Length guard (0005): a stuck radar id sheds its oldest points instead of
	// growing past max_track_points. 1040 distinct positions in => the newest
	// 1000 out, oldest 40 gone.
	{
		track_store::Store store(120);
		constexpr int recorded = static_cast<int>(track_store::max_track_points) + 40;
		for (int i = 0; i < recorded; ++i) {
			store.update(sky(1000.0 + i, {plane("ad5480", "STUCK", 37.0 + i * 0.001, -93.0)}));
		}

		const track_store::Entry* entry = found(store, "ad5480");
		report(entry && entry->track.size() == track_store::max_track_points,
		"the trail is capped at the documented constant");
		if (entry && entry->track.size() == track_store::max_track_points) {
			report(entry->track.front().at_secs == 1040.0, "the oldest points are the ones shed");
			report(entry->track.back().at_secs == 2039.0, "the newest position is always kept");
			report(entry->track.front().lat != entry->track.back().lat,
			"the retained trail is still a trail");
		}
	}

	// Recording is viewport-independent (0005): distance from the anchor is not
	// an input to this module, so an off-screen aircraft records exactly like
	// one overhead, and its trail is intact when a later snapshot leaves it out.
	{
		track_store::Store store(120);
		store.update(sky(1000.0, {
		plane("a5bb1b", "ATHOME", 37.21, -93.29),
		plane("ad5480", "OFFSCREEN", 47.21, -83.28)}));
		const track_store::Entry* at_home = found(store, "a5bb1b");
		const track_store::Entry* offscreen = found(store, "ad5480");
		report(at_home && offscreen && at_home->track.size() == 1 &&
		offscreen->track.size() == 1, "off-screen records like on-screen");

		store.update(sky(1010.0, {plane("a5bb1b", "ATHOME", 37.22, -93.29)}));
		const track_store::Entry* restored = found(store, "ad5480");
		report(restored && restored->track.size() == 1 &&
		restored->track[0].lat == 47.21 &&
		restored->track[0].at_secs == 1000.0,
		"the unrendered trail is still there, point for point");
	}

	// Snapshot times only move forward. A snapshot whose "now" is older than the
	// last accepted one would age out live aircraft or spare unheard ones, so it
	// is refused outright — and the refusal latches, because a store with a
	// broken clock has no honest way to keep guessing.
	{
		track_store::Store store(120);
		report(store.update(sky(1000.0, {plane("a5bb1b", "ASA516", 37.21, -93.28)})).has_value(),
		"an in-order snapshot is accepted");

		const auto backdated = store.update(sky(999.0, {plane("a5bb1b", "ASA516", 37.99, -93.99)}));
		report(!backdated, "a backdated snapshot is refused");
		report(!backdated && want_error(backdated.error(),
		"expected snapshot 'now' >= 1000.000000", "got 999.000000"),
		"the refusal names both times");

		const track_store::Entry* untouched = found(store, "a5bb1b");
		report(untouched && untouched->track.size() == 1 &&
		untouched->track[0].at_secs == 1000.0, "a refused snapshot records nothing");

		report(!store.update(sky(1010.0, {})), "the refusal latches, even for a newer snapshot");
	}

	// A callsign-keyed aircraft later seen with a radar id changes key. 0005
	// forbids merging the two flights, so they stay separate trails and the
	// callsign orphan ages out on the loss window's own schedule.
	{
		track_store::Store store(120);
		store.update(sky(1000.0, {plane("", "ASA516", 37.21, -93.28)}));
		store.update(sky(1010.0, {plane("a5bb1b", "ASA516", 37.22, -93.27)}));

		report(store.entries().size() == 2, "a rekey does not merge the flights");
		const track_store::Entry* orphan = found(store, "ASA516");
		const track_store::Entry* rekeyed = found(store, "a5bb1b");
		report(orphan && orphan->track.size() == 1 &&
		orphan->track[0].at_secs == 1000.0, "the callsign trail keeps only its own point");
		report(rekeyed && rekeyed->track.size() == 1 &&
		rekeyed->track[0].at_secs == 1010.0, "the radar id trail starts fresh");

		const auto lost = store.update(sky(1121.0, {plane("a5bb1b", "ASA516", 37.23, -93.26)}));
		report(lost && *lost == std::vector<std::string>{"ASA516"},
		"the orphan ages out while the rekeyed flight stays live");
		report(found(store, "a5bb1b") != nullptr, "the rekeyed flight's trail is untouched");
	}

	return check::summary("test_track_store");
}
