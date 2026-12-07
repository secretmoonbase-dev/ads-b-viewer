#pragma once

// plane_photo_fetch.hpp - the photo card's transfer shell (Issue 12,
// Decision 0016): the same libcurl multi pump as tile_fetch (Decision
// 0011) - transfers only advance inside pump(), nothing here blocks -
// with the whole disk-store half absent: the ToS forbids caching image
// bytes, so they travel through memory and die with the card.
// Not linked into make test (network = no unit test, the tile_fetch
// precedent); proven live by source/tools/plane_photo_probe.

#include "plane_photo.hpp"

#include <curl/curl.h>
#include <curl/multi.h>
#include <deque>
#include <expected>
#include <map>
#include <optional>
#include <string>

namespace plane_photo_fetch {

	// A JSON question chains two transfers inside - the API answer for
	// this hex (parsed by plane_photo::parse_response), then the GET of
	// the returned thumbnail_large URL verbatim - and reports ONE event
	// per aircraft. An image-only start covers the case the cache already
	// knows about: the Meta is fresh but the card has no bytes on screen,
	// so only the image is asked for, never the JSON again (one question
	// per aircraft per its TTL, the ToS's own arithmetic).
	class Fetcher {
	public:
		// The User-Agent carries the ToS contact (Decision 0016: the API
		// answers only to one; viewer_config validated the pairing already).
		explicit Fetcher(std::string user_agent);
		~Fetcher();
		Fetcher(const Fetcher&) = delete;
		Fetcher& operator=(const Fetcher&) = delete;

		// Start one aircraft's JSON->image chain. One at a time per
		// radar_id - a second start names it as already fetching (the
		// event loop gates on the cache anyway; this is the belt). An
		// empty radar_id - an identity from a callsign fallback, no
		// address to ask for - fails fast, naming the expectation.
		std::expected<void, std::string> start(const std::string& radar_id);

		// Start just the image transfer, for a radar_id whose Meta the
		// caller has from the cache: the image URL is fetched verbatim as
		// the answer handed it over, and the same completion shape comes
		// back (the answer to cache, plus the bytes).
		std::expected<void, std::string> start(const std::string& radar_id,
		const plane_photo::Meta& meta);

		// Drive flying transfers in a bounded slice, the tile_fetch pump
		// rule: perform, drain, fdset + zero-timeout select, never a wait.
		void pump(int max_rounds);

		// One finished chain, in arrival order. answer is exactly what
		// plane_photo::Cache::put takes - the Meta, the valid no-photo
		// nullopt, or the failure message - so the event loop caches the
		// event without re-parsing anything (image-chain completions
		// carry the Meta they were started with). jpeg holds the raw
		// bytes only when a photo landed: verbatim, undecoded, unstored -
		// chrome turns bytes into a display surface.
		struct Completion {
			std::string radar_id;
			std::expected<std::optional<plane_photo::Meta>, std::string> answer;
			std::optional<std::string> jpeg;
		};
		std::optional<Completion> completion();

		int inflight() const; // chains flying (each counts once, per stage)

		// Is this aircraft's chain already flying? The event loop gates its
		// requests on this - the start() belt stays a belt, not a daily
		// error report.
		bool flying(const std::string& radar_id) const;

	private:
		enum class Stage { json, image };

		struct Transfer {
			std::string radar_id;
			Stage stage = Stage::json;
			std::string body;      // the response accumulating here
			std::string image_url; // the URL fetched, for wording
			std::optional<plane_photo::Meta> meta; // image stage: carried back
		};

		std::expected<CURL*, std::string> begin(const std::string& radar_id,
		const std::string& url, Stage stage, std::optional<plane_photo::Meta> meta);
		std::string api_url_of(const std::string& radar_id) const;
		void drain();
		void drop(CURL* easy);

		std::string user_agent_;
		std::map<CURL*, Transfer> transfers_; // multi-owned handles, our data
		std::deque<Completion> completions_;
		CURLM* multi_ = nullptr;
	};

}
