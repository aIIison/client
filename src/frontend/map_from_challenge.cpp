#include "map_from_challenge.h"

#include "console.h"

#include <cstring>

namespace p2sr {

	MapFromChallenge* MapFromChallenge::m_instance{ };

	bool MapFromChallenge::needs_disconnect( const game_state_t& state ) noexcept {
		return state.m_challenge_mode && state.m_map[ 0 ] && !state.m_loading;
	}

	bool MapFromChallenge::session_map( const sdk::CCommand& command ) noexcept {
		return command.ArgC( ) == 3 && std::strcmp( command.Arg( 2 ), "reserved" ) == 0;
	}

	bool MapFromChallenge::forward_line( const sdk::CCommand& command, char* out, std::size_t size ) noexcept {
		if( !out || size == 0 || command.ArgC( ) < 2 )
			return false;

		std::size_t length = 0;
		const auto  append = [ & ]( const char* text ) {
            const std::size_t count = std::strlen( text );
            if( length + count >= size )
                return false;
            std::memcpy( out + length, text, count );
            length += count;
            return true;
		};
		if( !append( "disconnect; map" ) )
			return false;
		for( int index = 1; index < command.ArgC( ); ++index ) {
			const char* argument = command.Arg( index );
			if( std::strpbrk( argument, ";\"\r\n" ) || !append( " " ) || !append( argument ) )
				return false;
		}
		out[ length ] = '\0';
		return true;
	}

	MapFromChallenge::~MapFromChallenge( ) {
		remove( );
	}

	bool MapFromChallenge::install( const sources_t& sources ) {
		if( !sources.m_events || !sources.m_state || !sources.m_cvar || !sources.m_run )
			return false;

		remove( );
		m_sources    = sources;
		m_forwarding = false;
		m_instance   = this;
		return m_sources.m_events->add_listener< frame_event_t >( &on_frame, this );
	}

	void MapFromChallenge::remove( ) {
		if( m_sources.m_events )
			m_sources.m_events->remove_listeners( this );
		m_map.remove( );
		if( m_instance == this )
			m_instance = nullptr;
		m_sources    = { };
		m_forwarding = false;
	}

	void MapFromChallenge::fail( const char* why ) {
		console_print( "[p2sr] map from challenge mode: %s\n", why );
		if( m_sources.m_failed )
			m_sources.m_failed( m_sources.m_context, why );
	}

	bool MapFromChallenge::hook( sdk::ICvar* cvar ) {
		if( !cvar || !m_map.install( cvar, "map", &map ) ) {
			fail( "the engine's map command couldn't be wrapped; a map from challenge mode stays as the game does it" );
			return false;
		}
		return true;
	}

	// once the bridge reached the console: from the first frames on.
	void MapFromChallenge::on_frame( void* context, const frame_event_t& ) {
		auto&       self = *static_cast< MapFromChallenge* >( context );
		sdk::ICvar* cvar = self.m_sources.m_cvar( self.m_sources.m_context );
		if( !cvar )
			return;

		self.m_sources.m_events->remove_listener< frame_event_t >( &on_frame, context );
		self.hook( cvar );
	}

	void P2SR_CDECL MapFromChallenge::map( const sdk::CCommand& command ) {
		MapFromChallenge* self = m_instance;
		if( !self )
			return;

		// a chamber started from inside one: the new session's own map,
		// which leaves the old map by itself and keeps that session.
		if( session_map( command ) ) {
			self->m_map.call_original( command );
			return;
		}

		// our own forwarded `map` runs after the disconnect, while the
		// snapshot may still say challenge mode: it goes through.
		if( self->m_forwarding || !needs_disconnect( *self->m_sources.m_state ) ) {
			self->m_forwarding = false;
			self->m_map.call_original( command );
			return;
		}

		char line[ 288 ];
		if( !forward_line( command, line, sizeof( line ) ) ) {
			self->m_map.call_original( command );
			return;
		}
		self->m_forwarding = true;
		if( !self->m_sources.m_run( self->m_sources.m_context, line ) ) {
			self->m_forwarding = false;
			self->m_map.call_original( command );
			return;
		}
		++self->m_forwarded;
		console_print( "[p2sr] map from challenge mode: leaving the challenge mode map first\n" );
	}

}
