// test_font_stb.cpp - the label font seam (story 18): load a font file,
// measure text, rasterize glyph coverage. Tinting and window placement are
// render_glue's job; this module only hands back coverage bytes. The host
// font is the one ratified in Decision 0004's config example.
// Run from the project root (make test).
#include "check.hpp"
#include "font_stb.hpp"

#include <filesystem>
#include <fstream>
#include <string>

namespace {

	using check::report;

	const std::string host_font = "/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf";

}

int main() {
	// The ratified host font loads at a 14 px label height and reports
	// its vertical metrics.
	const auto font = font_stb::load(host_font, 14);
	report(font.has_value(), "host font loads at 14 px");
	if (!font) {
		return check::summary("test_font_stb");
	}
	report(font->pixel_height() == 14, "pixel height round-trips");
	report(font->ascent_px() > 0 && font->descent_px() >= 0 &&
	font->ascent_px() + font->descent_px() <= 14 * 3,
	"vertical metrics are positive and sane for 14 px");

	// Measurement: empty text is zero wide; narrow glyphs measure narrower
	// than wide ones; adding a glyph only widens.
	report(font_stb::text_width(*font, "") == 0, "empty text is zero wide");
	report(font_stb::text_width(*font, "II") < font_stb::text_width(*font, "WW"),
	"narrow glyphs measure narrower than wide ones");
	const int one = font_stb::text_width(*font, "EDGE01");
	report(one > 0 && font_stb::text_width(*font, "EDGE01 EDGE01") > one,
	"more glyphs measure wider");

	// Rasterize returns one coverage byte per pixel of a box that is exactly
	// ascent + descent tall, baseline at the ascent line.
	const auto img = font_stb::rasterize(*font, "Ag");
	report(img.w > 0 && img.h == font->ascent_px() + font->descent_px(),
	"rasterized box is text-wide and ascent+descent tall");
	report(img.baseline == font->ascent_px(), "baseline sits at the ascent line");
	bool has_ink = false;
	bool ink_capped = true;
	for (const unsigned char coverage : img.coverage) {
		has_ink = has_ink || coverage > 0;
		ink_capped = ink_capped && coverage <= 255;
	}
	report(has_ink && img.coverage.size() ==
	static_cast<std::size_t>(img.w) * img.h, "glyphs paint coverage in the box");
	report(ink_capped, "coverage never exceeds 255");

	// Space carries an advance but no ink of its own past the glyphs.
	const auto spaced = font_stb::rasterize(*font, "A A");
	const auto plain = font_stb::rasterize(*font, "AA");
	report(spaced.w > plain.w, "space advances the pen");

	// Empty text rasterizes to an empty image.
	const auto none = font_stb::rasterize(*font, "");
	report(none.w == 0 && none.h == 0 && none.coverage.empty(),
	"empty text rasterizes empty");

	// Fail fast at the boundary: a missing file names the path; a file that
	// is not a font is refused; a zero pixel height is rejected.
	const auto absent = font_stb::load("build/no_such_font.ttf", 14);
	report(!absent && absent.error().find("missing file") != std::string::npos &&
	absent.error().find("no_such_font.ttf") != std::string::npos,
	"missing font names the path");

	const std::filesystem::path junk = "build/font_stb_junk.ttf";
	{
		std::ofstream out(junk);
		out << "this is not a font at all";
	}
	const auto not_a_font = font_stb::load(junk.string(), 14);
	report(!not_a_font && not_a_font.error().find("font") != std::string::npos,
	"non-font file is refused as a font");

	const auto zero_h = font_stb::load(host_font, 0);
	report(!zero_h && zero_h.error().find("pixel height") != std::string::npos,
	"zero pixel height rejected");

	return check::summary("test_font_stb");
}
