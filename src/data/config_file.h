#pragma once

#include "config.h"

#include <cstdint>
#include <string>
#include <vector>

namespace p2sr {

	// the config file, inside the user data folder. it is a small INI-style
	// text file the client writes and people may edit by hand:
	//
	//   # comment
	//   version = 1
	//   profile = challenge_mode
	//
	//   [shared]
	//   hud_timer = 1
	//   board_url = "https://example.invalid/api/v1"
	//
	//   [challenge_mode]
	//   auto_restart = 1
	//
	// [shared] holds the settings every profile uses; [challenge_mode],
	// [fullgame] and [practice] hold one value each for per-profile settings.
	// a per-profile setting found in [shared] applies to every profile.
	// text values are double-quoted with \\, \", \n, \r and \t escapes;
	// numbers are plain decimals with a '.' whatever the locale.
	inline constexpr const char*   config_file_name{ "config.ini" };
	inline constexpr std::uint32_t config_file_version{ 1 };
	inline constexpr const char*   config_shared_section{ "shared" };

	// one name = value line, with the value unquoted and unescaped.
	struct config_line_t {
		std::string m_section;
		std::string m_name;
		std::string m_value;
		bool        m_quoted;
	};

	struct config_document_t {
		std::uint32_t                m_version;
		std::string                  m_profile;  // empty when the file names none
		std::vector< config_line_t > m_lines;
	};

	enum class config_parse_t : std::uint8_t {
		parsed,
		malformed,  // a line that isn't a comment, a section or name = value; a bad name, section or escape; no version
		newer,      // written by a newer client; never overwritten
	};

	config_parse_t parse_config( const std::string& text, config_document_t& document );

	// the file text, with the sections in a fixed order (shared first, then
	// the profiles) and lines in document order inside each.
	std::string format_config( const config_document_t& document );

	// names are [A-Za-z0-9_.-]+, so every name round-trips through the file.
	bool config_name_valid( const char* name ) noexcept;

	// 0 for [shared], 1 + the profile for a profile section, -1 for anything else.
	int config_section( const std::string& name ) noexcept;

	// a numeric setting value as the file writes it: toggles as 0 or 1,
	// integers and keys as whole numbers, decimals in the shortest form that
	// reads back as the same float.
	std::string format_config_number( setting_type_t type, double value );

	// the reverse; toggles also accept true and false. false for text that
	// isn't a number of that type; range checks are the caller's.
	bool parse_config_number( setting_type_t type, const std::string& text, double& value );

}
