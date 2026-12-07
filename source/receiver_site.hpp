#pragma once

#include <filesystem>
#include <optional>
#include <string_view>

namespace receiver_site {
	struct Site {
		double lat;
		double lon;
	};

	// Pure: the first complete, in-range `--lat <v> --lon <v>` pair (either
	// flag may lead) inside readsb's EnvironmentFile text — the stack's
	// spelling, quotes included. One ratified shape: `--lat=<v>` deliberately
	// does not parse. Anything else answers nullopt; the caller decides the
	// stand-in (Decision 0017).
	std::optional<Site> parse(std::string_view text);

	// Thin read: the EnvironmentFile at path. Unreadable or absent answers
	// nullopt — no site is a fallback, not an error.
	std::optional<Site> read(const std::filesystem::path& path);
}
