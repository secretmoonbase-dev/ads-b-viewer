#pragma once

#include "stb/stb_truetype.h"

#include <expected>
#include <string>
#include <string_view>
#include <vector>

namespace font_stb {

	// The vendored stb_truetype seam for callsign labels (story 18). This
	// module reads a font file and hands back coverage bytes; tinting the
	// text and placing it on the window is render_glue's job. No kerning:
	// glyph advances only, whole-pixel placement, documented and uniform.

	// One coverage byte per pixel (0 = none, 255 = full ink), rows of w,
	// h = ascent + descent tall, baseline at row `baseline`. Empty text
	// rasterizes to an empty image.
	struct Image {
		int w = 0;
		int h = 0;
		int baseline = 0;
		std::vector<unsigned char> coverage;
	};

	// Owns the font bytes; move-only so stb's internal pointer never dangles.
	class Font {
	public:
		Font(const Font&) = delete;
		Font& operator=(const Font&) = delete;
		Font(Font&&) = default;
		Font& operator=(Font&&) = default;

		int pixel_height() const;
		int ascent_px() const;
		int descent_px() const;

	private:
		friend std::expected<Font, std::string> load(const std::string& path,
		int pixel_height);
		friend int text_width(const Font& font, std::string_view text);
		friend Image rasterize(const Font& font, std::string_view text);

		Font() = default;

		// Pen advance in px after `text`: sum of glyph advances at the
		// font's scale. Kerning-free by design, documented on the module.
		double pen_advance(std::string_view text) const;

		stbtt_fontinfo info_ = {};
		std::vector<unsigned char> bytes_;
		double scale_ = 0.0;
		int pixel_height_ = 0;
		int ascent_px_ = 0;
		int descent_px_ = 0;
	};

	// Load and init a font file at a label height in px. Fail fast: a
	// missing file names the path; a file stb cannot read as a font is
	// refused as one; a non-positive pixel height is rejected outright.
	std::expected<Font, std::string> load(const std::string& path, int pixel_height);

	// Sum of glyph advances at the font's pixel height, rounded up.
	int text_width(const Font& font, std::string_view text);

	Image rasterize(const Font& font, std::string_view text);

}
