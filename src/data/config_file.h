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
	//   version = 2
	//
	//   hud_timer = 1
	//   board_url = "https://example.invalid/api/v1"
	//
	// one value per setting. text values are double-quoted with \\, \", \n,
	// \r and \t escapes; numbers are plain decimals with a '.' whatever the
	// locale.
	//
	// version 1 files kept setting profiles: a "profile = ..." line and
	// [shared], [challenge_mode], [fullgame] and [practice] sections. they
	// still read: [shared] and [challenge_mode] give the values (the latter
	// wins), the other two sections and the profile line are ignored.
	inline constexpr const char*   config_file_name{ "config.ini" };
	inline constexpr std::uint32_t config_file_version{ 2 };

	// one name = value line, with the value unquoted and unescaped.
	struct config_line_t {
		std::string m_name;
		std::string m_value;
		bool        m_quoted;
	};

	struct config_document_t {
		std::uint32_t                m_version;
		std::vector< config_line_t > m_lines;  // one per name, in file order
	};

	enum class config_parse_t : std::uint8_t {
		parsed,
		malformed,  // a line that isn't a comment, a section or name = value; a bad name, section or escape; no version
		newer,      // written by a newer client; never overwritten
	};

	config_parse_t parse_config( const std::string& text, config_document_t& document );

	// the file text, lines in document order.
	std::string format_config( const config_document_t& document );

	// names are [A-Za-z0-9_.-]+, so every name round-trips through the file.
	bool config_name_valid( const char* name ) noexcept;

	// a numeric setting value as the file writes it: toggles as 0 or 1,
	// integers and keys as whole numbers, decimals in the shortest form that
	// reads back as the same float.
	std::string format_config_number( setting_type_t type, double value );

	// the reverse; toggles also accept true and false. false for text that
	// isn't a number of that type; range checks are the caller's.
	bool parse_config_number( setting_type_t type, const std::string& text, double& value );

}
