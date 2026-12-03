#pragma once

#include <cstdint>
#include <string>

// a Settings row's binds (#609): a key that toggles an on/off row, or holds it
// on or off while it is down. Like every gameplay key (#424) each is a game
// bind of a console command, so the Binds page lists, sets and clears them:
//   p2sr_setting_toggle <setting>     the row's switch, as a click on it
//   +p2sr_setting_on <setting>        on while the key is held
//   +p2sr_setting_off <setting>       off while the key is held
// the engine runs the '-' command with the same setting when the key goes up.
namespace p2sr::settings {
	enum class bind_kind_t : std::int32_t {
		toggle,
		hold_on,
		hold_off,
	};

	inline constexpr std::int32_t bind_kind_count{ 3 };

	inline constexpr const char* toggle_command{ "p2sr_setting_toggle" };
	inline constexpr const char* hold_on_command{ "+p2sr_setting_on" };
	inline constexpr const char* hold_on_release{ "-p2sr_setting_on" };
	inline constexpr const char* hold_off_command{ "+p2sr_setting_off" };
	inline constexpr const char* hold_off_release{ "-p2sr_setting_off" };

	// the bind's command for a setting ("+p2sr_setting_on feature_pb_ghost").
	std::string setting_bind( bind_kind_t kind, const char* setting );

	// one ';' part of a bind: whether it is a setting bind, and which. the
	// setting is a whole word of letters, digits, '_' and '.'.
	bool parse_setting_bind( const char* part, bind_kind_t& kind, std::string& setting );

	// what a kind does, for the menu and the Binds page: "Toggle", "On while
	// held", "Off while held".
	const char* bind_kind_label( bind_kind_t kind ) noexcept;
}
