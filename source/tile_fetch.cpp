#include "tile_fetch.hpp"

#include <algorithm>
#include <charconv>
#include <cstdio>
#include <curl/curl.h>
#include <curl/multi.h>
#include <filesystem>
#include <string>
#include <sys/select.h>
#include <sys/time.h>
#include <utility>

namespace tile_fetch {

	namespace {

		// The only ratified tile source (Decision 0008).
		constexpr const char* endpoint = "https://tile.openstreetmap.org";
		// Conservatism (0008): a wedged tile server is cut off quickly.
		constexpr long connect_timeout_s = 5;
		constexpr long fetch_timeout_s = 10;

		std::string tile_name(const projection::TileIndex& tile) {
			return "z" + std::to_string(tile.z) + "/" + std::to_string(tile.x) +
			"/" + std::to_string(tile.y);
		}

		std::string url_of(const projection::TileIndex& tile) {
			return std::string(endpoint) + "/" + std::to_string(tile.z) + "/" +
			std::to_string(tile.x) + "/" + std::to_string(tile.y) + ".png";
		}

		std::size_t append_body(char* data, std::size_t size, std::size_t count, void* body) {
			static_cast<std::string*>(body)->append(data, size * count);
			return size * count;
		}

		bool to_int(std::string_view text, int& out) {
			int value = 0;
			const auto [last, ec] = std::from_chars(text.begin(), text.end(), value);
			if (ec != std::errc() || last != text.end()) {
				return false;
			}
			out = value;
			return true;
		}

	}

	Fetcher::Fetcher(std::filesystem::path cache_dir, int cache_max,
	std::string user_agent)
	: cache_dir_(std::move(cache_dir)), cache_max_(cache_max),
	user_agent_(std::move(user_agent))
	{
		std::filesystem::create_directories(cache_dir_);
		index_disk();
		multi_ = curl_multi_init();
		if (multi_ == nullptr) {
			std::fprintf(stderr, "tile_fetch: libcurl could not open a multi "
			"session (expected a usable libcurl)\n");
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

	void Fetcher::index_disk() {
		// The <z>/<x>_<y>.png layout the fetch itself writes: tiles on
		// disk from before a reboot are cached tiles again.
		for (const auto& level : std::filesystem::directory_iterator(cache_dir_)) {
			int z = 0;
			if (!level.is_directory() || !to_int(level.path().filename().string(), z)) {
				continue;
			}
			for (const auto& png : std::filesystem::directory_iterator(level.path())) {
				const std::string name = png.path().filename().string();
				if (png.path().extension() != ".png") {
					continue;
				}
				const std::string stem = name.substr(0, name.size() - 4);
				const std::size_t sep = stem.find('_');
				int x = 0;
				int y = 0;
				if (sep != std::string::npos && to_int(stem.substr(0, sep), x) &&
				to_int(stem.substr(sep + 1), y)) {
					lru_.push_back({z, x, y});
					have_.insert({z, x, y});
				}
			}
		}
		evict_to_cap();
	}

	const std::set<projection::TileIndex>& Fetcher::have() const {
		return have_;
	}

	std::expected<std::filesystem::path, std::string> Fetcher::cached(
	const projection::TileIndex& tile)
	{
		if (!have_.contains(tile)) {
			return std::unexpected("tile " + tile_name(tile) + " is not cached "
			"(expected the pump to have fetched it)");
		}
		const std::filesystem::path hit = path_of(tile);
		const auto live = std::find(lru_.begin(), lru_.end(), tile);
		if (!std::filesystem::exists(hit)) {
			// Indexed but gone from disk (manual delete, half-cleaned cache):
			// drop it from the index so the next replan sees a miss and the
			// pump refetches it, instead of this error printing on every
			// repaint forever.
			have_.erase(tile);
			if (live != lru_.end()) {
				lru_.erase(live);
			}
			return std::unexpected("tile " + tile_name(tile) + " is indexed but "
			"missing from " + hit.string() + " (dropped from the cache index "
			"for refetch; expected a cache file)");
		}
		// Drawn now is recent: move it to the fresh end of the LRU.
		if (live != lru_.end()) {
			lru_.splice(lru_.end(), lru_, live);
		}
		return hit;
	}

	std::expected<Start, std::string> Fetcher::start(
	const projection::TileIndex& tile)
	{
		if (have_.contains(tile)) {
			return Start::already_cached;
		}
		const bool flying = std::any_of(transfers_.begin(), transfers_.end(),
		[&](const auto& entry) { return entry.second.tile == tile; });
		if (flying) {
			return std::unexpected("tile " + tile_name(tile) +
			" is already fetching (expected one transfer per tile)");
		}
		if (multi_ == nullptr) {
			return std::unexpected("tile " + tile_name(tile) + ": no libcurl "
			"multi session (expected a usable libcurl)");
		}
		CURL* easy = curl_easy_init();
		if (easy == nullptr) {
			return std::unexpected("tile " + tile_name(tile) +
			": libcurl could not start a transfer (expected a usable libcurl)");
		}
		const auto [it, inserted] = transfers_.try_emplace(easy, Transfer{tile, {}});
		curl_easy_setopt(easy, CURLOPT_URL, url_of(tile).c_str());
		curl_easy_setopt(easy, CURLOPT_USERAGENT, user_agent_.c_str());
		curl_easy_setopt(easy, CURLOPT_CONNECTTIMEOUT, connect_timeout_s);
		curl_easy_setopt(easy, CURLOPT_TIMEOUT, fetch_timeout_s);
		curl_easy_setopt(easy, CURLOPT_WRITEFUNCTION, append_body);
		curl_easy_setopt(easy, CURLOPT_WRITEDATA, &it->second.body);
		if (curl_multi_add_handle(multi_, easy) != CURLM_OK) {
			transfers_.erase(it);
			curl_easy_cleanup(easy);
			return std::unexpected("tile " + tile_name(tile) +
			": libcurl could not queue the transfer (expected a usable multi session)");
		}
		return Start::started;
	}

	void Fetcher::pump(int max_rounds) {
		// A bounded slice, never a wait: perform does what the sockets
		// allow, fdset + a zero-timeout select give them a turn each
		// round, and completions drain after every perform — including
		// the last one, where running has already reached zero.
		for (int round = 0; round < max_rounds && !transfers_.empty(); ++round) {
			int running = 0;
			const CURLMcode performed = curl_multi_perform(multi_, &running);
			// Drain even on a perform failure: a transfer can already be done,
			// and a completion left in libcurl's queue would leave the handle
			// stuck in transfers_ and exhaust the pump's in-flight cap.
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
			// fd < 0 means libcurl has no socket to watch yet (DNS,
			// connect setup); select(0) then just returns the slice.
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

	void Fetcher::drain() {
		// libcurl 8.18 writes the queue count unconditionally: passing nullptr
		// for it segfaults inside libcurl (measured, not folklore). A real int.
		int queued = 0;
		for (CURLMsg* msg = curl_multi_info_read(multi_, &queued); msg != nullptr;
		msg = curl_multi_info_read(multi_, &queued))
		{
			if (msg->msg != CURLMSG_DONE) {
				continue;
			}
			// The DONE handle is multi-owned until remove_handle; its
			// Transfer lives in the map, keyed by the handle itself.
			const auto it = transfers_.find(msg->easy_handle);
			if (it == transfers_.end()) {
				drop(msg->easy_handle); // a handle we no longer track: release it
				continue;
			}
			Transfer& transfer = it->second;
			const std::string url = url_of(transfer.tile);
			if (msg->data.result != CURLE_OK) {
				completions_.push_back({transfer.tile, std::unexpected(
				"GET " + url + " failed: " + curl_easy_strerror(msg->data.result) +
				" (expected HTTP 200 within " + std::to_string(fetch_timeout_s) + " s)")});
			}
			else {
				long status = 0;
				curl_easy_getinfo(msg->easy_handle, CURLINFO_RESPONSE_CODE, &status);
				if (status != 200) {
					completions_.push_back({transfer.tile, std::unexpected(
					"GET " + url + " returned HTTP " + std::to_string(status) +
					" (expected 200)")});
				}
				else {
					const auto stored = store(transfer);
					completions_.push_back({transfer.tile, stored.has_value()
					? std::expected<void, std::string>{}
					: std::unexpected("tile " + tile_name(transfer.tile) + ": " +
					stored.error())});
				}
			}
			drop(it->first);
			transfers_.erase(it);
		}
	}

	std::expected<void, std::string> Fetcher::store(const Transfer& transfer) {
		// Atomic write: temp beside the target, then rename.
		const std::filesystem::path target = path_of(transfer.tile);
		std::filesystem::create_directories(target.parent_path());
		const std::filesystem::path temp = target.string() + ".part";
		std::FILE* out = std::fopen(temp.c_str(), "wb");
		if (out == nullptr) {
			return std::unexpected("cannot write " + temp.string() +
			" (expected a writable cache dir)");
		}
		const std::size_t written = std::fwrite(transfer.body.data(), 1,
		transfer.body.size(), out);
		const bool closed = std::fclose(out) == 0;
		if (written != transfer.body.size() || !closed) {
			std::filesystem::remove(temp);
			return std::unexpected("writing " + temp.string() + " was incomplete "
			"(expected " + std::to_string(transfer.body.size()) + " bytes)");
		}
		std::filesystem::rename(temp, target);
		lru_.push_back(transfer.tile);
		have_.insert(transfer.tile);
		evict_to_cap();
		return {};
	}

	void Fetcher::drop(CURL* easy) {
		curl_multi_remove_handle(multi_, easy);
		curl_easy_cleanup(easy);
	}

	void Fetcher::evict_to_cap() {
		while (static_cast<int>(lru_.size()) > cache_max_) {
			std::filesystem::remove(path_of(lru_.front()));
			have_.erase(lru_.front());
			lru_.pop_front();
		}
	}

	std::filesystem::path Fetcher::path_of(const projection::TileIndex& tile) const {
		return cache_dir_ / std::to_string(tile.z) /
		(std::to_string(tile.x) + "_" + std::to_string(tile.y) + ".png");
	}

}
