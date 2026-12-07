// test_plane_photo.cpp - the photo answer's parse and cache (Issue 12,
// Decision 0016). The happy path uses the live planespotters response
// for fixture a5bb1b (fetched from the API 2026-11-08, kept verbatim
// below: URLs out of the cache exactly as in, the ?utm_source= query on
// the link is the API's own and stays). The cache cases are the ToS
// TTLs as clock arithmetic; the clock is the test's own.
#include "check.hpp"
#include "plane_photo.hpp"

#include <optional>
#include <string>

using check::report;

namespace {

	// The live body, verbatim (id and thumbnail keys kept too - the parse
	// ignores what it does not need; deleting keys would test a tidier
	// API than the real one).
	const std::string live_a5bb1b =
	R"({"photos":[{"id":"1992138",)"
	R"("thumbnail":{"src":"https://t.plnspttrs.net/13323/1992138_085aac3f9d_t.jpg",)"
	R"("size":{"width":200,"height":133}},)"
	R"("thumbnail_large":{"src":"https://t.plnspttrs.net/13323/1992138_085aac3f9d_280.jpg",)"
	R"("size":{"width":420,"height":280}},)"
	R"("link":"https://www.planespotters.net/photo/1992138/n469as-alaska-airlines-boeing-737-990er-wl?utm_source=api",)"
	R"("photographer":"Jay Huang"}]})";

	plane_photo::Meta expect_ok(const std::string& body) {
		const auto got = plane_photo::parse_response(body);
		if (!got || !got->has_value()) {
			report(false, "unexpected parse failure on a valid body");
			return plane_photo::Meta{};
		}
		return **got;
	}

}

int main() {
	// The live shape: URLs verbatim (the link's ?utm_source=api query is
	// the API's own), the 420x280 thumbnail_large as the image, the
	// photographer as the credit.
	const auto meta = expect_ok(live_a5bb1b);
	report(meta.image_url == "https://t.plnspttrs.net/13323/1992138_085aac3f9d_280.jpg",
	"the thumbnail_large src is kept verbatim, not the small thumbnail");
	report(meta.link == "https://www.planespotters.net/photo/1992138/"
	"n469as-alaska-airlines-boeing-737-990er-wl?utm_source=api",
	"the photo-page link is kept verbatim, query included");
	report(meta.photographer == "Jay Huang", "the photographer credit is kept");

	// "photos":[] is a valid answer - this aircraft has no photo, and the
	// card shows its placeholder without treating it as a failure.
	const auto none = plane_photo::parse_response(R"({"photos":[]})");
	report(none && !none->has_value(), "\"photos\":[] parses as a valid no-photo answer");

	// Shape changes fail naming the key and what was expected.
	const auto malformed = plane_photo::parse_response("{photos");
	report(!malformed && malformed.error().find("malformed JSON") != std::string::npos,
	"malformed JSON fails naming the expectation");
	const auto not_object = plane_photo::parse_response("[]");
	report(!not_object && not_object.error().find("JSON object") != std::string::npos,
	"a non-object answer fails naming the expectation");
	const auto no_photos = plane_photo::parse_response(R"({"error":"bad hex"})");
	report(!no_photos && no_photos.error().find("photos") != std::string::npos,
	"the API's own error object names the missing 'photos' key");
	const auto http_src = plane_photo::parse_response(
	R"({"photos":[{"thumbnail_large":{"src":"http://t.plnspttrs.net/x.jpg"},)"
	R"("link":"https://www.planespotters.net/photo/1/x","photographer":"a"}]})");
	report(!http_src && http_src.error().find("https://") != std::string::npos,
	"a non-https image URL is refused naming the expectation");
	const auto no_link = plane_photo::parse_response(
	R"({"photos":[{"thumbnail_large":{"src":"https://t.plnspttrs.net/x.jpg"}}]})");
	report(!no_link && no_link.error().find("link") != std::string::npos,
	"a missing link fails naming the key");
	const auto no_credit = plane_photo::parse_response(
	R"({"photos":[{"thumbnail_large":{"src":"https://t.plnspttrs.net/x.jpg"},)"
	R"("link":"https://www.planespotters.net/photo/1/x"}]})");
	report(no_credit && no_credit->has_value() && no_credit.value()->photographer.empty(),
	"no photographer in the answer means no credit to show, not a failure");

	// The cache TTLs, on the test's own clock. Positive: the ToS's 24 h
	// cap, fresh right up to it and stale at it.
	plane_photo::Cache cache;
	cache.put("a5bb1b", std::optional<plane_photo::Meta>{meta}, 1000.0);
	report(cache.lookup("a5bb1b", 1000.0 + plane_photo::Cache::ttl_positive_s - 1).fresh,
	"a photo answer stays fresh to the last second of the 24 h cap");
	report(!cache.lookup("a5bb1b", 1000.0 + plane_photo::Cache::ttl_positive_s).fresh,
	"the 24 h cap is exact: expired at the cap, not after it");

	// No-photo and failure: 15 minutes, then the fetch plan may try again.
	cache.put("nodata", std::optional<plane_photo::Meta>{}, 1000.0);
	report(cache.lookup("nodata", 1899.0).fresh &&
	!cache.lookup("nodata", 1901.0).fresh, "a no-photo answer retries after 15 min");
	cache.put("broke", std::unexpected<std::string>("HTTP 503"), 1000.0);
	const auto broke = cache.lookup("broke", 1500.0);
	report(broke.fresh && !broke.answer.has_value() &&
	broke.answer.error() == "HTTP 503",
	"a failure stays cached as a failure inside its TTL");
	report(!cache.lookup("broke", 1901.0).fresh, "a failure retries after 15 min");
	report(!cache.lookup("never", 1000.0).fresh,
	"an unknown identity is not fresh and carries no answer");

	// The cap: 64 entries, and at the cap the soonest-expiring entry is
	// the one evicted. expiring[0] dies; the freshest survivor stays.
	plane_photo::Cache full;
	for (std::size_t i = 0; i < plane_photo::Cache::max_entries; ++i) {
		// All positive (24 h TTL) but stamped at staggered times, so the
		// expiry order is the stamp order: i = 0 expires soonest.
		full.put("hex" + std::to_string(i),
		std::optional<plane_photo::Meta>{meta}, 1000.0 + static_cast<double>(i));
	}
	report(full.size() == plane_photo::Cache::max_entries, "the cap fills at 64");
	full.put("newest", std::optional<plane_photo::Meta>{meta}, 2000.0);
	// hex0's expiry (1000 + 24 h) is still ahead of now: if it reads
	// stale at 2000.0, the only explanation is that the put evicted it.
	report(full.size() == plane_photo::Cache::max_entries &&
	!full.lookup("hex0", 2000.0).fresh,
	"at the cap the soonest-expiring entry is evicted to make room");
	report(full.lookup("hex63", 2000.0).fresh && full.lookup("newest", 2001.0).fresh,
	"the freshest entries survive the eviction");

	// Re-putting replaces the answer and its expiry - a fresh no-photo
	// shortens a stale positive's cache, not extends it.
	plane_photo::Cache re;
	re.put("same", std::optional<plane_photo::Meta>{meta}, 1000.0);
	re.put("same", std::optional<plane_photo::Meta>{}, 1000.0);
	report(!re.lookup("same", 1901.0).fresh, "a re-put replaces the TTL, shorter wins");

	return check::summary("test_plane_photo");
}
