#include "map_from_challenge.h"

#include "bridge/engine_bridge.h"
#include "client.h"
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

	MapFromChallenge::MapFromChallenge( ) : SelfAdding{ "map_from_challenge", stage_t::loading } {
	}

	void MapFromChallenge::first_frame( ) {
		m_instance = this;

		if( m_map.install( game( ).cvar( ), "map", &map ) )
			return;

		const char* const why = "map from challenge mode: the engine's map command couldn't be wrapped; a map from "
		                        "challenge mode stays as the game does it";

		console_print( "[p2sr] %s\n", why );
		client( ).require( false, why );
	}

	void MapFromChallenge::remove( ) {
		m_map.remove( );
		m_forwarding = false;

		if( m_instance == this )
			m_instance = nullptr;
	}

	void MapFromChallenge::map( const sdk::CCommand& command ) {
		MapFromChallenge* self = m_instance;
		if( self && !self->forward( command ) )
			self->m_map.call_original( command );
	}

	bool MapFromChallenge::forward( const sdk::CCommand& command ) {
		// our own `map` comes back here after the disconnect, when the game state may still say challenge mode. it
		// goes to the game.
		if( m_forwarding || !needs_disconnect( client( ).game_state( ) ) ) {
			m_forwarding = false;
			return false;
		}

		char line[ 288 ];
		if( !forward_line( command, line, sizeof( line ) ) )
			return false;

		// this has to be set before the line runs.
		m_forwarding = true;

		if( !game( ).run_command( line ) ) {
			m_forwarding = false;
			return false;
		}

		console_detail( "[p2sr] map from challenge mode: leaving the challenge mode map first\n" );

		return true;
	}

}
