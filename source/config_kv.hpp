#pragma once

#include <expected>
#include <filesystem>
#include <map>
#include <string>
#include <string_view>

namespace config_kv {
	std::expected<std::map<std::string, std::string>, std::string> parse(std::string_view text);

	// The flat config file at the flat path (Decision 0004; first-run
	// posture amended by Decision 0017): load reads the file and parses it,
	// and a file that exists is strict — parse or key errors refuse. The
	// file-missing case is the caller's echoed defaults (config_defaults);
	// load's own missing-file error stays as the race guard. save writes
	// 'key = value' lines sorted, atomically: bytes land in <path>.tmp,
	// then a rename moves them into place (story 9's drag-recenter
	// write-back; crash recovery is a requirement).
	std::expected<std::map<std::string, std::string>, std::string> load(
	const std::filesystem::path& path);
	std::expected<void, std::string> save(
	const std::map<std::string, std::string>& entries, const std::filesystem::path& path);
}
