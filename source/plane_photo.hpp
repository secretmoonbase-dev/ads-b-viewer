#pragma once

// plane_photo.hpp - the photo card's metadata, pure (Issue 12, Decision
// 0016): parse one planespotters API answer into the one Meta the card
// needs, and hold a small per-identity cache of those answers. No
// network here - fetching is plane_photo_fetch's job; the answer's
// lifetime rules below are the ToS written into code (JSON cacheable
// for at most 24 h; image binaries never pass through this module at
// all - they live only in chrome's display slot).

#include <expected>
#include <map>
#include <optional>
#include <string>
#include <string_view>

namespace plane_photo {

	// One aircraft's photo as the API answered. Both URLs are stored
	// exactly as they arrived, no normalization (the ToS fetches the
	// image from the returned URL verbatim, and the QR links back to the
	// returned page verbatim - including its query).
	struct Meta {
		std::string image_url; // thumbnail_large.src, https://
		std::string link;      // the photo page, https://
		std::string photographer; // credited visibly next to the photo
	};

	// Parse one API response body. nullopt (not an error) is a valid
	// answer: the aircraft has no photo. Malformed JSON or a shape that
	// does not carry the expected fields fails naming what was expected
	// - an API change is a finding, not a silently empty slot. Only the
	// first photo is ever used: one photo per plane, one request per
	// aircraft (the ToS's own terms).
	std::expected<std::optional<Meta>, std::string> parse_response(
	std::string_view body);

	// The per-identity cache of parse answers. The clock is an input
	// everywhere (status_bar's clock discipline - tests hand their own
	// seconds, and the app's clock is one place, not three). Image bytes
	// are not cacheable anywhere (ToS), so they are not typeable here.
	class Cache {
	public:
		// TTLs, from the ToS down: a photo answer is fresh for the 24 h
		// the ToS caps the JSON cache at; "no photos for this hex" and a
		// failed request retry after 15 minutes - recent enough that a
		// newly photographed aircraft shows up soon, quiet enough that
		// the API is never hammered.
		static constexpr double ttl_positive_s = 86400.0;
		static constexpr double ttl_no_photo_s = 900.0;
		static constexpr double ttl_failure_s = 900.0;
		// The cap: one answer per identity, comfortably above what one
		// screen selects in a sitting. At the cap, the entry expiring
		// soonest is the one evicted - deterministic, no LRU bookkeeping.
		static constexpr std::size_t max_entries = 64;

		// fresh: the cached answer, trustworthy at now_secs (the fetch
		// plan asks this and does nothing else when told fresh).
		// unknown identity: fresh false, no answer.
		struct Look {
			bool fresh = false;
			std::expected<std::optional<Meta>, std::string> answer;
		};

		Look lookup(const std::string& radar_id, double now_secs) const;

		// Store one JSON answer (its shape picks the TTL documented
		// above), stamped at now_secs. Re-putting an identity replaces
		// its answer - including shortening an expiry.
		void put(const std::string& radar_id,
		std::expected<std::optional<Meta>, std::string> answer,
		double now_secs);

		std::size_t size() const;

	private:
		struct Entry {
			std::expected<std::optional<Meta>, std::string> answer;
			double expiry_secs = 0.0;
		};

		std::map<std::string, Entry> entries_;
	};

}
