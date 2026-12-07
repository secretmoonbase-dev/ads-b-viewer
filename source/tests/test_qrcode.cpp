// test_qrcode.cpp - the QR seam over vendored Nayuki qrcodegen (Issue 12,
// Decision 0016): the frozen-matrix vectors below are proven, not
// self-referential - each was rendered at 8 px per module with a 4-module
// quiet zone and decoded back to its exact text by OpenCV's independent
// QR decoder (2026-11-08). segno, a second independent encoder, agrees
// on the version and ECC of both; encoders may legitimately differ in
// which penalty-minimizing mask they pick, so what is frozen here is
// this exact (decode-verified) matrix, not any particular tie-break.
// The oversized case is the degrade path: a link that cannot fit yields
// nullopt, and chrome shows no QR rather than a truncated or smeared one.
#include "check.hpp"
#include "qrcode.hpp"

#include <string>
#include <string_view>
#include <vector>

namespace {

	using check::report;

	const std::string link =
	"https://www.planespotters.net/photo/719515/"
	"boeing-737-900er-n525as-alaska-airlines";

	bool matches(const qrcode::Bitmap& b, const std::vector<std::string_view>& want) {
		if (b.size != static_cast<int>(want.size())) {
			return false;
		}
		for (int y = 0; y < b.size; ++y) {
			for (int x = 0; x < b.size; ++x) {
				const char got = b.dark[static_cast<std::size_t>(y) * b.size + x]
				? '#' : '.';
				if (got != want[static_cast<std::size_t>(y)][static_cast<std::size_t>(x)]) {
					return false;
				}
			}
		}
		return true;
	}

	const std::vector<std::string_view> hello_world_v1_m = {
		"#######.##....#######",
		"#.....#.#..#..#.....#",
		"#.###.#.#..##.#.###.#",
		"#.###.#.#.....#.###.#",
		"#.###.#.#.#...#.###.#",
		"#.....#...#...#.....#",
		"#######.#.#.#.#######",
		"........#............",
		".##.#.##....#.#.#####",
		".#......####....#...#",
		"..##.###.##...#.##...",
		".##.##.#..##.#.#.###.",
		"#...#.#.#.###.###.#.#",
		"........##.#..#...#.#",
		"#######.#.#....#.##..",
		"#.....#..#.##.##.#...",
		"#.###.#.#.#...#######",
		"#.###.#..#.#.#.#...#.",
		"#.###.#.#..#.###.#..#",
		"#.....#.#.####...#.##",
		"#######....#.###....#",
	};

	const std::vector<std::string_view> photo_page_v4_m = {
		"#######.####...###...##.......#######",
		"#.....#.####..##...#.#......#.#.....#",
		"#.###.#.##.####...##.#...#.#..#.###.#",
		"#.###.#...#.#.####.#.###.#..#.#.###.#",
		"#.###.#.####.#...###.#....#.#.#.###.#",
		"#.....#....#.###..#.#.####....#.....#",
		"#######.#.#.#.#.#.#.#.#.#.#.#.#######",
		"..........#.#..##.#...#####..........",
		"#..######.#.#.#..#......#..###..#.###",
		"#.##....#....#..####.####.##.#..##.#.",
		".#..###.###.##.##.....##...#..##..#.#",
		"..##.#...####.#.##....#.#.#.#..#.####",
		"##..#.###.####.#..###..#...##.#..#..#",
		"#...##.####....#.##..#.#...###..##...",
		"......##.#.#.###...#.#...####.#.#####",
		".###.#..#.#.#.#.#.#.#.#......#.#.##..",
		".#.##.#######..#...##.##.#..####..###",
		"...#.#....#.......#####....##....##..",
		"..#.###.##..#.#.#..#...#..###.#.#.#.#",
		"####.#...#.###.##..#....##...#...#..#",
		".#..###.###.#.#..##.....#.########...",
		".#.#....###.#..###.#..##.#.#.#..#.#..",
		"#.#.###.##..#..####.##.###.#..##.#..#",
		"##..##.#..###.#..#.....#....#..####..",
		".##.###.##.#..###..##..##.##.###.....",
		"##.#....###.##....#.#.##.#.#...##.#..",
		"##...###.###..##.#.###...#.#.##.#.###",
		"#.#.#.....##..###...#.....#.##.####..",
		"#.##..####.#.####.#...##.#..#########",
		"........#.##.####..##......##...#.##.",
		"#######.#..###.#...#..####..#.#.#..##",
		"#.....#.##.##.....#...#..#.##...#..##",
		"#.###.#.#.###....#.........######..##",
		"#.###.#.#####.##..##..####....#..#.##",
		"#.###.#..##..######..#####..##..###.#",
		"#.....#..#..#.#..#.#..#.#.##....#####",
		"#######.#####..#..#.#.##...##.##.#..#",
	};

}

int main() {
	// A short alphanumeric text: the compact-mode choice QR itself makes,
	// version 1 at medium ECC, 21 modules.
	const auto hello = qrcode::encode("HELLO WORLD");
	report(hello && matches(*hello, hello_world_v1_m),
	"\"HELLO WORLD\" encodes to the decode-verified version 1 matrix");

	// A typical planespotters photo-page link: version 4, 37 modules -
	// which is what plane_panel::qr_fit sized at 3 px modules (scannable)
	// in the 264x176 slot. The URL round-trips exactly: no link shown is
	// a link that is not the one the decode proved (Decision 0016).
	const auto photo = qrcode::encode(link);
	report(photo && photo->size == 37 && matches(*photo, photo_page_v4_m),
	"a typical photo-page link encodes to the decode-verified version 4 matrix");

	// The degrade path: longer than version 40 at medium ECC can hold.
	const auto too_long = qrcode::encode(std::string(4000, 'a') + "!.~");
	report(!too_long, "a link too long for any version yields nullopt, not a QR");

	return check::summary("test_qrcode");
}
