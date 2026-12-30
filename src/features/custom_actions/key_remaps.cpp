#include "key_remaps.h"

#include "report.h"
#include "settings/settings_keys.h"

#include <algorithm>
#include <cstddef>
#include <cstdio>

// which keys are remapped now, and what a remapped key runs.
namespace p2sr::custom_actions {
	void KeyRemaps::run( const remap_t& remap, bool pressed ) const {
		if( !m_sources.m_run )
			return;

		// "+jump" and "-jump", then the key's code, as the engine sends a bind's.
		const std::string command = ( pressed ? "+" : "-" ) + remap.m_action.substr( 1 ) + " " +
		                            std::to_string( remap.m_code );
		m_sources.m_run( m_sources.m_context, remap.m_owner, command.c_str( ) );
	}

	void KeyRemaps::add( std::uint32_t owner, std::int32_t code, const std::string& action ) {
		if( code <= 0 || action.size( ) < 2 || action[ 0 ] != '+' )
			return;

		const bool was_active = active( );

		remap_t remap{ };
		remap.m_owner  = owner;
		remap.m_code   = code;
		remap.m_action = action;
		m_remaps.push_back( remap );
		if( !was_active && m_sources.m_active )
			m_sources.m_active( m_sources.m_context, true );
	}

	void KeyRemaps::remove( std::uint32_t owner ) {
		const bool was_active = active( );
		for( const remap_t& remap : m_remaps ) {
			if( remap.m_owner == owner && remap.m_down )
				run( remap, false );
		}

		m_remaps.erase( std::remove_if( m_remaps.begin( ), m_remaps.end( ),
		                                [ owner ]( const remap_t& remap ) { return remap.m_owner == owner; } ),

		                // what it holds is let go of, then its remaps go.
		                m_remaps.end( ) );
		if( was_active && !active( ) && m_sources.m_active )
			m_sources.m_active( m_sources.m_context, false );
	}

	void KeyRemaps::clear( ) {
		const bool was_active = active( );
		m_remaps.clear( );
		if( was_active && m_sources.m_active )
			m_sources.m_active( m_sources.m_context, false );
	}

	bool KeyRemaps::overridden( std::size_t index ) const noexcept {
		const std::int32_t code = m_remaps[ index ].m_code;

		const auto same_key = [ code ]( const remap_t& remap ) { return remap.m_code == code; };
		const auto newer    = m_remaps.begin( ) + static_cast< std::ptrdiff_t >( index ) + 1;

		return std::any_of( newer, m_remaps.end( ), same_key );
	}

	// what each remapped key does now, the newest first, as event( ) looks for it.
	void KeyRemaps::report( Report& report ) const {
		constexpr std::size_t max_told{ 16 };

		int told{ };
		int waiting{ };
		int left_out{ };

		report.state( "key_remaps", active( ) ? "replacing" : "none" );

		for( std::size_t index = m_remaps.size( ); index-- > 0; ) {
			if( overridden( index ) ) {
				++waiting;
				continue;
			}

			// as much as there is room for in a state.
			const remap_t& remap = m_remaps[ index ];
			char           text[ Report::max_text / ( max_told + 1 ) ];

			const int size = std::snprintf( text, sizeof( text ), "%s does %s by %u",
			                                settings::engine_key_name( remap.m_code ), remap.m_action.c_str( ),
			                                remap.m_owner );

			if( told == static_cast< int >( max_told ) || size >= static_cast< int >( sizeof( text ) ) ) {
				++left_out;
				continue;
			}

			report.value( "key", text );
			++told;
		}

		report.value( "overridden", waiting );
		report.value( "left_out", left_out );
	}

	bool KeyRemaps::event( std::int32_t code, bool pressed ) {
		for( auto remap = m_remaps.rbegin( ); remap != m_remaps.rend( ); ++remap ) {
			if( remap->m_code != code )
				continue;

			// a release of a press the game saw is the game's.
			if( !pressed && !remap->m_down )
				return false;

			// a repeat of a press.
			if( pressed == remap->m_down )
				return true;

			remap->m_down = pressed;
			run( *remap, pressed );

			return true;
		}

		return false;
	}
}
