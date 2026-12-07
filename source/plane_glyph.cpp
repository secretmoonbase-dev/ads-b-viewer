#include "plane_glyph.hpp"

#include <cmath>
#include <numbers>
#include <vector>

namespace plane_glyph {

	namespace {

		// The canonical silhouette as icon-box fractions (u right, v down),
		// clockwise from the nose, symmetric about u = 0.5: fuselage with the
		// nose at top and tail at bottom, wings crossing at mid-height,
		// tailplane below them. Fractions scale with any icon size.
		const std::vector<std::pair<double, double>> silhouette = {
			{0.50, 0.04}, // nose
			{0.56, 0.36}, // fuselage right, wing leading junction
			{0.96, 0.50}, // right wingtip, leading corner
			{0.96, 0.58}, // right wingtip, trailing corner
			{0.56, 0.62}, // wing trailing meets the fuselage
			{0.56, 0.74}, // fuselage right, tailplane leading junction
			{0.72, 0.84}, // right tailplane tip, leading corner
			{0.72, 0.90}, // right tailplane tip, trailing corner
			{0.50, 0.96}, // tail
			{0.28, 0.90}, // mirrored tailplane (left side back up)
			{0.28, 0.84},
			{0.44, 0.74},
			{0.44, 0.62},
			{0.04, 0.58},
			{0.04, 0.50},
			{0.44, 0.36},
		};

	}

	std::vector<Point> outline(int size_px, double heading_deg) {
		// Compass heading -> radians. In screen coordinates (y down) the
		// plain rotation formula turns north into the clockwise compass
		// direction: nose offset (0, -1) at 90 deg becomes (1, 0) = east.
		const double rad = heading_deg * std::numbers::pi / 180.0;
		const double cos_h = std::cos(rad);
		const double sin_h = std::sin(rad);
		const double center = size_px / 2.0;

		std::vector<Point> out;
		out.reserve(silhouette.size());
		for (const auto& fraction : silhouette) {
			const double dx = fraction.first * size_px - center;
			const double dy = fraction.second * size_px - center;
			out.push_back(Point{
			center + dx * cos_h - dy * sin_h,
			center + dx * sin_h + dy * cos_h});
		}
		return out;
	}

}
