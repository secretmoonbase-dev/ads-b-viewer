// plane_photo.cpp - the planespotters answer's parse and its cache
// (Issue 12, Decision 0016). Pure: nlohmann reads the JSON the way
// ingest reads the status snapshot (non-throwing at the boundary), and
// the cache is a map plus the caller's clock - no curl, no SDL, no
// wall-clock calls anywhere.
#include "plane_photo.hpp"

#include <nlohmann/json.hpp>

#include <cstddef>
#include <string>
#include <utility>

namespace plane_photo {

	namespace {

		// The API's own words in the error: every message names the key
		// path and says what was expected, so a live 200 with a changed
		// shape reads as a finding in the log, not an empty card.
		std::expected<nlohmann::json, std::string> parse_json(std::string_view body) {
			nlohmann::json root = nlohmann::json::parse(body, nullptr, false);
			if (root.is_discarded()) {
				return std::unexpected(
				"photo API: expected a JSON object, got malformed JSON");
			}
			if (!root.is_object()) {
				return std::unexpected(
				"photo API: expected a JSON object, got " + std::string(root.type_name()));
			}
			return root;
		}

		// A URL string the card will fetch verbatim, https:// only: the
		// API answers with TLS URLs, and the ToS's image and page links
		// are used exactly as handed over. Any other shape or scheme is
		// an API change and fails naming the key and what was found.
		std::expected<std::string, std::string> url_of(
		const nlohmann::json& holder, const char* key, const char* what) {
			const auto it = holder.find(key);
			if (it == holder.end()) {
				return std::unexpected(std::string("photo API: expected '") +
				what + "' to be an https:// URL, got no such key");
			}
			if (!it->is_string()) {
				return std::unexpected(std::string("photo API: expected '") +
				what + "' to be an https:// URL, got " + std::string(it->type_name()));
			}
			std::string url = it->get<std::string>();
			if (url.rfind("https://", 0) != 0) {
				return std::unexpected(std::string("photo API: expected '") +
				what + "' to be an https:// URL, got \"" + url + "\"");
			}
			return url;
		}

	}

	std::expected<std::optional<Meta>, std::string> parse_response(
	std::string_view body)
	{
		auto root = parse_json(body);
		if (!root) {
			return std::unexpected(root.error());
		}
		const auto photos = root->find("photos");
		if (photos == root->end()) {
			return std::unexpected(
			"photo API: expected a 'photos' array, got no such key");
		}
		if (!photos->is_array()) {
			return std::unexpected(
			"photo API: expected a 'photos' array, got " + std::string(photos->type_name()));
		}
		if (photos->empty()) {
			return std::optional<Meta>{}; // valid answer: no photo for this hex
		}
		const nlohmann::json& photo = photos->front(); // one photo per plane
		if (!photo.is_object()) {
			return std::unexpected(
			"photo API: expected the first photo to be an object, got " +
			std::string(photo.type_name()));
		}
		const auto large = photo.find("thumbnail_large");
		if (large == photo.end()) {
			return std::unexpected(
			"photo API: expected 'thumbnail_large.src' to be an https:// URL, "
			"got no 'thumbnail_large' key");
		}
		if (!large->is_object()) {
			return std::unexpected(
			"photo API: expected 'thumbnail_large.src' to be an https:// URL, "
			"got 'thumbnail_large' as " + std::string(large->type_name()));
		}
		Meta meta;
		if (auto image = url_of(*large, "src", "thumbnail_large.src")) {
			meta.image_url = std::move(*image);
		}
		else {
			return std::unexpected(image.error());
		}
		if (auto link = url_of(photo, "link", "link")) {
			meta.link = std::move(*link);
		}
		else {
			return std::unexpected(link.error());
		}
		// The credit: the ToS requires the photographer's name visible
		// next to the photo. The live API carries it as a plain string;
		// absent means absent (there is nobody to credit, and the card
		// says so rather than inventing a name) - but a non-string here
		// is a shape change, so it fails like the rest.
		const auto photographer = photo.find("photographer");
		if (photographer != photo.end() && !photographer->is_string()) {
			return std::unexpected(
			"photo API: expected 'photographer' to be a string, got " +
			std::string(photographer->type_name()));
		}
		if (photographer != photo.end()) {
			meta.photographer = photographer->get<std::string>();
		}
		return std::optional<Meta>{std::move(meta)};
	}

	Cache::Look Cache::lookup(const std::string& radar_id, double now_secs) const {
		const auto it = entries_.find(radar_id);
		if (it == entries_.end() || now_secs >= it->second.expiry_secs) {
			return Look{}; // unknown or expired: the fetch plan's turn
		}
		return Look{.fresh = true, .answer = it->second.answer};
	}

	void Cache::put(const std::string& radar_id,
	std::expected<std::optional<Meta>, std::string> answer, double now_secs)
	{
		double ttl = ttl_no_photo_s;
		if (!answer) {
			ttl = ttl_failure_s;
		}
		else if (answer->has_value()) {
			ttl = ttl_positive_s;
		}
		if (entries_.size() >= max_entries && !entries_.contains(radar_id)) {
			// At the cap: the entry expiring soonest is evicted (ties
			// break on map key order - deterministic either way).
			auto soonest = entries_.begin();
			for (auto it = entries_.begin(); it != entries_.end(); ++it) {
				if (it->second.expiry_secs < soonest->second.expiry_secs) {
					soonest = it;
				}
			}
			entries_.erase(soonest);
		}
		entries_[radar_id] = Entry{.answer = std::move(answer),
		.expiry_secs = now_secs + ttl};
	}

	std::size_t Cache::size() const {
		return entries_.size();
	}

}
