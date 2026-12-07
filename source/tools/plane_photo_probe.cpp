// plane_photo_probe.cpp - tool: prove the photo chain end to end for one
// hex (Issue 12): plane_photo_fetch's JSON->image pump, plane_photo's
// parse of the live answer, and the JPEG arriving in memory - writing
// nothing anywhere, which is itself the check (the ToS keeps image
// bytes off disk; a probe that writes nothing proves the chain can run
// that way). Exit non-zero on any failure, so it belongs in the deploy
// ritual next to the other probes.
// The User-Agent comes from the host's real config.kv - the API's
// contact requirement (Decision 0016) is deployment's, and the probe
// should present exactly what the app will. Optional second argument
// overrides it, for testing a contact form before config.kv has one.
// Usage: plane_photo_probe <radar_id> [user_agent]   e.g. a5bb1b

#include "config_kv.hpp"
#include "plane_photo_fetch.hpp"
#include "viewer_config.hpp"

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <string>
#include <thread>

namespace {

	// Decision 0004's config home, the same resolution main uses.
	std::filesystem::path config_path() {
		const char* xdg = std::getenv("XDG_CONFIG_HOME");
		if (xdg != nullptr && *xdg != '\0') {
			return std::filesystem::path(xdg) / "ads-b-viewer" / "config.kv";
		}
		const char* home = std::getenv("HOME");
		if (home == nullptr || *home == '\0') {
			return {};
		}
		return std::filesystem::path(home) / ".config" / "ads-b-viewer" / "config.kv";
	}

}

int main(int argc, char** argv) {
	if (argc != 2 && argc != 3) {
		std::fprintf(stderr, "plane_photo_probe: expected a radar_id "
		"(and optionally a User-Agent override), e.g. a5bb1b\n");
		return 1;
	}
	const std::string radar_id = argv[1];
	std::string user_agent;
	if (argc == 3) {
		user_agent = argv[2];
	}
	else {
		const auto kv = config_kv::load(config_path());
		if (!kv) {
			std::fprintf(stderr, "plane_photo_probe: %s\n", kv.error().c_str());
			return 1;
		}
		const auto cfg = viewer_config::validate(*kv);
		if (!cfg) {
			std::fprintf(stderr, "plane_photo_probe: %s\n", cfg.error().c_str());
			return 1;
		}
		user_agent = cfg->user_agent;
	}

	std::printf("plane_photo_probe: %s as \"%s\"\n", radar_id.c_str(),
	user_agent.c_str());
	plane_photo_fetch::Fetcher fetcher(std::move(user_agent));
	if (const auto started = fetcher.start(radar_id); !started) {
		std::fprintf(stderr, "plane_photo_probe: %s\n", started.error().c_str());
		return 1;
	}

	// The same slice shape the event loop runs: bounded pump, drain, a
	// short sleep - never a blocking transfer call.
	bool reported = false;
	bool ok = false;
	const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(30);
	while (!reported && std::chrono::steady_clock::now() < deadline) {
		fetcher.pump(4);
		while (const auto done = fetcher.completion()) {
			reported = true;
			if (!done->answer.has_value()) {
				std::fprintf(stderr, "plane_photo_probe: %s\n",
				done->answer.error().c_str());
			}
			else if (!done->answer->has_value()) {
				std::printf("plane_photo_probe: valid no-photo answer for %s "
				"(the card would show its placeholder)\n", radar_id.c_str());
				ok = true;
			}
			else if (done->jpeg) {
				std::printf("plane_photo_probe: %s answered %zu JPEG bytes "
				"for \"%s\", held in memory only - nothing was written\n",
				radar_id.c_str(), done->jpeg->size(),
				done->answer->value().photographer.c_str());
				ok = true;
			}
			else {
				// Unreachable by the chain's construction; named, not
				// assumed, like the fetcher's own completion rules.
				std::fprintf(stderr, "plane_photo_probe: the answer for %s "
				"carried a Meta but no image bytes (expected one or the "
				"other)\n", radar_id.c_str());
			}
		}
		if (!reported) {
			std::this_thread::sleep_for(std::chrono::milliseconds(50));
		}
	}
	if (!reported) {
		std::fprintf(stderr, "plane_photo_probe: no completion within 30 s "
		"(expected the chain to finish or fail inside the 10 s transfer caps)\n");
		return 1;
	}
	return ok ? 0 : 1;
}
