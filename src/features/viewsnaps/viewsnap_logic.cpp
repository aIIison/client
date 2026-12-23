#include "viewsnap_logic.h"

#include "text.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace p2sr::viewsnaps {
	namespace {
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
