// test_receiver_site.cpp — Decision 0017's site parse: the stack's
// EnvironmentFile spelling (verified on both hosts) must yield the pair;
// malformed, missing, or out-of-range spellings must answer nullopt, not a
// guess — the caller's stand-in only ever speaks when there is no site.
#include "check.hpp"
#include "receiver_site.hpp"

using check::report;

int main() {
	// The real line from the stack, quotes and trailing options included.
	const auto stack = receiver_site::parse(
		"DECODER_OPTIONS=\"--lat 37.55760501065796 --lon -93.04929946885592 --max-range 450\"\n");
	report(stack.has_value(), "the stack's DECODER_OPTIONS line parses");
	if (stack) {
		report(stack->lat == 37.55760501065796, "lat parses without precision loss");
		report(stack->lon == -93.04929946885592, "negative lon parses");
	}

	const auto reversed = receiver_site::parse("--lon -93.0 --lat 44.98\n");
	report(reversed.has_value() && reversed->lat == 44.98 && reversed->lon == -93.0,
		"either flag may lead the pair");

	const auto quoted = receiver_site::parse("--lat \"44.9778\" --lon \"-93.265\"");
	report(quoted.has_value() && quoted->lat == 44.9778, "quoted values trim to numbers");

	report(!receiver_site::parse("--lat 37.55760501065796\n").has_value(),
		"a lone --lat is no site");
	report(!receiver_site::parse("--lat 91.0 --lon -93.0\n").has_value(),
		"an out-of-range lat rejects the pair");
	report(!receiver_site::parse("--lat auto --lon -93.0\n").has_value(),
		"a non-numeric value rejects, it is never guessed");
	report(!receiver_site::parse("--lat=37.5 --lon=-93.0\n").has_value(),
		"the equals form is not the ratified shape");
	report(!receiver_site::parse("READSB_ARGS=\"--gain auto\"\n").has_value(),
		"a file naming no pair answers nullopt");

	return check::summary("receiver_site");
}
