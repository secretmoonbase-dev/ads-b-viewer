#include "check.hpp"
#include "status_bar.hpp"

#include <cmath>
#include <cstdlib>
#include <ctime>
#include <optional>
#include <string>
#include <vector>

namespace {

	using check::report;

	// The config defaults ratified in 0006, same home as test_viewport:
	// zoom 12 in a 768 px window, so in_viewport sees a known frame.
	const double home_lat = 37.21;
	const double home_lon = -93.29;

	viewport::State home_view() {
		viewport::State v;
		v.anchor_lat = home_lat;
		v.anchor_lon = home_lon;
		v.zoom = 12;
		v.zoom_min = 10;
		v.zoom_max = 16;
		v.window_w = 768;
		v.window_h = 768;
		return v;
	}

	// Hand-built aircraft in the store's input type: identity through
	// ingest's own rule (0005). lat/lon stay absent unless the caller sets
	// them - the store accepts a position-less entry.
	ingest::Aircraft plane(const std::string& id, double seen_secs) {
		ingest::Aircraft ac;
		ac.radar_id = id;
		ac.identity = ingest::identity_of(id, "");
		ac.seen_secs = seen_secs;
		return ac;
	}

	// A store fed with exactly one snapshot of these aircraft.
	track_store::Store fed_store(const std::vector<ingest::Aircraft>& fleet)
	{
		track_store::Store store(60);
		const ingest::Snapshot snap{.now_secs = 100.0, .aircraft = fleet};
		(void)store.update(snap);
		return store;
	}

}

int main() {
	// The clock renders a snapshot's "now" in the host's zone; the test pins
	// its zone to UTC so the expected string is a fact, not a geography
	// lesson. status_bar itself never reads a wall clock.
	::setenv("TZ", "UTC", 1);
	::tzset();
	// sample (Issue 06): state in, state out; every accepted snapshot
	// rebaselines, so a poisoned pair spoils one pair, not the run.
	{
		// Steady stream: 6 messages over 1 measured second.
		const status_bar::Msg_rate prev{.messages = 1000, .now_secs = 100.0};
		const ingest::Snapshot snap{.now_secs = 101.0, .messages = 1006};
		const auto rate = status_bar::sample(prev, snap);
		report(rate.per_s && std::fabs(*rate.per_s - 6.0) < 1e-9,
		"a steady stream measures delta messages over delta seconds");
		report(rate.messages == 1006 && rate.now_secs == 101.0,
		"the measured pair rebaselines to the newest snapshot");
	}
	{
		// Counter reset (readsb restart): unknown, never a negative rate.
		const status_bar::Msg_rate prev{.messages = 2000, .now_secs = 100.0};
		const ingest::Snapshot snap{.now_secs = 101.0, .messages = 5};
		const auto rate = status_bar::sample(prev, snap);
		report(!rate.per_s, "a counter reset reports unknown, never a negative rate");
		report(rate.messages == 5,
		"a reset rebaselines: the next pair measures from the new count");
	}
	{
		// Same-"now" rewrite of the status file: unknown, never divide by zero.
		const status_bar::Msg_rate prev{.messages = 1000, .now_secs = 100.0};
		const ingest::Snapshot snap{.now_secs = 100.0, .messages = 1005};
		const auto rate = status_bar::sample(prev, snap);
		report(!rate.per_s,
		"a same-now rewrite reports unknown, never divides by zero");
		report(rate.now_secs == 100.0 && rate.messages == 1005,
		"a same-now pair still rebaselines the counter");
	}
	{
		// First counter of the run (fresh start, or after a counter-less
		// file): nothing to measure against; it only rebaselines.
		const status_bar::Msg_rate prev;
		const ingest::Snapshot snap{.now_secs = 10.0, .messages = 50};
		const auto rate = status_bar::sample(prev, snap);
		report(!rate.per_s && rate.messages == 50,
		"the first counter only rebaselines: there is no earlier pair");
	}
	{
		// Counter absent on the new side (pre-counter recorded file, 0010).
		const status_bar::Msg_rate prev{.messages = 1000, .now_secs = 100.0};
		const ingest::Snapshot snap{.now_secs = 101.0};
		const auto rate = status_bar::sample(prev, snap);
		report(!rate.per_s && !rate.messages,
		"a counter-less snapshot reports unknown and holds no baseline");
	}
	{
		// Equal counters over real time: a true 0.0 is honest, not a placeholder.
		const status_bar::Msg_rate prev{.messages = 1000, .now_secs = 100.0};
		const ingest::Snapshot snap{.now_secs = 101.0, .messages = 1000};
		const auto rate = status_bar::sample(prev, snap);
		report(rate.per_s && *rate.per_s == 0.0,
		"a quiet second measures a true 0.0 msg/s");
	}
	// stats_of: placeholders before the first snapshot, counts and ages
	// after. Each placeholder names what is missing.
	{
		const track_store::Store empty_store(60);
		const auto stats = status_bar::stats_of(empty_store, home_view(),
		status_bar::Msg_rate{});
		report(stats.clock_text == "-- --- --:--:--",
		"no snapshot yet: the clock says so");
		report(stats.aircraft_text == "0/0", "no aircraft yet: 0/0");
		report(stats.rate_text == "-- msg/s",
		"no rate yet: -- msg/s, never a fake 0/s");
		report(stats.freshest_text == "no fix data", "no fix ages yet: it says so");
	}
	{
		// in/total (Issue 06): aircraft with a position are the whole
		// denominator; the numerator is those inside the viewport. The
		// anchor-centred plane is in, 30 degrees north is out, and a
		// position-less entry belongs to neither count. freshest is the
		// smallest age among the fixes that exist; the clock shows the
		// newest snapshot's now - a fixture-real epoch, UTC here because
		// the test pinned the zone.
		ingest::Aircraft here = plane("AAA", 1.5);
		here.lat = home_lat;
		here.lon = home_lon;
		ingest::Aircraft far_away = plane("BBB", 12.0);
		far_away.lat = home_lat + 30.0;
		far_away.lon = home_lon;
		const auto store = fed_store({here, far_away, plane("CCC", -1.0)});
		const status_bar::Msg_rate rate{.now_secs = 1793514897.0};
		const auto stats = status_bar::stats_of(store, home_view(), rate);
		report(stats.aircraft_text == "1/2",
		"in/total counts viewport-inside over every aircraft with a position");
		report(stats.freshest_text == "1.5 s", "freshest is the smallest fix age");
		report(stats.clock_text == "1Nov26 06:34:57",
		"the clock is the newest snapshot's now, as local wall time");
		report(stats.rate_text == "-- msg/s",
		"a now without a counter still clocks; the rate stays unknown");
	}
	{
		// A measured rate renders on the same chip.
		const track_store::Store empty_store(60);
		const status_bar::Msg_rate rate{.per_s = 6.0};
		const auto stats = status_bar::stats_of(empty_store, home_view(), rate);
		report(stats.rate_text == "6.0 msg/s", "a measured rate renders N.N msg/s");
	}
	{
		// A position with no fix age still counts in total; with no fix
		// ages anywhere, freshest says so rather than claiming 0.0 s.
		ingest::Aircraft unfixed = plane("DDD", -1.0);
		unfixed.lat = home_lat;
		unfixed.lon = home_lon;
		const auto store = fed_store({unfixed});
		const auto stats = status_bar::stats_of(store, home_view(),
		status_bar::Msg_rate{});
		report(stats.aircraft_text == "1/1", "a fix-less position still counts in total");
		report(stats.freshest_text == "no fix data", "no fix ages: it says so");
	}
	// range_label: half-open bands [lo, hi); open ends read as inequalities,
	// ">=" rendered as "+" so every font in the field has the glyph.
	{
		report(status_bar::range_label({.lo_ft = 0, .hi_ft = 8000}) ==
		"0-8000 ft", "a closed band reads lo-hi ft");
		report(status_bar::range_label({.lo_ft = 15000,
		.hi_ft = color_band::open_hi_ft}) == "15000+ ft",
		"an open top reads lo+ ft");
		report(status_bar::range_label({.lo_ft = color_band::open_lo_ft,
		.hi_ft = 1000}) == "<1000 ft", "an open bottom reads <hi ft");
		report(status_bar::range_label({.lo_ft = color_band::open_lo_ft,
		.hi_ft = color_band::open_hi_ft}) == "all ft",
		"the degenerate both-open band reads all ft");
	}

	// chip_box (Decision 0014): the bar rides the gear's row, its right edge
	// 8 px left of the gear, texts padded and gapped inside, gear unmoved.
	{
		const toggle_panel::Layout chrome = toggle_panel::layout_for(768, 768);
		const std::vector<int> widths{145, 50, 80, 80};
		const auto chip = status_bar::chip_box(widths, 12, chrome.gear);
		report(chip.box.x + chip.box.w == chrome.gear.x - 8,
		"the chip's right edge sits 8 px left of the gear");
		report(chip.box.y == chrome.gear.y && chip.box.h == chrome.gear.h,
		"the chip shares the gear's row and height");
		report(chip.text_x.size() == widths.size(),
		"one text position per width, in input order");
		report(chip.text_x[0] == chip.box.x + 8 &&
		chip.text_x[1] == chip.text_x[0] + 145 + 12 &&
		chip.text_x[3] == chip.text_x[2] + 80 + 12,
		"texts sit padded and gapped, left to right");
		report(chip.text_x[3] + 80 <= chip.box.x + chip.box.w - 8,
		"the last text clears the chip's right padding");
		report(chip.box.x >= 12,
		"the 768 window's full text budget stays inside the 12 px margin");
		report(!toggle_panel::contains(chrome.panel, chip.box.x, chip.box.y) &&
		!toggle_panel::contains(chrome.gear, chip.box.x + chip.box.w - 1,
		chip.box.y),
		"the chip touches neither the gear rect nor the panel rect");
	}
	{
		// Empty texts: a zero-width bar pinned to the same right edge - the
		// gear never moves because the chip exists.
		const toggle_panel::Layout chrome = toggle_panel::layout_for(768, 768);
		const auto chip = status_bar::chip_box({}, 12, chrome.gear);
		report(chip.box.w == 0 && chip.text_x.empty(), "no texts: no bar");
		report(chip.box.x == chrome.gear.x - 8,
		"even empty, the bar's edge pins to the gear");
	}
	{
		// The Pi's 1280 px window: same geometry, more room, margin to spare.
		const toggle_panel::Layout wide = toggle_panel::layout_for(1280, 800);
		const auto chip = status_bar::chip_box({145, 50, 80, 80}, 12, wide.gear);
		report(chip.box.x >= 12, "the 1280 window fits the chip with room");
	}

	return check::summary("status_bar");
}
