#include "held_buttons.h"

#include "console_commands.h"

#include <algorithm>

namespace p2sr {
	void HeldButtons::add_name( const char* name, int flags ) {
		if( m_ready || !name || ( name[ 0 ] != '+' && name[ 0 ] != '-' ) || !name[ 1 ] || ( name[ 0 ] == '-' && ( flags & cvar_flag_cheat ) ) )
			return;

		( name[ 0 ] == '+' ? m_presses : m_releases ).emplace_back( name + 1 );
	}

	void HeldButtons::finish( ) {
		std::sort( m_presses.begin( ), m_presses.end( ) );
		m_presses.erase( std::unique( m_presses.begin( ), m_presses.end( ) ), m_presses.end( ) );
		std::sort( m_releases.begin( ), m_releases.end( ) );

		std::vector< std::string > lines;
		for( const std::string& press : m_presses ) {
			if( std::binary_search( m_releases.begin( ), m_releases.end( ), press ) )
				lines.push_back( "-" + press );
		}

		m_releases = std::move( lines );
		m_presses.clear( );
		m_presses.shrink_to_fit( );
		m_ready = true;
	}
}
