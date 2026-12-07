#include "check.hpp"
#include "config_kv.hpp"

#include <cstddef>
#include <filesystem>
#include <fstream>
#include <map>
#include <string>
#include <string_view>

namespace {

	using check::report;

	bool has_error_containing(const std::string& msg, std::string_view want) {
		return msg.find(want) != std::string::npos;
	}

}

int main() {
	// The full ratified schema parses cleanly, comments and blanks included.
	const std::string good =
	"# anchor\n"
	"lat = 33.86\n"
	"\n"
	"lon = -118.35\nground_elev_ft = 115\n"
	"width=1280\nheight = 800\n"
	"zoom_min = 10\nzoom_max = 16\nzoom_default = 12\n"
	"track_unheard_secs = 15\ntile_cache_max = 4096\n"
	"tile_rate_per_s = 8\n"
	"status_url = http://localhost:8080/skydata/aircraft.json\n"
	"user_agent = ads-b-viewer/0.1\n"
	"coloring = on\nlabels = off\ntracks = on\n";
	const auto parsed = config_kv::parse(good);
	report(parsed.has_value(), "clean config parses");
	if (parsed) {
		report(parsed->size() == 16, "clean config has 16 keys");
		report(parsed->at("lat") == "33.86", "lat value kept verbatim");
		report(parsed->at("user_agent") == "ads-b-viewer/0.1",
		"spaces inside values survive");
		report(parsed->at("width") == "1280", "'width=1280' needs no spaces");
	}

	// A line without '=' is rejected, naming the line.
	const auto missing = config_kv::parse("lat = 1\noops\n");
	report(!missing, "line without '=' is rejected");
	if (!missing) {
		report(has_error_containing(missing.error(), "expected 'key = value'"),
		"missing '=' names the expectation");
		report(has_error_containing(missing.error(), "line 2"),
		"missing '=' names the line");
	}

	// An empty key is rejected.
	const auto empty_key = config_kv::parse("= 5\n");
	report(!empty_key, "empty key is rejected");
	if (!empty_key) {
		report(has_error_containing(empty_key.error(), "empty key"),
		"empty key says so");
	}

	// A key with stray punctuation is rejected, quoting the key.
	const auto bad_key = config_kv::parse("lat lon = 1\n");
	report(!bad_key, "key with a space is rejected");
	if (!bad_key) {
		report(has_error_containing(bad_key.error(), "key 'lat lon'"),
		"bad key is quoted in the message");
	}

	// A repeated key is rejected, naming it.
	const auto dupe = config_kv::parse("lat = 1\nlat = 2\n");
	report(!dupe, "duplicate key is rejected");
	if (!dupe) {
		report(has_error_containing(dupe.error(), "duplicate key 'lat'"),
		"duplicate names the key");
	}

	// Only the first '=' splits: the rest belongs to the value.
	const auto urlish = config_kv::parse("q = a=1&b=2\n");
	report(urlish && urlish->at("q") == "a=1&b=2", "'=' inside values survives");

	// CRLF endings are tolerated.
	const auto crlf = config_kv::parse("a=1\r\nb=2\r\n");
	report(crlf && crlf->at("a") == "1" && crlf->at("b") == "2",
	"CRLF endings tolerated");

	// File seam (startup read; story 9's atomic recenter write-back). Scratch
	// files live under build/, same pattern as track_persist's file test.
	{
		const std::filesystem::path scratch = "build/config_kv_scratch.kv";
		const std::map<std::string, std::string> settings = {
			{"lat", "33.86"}, {"lon", "-118.35"},
			{"user_agent", "ads-b-viewer/0.1"}, {"zoom_default", "12"},
		};

		// save then load round-trips the map exactly.
		const auto written = config_kv::save(settings, scratch);
		report(written.has_value(), "save writes the config file");
		const auto read_back = config_kv::load(scratch);
		report(read_back && read_back->size() == 4 &&
		read_back->at("lat") == "33.86" &&
		read_back->at("user_agent") == "ads-b-viewer/0.1",
		"load round-trips what save wrote");

		// save is atomic: after success the temp file is gone, only the
		// real file exists (temp + rename, 0004).
		report(!std::filesystem::exists(scratch.string() + ".tmp"),
		"save leaves no temp file behind");

		// save writes the ratified spelling: 'key = value' lines, sorted.
		std::ifstream raw(scratch);
		std::string first_line;
		std::getline(raw, first_line);
		report(first_line == "lat = 33.86", "save writes 'key = value' lines sorted");

		// A missing config file is a startup error naming the path.
		const auto absent = config_kv::load("build/does_not_exist.kv");
		report(!absent && has_error_containing(absent.error(), "missing file") &&
		has_error_containing(absent.error(), "does_not_exist.kv"),
		"missing config file names itself");

		// A corrupt file is refused fast with parse's wording and the path.
		std::ofstream broken(scratch);
		broken << "lat = 1\noops\n";
		broken.close();
		const auto broken_in = config_kv::load(scratch);
		report(!broken_in &&
		has_error_containing(broken_in.error(), "expected 'key = value'") &&
		has_error_containing(broken_in.error(), "config_kv_scratch.kv"),
		"corrupt config names file and expectation");

		// save failure is an error too: a path whose directory is absent.
		const auto nowhere = config_kv::save(settings, "build/no_such_dir/x.kv");
		report(!nowhere && has_error_containing(nowhere.error(), "no_such_dir"),
		"save failure names the path it could not write");
	}

	return check::summary("test_config_kv");
}
