#pragma once

#include "track_store.hpp"

#include <expected>
#include <string>

namespace track_persist {

	// The thin persistence wrapper beside the pure track store (0005, story 26):
	// one flat JSONL file in the state dir, one line per identity. Persistence
	// is I/O here, never inside the pure core.

	// Write the store's whole current state atomically: bytes land in
	// <path>.tmp, then a rename moves them into place — a torn save can never
	// become the state file.
	std::expected<void, std::string> save(const track_store::Store& store, const std::string& path);

	// Read state back for reboot. A missing file is a first run: an empty
	// store, not a failure (written down). A corrupt line is refused fast —
	// the message names the line and what was expected — and the file stays
	// untouched on disk: parked for manual review, never half-resumed.
	std::expected<track_store::Store, std::string> load(int unheard_secs, const std::string& path);

}
