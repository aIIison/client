#pragma once

#include "config.h"

#include <cstdint>
#include <string>
#include <vector>

namespace p2sr {

	// the settings files, inside the user data folder: settings.ini holds what
	// a player chooses in a menu, state.ini what the client remembers. both
	// are small INI-style text files the client rewrites; people may edit
	// settings.ini by hand while the game is closed:
	//
	//   # comment
	//   version = 3
	//
	//   [hud]
	//   # --- Crosshair ---
	//   # Colour. The drawn crosshair's colour. Default: "#FFFFFF".
	//   crosshair_colour = "#FF7F00"
	//   feature_no_weapon_sway = off
	//   feature_no_weapon_sway @ coop = on
	//
	// only values that differ from their default are written. a [section] in
	// settings.ini is a heading for the reader: names are looked up wherever
	// they are. in state.ini the section is the name's prefix ([cm] board_tab
	// is cm.board_tab; [client] holds names without a dot). toggles read on,
	// off, true, false, 1 or 0 and are written on or off; choices are written
	// bare; text is double-quoted with \\, \", \n, \r and \t escapes; numbers
	// are plain decimals with a '.' whatever the locale. "name @ place = value"
	// is the setting's value in a place (words of [A-Za-z0-9_./-]).
	inline constexpr const char*   settings_file_name{ "settings.ini" };
	inline constexpr std::uint32_t settings_file_version{ 3 };
	inline constexpr const char*   state_file_name{ "state.ini" };
	inline constexpr std::uint32_t state_file_version{ 1 };

	// a line of settings.ini or state.ini, with the value unquoted and
	// unescaped.
	struct ini_line_t {
		std::string m_section;  // the [section] it was read under
		std::string m_name;     // the setting's full name
		std::string m_place;    // after '@'; empty for the setting's own value
		std::string m_value;
		bool        m_quoted;
	};

	// a line that was skipped, 1-based, and why.
	struct ini_problem_t {
		std::size_t m_line;
		const char* m_reason;
	};

	struct ini_document_t {
		std::uint32_t                m_version;
		std::vector< ini_line_t >    m_lines;  // one per name and place, in file order
		std::vector< ini_problem_t > m_skipped;
	};

	enum class ini_parse_t : std::uint8_t {
		parsed,    // every line that reads is in the document; the rest are in m_skipped
		unusable,  // no version line, or not text
		newer,     // written by a newer client: read, but never overwritten
	};

	// newest is the format's version; prefixed reads state.ini's names.
	ini_parse_t parse_ini( const std::string& text, std::uint32_t newest, bool prefixed, ini_document_t& document );

	// a place as written after '@': blanks collapse to one space; false for
	// an empty place or one with other characters.
	bool normalize_place( std::string& place );

	// appends value as a file holds it: quoted and escaped, or bare.
	void append_ini_value( std::string& out, const std::string& value, bool quoted );

	// "on" or "off".
	const char* toggle_word( bool on ) noexcept;

	// the comment line written above a setting, without the leading "# ":
	// its label, description, default and the values it takes.
	std::string setting_comment( const setting_info_t& info );

	// the old single file, read once and then moved into backups/ (version
	// 2; version 1 files kept setting profiles: a "profile = ..." line and
	// [shared], [challenge_mode], [fullgame] and [practice] sections. they
	// still read: [shared] and [challenge_mode] give the values (the latter
	// wins), the other two sections and the profile line are ignored).
	inline constexpr const char*   config_file_name{ "config.ini" };
	inline constexpr std::uint32_t config_file_version{ 2 };
	inline constexpr const char*   config_backup_folder{ "backups" };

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

	// names are [A-Za-z0-9_.-]+, so every name round-trips through the file.
	bool config_name_valid( const char* name ) noexcept;

	// a numeric setting value as the file writes it: toggles as 0 or 1,
	// integers and keys as whole numbers, decimals in the shortest form that
	// reads back as the same float.
	std::string format_config_number( setting_type_t type, double value );

	// the reverse; toggles also accept on, off, true and false. false for text that
	// isn't a number of that type; range checks are the caller's.
	bool parse_config_number( setting_type_t type, const std::string& text, double& value );

}
