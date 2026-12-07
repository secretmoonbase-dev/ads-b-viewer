#pragma once

#include "receiver_site.hpp"

#include <map>
#include <optional>
#include <string>

namespace config_defaults {
	// The built-in first-run table (Decision 0017): used only when the
	// config file is missing, and echoed at startup — never silent. It
	// carries every key of the closed schema; test_config_defaults runs it
	// through viewer_config::validate, so the defaults can never drift from
	// the operator schema. A config file that exists is strict, as always.
	std::map<std::string, std::string> table();

	// The table with the site keys replaced by the receiver's own position
	// when one was found (0017); the stand-in stays otherwise.
	std::map<std::string, std::string> first_run_table(std::optional<receiver_site::Site> site);

	// The stand-in site: Minneapolis, MN — the owner's pick for a popular
	// area when the receiver names no position (0017). ground_elev stays 0
	// (bands from sea level) until the operator writes the truth.
	inline constexpr double standin_lat = 44.9778;
	inline constexpr double standin_lon = -93.265;

	// Where the tar1090/readsb stack of 0010 writes the receiver's own
	// position (DECODER_OPTIONS="--lat … --lon …"); verified on both hosts.
	inline constexpr char receiver_args_path[] = "/etc/default/readsb";
}
