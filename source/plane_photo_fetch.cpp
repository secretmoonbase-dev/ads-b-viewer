// plane_photo_fetch.cpp - the photo chain's libcurl multi pump (Issue 12,
// Decision 0016). The pump slice is tile_fetch's, copied in structure on
// purpose: perform, drain (even when perform failed - a done transfer
// left in libcurl's queue would strand the handle), fdset + a
// zero-timeout select. What tile_fetch does after a 200 - the atomic
// write, the LRU, the cap - is deliberately absent: the ToS caches the
// JSON (that is plane_photo::Cache's job) but never the image.
#include "plane_photo_fetch.hpp"

#include <algorithm>
#include <cstdio>
#include <curl/curl.h>
#include <curl/multi.h>
#include <string>
#include <sys/select.h>
#include <sys/time.h>
#include <utility>

namespace plane_photo_fetch {

	namespace {

		// The only ratified photo source (Decision 0016).
		constexpr const char* api_endpoint =
		"https://api.planespotters.net/pub/photos/hex/";
		// Conservatism, same numbers as tile_fetch: cut a wedged server off
		// quickly; a legitimate answer on this API is a few hundred KB.
		constexpr long connect_timeout_s = 5;
		constexpr long fetch_timeout_s = 10;

		std::size_t append_body(char* data, std::size_t size, std::size_t count,
		void* body)
		{
			static_cast<std::string*>(body)->append(data, size * count);
			return size * count;
		}

	}

	Fetcher::Fetcher(std::string user_agent) : user_agent_(std::move(user_agent)) {
		multi_ = curl_multi_init();
		if (multi_ == nullptr) {
			std::fprintf(stderr, "plane_photo_fetch: libcurl could not open a "
			"multi session (expected a usable libcurl)\n");
		}
	}

	Fetcher::~Fetcher() {
		for (auto& [easy, transfer] : transfers_) {
			curl_multi_remove_handle(multi_, easy);
			curl_easy_cleanup(easy);
		}
		transfers_.clear();
		if (multi_ != nullptr) {
			curl_multi_cleanup(multi_);
		}
	}

	std::string Fetcher::api_url_of(const std::string& radar_id) const {
		return std::string(api_endpoint) + radar_id;
	}

	std::expected<CURL*, std::string> Fetcher::begin(const std::string& radar_id,
	const std::string& url, Stage stage, std::optional<plane_photo::Meta> meta)
	{
		if (multi_ == nullptr) {
			return std::unexpected("photo fetch for " + radar_id + ": no libcurl "
			"multi session (expected a usable libcurl)");
		}
		CURL* easy = curl_easy_init();
		if (easy == nullptr) {
			return std::unexpected("photo fetch for " + radar_id +
			": libcurl could not start a transfer (expected a usable libcurl)");
		}
		const auto [it, inserted] = transfers_.try_emplace(
		easy, Transfer{radar_id, stage, {}, url, std::move(meta)});
		curl_easy_setopt(easy, CURLOPT_URL, url.c_str());
		curl_easy_setopt(easy, CURLOPT_USERAGENT, user_agent_.c_str());
		curl_easy_setopt(easy, CURLOPT_CONNECTTIMEOUT, connect_timeout_s);
		curl_easy_setopt(easy, CURLOPT_TIMEOUT, fetch_timeout_s);
		curl_easy_setopt(easy, CURLOPT_WRITEFUNCTION, append_body);
		curl_easy_setopt(easy, CURLOPT_WRITEDATA, &it->second.body);
		if (curl_multi_add_handle(multi_, easy) != CURLM_OK) {
			transfers_.erase(it);
			curl_easy_cleanup(easy);
			return std::unexpected("photo fetch for " + radar_id +
			": libcurl could not queue the transfer (expected a usable multi session)");
		}
		return easy;
	}

	std::expected<void, std::string> Fetcher::start(const std::string& radar_id) {
		if (radar_id.empty()) {
			return std::unexpected("photo fetch: expected a non-empty radar_id, "
			"got none (this identity has no address to ask the photo API about)");
		}
		if (flying(radar_id)) {
			return std::unexpected("photo fetch for " + radar_id +
			" is already in flight (expected one chain per aircraft)");
		}
		return begin(radar_id, api_url_of(radar_id), Stage::json,
		std::nullopt).transform([](CURL*) {});
	}

	std::expected<void, std::string> Fetcher::start(const std::string& radar_id,
	const plane_photo::Meta& meta)
	{
		if (flying(radar_id)) {
			return std::unexpected("photo fetch for " + radar_id +
			" is already in flight (expected one chain per aircraft)");
		}
		// The Meta's image URL verbatim (Decision 0016) - and the Meta
		// rides along in the Transfer so the completion can hand the
		// caller back exactly what the cache already holds.
		return begin(radar_id, meta.image_url, Stage::image, meta)
		.transform([](CURL*) {});
	}

	void Fetcher::pump(int max_rounds) {
		// The tile_fetch slice rule, verbatim in structure: bounded rounds,
		// drain after every perform (a chained image transfer added by a
		// drain keeps transfers_ non-empty and rides the next round), never
		// a wait.
		for (int round = 0; round < max_rounds && !transfers_.empty(); ++round) {
			int running = 0;
			const CURLMcode performed = curl_multi_perform(multi_, &running);
			drain();
			if (performed != CURLM_OK) {
				break;
			}
			if (running == 0 || transfers_.empty()) {
				break;
			}
			fd_set read;
			fd_set write;
			fd_set except;
			FD_ZERO(&read);
			FD_ZERO(&write);
			FD_ZERO(&except);
			int fd = -1;
			curl_multi_fdset(multi_, &read, &write, &except, &fd);
			timeval zero{0, 0}; // select may write to the timeout
			if (fd >= 0) {
				select(fd + 1, &read, &write, &except, &zero);
			}
		}
	}

	std::optional<Fetcher::Completion> Fetcher::completion() {
		if (completions_.empty()) {
			return std::nullopt;
		}
		Completion done = std::move(completions_.front());
		completions_.pop_front();
		return done;
	}

	int Fetcher::inflight() const {
		return static_cast<int>(transfers_.size());
	}

	bool Fetcher::flying(const std::string& radar_id) const {
		return std::any_of(transfers_.begin(), transfers_.end(),
		[&](const auto& entry) { return entry.second.radar_id == radar_id; });
	}

	void Fetcher::drain() {
		// The libcurl queue-count lesson from tile_fetch (measured, not
		// folklore): pass a real int, never nullptr.
		int queued = 0;
		for (CURLMsg* msg = curl_multi_info_read(multi_, &queued); msg != nullptr;
		msg = curl_multi_info_read(multi_, &queued))
		{
			if (msg->msg != CURLMSG_DONE) {
				continue;
			}
			const auto it = transfers_.find(msg->easy_handle);
			if (it == transfers_.end()) {
				drop(msg->easy_handle); // a handle we no longer track: release it
				continue;
			}
			// Read the handle's own reports before dropping it; move the
			// Transfer out so the branches below run after the erase.
			const CURLcode result = msg->data.result;
			long status = 0;
			curl_easy_getinfo(msg->easy_handle, CURLINFO_RESPONSE_CODE, &status);
			Transfer transfer = std::move(it->second);
			transfers_.erase(it);
			drop(msg->easy_handle);
			const std::string url = transfer.image_url;

			if (result != CURLE_OK) {
				completions_.push_back({transfer.radar_id,
				std::expected<std::optional<plane_photo::Meta>, std::string>(
				std::unexpected("GET " + url + " failed: " +
				curl_easy_strerror(result) + " (expected HTTP 200 within " +
				std::to_string(fetch_timeout_s) + " s)")), std::nullopt});
				continue;
			}
			if (status != 200) {
				completions_.push_back({transfer.radar_id,
				std::expected<std::optional<plane_photo::Meta>, std::string>(
				std::unexpected("GET " + url + " returned HTTP " +
				std::to_string(status) + " (expected 200)")), std::nullopt});
				continue;
			}

			if (transfer.stage == Stage::json) {
				// Pure parse (plane_photo owns the shape); then chain the
				// image GET onto the same multi. The caller still gets one
				// event per aircraft, just later.
				const auto answer = plane_photo::parse_response(transfer.body);
				if (!answer) {
					completions_.push_back({transfer.radar_id,
					std::expected<std::optional<plane_photo::Meta>, std::string>(
					std::unexpected("photo API for " + transfer.radar_id + ": " +
					answer.error())), std::nullopt});
					continue;
				}
				if (!answer->has_value()) {
					completions_.push_back({transfer.radar_id,
					std::expected<std::optional<plane_photo::Meta>, std::string>{
					std::optional<plane_photo::Meta>{}}, std::nullopt});
					continue;
				}
				const plane_photo::Meta meta = **answer;
				if (const auto chained = begin(transfer.radar_id,
				meta.image_url, Stage::image, meta); !chained)
				{
					completions_.push_back({transfer.radar_id,
					std::expected<std::optional<plane_photo::Meta>, std::string>(
					std::unexpected(chained.error())), std::nullopt});
				}
				continue;
			}

			// Image stage: the bytes are the completion - raw, verbatim,
			// in memory - beside the Meta that started the chain. An empty
			// 200 is a lie worth naming.
			if (transfer.body.empty()) {
				completions_.push_back({transfer.radar_id,
				std::expected<std::optional<plane_photo::Meta>, std::string>(
				std::unexpected("GET " + url + " returned an empty body "
				"(expected JPEG image bytes)")), std::nullopt});
				continue;
			}
			if (!transfer.meta) {
				// Unreachable by begin's construction; named, not assumed.
				completions_.push_back({transfer.radar_id,
				std::expected<std::optional<plane_photo::Meta>, std::string>(
				std::unexpected("photo chain for " + transfer.radar_id +
				": image completion carried no Meta (expected one)")),
				std::nullopt});
				continue;
			}
			completions_.push_back({transfer.radar_id,
			std::expected<std::optional<plane_photo::Meta>, std::string>{
			std::optional<plane_photo::Meta>{*transfer.meta}},
			std::move(transfer.body)});
		}
	}

	void Fetcher::drop(CURL* easy) {
		curl_multi_remove_handle(multi_, easy);
		curl_easy_cleanup(easy);
	}

}
