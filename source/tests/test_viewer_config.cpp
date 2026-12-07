#include "check.hpp"
#include "viewer_config.hpp"

#include <map>
#include <string>
#include <string_view>

namespace {

	using check::report;

	std::map<std::string, std::string> base() {
		return {
			{"lat", "33.86"}, {"lon", "-118.35"}, {"ground_elev_ft", "115"},
			{"width", "1280"}, {"height", "800"},
			{"zoom_min", "10"}, {"zoom_max", "16"}, {"zoom_default", "12"},
			{"track_unheard_secs", "15"}, {"touch_tap_ms", "200"},
			{"tile_cache_max", "4096"},
			{"tile_rate_per_s", "8"},
			{"status_url", "http://localhost:8080/skydata/aircraft.json"},
			{"user_agent", "ads-b-viewer/0.1"},
			{"coloring", "on"}, {"labels", "off"}, {"tracks", "on"},
			{"photos", "off"},
			// color_bands lands with the color module (story 19).
			{"color_bands", "0:8000=#4A90D9,8000:18000=#50C878,18000:=#FFD23F"},
			// font_path lands with the label module (story 19).
			{"font_path", "/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf"},
		};
	}

	bool want_error(const std::string& err, std::string_view key_part,
	std::string_view expectation)
	{
		return err.find(key_part) != std::string::npos &&
		err.find(expectation) != std::string::npos;
	}

}

int main() {
	// A complete, in-range map validates and round-trips to typed fields.
	const auto ok = viewer_config::validate(base());
	report(ok.has_value(), "complete schema validates");
	if (ok) {
		report(ok->width == 1280 && ok->height == 800, "window sizes are ints");
		report(ok->zoom_min == 10 && ok->zoom_max == 16 &&
		ok->zoom_default == 12, "zoom levels carry through");
		report(ok->lat == 33.86 && ok->lon == -118.35, "anchor coordinates exact");
		report(ok->track_unheard_secs == 15 &&
		ok->tile_cache_max == 4096 && ok->tile_rate_per_s == 8.0 &&
		ok->touch_tap_ms == 200, "policy numbers carry through");
		report(ok->coloring && !ok->labels && ok->tracks, "flags map to bools");
		report(!ok->photos, "photos off passes with a contact-less UA");
		report(ok->status_url ==
		"http://localhost:8080/skydata/aircraft.json", "status_url kept");
		// The band table is typed by the time config hands it over (story 16).
		report(ok->color_bands.size() == 3 &&
		ok->color_bands[0].lo_ft == 0 && ok->color_bands[0].hi_ft == 8000 &&
		ok->color_bands[0].color.r == 0x4A && ok->color_bands[0].color.g == 0x90 &&
		ok->color_bands[0].color.b == 0xD9 &&
		ok->color_bands[2].lo_ft == 18000 && ok->color_bands[2].hi_ft == color_band::open_hi_ft,
		"band table carried through as typed bands");
		report(ok->font_path == "/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf",
		"font path kept verbatim");
	}

	// touch_tap_ms (Issue 11, 0015 amended): the tap duration knob keeps a
	// sane range - a 0 ms tap could never be felt, a 1 s one is a hold.
	auto tapless = base();
	tapless["touch_tap_ms"] = "0";
	const auto no_tap = viewer_config::validate(tapless);
	report(!no_tap && want_error(no_tap.error(), "touch_tap_ms", "[50, 1000]"),
	"touch_tap_ms=0 rejected with its range");

	// Missing and unknown keys are named.
	auto missing = base();
	missing.erase("zoom_default");
	const auto no_default = viewer_config::validate(missing);
	report(!no_default && want_error(no_default.error(),
	"zoom_default", "missing key"), "missing key names the key");
	auto extra = base();
	extra["bogus"] = "x";
	const auto with_extra = viewer_config::validate(extra);
	report(!with_extra && want_error(with_extra.error(),
	"bogus", "unknown key"), "unknown key names the key");

	// Out-of-range and malformed values name the key and the expectation.
	auto hot = base();
	hot["lat"] = "91";
	const auto too_warm = viewer_config::validate(hot);
	report(!too_warm && want_error(too_warm.error(), "'lat'", "[-90, 90]"),
	"lat=91 rejected with its range");
	auto junky = base();
	junky["width"] = "1280x";
	const auto trailing = viewer_config::validate(junky);
	report(!trailing && want_error(trailing.error(), "'width'",
	"expected an integer"), "trailing junk is rejected");

	// The zoom ordering cross-check fires.
	auto skewed = base();
	skewed["zoom_default"] = "17";
	const auto skewed_out = viewer_config::validate(skewed);
	report(!skewed_out && want_error(skewed_out.error(),
	"zoom_default", "zoom_min <= zoom_default <= zoom_max"),
	"default outside min..max rejected");

	// Rate must be strictly positive.
	auto idle = base();
	idle["tile_rate_per_s"] = "0";
	const auto idle_out = viewer_config::validate(idle);
	report(!idle_out && want_error(idle_out.error(),
	"'tile_rate_per_s'", "(0, 60]"), "rate of 0 rejected");

	// Decision 0016: photos on demands a contact in user_agent — the API
	// 403s every request without one, so a contact-less pairing fails at
	// startup instead of emptying every photo slot at runtime.
	auto photos_no_contact = base();
	photos_no_contact["photos"] = "on";
	const auto uncontacted = viewer_config::validate(photos_no_contact);
	report(!uncontacted && want_error(uncontacted.error(),
	"'user_agent'", "contact email or URL"),
	"photos=on with a bare UA names both keys and the expectation");
	auto photos_email = base();
	photos_email["photos"] = "on";
	photos_email["user_agent"] = "ads-b-viewer/0.1 (+andrew@example.com)";
	const auto emailed = viewer_config::validate(photos_email);
	report(emailed && emailed->photos &&
	emailed->user_agent == "ads-b-viewer/0.1 (+andrew@example.com)",
	"photos=on with an email-carrying UA validates");
	auto photos_url = base();
	photos_url["photos"] = "on";
	photos_url["user_agent"] = "ads-b-viewer/0.1 (+https://example.org/adsb)";
	const auto url_contact = viewer_config::validate(photos_url);
	report(static_cast<bool>(url_contact), "URL contact form validates too");
	auto no_photos_key = base();
	no_photos_key.erase("photos");
	const auto photos_missing = viewer_config::validate(no_photos_key);
	report(!photos_missing && want_error(photos_missing.error(),
	"photos", "missing key"), "missing photos key names the key (closed schema)");

	// Non-localhost status_url and blank user_agent are rejected.
	auto remote = base();
	remote["status_url"] = "https://localhost:8080/aircraft.json";
	const auto remote_out = viewer_config::validate(remote);
	report(!remote_out && want_error(remote_out.error(),
	"'status_url'", "http://localhost"), "https status_url rejected");

	// Decision 0010: the status source may also be an absolute file path
	// (the dev host reads readsb's /run/readsb/aircraft.json directly).
	auto file_source = base();
	file_source["status_url"] = "/run/readsb/aircraft.json";
	const auto file_out = viewer_config::validate(file_source);
	report(file_out && file_out->status_url == "/run/readsb/aircraft.json",
	"absolute status path accepted (Decision 0010)");
	auto relative_source = base();
	relative_source["status_url"] = "run/readsb/aircraft.json";
	const auto relative_out = viewer_config::validate(relative_source);
	report(!relative_out && want_error(relative_out.error(),
	"'status_url'", "'/'"), "relative status path rejected");
	auto blank = base();
	blank["user_agent"] = "";
	const auto blank_out = viewer_config::validate(blank);
	report(!blank_out && want_error(blank_out.error(),
	"'user_agent'", "non-empty"), "blank user_agent rejected");

	// Flags accept only exact on/off.
	auto shouty = base();
	shouty["coloring"] = "ON";
	const auto shouty_out = viewer_config::validate(shouty);
	report(!shouty_out && want_error(shouty_out.error(),
	"'coloring'", "exactly 'on' or 'off'"), "ON is not on");

	// The band table key is required (closed schema) and a malformed table is
	// refused naming the key and the failing part.
	auto no_bands = base();
	no_bands.erase("color_bands");
	const auto bands_missing = viewer_config::validate(no_bands);
	report(!bands_missing && want_error(bands_missing.error(),
	"color_bands", "missing key"), "missing band table names the key");
	auto bad_bands = base();
	bad_bands["color_bands"] = "0:8000=4A90D9";
	const auto bands_bad = viewer_config::validate(bad_bands);
	report(!bands_bad && want_error(bands_bad.error(),
	"'color_bands'", "hex"), "malformed band names key and failing part");

	// The font path is required and must be absolute (jailed, explicit —
	// render_glue opens it and reports if the file is not really a font).
	auto no_font = base();
	no_font.erase("font_path");
	const auto font_missing = viewer_config::validate(no_font);
	report(!font_missing && want_error(font_missing.error(),
	"font_path", "missing key"), "missing font path names the key");
	auto relative_font = base();
	relative_font["font_path"] = "DejaVuSans.ttf";
	const auto font_relative = viewer_config::validate(relative_font);
	report(!font_relative && want_error(font_relative.error(),
	"'font_path'", "absolute"), "relative font path rejected");
	auto blank_font = base();
	blank_font["font_path"] = "";
	const auto font_blank = viewer_config::validate(blank_font);
	report(!font_blank && want_error(font_blank.error(),
	"'font_path'", "absolute"), "blank font path rejected");

	return check::summary("test_viewer_config");
}
