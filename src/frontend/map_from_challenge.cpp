#include "map_from_challenge.h"

#include "console.h"

#include <cstring>

namespace p2sr {

	MapFromChallenge* MapFromChallenge::m_instance{ };

	namespace {
		// adds text at length, without a zero byte after it. false when it and that byte don't fit.
		bool append( char* out, std::size_t size, std::size_t& length, const char* text ) noexcept {
			const std::size_t count = std::strlen( text );
			if( length + count >= size )
				return false;

			std::memcpy( out + length, text, count );
			length += count;

			return true;
		}
	}

	bool MapFromChallenge::needs_disconnect( const game_state_t& state ) noexcept {
		return state.m_challenge_mode && state.m_map[ 0 ] && !state.m_loading;
	}

	bool MapFromChallenge::forward_line( const sdk::CCommand& command, char* out, std::size_t size ) noexcept {
		if( !out || size == 0 || command.ArgC( ) < 2 )
			return false;

		// leave the map first.
		std::size_t length = 0;
		if( !append( out, size, length, "disconnect; map" ) )
			return false;

		// the same arguments, unless one could end the command early.
		for( int index = 1; index < command.ArgC( ); ++index ) {
			const char* argument = command.Arg( index );
			if( std::strpbrk( argument, ";\"\r\n" ) )
				return false;

			if( !append( out, size, length, " " ) || !append( out, size, length, argument ) )
				return false;
		}

		out[ length ] = '\0';
		return true;
	}

	MapFromChallenge::~MapFromChallenge( ) {
		remove( );
	}

	bool MapFromChallenge::install( const sources_t& sources ) {
		if( !sources.m_events || !sources.m_state )
			return false;

		if( !sources.m_cvar || !sources.m_run )
			return false;

		remove( );

		m_sources    = sources;
		m_forwarding = false;
		m_instance   = this;

		return m_sources.m_events->add_listener< frame_event_t >( member_callback< &MapFromChallenge::on_frame >,
		                                                          this );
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

	void MapFromChallenge::hook_failed( const char* why ) {
		console_print( "[p2sr] map from challenge mode: %s\n", why );

		if( m_sources.m_failed )
			m_sources.m_failed( m_sources.m_context, why );
	}

	bool MapFromChallenge::hook( sdk::ICvar* cvar ) {
		if( !cvar || !m_map.install( cvar, "map", &map ) ) {
			hook_failed( "the engine's map command couldn't be wrapped; a map from challenge mode stays as the game does it" );
			return false;
		}

		return true;
	}

	void MapFromChallenge::on_frame( const frame_event_t& ) {
		sdk::ICvar* cvar = m_sources.m_cvar( m_sources.m_context );
		if( !cvar )
			return;

		// the console is there: wrap the command, and stop looking.
		m_sources.m_events->remove_listener< frame_event_t >( member_callback< &MapFromChallenge::on_frame >, this );
		hook( cvar );
	}

	void MapFromChallenge::map( const sdk::CCommand& command ) {
		MapFromChallenge* self = m_instance;
		if( self && !self->forward( command ) )
			self->m_map.call_original( command );
	}

	bool MapFromChallenge::forward( const sdk::CCommand& command ) {
		// our own `map` comes back here after the disconnect, when the game state may still say challenge mode. it
		// goes to the game.
		if( m_forwarding || !needs_disconnect( *m_sources.m_state ) ) {
			m_forwarding = false;
			return false;
		}

		char line[ 288 ];
		if( !forward_line( command, line, sizeof( line ) ) )
			return false;

		// this has to be set before the line runs.
		m_forwarding = true;

		if( !m_sources.m_run( m_sources.m_context, line ) ) {
			m_forwarding = false;
			return false;
		}

		++m_forwarded;
		console_detail( "[p2sr] map from challenge mode: leaving the challenge mode map first\n" );

		return true;
	}

}
