// qrcode.cpp - the house seam over vendored Nayuki qrcodegen (Issue 12).
// Upstream signals "does not fit" with exceptions (length_error/domain_
// error paths); this is the one place that catches them and turns them
// into nullopt - no exceptions cross out of this module. Everything else
// is upstream's, verbatim, under its own header.
#include "qrcode.hpp"

#include "nayuki/qrcodegen.hpp"

#include <exception>
#include <stdexcept>

namespace qrcode {

	std::optional<Bitmap> encode(const std::string& text) {
		try {
			const qrcodegen::QrCode qr = qrcodegen::QrCode::encodeText(
			text.c_str(), qrcodegen::QrCode::Ecc::MEDIUM);
			Bitmap out;
			out.size = qr.getSize();
			out.dark.resize(static_cast<std::size_t>(out.size) *
			static_cast<std::size_t>(out.size));
			for (int y = 0; y < out.size; ++y) {
				for (int x = 0; x < out.size; ++x) {
					out.dark[static_cast<std::size_t>(y) *
					static_cast<std::size_t>(out.size) + x] =
					qr.getModule(x, y);
				}
			}
			return out;
		}
		catch (const std::length_error&) {
			// The library's data_too_long (it derives from length_error):
			// a link too long for even version 40 at medium ECC. The card
			// shows no QR then - visibly, never a truncated link.
			return std::nullopt;
		}
		catch (const std::domain_error&) {
			// Mode complaints (non-numeric/unencodable): encodeText's auto
			// selection cannot hit these itself - defensive only.
			return std::nullopt;
		}
		catch (const std::invalid_argument&) {
			return std::nullopt; // the library's "invalid value" guards
		}
	}

}
