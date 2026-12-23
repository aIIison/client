#include "viewsnap_logic.h"

#include "text.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace p2sr::viewsnaps {
	namespace {
		// the shortest text the game reads back as the same float (it keeps
		// a cvar's value as one): 0.0001, not 0.000100000005.
		std::string formatted( double value ) {
			char text[ 32 ];

			for( int digits = 6; digits <= 9; ++digits ) {
				std::snprintf( text, sizeof( text ), "%.*g", digits, value );

				if( static_cast< float >( std::strtod( text, nullptr ) ) == static_cast< float >( value ) )
					break;
			}

			return text;
		}

		void replace_all( std::string& text, const std::string& from, const std::string& to ) {
			for( std::size_t at = text.find( from ); at != std::string::npos; at = text.find( from, at + to.size( ) ) )
				text.replace( at, from.size( ), to );
		}
	}

	bool number_text( const char* text ) {
		if( !text || !*text || std::strlen( text ) > 64 )
			return false;

		char*        end{ };
		const double value = std::strtod( text, &end );

		return end != text && *end == '\0' && std::isfinite( value ) && std::strchr( "+-.0123456789", text[ 0 ] );
	}

	std::string kept_text( const char* text, double value ) {
		return number_text( text ) ? std::string{ text } : formatted( value );
	}

	float kept_value( const std::string& text ) {
		return static_cast< float >( std::strtod( text.c_str( ), nullptr ) );
	}

	std::string saved_text( const saved_mouse_t& saved ) {
		std::string text = saved.m_sensitivity + " " + saved.m_yaw + " " + saved.m_customaccel;

		if( !saved.m_rawinput.empty( ) )
			text += " " + saved.m_rawinput;

		return text;
	}

	bool parse_saved( const char* text, saved_mouse_t& out ) {
		if( !text )
			return false;

		std::vector< std::string > words;

		for( const char* at = text; *at; ) {
			while( *at == ' ' )
				++at;

			const char* start = at;
			while( *at && *at != ' ' )
				++at;

			if( at != start )
				words.emplace_back( start, at );
		}

		if( words.size( ) != 3 && words.size( ) != 4 )
			return false;

		for( const std::string& word : words ) {
			if( !number_text( word.c_str( ) ) )
				return false;
		}

		if( !( kept_value( words[ 0 ] ) > 0.0f ) )
			return false;

		out = { words[ 0 ], words[ 1 ], words[ 2 ], words.size( ) == 4 ? words[ 3 ] : std::string{} };
		return true;
	}

	std::string value_command( const char* cvar, double value ) {
		return std::string{ cvar } + " " + formatted( value );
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
		replace_all( text, ", viewsnap_next", ", then Arm next snap" );
		replace_all( text, " viewsnap_next", ", then Arm next snap" );
		replace_all( text, "viewsnap_next", "Arm next snap" );
		replace_all( text, "viewsnap_prev", "Previous snap" );

		return text;
	}
}
