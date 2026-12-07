#include "label.hpp"

#include <string>

namespace label {

	std::string text_of(const std::string& callsign, const std::string& radar_id) {
		// Trim both ends: readsb pads to 8 chars and some producers pad both
		// sides. Padding is not part of the label.
		const auto first = callsign.find_first_not_of(' ');
		if (first != std::string::npos) {
			const auto last = callsign.find_last_not_of(' ');
			return callsign.substr(first, last - first + 1);
		}
		return radar_id;
	}

	Box center_below(const Box& icon, int text_w, int text_h) {
		return Box{
		icon.x + icon.w / 2 - text_w / 2,
		icon.y + icon.h + gap_px,
		text_w,
		text_h};
	}

}
