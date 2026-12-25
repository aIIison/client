#include "viewsnap_logic.h"

#include "custom_actions/custom_actions.h"
#include "custom_actions/place_keys.h"
#include "settings/settings_keys.h"
#include "text.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace p2sr::viewsnaps {
	namespace {
		// Arm next snap, and its name from before, which a key still has until the session's first level start
		// (game_options/old_keys.h).
		constexpr const char* arm_command{ "p2sr_snap next" };
		constexpr const char* old_arm_command{ "p2sr_viewsnap next" };

		void replace_all( std::string& text, const std::string& from, const std::string& to ) {
			for( std::size_t at = text.find( from ); at != std::string::npos; at = text.find( from, at + to.size( ) ) )
				text.replace( at, from.size( ), to );
		}
	}

	std::string value_text( double value ) {
		char text[ 32 ];

		for( int digits = 6; digits <= 9; ++digits ) {
			std::snprintf( text, sizeof( text ), "%.*g", digits, value );

			if( static_cast< float >( std::strtod( text, nullptr ) ) == static_cast< float >( value ) )
				break;
		}

		return text;
	}

	float kept_value( const std::string& text ) {
		return static_cast< float >( std::strtod( text.c_str( ), nullptr ) );
	}

	std::string mouse_text( const own_mouse_t& own ) {
		return own.m_sensitivity + " " + own.m_yaw + " " + own.m_customaccel + " " + own.m_rawinput;
	}

	bool arm_key_set( const char* ( *binding )( void* context, std::int32_t code ), void* context,
	                  const std::vector< custom_actions::action_t >& actions, const settings::here_t& here ) {
		std::vector< std::string > commands{ arm_command, old_arm_command };

		// the custom actions that do it here.
		for( const custom_actions::action_t& action : actions ) {
			const bool arms = contains_step( action, custom_actions::step_kind_t::game_action, arm_command );
			if( !arms || !custom_actions::works_here( action.m_place, here ) )
				continue;

			// a key of its own isn't among the game's binds.
			if( !action.m_keys.empty( ) )
				return true;

			commands.push_back( custom_actions::action_bind( action.m_id ) );
		}

		// is a key bound to one of them?
		for( std::int32_t code = 1; code <= settings::key_last; ++code ) {
			const char* const bind = binding( context, code );

			for( const std::string& command : commands ) {
				if( settings::bind_has( bind, command.c_str( ) ) )
					return true;
			}
		}

		return false;
	}

	settings::condition_t route_conditions( const settings::play_t& play ) noexcept {
		settings::play_t chamber = play;
		chamber.m_practice       = false;

		return settings::possible_conditions( play ) | settings::possible_conditions( chamber );
	}

	const char* srconfigs_category( bool challenge_mode, bool coop, bool solo_coop ) noexcept {
		if( challenge_mode )
			return coop ? "coop_cm" : "sp_cm";

		if( solo_coop )
			return "solocoop";

		return coop ? "amc" : "fullgame";
	}

	const snap_route_t* route_for( const std::vector< snap_route_t >& routes, const settings::here_t& here,
	                               const std::string& category ) {
		for( const snap_route_t& route : routes ) {
			if( route_holds( route, here, category ) )
				return &route;
		}

		return nullptr;
	}

	std::string player_hint( const std::string& hint ) {
		std::string text = hint;

		// the longer spellings first, so the joining comma isn't doubled.
		replace_all( text, ", viewsnap_next", ", then Arm next snap" );
		replace_all( text, " viewsnap_next", ", then Arm next snap" );
		replace_all( text, "viewsnap_next", "Arm next snap" );
		replace_all( text, "viewsnap_prev", "Previous snap" );

		return text;
	}
}
