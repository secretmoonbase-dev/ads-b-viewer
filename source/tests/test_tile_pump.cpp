#include "check.hpp"
#include "tile_pump.hpp"

#include <vector>

namespace {

	using check::report;
	using projection::TileIndex;

	// Ratified shape (Decision 0011): token-bucket admission at the config
	// rate with a bounded start burst, in-flight cap 4. Every expectation
	// below is worked by hand from that contract, not recomputed the way the
	// module does it.
	constexpr tile_pump::Limits limits{.rate_per_s = 2.0, .start_burst = 8.0,
	.max_inflight = 4};

	// A 3x3 z12 ring centred on (12,10,10); input order is row-major
	// top-left, the same order tile_ring::select produces.
	const TileIndex centre{12, 10, 10};
	const std::vector<TileIndex> ring{
		{12, 9, 9}, {12, 10, 9}, {12, 11, 9},
		{12, 9, 10}, {12, 10, 10}, {12, 11, 10},
		{12, 9, 11}, {12, 10, 11}, {12, 11, 11},
	};

}

int main() {
	// Centre-out order: centre first, then the 4-neighbour ring, then the
	// corners; equal distances keep their given order (stable). Row-major
	// input puts the neighbours at (10,9) (9,10) (11,10) (10,11) and the
	// corners at (9,9) (11,9) (9,11) (11,11).
	{
		tile_pump::Pump pump({.rate_per_s = 100.0, .start_burst = 100.0,
		.max_inflight = 100}); // burst so big the whole queue admits at once
		pump.requeue(ring, centre);
		const std::vector<TileIndex> order = pump.admit(0);
		report(order.size() == 9, "whole queue admitted in one burst");
		const std::vector<TileIndex> wanted{{12, 10, 10}, {12, 10, 9}, {12, 9, 10},
		{12, 11, 10}, {12, 10, 11}, {12, 9, 9}, {12, 11, 9}, {12, 9, 11},
		{12, 11, 11}};
		report(order == wanted, "queue is centre-out, ties in given order");
		report(pump.inflight() == 9 && pump.waiting() == 0, "admitted tiles are flying");
		for (const TileIndex& t : order) {
			pump.landed(t);
		}
		report(pump.idle(), "all landed: the pump is idle");
	}

	// Order is measured from the centre tile, not from the input order.
	{
		tile_pump::Pump pump({.rate_per_s = 100.0, .start_burst = 100.0,
		.max_inflight = 100});
		std::vector<TileIndex> mixed{{12, 9, 11}, {12, 9, 9}, {12, 10, 10},
		{12, 11, 11}, {12, 11, 9}};
		pump.requeue(mixed, centre);
		const std::vector<TileIndex> order = pump.admit(0);
		report(order.size() == 5 && order[0] == TileIndex{12, 10, 10} &&
		order[1] == TileIndex{12, 9, 11} && order[4] == TileIndex{12, 11, 9},
		"mixed input re-sorted centre-out, ties stable");
	}

	// Token bucket at t=0 starts full at rate + burst (2 + 8 = 10 tokens),
	// but the in-flight cap admits only 4.
	{
		tile_pump::Pump pump(limits);
		pump.requeue(ring, centre);
		const std::vector<TileIndex> first = pump.admit(0);
		report(first.size() == 4 && pump.inflight() == 4 && pump.waiting() == 5,
		"four tiles start, five wait: the inflight cap binds first");
		report(pump.admit(0).empty(), "no admission while the cap is full");
		report(!pump.idle(), "flying tiles keep the pump busy");

		// A 250 ms tick refills 0.5 tokens, but nothing starts: the cap is
		// still full, so the rate alone decides when the next tile may fly.
		report(pump.admit(250).empty(), "no admission at 250 ms: the cap still binds");

		// All four land; the same instant may start the next four (10
		// start tokens minus 0.5 refilled = 6.5 pay for eight admits, the
		// cap covered the first four). The 250 ms refill spills over into
		// the ninth: 2.5 tokens left admit it at once — the burst's point.
		for (const TileIndex& t : first) {
			pump.landed(t);
		}
		const std::vector<TileIndex> second = pump.admit(250);
		report(second.size() == 4 && pump.waiting() == 1,
		"10 start tokens cover eight admits");
		for (const TileIndex& t : second) {
			pump.landed(t);
		}
		const std::vector<TileIndex> ninth = pump.admit(250);
		report(ninth.size() == 1, "the burst leftover carries the ninth tile");
		for (const TileIndex& t : ninth) {
			pump.landed(t);
		}
		report(pump.idle(), "ring complete");
	}

	// A long idle banks at most rate + burst, never a credit card: drained
	// to 6 tokens at t=0, a 60 s gap refills past the cap, so only 10
	// admits are possible — 4 now (cap) with 5 still waiting.
	{
		tile_pump::Pump pump(limits);
		pump.requeue(ring, centre);
		for (const TileIndex& t : pump.admit(0)) {
			pump.landed(t); // 4 admitted, 6 tokens left
		}
		const std::vector<TileIndex> batch = pump.admit(62000);
		report(batch.size() == 4 && pump.waiting() == 1 && pump.inflight() == 4,
		"60 s idle banks at most rate + burst, not 124 tokens");
	}

	// Requeue (pan/zoom replan): tiles already flying are not re-queued,
	// tiles no longer wanted are dropped, and tiles that failed this
	// session never come back (one bad tile is background, no retry churn).
	{
		tile_pump::Pump pump(limits);
		pump.requeue(ring, centre);
		const std::vector<TileIndex> flying = pump.admit(0); // 4 flying, 5 waiting
		pump.failed(flying[0]);
		pump.requeue(ring, centre);
		report(pump.inflight() == 3 && pump.waiting() == 5,
		"replan keeps flying tiles out of the queue and silences the failed one");

		// Pan so a waiting tile is no longer wanted: it leaves the queue.
		std::vector<TileIndex> panned = ring;
		panned.pop_back();
		pump.requeue(panned, centre);
		report(pump.waiting() == 4, "tiles no longer missing are dropped from the queue");

		// The failed tile reappears in the missing list: still silenced.
		pump.requeue(ring, centre);
		report(pump.waiting() == 5, "session failure survives replans");
		report(pump.inflight() == 3, "the completed fetch's slot stays honest");
	}

	return check::summary("test_tile_pump");
}
