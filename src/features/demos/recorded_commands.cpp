#include "recorded_commands.h"

#include "game_options/cvar_rows.h"
#include "game_options/remembered_cvar.h"
#include "run/rules.h"
#include "settings/setting_binds.h"
#include "text.h"
#include "tier1/convar.h"

#include <algorithm>
#include <iterator>

// decides what of a console command goes into a demo.
namespace p2sr::demos {
	namespace {
		// the most bytes of a command.
		constexpr std::size_t max_command{ 160 };

		// the gameplay commands and variables that no other list has: cheats and the run rules' settings count too.
		// one that never takes an argument needs no place here.
		constexpr const char* gameplay_names[]{
		    // cheats, the game's speed and its movement.
		    "sv_cheats",
		    "host_timescale",
		    "host_framerate",
		    "sv_player_funnel_into_portals",
		    "portal_use_player_avoidance",
		    "p2sr_timescale",
		    "p2sr_noclip",

		    // saves, loads and pauses.
		    "save",
		    "load",
		    "setpause",
		    "unpause",
		    "p2sr_save",
		    "p2sr_load",
		    "p2sr_savestate",
		    "p2sr_mark",
		    "p2sr_goto",
		    "p2sr_bookmark",

		    // maps and restarts.
		    "map",
		    "ss_map",
		    "changelevel",
		    "changelevel2",
		    "sv_bonus_challenge",
		    "p2sr_challenge_mode",
		    "p2sr_cm_play",
		    "p2sr_practice_start",
		    "p2sr_restart",
		    "p2sr_takeover",

		    // portals and coop.
		    "change_portalgun_linkage_id",
		    "mp_select_level",
		    "mp_mark_course_complete",
		    "in_forceuser",

		    // the client's mode, its features and its viewsnaps.
		    "p2sr_mode",
		    "p2sr_feature",
		    "p2sr_snap",
		};

		// chat, and what leads to a server or signs in at one.
		constexpr const char* private_parts[]{ "password", "rcon", "chat", "messagemode" };
		constexpr const char* private_starts[]{ "con_", "connect", "say" };

		bool same_name( std::string_view one, std::string_view other ) noexcept {
			return one.size( ) == other.size( ) && starts_without_case( one.data( ), other.data( ), other.size( ) );
		}

		bool name_starts( std::string_view name, std::string_view start ) noexcept {
			return name.size( ) >= start.size( ) && starts_without_case( name.data( ), start.data( ), start.size( ) );
		}

		bool holds_without_case( std::string_view text, std::string_view part ) noexcept {
			for( std::size_t at = 0; at + part.size( ) <= text.size( ); ++at ) {
				if( starts_without_case( text.data( ) + at, part.data( ), part.size( ) ) )
					return true;
			}

			return false;
		}

		bool private_name( std::string_view name ) noexcept {
			const auto starts = [ name ]( std::string_view start ) { return name_starts( name, start ); };
			const auto holds  = [ name ]( std::string_view part ) { return holds_without_case( name, part ); };

			return same_name( name, "con" ) ||
			       std::any_of( std::begin( private_starts ), std::end( private_starts ), starts ) ||
			       std::any_of( std::begin( private_parts ), std::end( private_parts ), holds );
		}

		bool gameplay_name( std::string_view name, int flags ) noexcept {
			// the script commands are cheats, and what they run is free text.
			if( name_starts( name, "script" ) )
				return false;

			const auto listed = [ name ]( const char* other ) { return same_name( name, other ); };
			const auto ruled  = [ name ]( const run_mode::rule_t& rule ) { return same_name( name, rule.m_name ); };
			const auto kept   = [ name ]( const game_options::kept_option_t& option ) {
                return same_name( name, option.m_option->m_cvar );
			};

			return ( flags & sdk::FCVAR_CHEAT ) != 0 || run_mode::action_command( name ) ||
			       std::any_of( std::begin( gameplay_names ), std::end( gameplay_names ), listed ) ||
			       std::any_of( std::begin( run_mode::rules ), std::end( run_mode::rules ), ruled ) ||
			       std::any_of( std::begin( game_options::kept_options ), std::end( game_options::kept_options ), kept );
		}

		// p2sr_toggle, p2sr_hold or p2sr_setting_..., with '+' or '-' for one that holds.
		bool setting_command( std::string_view name ) noexcept {
			const bool             holds = button_command( name );
			const std::string_view plain = holds ? name.substr( 1 ) : name;

			return same_name( plain, settings::toggle_command ) || same_name( plain, settings::hold_on_command + 1 ) ||
			       name_starts( plain, "p2sr_setting_" );
		}

		// whether a key for a setting is told whole: a row of the feature table, or a gameplay option. any other is the
		// player's own business.
		bool gameplay_setting( std::string_view arguments ) noexcept {
			const std::string_view setting = arguments.substr( 0, arguments.find( ' ' ) );

			const auto kept = [ setting ]( const game_options::kept_option_t& option ) {
				return same_name( setting, option.m_option->m_setting );
			};

			return name_starts( setting, "feature_" ) || gameplay_name( setting, 0 ) ||
			       same_name( setting, game_options::CvarRows::slow_walk_setting ) ||
			       same_name( setting, game_options::CvarRows::fullbright_setting ) ||
			       std::any_of( std::begin( game_options::kept_options ), std::end( game_options::kept_options ), kept );
		}

		// a key's code, or a custom action's number and that.
		bool only_numbers( std::string_view arguments ) noexcept {
			return arguments.find_first_not_of( "0123456789 " ) == std::string_view::npos;
		}

		// a path, another command's text or anything that isn't plain.
		bool private_arguments( std::string_view arguments ) noexcept {
			const auto plain = []( char letter ) { return letter >= ' ' && letter <= '~'; };

			if( !std::all_of( arguments.begin( ), arguments.end( ), plain ) )
				return true;

			if( arguments.find_first_of( "\\:~@" ) != std::string_view::npos ||
			    arguments.find( ".." ) != std::string_view::npos )
				return true;

			// a path from the root on, or a word that a private command has.
			while( !arguments.empty( ) ) {
				const std::size_t      end  = std::min( arguments.find_first_of( " \"" ), arguments.size( ) );
				const std::string_view word = arguments.substr( 0, end );

				if( !word.empty( ) && ( word.front( ) == '/' || private_name( word ) ) )
					return true;

				arguments.remove_prefix( std::min( end + 1, arguments.size( ) ) );
			}

			return false;
		}
	}

	recorded_t recorded( std::string_view name, std::string_view arguments, int flags ) noexcept {
		if( ( flags & ( sdk::FCVAR_DONTRECORD | sdk::FCVAR_PROTECTED ) ) != 0 || private_name( name ) )
			return recorded_t::never;

		const bool known    = gameplay_name( name, flags ) || ( setting_command( name ) && gameplay_setting( arguments ) );
		const bool gameplay = known && !private_arguments( arguments );
		const bool button   = button_command( name ) && only_numbers( arguments );

		return arguments.empty( ) || gameplay || button ? recorded_t::whole : recorded_t::by_name;
	}

	std::string recorded_text( std::string_view name, std::string_view arguments, int flags ) {
		const recorded_t how = recorded( name, arguments, flags );

		if( how == recorded_t::never )
			return { };

		std::string text{ name };

		if( how == recorded_t::by_name )
			return text + " [the rest left out]";

		if( !arguments.empty( ) )
			text.append( " " ).append( arguments );

		if( text.size( ) > max_command )
			text = text.substr( 0, max_command ) + "[cut here]";

		return text;
	}
}
