#include "check.hpp"
#include "ingest.hpp"

#include <cstddef>
#include <string>
#include <string_view>

namespace {

	using check::report;

	// Rejection assertion (viewer_config prior art): the message names the
	// offender and says what was expected.
	bool want_error(const std::string& err, std::string_view offender,
	std::string_view expectation)
	{
		return err.find(offender) != std::string::npos &&
		err.find(expectation) != std::string::npos;
	}

	// Shape taken from the 2026-11-01 live capture (Decision 0010); the
	// fixture files are gitignored, so the test carries its own copy.
	// Unknown keys (type, alt_geom, gs, nav_qnh, mlat, rssi, ...) must
	// pass through untouched.
	const char* const fixture_shape = R"({
		"now": 1793561833.000,
		"messages": 1544,
		"aircraft": [
			{"hex":"a5bb1b","type":"adsb_icao","flight":"ASA516  ","alt_baro":33000,
			"alt_geom":34475,"gs":510.7,"track":145.13,"nav_qnh":1013.6,
			"lat":37.395493,"lon":-93.031292,"nic":8,"rc":186,"seen_pos":1.513,
			"mlat":[],"tisb":[],"messages":205,"seen":1.5,"rssi":-21.0},
			{"hex":"ad5480","type":"adsb_icao","flight":"AAL640  ","alt_baro":30000,
			"alt_geom":31425,"gs":427.4,"track":282.02,
			"lat":37.305130,"lon":-92.778080,"nic":8,"rc":186,"seen_pos":35.773,
			"mlat":[],"tisb":[],"messages":81,"seen":0.1,"rssi":-20.2}
		]
	})";

	bool same_aircraft(const ingest::Aircraft& a, const ingest::Aircraft& b) {
		return a.radar_id == b.radar_id && a.callsign == b.callsign &&
		a.identity == b.identity && a.alt_ft == b.alt_ft &&
		a.ground_speed_kt == b.ground_speed_kt &&
		a.track_deg == b.track_deg &&
		a.type_designator == b.type_designator &&
		a.squawk == b.squawk && a.lat == b.lat && a.lon == b.lon &&
		a.nic == b.nic && a.seen_secs == b.seen_secs;
	}

}

int main() {
	// A real-shape snapshot validates: exact fields, 8-char callsigns
	// trimmed, identity = radar id, unknown keys ignored.
	const auto fixture = ingest::parse(fixture_shape);
	report(fixture.has_value(), "live fixture shape parses");
	if (fixture) {
		report(fixture->now_secs == 1793561833.0, "snapshot now is exact");
		report(fixture->messages == 1544, "envelope counter carries through");
		report(fixture->aircraft.size() == 2, "two aircraft in, two out");
		const ingest::Aircraft& first = fixture->aircraft[0];
		report(first.radar_id == "a5bb1b" && first.callsign == "ASA516" &&
		first.identity == "a5bb1b", "radar id keys, callsign trimmed");
		report(first.alt_ft == 33000 && first.track_deg == 145.13,
		"altitude and course carry through");
		report(first.lat == 37.395493 && first.lon == -93.031292 &&
		first.nic == 8 && first.seen_secs == 1.5, "position and trust carry");
		// gs sits in every capture since 2026-11-01 (Issue 12's correction
		// of Issue 11's data note); "t"/"squawk" simply aren't on these.
		report(first.ground_speed_kt == 510.7, "ground speed parses from gs");
		report(first.type_designator.empty() && !first.squawk,
		"absent t and squawk stay absent");
		const ingest::Aircraft& second = fixture->aircraft[1];
		report(second.radar_id == "ad5480" && second.callsign == "AAL640" &&
		second.alt_ft == 30000 && second.track_deg == 282.02 &&
		second.ground_speed_kt == 427.4 && second.seen_secs == 0.1,
		"second aircraft exact");
	}

	// trim_flight: padding gone, blanks are absence, inner space kept.
	report(ingest::trim_flight("ASA516  ") == "ASA516", "right padding trimmed");
	report(ingest::trim_flight("  AAL640") == "AAL640", "left padding trimmed");
	report(ingest::trim_flight("        ") == "", "blank label is absence");
	report(ingest::trim_flight("") == "", "empty label is absence");
	report(ingest::trim_flight("ASA 516") == "ASA 516", "inner space kept");

	// identity_of is the one place the keying rule lives (0005), so no builder
	// re-derives it: radar id first, callsign only as fallback.
	report(ingest::identity_of("a5bb1b", "ASA516") == "a5bb1b",
	"radar id wins over a callsign");
	report(ingest::identity_of("", "ASA516") == "ASA516",
	"callsign keys when the radar id is absent");

	// An empty aircraft array is a valid empty sky; a missing key is not.
	const auto empty = ingest::parse(R"({"now":1.0,"aircraft":[]})");
	report(empty && empty->aircraft.empty(), "empty sky is valid");
	report(empty && !empty->messages, "absent counter stays absent");
	const auto no_array = ingest::parse(R"({"now":1.0})");
	report(!no_array && want_error(no_array.error(),
	"'aircraft'", "array"), "missing aircraft array rejected");

	// Only hex: every optional lands as absence, identity falls back right.
	const auto minimal = ingest::parse(R"({"now":1.0,"aircraft":[{"hex":"abc123"}]})");
	report(minimal && minimal->aircraft.size() == 1, "minimal aircraft parses");
	if (minimal) {
		const ingest::Aircraft& ac = minimal->aircraft[0];
		report(ac.identity == "abc123" && ac.callsign.empty(),
		"identity is the radar id");
		report(!ac.alt_ft && !ac.track_deg && !ac.lat && !ac.lon,
		"absent optionals stay absent");
		report(!ac.ground_speed_kt && ac.type_designator.empty() && !ac.squawk,
		"gs/t/squawk absence rides the minimal path too (Issue 12)");
		report(ac.nic == -1 && ac.seen_secs == -1.0, "trust and seen absence");
	}

	// Issue 12: t and squawk parse when present. "type" ("adsb_icao") is
	// readsb's address class, never a designator. The squawk normalizes to
	// a 4-digit digit string from either producer shape.
	const auto rich = ingest::parse(
	R"({"now":1.0,"aircraft":[{"hex":"abc123","type":"adsb_icao","t":"A320","squawk":"0700"}]})");
	report(rich && rich->aircraft[0].type_designator == "A320" &&
	rich->aircraft[0].squawk == "0700", "t and squawk parse when present");
	const auto int_squawk = ingest::parse(
	R"({"now":1.0,"aircraft":[{"hex":"abc123","squawk":700}]})");
	report(int_squawk && int_squawk->aircraft[0].squawk == "0700",
	"integer squawk normalizes to 4 digits");
	const auto short_squawk = ingest::parse(
	R"({"now":1.0,"aircraft":[{"hex":"abc123","squawk":"700"}]})");
	report(short_squawk && short_squawk->aircraft[0].squawk == "0700",
	"short digit string pads to 4 digits");
	const auto bad_squawk = ingest::parse(
	R"({"now":1.0,"aircraft":[{"hex":"abc123","squawk":"12A4"}]})");
	report(!bad_squawk && want_error(bad_squawk.error(), "squawk", "digits"),
	"non-digit squawk rejected naming the expectation");
	const auto long_squawk = ingest::parse(
	R"({"now":1.0,"aircraft":[{"hex":"abc123","squawk":"12345"}]})");
	report(!long_squawk && want_error(long_squawk.error(), "squawk", "digits"),
	"five-digit squawk rejected too");
	const auto rich_markers = ingest::parse(
	R"({"now":1.0,"aircraft":[{"hex":"abc123","t":"unknown","squawk":"n/a","gs":"DLT"}]})");
	report(rich_markers && rich_markers->aircraft[0].type_designator.empty() &&
	!rich_markers->aircraft[0].squawk &&
	!rich_markers->aircraft[0].ground_speed_kt,
	"markers on t/squawk/gs land as absence, not errors");
	if (rich) {
		// The normalized string round-trips through the JSONL seam:
		// to_line writes what parse will read back unchanged.
		const auto again = ingest::parse(ingest::to_line(*rich));
		report(again && again->aircraft.size() == 1 &&
		same_aircraft(again->aircraft[0], rich->aircraft[0]),
		"t and squawk round-trip through the record line");
	}

	// Callsign fallback: no hex, identity is the trimmed callsign.
	const auto fallback = ingest::parse(R"({"now":1.0,"aircraft":[{"flight":"  N123  "}]})");
	report(fallback && fallback->aircraft[0].radar_id.empty() &&
	fallback->aircraft[0].callsign == "N123" &&
	fallback->aircraft[0].identity == "N123", "callsign keys when hex absent");

	// A blank flight beside a hex is absence, not a label.
	const auto blank = ingest::parse(R"({"now":1.0,"aircraft":[{"hex":"abc123","flight":"        "}]})");
	report(blank && blank->aircraft[0].callsign.empty() &&
	blank->aircraft[0].identity == "abc123", "blank flight is absence");

	// readsb no-value markers land as absence, never as an error (0010).
	const auto markers = ingest::parse(
	R"({"now":1.0,"aircraft":[{"hex":"abc123","alt_baro":"DLT","track":"unknown"}]})");
	report(markers && !markers->aircraft[0].alt_ft &&
	!markers->aircraft[0].track_deg, "DLT/unknown land as absence");

	// to_line: one compact line, re-parseable, absent fields omitted.
	if (fixture) {
		const std::string line = ingest::to_line(*fixture);
		report(line.find('\n') == std::string::npos, "JSONL line is one line");
		const auto again = ingest::parse(line);
		report(again.has_value(), "to_line output re-parses");
		if (again) {
			bool same = again->now_secs == fixture->now_secs &&
			again->aircraft.size() == fixture->aircraft.size();
			for (std::size_t i = 0; same && i < fixture->aircraft.size(); ++i) {
				same = same_aircraft(fixture->aircraft[i], again->aircraft[i]);
			}
			report(same, "record line round-trips exactly");
			report(again->messages == fixture->messages &&
			line.find("\"messages\":1544") != std::string::npos,
			"present counter round-trips through the record line");
		}
	}
	if (minimal) {
		const std::string line = ingest::to_line(*minimal);
		report(line.find("alt_baro") == std::string::npos &&
		line.find("null") == std::string::npos,
		"absent fields are omitted, not nulls");
		report(line.find("messages") == std::string::npos,
		"absent counter is omitted too");
		const auto again = ingest::parse(line);
		report(again && same_aircraft(again->aircraft[0],
		minimal->aircraft[0]), "minimal line round-trips");
	}

	// Malformed envelopes are rejected naming what was expected.
	const auto junk = ingest::parse("not json at all");
	report(!junk && want_error(junk.error(),
	"snapshot", "unparseable"), "unparseable text rejected");
	const auto array = ingest::parse("[1,2,3]");
	report(!array && want_error(array.error(),
	"snapshot", "JSON object"), "top-level array rejected");
	const auto no_now = ingest::parse(R"({"aircraft":[]})");
	report(!no_now && want_error(no_now.error(), "'now'", "present"),
	"missing now rejected");
	const auto now_text = ingest::parse(R"({"now":"later","aircraft":[]})");
	report(!now_text && want_error(now_text.error(), "'now'", "number"),
	"string now rejected");
	const auto array_now = ingest::parse(R"({"now":[1],"aircraft":[]})");
	report(!array_now && want_error(array_now.error(),
	"'now'", "got array"), "container now named by type");
	const auto msgs_text = ingest::parse(R"({"now":1.0,"messages":"later","aircraft":[]})");
	report(!msgs_text && want_error(msgs_text.error(),
	"'messages'", "integer"), "string counter rejected");
	const auto msgs_array = ingest::parse(R"({"now":1.0,"messages":[1],"aircraft":[]})");
	report(!msgs_array && want_error(msgs_array.error(),
	"'messages'", "got array"), "container counter named by type");

	// Malformed aircraft name the offender by index.
	const auto bad_entry = ingest::parse(R"({"now":1.0,"aircraft":["nope"]})");
	report(!bad_entry && want_error(bad_entry.error(),
	"aircraft[0]", "object"), "non-object aircraft rejected");
	const auto bad_hex = ingest::parse(R"({"now":1.0,"aircraft":[{"hex":"a"},{"hex":1}]})");
	report(!bad_hex && want_error(bad_hex.error(),
	"aircraft[1]", "'hex'"), "second offender indexed");
	const auto no_name = ingest::parse(R"({"now":1.0,"aircraft":[{"alt_baro":100}]})");
	report(!no_name && want_error(no_name.error(),
	"aircraft[0]", "identify"), "nameless aircraft rejected");
	const char* const bad_alt = R"({"now":1.0,"aircraft":[{"hex":"a","alt_baro":"banana"}]})";
	const auto bad_alt_out = ingest::parse(bad_alt);
	report(!bad_alt_out && want_error(bad_alt_out.error(),
	"'alt_baro'", "\"banana\""), "junk alt quoted back");
	report(!bad_alt_out && want_error(bad_alt_out.error(),
	"'alt_baro'", "DLT/unknown/n/a"), "expectation names the markers");
	const auto lon_only = ingest::parse(R"({"now":1.0,"aircraft":[{"hex":"a","lon":-93.0}]})");
	report(!lon_only && want_error(lon_only.error(),
	"lat", "pair"), "lon without lat rejected");
	const auto lat_text = ingest::parse(R"({"now":1.0,"aircraft":[{"hex":"a","lat":"here","lon":-93.0}]})");
	report(!lat_text && want_error(lat_text.error(),
	"'lat'", "number"), "string lat rejected");
	const auto nic_word = ingest::parse(R"({"now":1.0,"aircraft":[{"hex":"a","nic":"high"}]})");
	report(!nic_word && want_error(nic_word.error(),
	"'nic'", "integer"), "string nic rejected");
	const auto seen_flag = ingest::parse(R"({"now":1.0,"aircraft":[{"hex":"a","seen":true}]})");
	report(!seen_flag && want_error(seen_flag.error(),
	"'seen'", "number"), "boolean seen rejected");

	return check::summary("test_ingest");
}
