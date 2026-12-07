#include "ingest_adapter.hpp"

#include <chrono>
#include <curl/curl.h>
#include <fstream>
#include <sstream>
#include <thread>

namespace ingest_adapter {

	namespace {

		// Conservatism (story 3): a wedged dump1090 is cut off fast.
		constexpr long connect_timeout_s = 2;
		constexpr long fetch_timeout_s = 3;

		// libcurl's write callback shape, spelled exactly.
		std::size_t append_body(void* data, std::size_t size, std::size_t count, void* body) {
			static_cast<std::string*>(body)->append(static_cast<const char*>(data), size * count);
			return size * count;
		}

		bool is_http(const std::string& status_url) {
			return status_url.starts_with("http://") || status_url.starts_with("https://");
		}

	}

	std::expected<std::string, std::string> check_status_source(const std::string& status_url) {
		if (status_url.empty()) {
			return std::unexpected("ingest_adapter: status_url is empty (expected a file path or an http://localhost URL)");
		}
		if (!status_url.contains("://")) {
			return status_url;   // a local file path (0010's dev-host value)
		}
		if (!is_http(status_url)) {
			return std::unexpected("ingest_adapter: status_url \"" + status_url +
			"\" uses a scheme other than http/https (expected a file path or an http://localhost URL)");
		}
		const std::string host_part = status_url.substr(status_url.find("://") + 3);
		const std::string host = host_part.substr(0, host_part.find_first_of(":/"));
		if (host == "localhost" || host == "127.0.0.1" || host == "::1") {
			return status_url;
		}
		return std::unexpected("ingest_adapter: status_url \"" + status_url +
		"\" is not localhost (expected a file path or a URL at localhost, 127.0.0.1 or ::1)");
	}

	std::expected<std::string, std::string> poll(const std::string& status_url) {
		const auto accepted = check_status_source(status_url);
		if (!accepted) {
			return std::unexpected(accepted.error());
		}

		if (!is_http(status_url)) {
			std::ifstream in(status_url, std::ios::binary);
			if (!in) {
				return std::unexpected("ingest_adapter: cannot read status source \"" + status_url +
				"\" (expected a readable file)");
			}
			std::ostringstream payload;
			payload << in.rdbuf();
			return payload.str();
		}

		std::string payload;
		CURL* easy = curl_easy_init();
		if (easy == nullptr) {
			return std::unexpected("ingest_adapter: libcurl could not start a transfer (expected a usable libcurl)");
		}
		curl_easy_setopt(easy, CURLOPT_URL, status_url.c_str());
		curl_easy_setopt(easy, CURLOPT_CONNECTTIMEOUT, connect_timeout_s);
		curl_easy_setopt(easy, CURLOPT_TIMEOUT, fetch_timeout_s);
		curl_easy_setopt(easy, CURLOPT_WRITEFUNCTION, append_body);
		curl_easy_setopt(easy, CURLOPT_WRITEDATA, &payload);
		const CURLcode done = curl_easy_perform(easy);
		long status = 0;
		curl_easy_getinfo(easy, CURLINFO_RESPONSE_CODE, &status);
		curl_easy_cleanup(easy);

		if (done != CURLE_OK) {
			return std::unexpected("ingest_adapter: GET " + status_url + " failed: " +
			curl_easy_strerror(done) + " (expected a snapshot within " + std::to_string(fetch_timeout_s) + " s)");
		}
		if (status != 200) {
			return std::unexpected("ingest_adapter: GET " + status_url + " returned HTTP " +
			std::to_string(status) + " (expected 200)");
		}
		return payload;
	}

	std::expected<void, std::string> record(const std::string& path, const ingest::Snapshot& snapshot) {
		std::ofstream out(path, std::ios::app);
		if (!out) {
			return std::unexpected("ingest_adapter: cannot append to record file \"" + path +
			"\" (expected a writable path)");
		}
		out << ingest::to_line(snapshot) << '\n';
		out.flush();
		if (!out) {
			return std::unexpected("ingest_adapter: writing record file \"" + path + "\" failed (expected a writable path)");
		}
		return {};
	}

	std::expected<std::size_t, std::string> replay(const std::string& path,
	const std::function<void(const ingest::Snapshot&)>& on_snapshot)
	{
		std::ifstream in(path);
		if (!in) {
			return std::unexpected("ingest_adapter: cannot open replay file \"" + path +
			"\" (expected a readable JSONL file)");
		}

		std::size_t count = 0;
		std::string line;
		int line_no = 0;
		bool first = true;
		double previous_now_secs = 0.0;
		while (std::getline(in, line)) {
			++line_no;
			if (line.empty()) {
				continue;   // a trailing newline carries no snapshot
			}
			const auto snapshot = ingest::parse(line);
			if (!snapshot) {
				return std::unexpected("ingest_adapter: replay line " + std::to_string(line_no) +
				": " + snapshot.error());
			}
			// Captured pace: the wall wait equals the snapshots' "now" gap.
			// Out-of-order "now" is not replay's problem — the store refuses
			// it, exactly as it would live.
			if (!first) {
				const double gap_secs = snapshot->now_secs - previous_now_secs;
				if (gap_secs > 0.0) {
					std::this_thread::sleep_for(std::chrono::duration<double>(gap_secs));
				}
			}
			previous_now_secs = snapshot->now_secs;
			first = false;
			on_snapshot(*snapshot);
			++count;
		}
		return count;
	}

}
