// which keys are remapped now, and what a remapped key runs.
#include "key_remaps.h"

#include <algorithm>

namespace p2sr::custom_actions {
	void KeyRemaps::run( const remap_t& remap, bool pressed ) const {
		if( !m_sources.m_run )
			return;

		// "+jump" and "-jump", then the key's code, as the engine sends a bind's.
		const std::string command = ( pressed ? "+" : "-" ) + remap.m_action.substr( 1 ) + " " +
		                            std::to_string( remap.m_code );
		m_sources.m_run( m_sources.m_context, command.c_str( ) );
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

	bool KeyRemaps::has( std::uint32_t owner ) const noexcept {
		return std::any_of( m_remaps.begin( ), m_remaps.end( ),
		                    [ owner ]( const remap_t& remap ) { return remap.m_owner == owner; } );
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
