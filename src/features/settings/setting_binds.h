#pragma once

#include <cstdint>
#include <string>

// a Settings row's binds (#609): a key that toggles an on/off row, holds it on
// or off while it is down, or gives a number two values (#662) that it
// toggles between or holds one of while it is down (#903). Like every
// gameplay key (#424) each is a game bind of a console command, so the Controls
// page lists, sets and clears them:
//   p2sr_setting_toggle <setting>     the row's switch, as a click on it
//   +p2sr_setting_on <setting>        on while the key is held
//   +p2sr_setting_off <setting>       off while the key is held
//   p2sr_setting_switch <setting> <a> <b>    to the other value
//   +p2sr_setting_second <setting> <a> <b>   b while the key is held, a after
//   +p2sr_setting_first <setting> <a> <b>    a while the key is held, b after
// a number's setting may be a game option's variable too (cl_fov), and its
// values are as the row shows them; each press is saved, as typing it is.
// the engine runs the '-' command with the same words when the key goes up.
namespace p2sr::settings {
	enum class bind_kind_t : std::int32_t {
		toggle,
		hold_on,
		hold_off,
		values,       // a number: toggles between its two values
		hold_second,  // a number: its second value while held
		hold_first,   // a number: its first value while held
	};

	inline constexpr std::int32_t bind_kind_count{ 6 };

	inline constexpr const char* toggle_command{ "p2sr_setting_toggle" };
	inline constexpr const char* hold_on_command{ "+p2sr_setting_on" };
	inline constexpr const char* hold_on_release{ "-p2sr_setting_on" };
	inline constexpr const char* hold_off_command{ "+p2sr_setting_off" };
	inline constexpr const char* hold_off_release{ "-p2sr_setting_off" };

	inline constexpr const char* switch_command{ "p2sr_setting_switch" };
	inline constexpr const char* hold_second_command{ "+p2sr_setting_second" };
	inline constexpr const char* hold_second_release{ "-p2sr_setting_second" };
	inline constexpr const char* hold_first_command{ "+p2sr_setting_first" };
	inline constexpr const char* hold_first_release{ "-p2sr_setting_first" };

	// a number's binds: their setting is a value_pair_t.
	constexpr bool number_bind( bind_kind_t kind ) noexcept {
		return kind == bind_kind_t::values || kind == bind_kind_t::hold_second || kind == bind_kind_t::hold_first;
	}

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

	// the value a number bind's key gives the row, now at value: a toggle's
	// press switches (its release does nothing: false), a hold's press takes
	// the held value and its release the other one.
	bool press_value( bind_kind_t kind, const value_pair_t& pair, double value, bool pressed, double& result ) noexcept;

	// a number as its row shows it: 90, 0.5, 1.25.
	std::string value_text( double value );

	// the bind's command for a setting ("+p2sr_setting_on feature_pb_ghost");
	// for a number's binds, setting is the value_pair.
	std::string setting_bind( bind_kind_t kind, const char* setting );

	// one ';' part of a bind: whether it is a setting bind, and which. the
	// setting is a whole word of letters, digits, '_' and '.'; for a number's
	// binds the value_pair. a bind saved before #903 ("p2sr_setting_switch")
	// is the number's toggle.
	bool parse_setting_bind( const char* part, bind_kind_t& kind, std::string& setting );

	// what a kind does, for the menu and the Controls page, worded alike for
	// both kinds of row: "Toggle", "On while held", "Off while held";
	// "Toggle", "Second value while held", "First value while held".
	const char* bind_kind_label( bind_kind_t kind ) noexcept;

	// a number bind as the Controls page names it: "90 / 110" for a toggle,
	// "110 while held, else 90" for a hold.
	std::string values_label( bind_kind_t kind, const value_pair_t& pair );
}
