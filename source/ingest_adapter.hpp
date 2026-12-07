#pragma once

#include "ingest.hpp"

#include <cstddef>
#include <expected>
#include <functional>
#include <string>

namespace ingest_adapter {

	// Thin I/O shell around ingest::parse (0003): dev data never forks the
	// ingest path — live polling, --record and --replay all hand the same
	// bytes to the same parser.

	// The boundary check of story 2 (0010): status_url takes a local file
	// path or an http/https URL at localhost, 127.0.0.1 or ::1. Anything
	// else is rejected before any I/O, with a message that says what was
	// expected. An accepted source is returned unchanged.
	std::expected<std::string, std::string> check_status_source(const std::string& status_url);

	// One poll of an accepted source: file read or localhost HTTP GET over
	// libcurl with a short timeout (story 3), raw payload bytes out. Parsing
	// is ingest's job, not this one's.
	std::expected<std::string, std::string> poll(const std::string& status_url);

	// --record tee (story 27): append one snapshot as a JSONL line
	// (ingest::to_line's compact payload + "now" shape).
	std::expected<void, std::string> record(const std::string& path, const ingest::Snapshot& snapshot);

	// --replay (story 28): JSONL lines through ingest::parse — the same
	// parse call live polling makes — and on_snapshot per snapshot, at the
	// captured pace: each snapshot after the first is delivered after a wait
	// equal to its "now" gap. Blank lines carry no snapshot and are skipped;
	// a malformed line stops the replay fast and the message names the line
	// number, carrying parse's "expected" wording. Returns the snapshot count.
	std::expected<std::size_t, std::string> replay(const std::string& path,
	const std::function<void(const ingest::Snapshot&)>& on_snapshot);

}
