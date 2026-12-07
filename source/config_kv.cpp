#include "config_kv.hpp"

#include <filesystem>
#include <fstream>
#include <map>
#include <sstream>
#include <string>
#include <string_view>

namespace config_kv {

	namespace {

		std::string_view trim(std::string_view s) {
			const auto is_space = [](char c) { return c == ' ' || c == '\t' || c == '\r'; };
			while (!s.empty() && is_space(s.front())) {
				s.remove_prefix(1);
			}
			while (!s.empty() && is_space(s.back())) {
				s.remove_suffix(1);
			}
			return s;
		}

		bool key_is_well_formed(std::string_view key) {
			// Letters, digits and '_' only; a key may not start with a digit.
			if (key.empty() || (key.front() >= '0' && key.front() <= '9')) {
				return false;
			}
			for (const char c : key) {
				const bool ok = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
				(c >= '0' && c <= '9') || c == '_';
				if (!ok) {
					return false;
				}
			}
			return true;
		}

	}

	std::expected<std::map<std::string, std::string>, std::string> parse(std::string_view text) {
		std::map<std::string, std::string> entries;
		std::size_t line_no = 0;
		std::size_t start = 0;

		while (true) {
			const auto nl = text.find('\n', start);
			const std::string_view raw = (nl == std::string_view::npos)
			? text.substr(start)
			: text.substr(start, nl - start);
			const std::string_view line = trim(raw);

			if (!line.empty() && line.front() != '#') {
				const auto eq = line.find('=');
				if (eq == std::string_view::npos) {
					// One '=' per key; values may carry further '=' of their own.
					return std::unexpected("line " + std::to_string(line_no + 1) +
					": '" + std::string(line) + "' — expected 'key = value'");
				}
				const std::string_view key = trim(line.substr(0, eq));
				const std::string value(trim(line.substr(eq + 1)));

				if (key.empty()) {
					return std::unexpected("line " + std::to_string(line_no + 1) +
					": empty key — expected 'key = value'");
				}
				if (!key_is_well_formed(key)) {
					return std::unexpected("line " + std::to_string(line_no + 1) +
					": key '" + std::string(key) + "' — expected letters, digits and '_' only");
				}
				if (entries.contains(std::string(key))) {
					return std::unexpected("duplicate key '" + std::string(key) + "'");
				}
				entries[std::string(key)] = value;
			}

			if (nl == std::string_view::npos) {
				break;
			}
			start = nl + 1;
			++line_no;
		}

		return entries;
	}

	std::expected<std::map<std::string, std::string>, std::string> load(
	const std::filesystem::path& path)
	{
		if (!std::filesystem::exists(path)) {
			return std::unexpected("missing file '" + path.string() +
			"' — expected the config file there");
		}
		std::ifstream in(path);
		if (!in) {
			return std::unexpected("could not read '" + path.string() +
			"' — expected a readable config file");
		}
		std::stringstream buffer;
		buffer << in.rdbuf();
		auto entries = parse(buffer.str());
		if (!entries) {
			// parse names the line; the file name is this wrapper's to add.
			return std::unexpected(path.string() + ": " + entries.error());
		}
		return entries;
	}

	std::expected<void, std::string> save(
	const std::map<std::string, std::string>& entries, const std::filesystem::path& path)
	{
		// Atomic write (0004): temp, then rename. A torn save can never
		// become the config file.
		const std::filesystem::path temp = path.string() + ".tmp";
		std::ofstream out(temp);
		if (!out) {
			return std::unexpected("could not write '" + temp.string() +
			"' — expected a writable config path");
		}
		for (const auto& entry : entries) {
			out << entry.first << " = " << entry.second << "\n";
		}
		out.close();
		if (!out) {
			return std::unexpected("write to '" + temp.string() + "' failed");
		}
		std::error_code ec;
		std::filesystem::rename(temp, path, ec);
		if (ec) {
			return std::unexpected("rename '" + temp.string() + "' to '" + path.string() +
			"' failed: " + ec.message());
		}
		return {};
	}

}
