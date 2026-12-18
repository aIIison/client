#pragma once

#include <cstddef>
#include <cstdint>
#include <limits>
#include <string_view>

// the rules' limits that the run badge reads (docs/verification.md, R-cmd
// and R-misc): every row of the command list that names a game setting the
// client can read, and what the rules' prose adds. written by hand from
// p2sr/rules at commit 3cb8816 (commands.csv and the general rules'
// 01_commands.md and 08_miscellaneous.md). the list's SAR rows aren't the
// game's: the client keeps SAR out, and its own equivalents are in
// docs/verification.md.
namespace p2sr::run_mode {
	// how a rule reads its value.
	enum class rule_kind_t : std::uint8_t {
		// between m_min and m_max; only whole numbers with m_whole (the list
		// gives "0, 1").
		range,
		// any number but NaN or an infinity: the list's "Non-NaN related
		// values", and the commands page's ban on movement settings that make
		// the engine produce NaN or infinite movement. m_value is the game's
		// own, what the pre-run check sets back.
		finite,
		// "Banned" (#992): the player may not change it, so it stays at the
		// game's own value: m_value, the game's default and the value the
		// list gives, or the value the setting had when the client first
		// read it, when that lies in [m_min, m_max]. the engine sets rate
		// from Steam's own setting as it starts (docs/re/rules.md), anywhere
		// from 1000 to 30000; the list's 10000 stays allowed beside it.
		game,
		// not a console variable: ticks per second, from the game's tick
		// interval, read as a map comes in. the game's own is m_value; the
		// rules ban changing it (-tickrate or anything else).
		tickrate,
	};

	struct rule_t {
		const char* m_name;
		rule_kind_t m_kind;
		float       m_min;
		float       m_max;
		float       m_value;  // finite, game and tickrate: the game's own value; range: unused
		bool        m_whole;
		// range: what the pre-run check sets a value outside the rules to,
		// the best one for a run (fps_max 999, full movement speed); NaN for
		// the allowed value nearest the player's (cl_fov is their choice).
		float m_best{ std::numeric_limits< float >::quiet_NaN( ) };
	};

	inline constexpr rule_t rules[]{
	    { "fps_max", rule_kind_t::range, 30.0f, 999.0f, 0.0f, false, 999.0f },
	    { "cl_fov", rule_kind_t::range, 45.0f, 140.0f, 0.0f, false },
	    { "cl_forwardspeed", rule_kind_t::range, 0.0f, 175.0f, 0.0f, false, 175.0f },
	    { "cl_backspeed", rule_kind_t::range, 0.0f, 175.0f, 0.0f, false, 175.0f },
	    { "cl_sidespeed", rule_kind_t::range, 0.0f, 175.0f, 0.0f, false, 175.0f },
	    { "cl_mouselook", rule_kind_t::range, 0.0f, 1.0f, 0.0f, true, 1.0f },
	    { "cl_showpos", rule_kind_t::range, 0.0f, 1.0f, 0.0f, true, 0.0f },
	    { "developer", rule_kind_t::range, 0.0f, 1.0f, 0.0f, true, 0.0f },
	    { "mat_fullbright", rule_kind_t::range, 0.0f, 1.0f, 0.0f, true, 0.0f },
	    // the list's "Non-NaN related values", then the other settings that
	    // turn mouse and key input into the player's view and movement.
	    { "sensitivity", rule_kind_t::finite, 0.0f, 0.0f, 3.0f, false },
	    { "cl_yawspeed", rule_kind_t::finite, 0.0f, 0.0f, 210.0f, false },
	    { "cl_pitchspeed", rule_kind_t::finite, 0.0f, 0.0f, 225.0f, false },
	    { "m_yaw", rule_kind_t::finite, 0.0f, 0.0f, 0.022f, false },
	    { "m_pitch", rule_kind_t::finite, 0.0f, 0.0f, 0.022f, false },
	    { "m_forward", rule_kind_t::finite, 0.0f, 0.0f, 1.0f, false },
	    { "m_side", rule_kind_t::finite, 0.0f, 0.0f, 0.8f, false },
	    { "zoom_sensitivity_ratio", rule_kind_t::finite, 0.0f, 0.0f, 0.5f, false },
	    { "cl_anglespeedkey", rule_kind_t::finite, 0.0f, 0.0f, 0.67f, false },
	    // banned: the list's value is the game's own (cl_interp 0.1,
	    // cl_interp_ratio 2, rate 10000), or none, which leaves them at the
	    // game's 0. cl_cmdrate and cl_updaterate aren't on the list; they
	    // are the network rates the rules leave at the game's.
	    { "cl_interp", rule_kind_t::game, 0.1f, 0.1f, 0.1f, false },
	    { "cl_interp_ratio", rule_kind_t::game, 2.0f, 2.0f, 2.0f, false },
	    { "rate", rule_kind_t::game, 1000.0f, 30000.0f, 10000.0f, false },
	    { "cl_cmdrate", rule_kind_t::game, 30.0f, 30.0f, 30.0f, false },
	    { "cl_updaterate", rule_kind_t::game, 20.0f, 20.0f, 20.0f, false },
	    { "vm_debug", rule_kind_t::game, 0.0f, 0.0f, 0.0f, false },
	    { "net_fakelag", rule_kind_t::game, 0.0f, 0.0f, 0.0f, false },
	    { "net_fakejitter", rule_kind_t::game, 0.0f, 0.0f, 0.0f, false },
	    { "net_fakeloss", rule_kind_t::game, 0.0f, 0.0f, 0.0f, false },
	    // the miscellaneous rules: the tickrate can't change.
	    { "tickrate", rule_kind_t::tickrate, 60.0f, 60.0f, 60.0f, false },
	};
	inline constexpr std::size_t rule_count = sizeof( rules ) / sizeof( rules[ 0 ] );
	static_assert( rule_count <= 32, "the badge keeps one bit per rule" );

	// the index of the tickrate rule: the one not read from the console.
	constexpr std::size_t tickrate_rule( ) noexcept {
		for( std::size_t index = 0; index < rule_count; ++index ) {
			if( rules[ index ].m_kind == rule_kind_t::tickrate )
				return index;
		}

		return rule_count;
	}
	static_assert( tickrate_rule( ) < rule_count, "the rules hold the tickrate" );

	// the Action commands (R-script, #1342): the scripting rules allow at most
	// one per key press and one per release. The command list's Action rows at
	// 3cb8816, and the rest of the player's movement and view buttons, which
	// the rules' definition counts as Action commands ("all player movement
	// commands") though the list has no row for them (+jump, +moveup, +speed,
	// +walk). +remote_view (Non-functional), +zoom and +mouse_menu
	// (Functional) aren't. stopvideos is an Action only in a cutscene video,
	// and a key's bind can't tell, so it isn't counted.
	inline constexpr const char* action_commands[]{
	    "+forward",
	    "-forward",
	    "+back",
	    "-back",
	    "+moveleft",
	    "-moveleft",
	    "+moveright",
	    "-moveright",
	    "+left",
	    "-left",
	    "+right",
	    "-right",
	    "+duck",
	    "-duck",
	    "+jump",
	    "-jump",
	    "+moveup",
	    "-moveup",
	    "+movedown",
	    "-movedown",
	    "+speed",
	    "-speed",
	    "+walk",
	    "-walk",
	    "+use",
	    "-use",
	    "+attack",
	    "-attack",
	    "+attack2",
	    "-attack2",
	    "+lookup",
	    "-lookup",
	    "+lookdown",
	    "-lookdown",
	    "+quick_ping",
	    "+coop_ping",
	    "-mouse_menu",
	    "load",
	};

	// whether a command (its name, then its arguments) is an Action command;
	// names match without case, as the console's do.
	inline bool action_command( std::string_view command ) noexcept {
		const std::string_view name = command.substr( 0, command.find_first_of( " \t" ) );
		for( const char* action : action_commands ) {
			const std::string_view text{ action };
			if( text.size( ) != name.size( ) )
				continue;
			std::size_t index = 0;
			while( index < name.size( ) && ( name[ index ] | 0x20 ) == ( text[ index ] | 0x20 ) )
				++index;
			if( index == name.size( ) )
				return true;
		}

		return false;
	}
}
