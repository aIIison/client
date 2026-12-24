#include "load_screen_delays.h"

#include <cstdio>

namespace p2sr {

	bool format_cvar_command( const char* name, const char* value, char* out, std::size_t size ) noexcept {
		if( !name || !value || !out || !size )
			return false;

		const int written = std::snprintf( out, size, "%s %s", name, value );
		return written > 0 && static_cast< std::size_t >( written ) < size;
	}

	LoadScreenDelays::~LoadScreenDelays( ) {
		remove( );
	}

	bool LoadScreenDelays::install( ConsoleCommandRegistry& commands, sdk::IVEngineClient* engine_client ) {
		remove( );

		if( !engine_client )
			return false;

		// all of them or none: with one missing, a part of the screen's waits would stay and the row
		// wouldn't say so.
		for( std::size_t index = 0; index < load_screen_delay_count; ++index ) {
			const char*  name = load_screen_delay_cvars[ index ];
			sdk::ConVar* cvar = commands.find_variable( name );
			if( !cvar || !commands.remove_flags( name, sdk::FCVAR_DEVELOPMENTONLY | sdk::FCVAR_HIDDEN ) )
				return false;

			// keep what the game had.
			const sdk::ConVar* value = cvar->m_pParent ? cvar->m_pParent : cvar;
			std::snprintf( m_original[ index ], max_cvar_value, "%s", value->m_pszString ? value->m_pszString : "" );
		}

		m_engine_client = engine_client;
		return true;
	}

	void LoadScreenDelays::remove( ) {
		if( m_engine_client && m_enabled )
			set_all( false );

		m_engine_client = nullptr;
		m_enabled       = false;
	}

	void LoadScreenDelays::set_enabled( bool enabled ) noexcept {
		if( !m_engine_client || enabled == m_enabled )
			return;

		set_all( enabled );
		m_enabled = enabled;
	}

	void LoadScreenDelays::set_all( bool zero ) noexcept {
		for( std::size_t index = 0; index < load_screen_delay_count; ++index ) {
			const char* value = zero ? "0" : m_original[ index ];
			char        command[ 96 ];

			if( format_cvar_command( load_screen_delay_cvars[ index ], value, command, sizeof( command ) ) )
				m_engine_client->ExecuteClientCmd( command );
		}
	}

}
