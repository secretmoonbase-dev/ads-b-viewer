#include "font_stb.hpp"

#define STB_TRUETYPE_IMPLEMENTATION
#include "stb/stb_truetype.h"

#include <algorithm>
#include <cmath>
#include <expected>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

namespace font_stb {

	int Font::pixel_height() const { return pixel_height_; }
	int Font::ascent_px() const { return ascent_px_; }
	int Font::descent_px() const { return descent_px_; }

	std::expected<Font, std::string> load(const std::string& path, int pixel_height) {
		if (pixel_height <= 0) {
			return std::unexpected("expected a positive pixel height, got " +
			std::to_string(pixel_height));
		}
		if (!std::filesystem::exists(path)) {
			return std::unexpected("missing file '" + path +
			"' — expected the font file there");
		}
		std::ifstream in(path, std::ios::binary);
		if (!in) {
			return std::unexpected("could not read '" + path +
			"' — expected a readable font file");
		}
		Font font;
		font.bytes_.assign(std::istreambuf_iterator<char>(in),
		std::istreambuf_iterator<char>());
		if (in.bad()) {
			return std::unexpected("could not read '" + path +
			"' — expected a readable font file");
		}
		const int offset = stbtt_GetFontOffsetForIndex(font.bytes_.data(), 0);
		if (offset < 0 ||
		stbtt_InitFont(&font.info_, font.bytes_.data(), offset) == 0)
		{
			return std::unexpected("could not read font '" + path +
			"' — expected a readable TrueType or OpenType font");
		}
		font.scale_ = stbtt_ScaleForPixelHeight(&font.info_, pixel_height);
		if (font.scale_ <= 0.0) {
			return std::unexpected("could not read font '" + path +
			"' — expected a readable TrueType or OpenType font");
		}
		font.pixel_height_ = pixel_height;
		int ascent = 0;
		int descent = 0;
		int line_gap = 0; // single-line labels: leading is not applied, written down
		stbtt_GetFontVMetrics(&font.info_, &ascent, &descent, &line_gap);
		font.ascent_px_ = static_cast<int>(std::ceil(ascent * font.scale_));
		font.descent_px_ = static_cast<int>(std::ceil(-descent * font.scale_));
		return font;
	}

	double Font::pen_advance(std::string_view text) const {
		double pen = 0.0;
		for (const char c : text) {
			int advance = 0;
			int lsb = 0;
			stbtt_GetCodepointHMetrics(&info_,
			static_cast<int>(static_cast<unsigned char>(c)), &advance, &lsb);
			pen += advance * scale_;
		}
		return pen;
	}

	int text_width(const Font& font, std::string_view text) {
		return static_cast<int>(std::ceil(font.pen_advance(text)));
	}

	Image rasterize(const Font& font, std::string_view text) {
		if (text.empty()) {
			return Image{};
		}
		Image img;
		img.w = static_cast<int>(std::ceil(font.pen_advance(text)));
		img.baseline = font.ascent_px_;
		img.h = font.ascent_px_ + font.descent_px_;
		img.coverage.assign(static_cast<std::size_t>(img.w) * img.h, 0);

		double pen = 0.0;
		for (const char c : text) {
			const int codepoint = static_cast<int>(static_cast<unsigned char>(c));
			const int column = static_cast<int>(std::floor(pen));
			const double subpixel = pen - column;
			int gw = 0;
			int gh = 0;
			int xoff = 0;
			int yoff = 0;
			unsigned char* bitmap = stbtt_GetCodepointBitmapSubpixel(
			&font.info_, font.scale_, font.scale_, subpixel, 0.0,
			codepoint, &gw, &gh, &xoff, &yoff);
			if (bitmap != nullptr) {
				const int gx = column + xoff;
				const int gy = img.baseline + yoff;
				for (int row = 0; row < gh; ++row) {
					for (int col = 0; col < gw; ++col) {
						const int dx = gx + col;
						const int dy = gy + row;
						if (dx < 0 || dy < 0 || dx >= img.w || dy >= img.h) {
							continue; // ink outside the box is clipped, never wrapped
						}
						auto& cell = img.coverage[static_cast<std::size_t>(dy) * img.w + dx];
						cell = std::max(cell, bitmap[static_cast<std::size_t>(row) * gw + col]);
					}
				}
				stbtt_FreeBitmap(bitmap, nullptr);
			}
			int advance = 0;
			int lsb = 0;
			stbtt_GetCodepointHMetrics(&font.info_, codepoint, &advance, &lsb);
			pen += advance * font.scale_;
		}
		return img;
	}

}
