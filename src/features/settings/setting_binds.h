#pragma once

#include <cstdint>
#include <string>

// a Settings row's binds (#609): a key that toggles an on/off row, holds it on
// or off while it is down, or switches a number between two values (#662).
// Like every gameplay key (#424) each is a game bind of a console command, so
// the Binds page lists, sets and clears them:
//   p2sr_setting_toggle <setting>     the row's switch, as a click on it
//   +p2sr_setting_on <setting>        on while the key is held
//   +p2sr_setting_off <setting>       off while the key is held
//   p2sr_setting_switch <setting> <a> <b>   to the other value, saved
// a switch's setting may be a game option's variable too (cl_fov), and its
// values are as the row shows them.
// the engine runs the '-' command with the same setting when the key goes up.
namespace p2sr::settings {
	enum class bind_kind_t : std::int32_t {
		toggle,
		hold_on,
		hold_off,
		values,
	};

	inline constexpr std::int32_t bind_kind_count{ 4 };

	inline constexpr const char* toggle_command{ "p2sr_setting_toggle" };
	inline constexpr const char* hold_on_command{ "+p2sr_setting_on" };
	inline constexpr const char* hold_on_release{ "-p2sr_setting_on" };
	inline constexpr const char* hold_off_command{ "+p2sr_setting_off" };
	inline constexpr const char* hold_off_release{ "-p2sr_setting_off" };

	inline constexpr const char* switch_command{ "p2sr_setting_switch" };

	// a values bind's setting: the row and its two values.
	struct value_pair_t {
		std::string m_name;
		double      m_first;
		double      m_second;
	};

	// "<setting> <a> <b>", and back; false when it isn't that.
	std::string value_pair( const value_pair_t& pair );
	bool        parse_value_pair( const std::string& setting, value_pair_t& pair );

	// the value a press switches to: the one further from the row's, so a
	// value the row couldn't take whole still gives way to the other.
	double other_value( const value_pair_t& pair, double value ) noexcept;

	// a number as its row shows it: 90, 0.5, 1.25.
	std::string value_text( double value );

	// the bind's command for a setting ("+p2sr_setting_on feature_pb_ghost");
	// for values, setting is the value_pair.
	std::string setting_bind( bind_kind_t kind, const char* setting );

	// one ';' part of a bind: whether it is a setting bind, and which. the
	// setting is a whole word of letters, digits, '_' and '.'; for values the
	// value_pair.
	bool parse_setting_bind( const char* part, bind_kind_t& kind, std::string& setting );

	// what a kind does, for the menu and the Binds page: "Toggle", "On while
	// held", "Off while held", "Switch between two values".
	const char* bind_kind_label( bind_kind_t kind ) noexcept;
}
