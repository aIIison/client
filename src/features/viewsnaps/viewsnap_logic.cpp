#include "viewsnap_logic.h"

#include "text.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>

namespace p2sr::viewsnaps {
	namespace {
		std::string number_text( double value ) {
			char text[ 32 ];
			std::snprintf( text, sizeof( text ), "%.9g", value );
			return text;
		}

		// the next number in text, from at; false at the end or for one that isn't finite.
		bool next_number( const char*& at, double& out ) {
			char* end{ };
			out = std::strtod( at, &end );
			if( end == at || !std::isfinite( out ) )
				return false;
			at = end;
			return true;
		}

		bool rest_empty( const char* at ) {
			while( *at == ' ' )
				++at;
			return *at == '\0';
		}

		void replace_all( std::string& text, const std::string& from, const std::string& to ) {
			for( std::size_t at = text.find( from ); at != std::string::npos; at = text.find( from, at + to.size( ) ) )
				text.replace( at, from.size( ), to );
		}
	}

	std::string saved_text( const saved_mouse_t& saved ) {
		return number_text( saved.m_sensitivity ) + " " + number_text( saved.m_yaw ) + " " + std::to_string( saved.m_customaccel );
	}

	bool parse_saved( const char* text, saved_mouse_t& out ) {
		double sensitivity{ };
		double yaw{ };
		double accel{ };
		if( !text || !next_number( text, sensitivity ) || !next_number( text, yaw ) || !next_number( text, accel ) || !rest_empty( text ) || sensitivity <= 0.0 )
			return false;

		out = { static_cast< float >( sensitivity ), static_cast< float >( yaw ), static_cast< std::int32_t >( accel ) };
		return true;
	}

	std::string auto_text( const auto_divider_t& state ) {
		return number_text( state.m_sensitivity ) + " " + std::to_string( state.m_divider );
	}

	bool parse_auto( const char* text, auto_divider_t& out ) {
		double sensitivity{ };
		double divider{ };
		if( !text || !next_number( text, sensitivity ) || !next_number( text, divider ) || !rest_empty( text ) || sensitivity <= 0.0 || divider < 1.0 || divider > max_divider )
			return false;

		out = { static_cast< float >( sensitivity ), static_cast< std::uint32_t >( divider ) };
		return true;
	}

	std::string value_command( const char* cvar, double value ) {
		return std::string{ cvar } + " " + number_text( value );
	}

	std::uint32_t auto_divider( float sensitivity, std::uint32_t row ) noexcept {
		if( !std::isfinite( sensitivity ) || sensitivity <= 0.0f )
			return 1;

		const double  most    = std::floor( static_cast< double >( max_auto_sensitivity ) / sensitivity );
		std::uint32_t divider = row < 1 ? 1 : row > max_divider ? max_divider
		                                                        : row;
		if( most < divider )
			divider = most < 1.0 ? 1 : static_cast< std::uint32_t >( most );
		return divider;
	}

	const char* srconfigs_category( bool challenge_mode, bool coop, bool solo_coop ) noexcept {
		if( challenge_mode )
			return coop ? "coop_cm" : "sp_cm";
		if( solo_coop )
			return "solocoop";
		return coop ? "amc" : "fullgame";
	}

	const snap_route_t* route_for( const std::vector< snap_route_t >& routes, const settings::here_t& here, const std::string& category, pick_fn_t pick, void* context ) {
		for( const snap_route_t& route : routes ) {
			if( !route_holds( route, here, category ) )
				continue;
			if( !route.m_choice.empty( ) ) {
				const char* picked = pick ? pick( context, route.m_choice ) : nullptr;
				if( !picked || !equal_without_case( route.m_variant, picked ) )
					continue;
			}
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

	std::string step_label( std::size_t step, std::size_t count ) {
		return "Snap " + std::to_string( step + 1 ) + " of " + std::to_string( count );
	}
}
