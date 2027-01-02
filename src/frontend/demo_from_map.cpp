#include "demo_from_map.h"

#include "bridge/engine_bridge.h"
#include "callback.h"
#include "client.h"
#include "console.h"
#include "game_state.h"

#include <cstring>
#include <string>

namespace p2sr {

	DemoFromMap* DemoFromMap::m_instance{ };

	DemoFromMap::DemoFromMap( ) : SelfAdding{ "demo_from_map", stage_t::loading } {
	}

	void DemoFromMap::first_frame( ) {
		m_instance = this;

		if( !m_playdemo.install( game( ).cvar( ), "playdemo", &playdemo ) )
			client( ).require( false, "the game's playdemo couldn't be wrapped; run while a map plays, it can end the game" );
	}

	void DemoFromMap::remove( ) {
		m_playdemo.remove( );
		m_start.clear( );

		if( m_instance == this )
			m_instance = nullptr;
	}

	void DemoFromMap::playdemo( const sdk::CCommand& command ) {
		DemoFromMap* self = m_instance;
		if( self && !self->leave_for( command ) )
			self->m_playdemo.call_original( command );
	}

	bool DemoFromMap::leave_for( const sdk::CCommand& command ) {
		// from the menu and over another demo the game plays it well.
		const game_state_t& state = client( ).game_state( );
		if( !state.m_map[ 0 ] || state.m_demo_playback )
			return false;

		// anything but one name only prints how it's used. a name with one of these would end the line early.
		const char* const name = command.Arg( 1 );
		if( command.ArgC( ) != 2 || std::strpbrk( name, ";\"\r\n" ) )
			return false;

		// leave the map, and wait for the menu. a demo that waits already gives way to this one.
		const bool waits = m_start.pending( );
		if( !m_start.queue( name ) )
			return false;

		if( !game( ).run_command( "disconnect" ) ) {
			m_start.clear( );
			return false;
		}

		if( !waits )
			events( ).add_listener< frame_event_t >( member_callback< &DemoFromMap::on_leaving >, this );

		console_detail( "[p2sr] playdemo: leaving the map first\n" );
		return true;
	}

	void DemoFromMap::on_leaving( const frame_event_t& event ) {
		const bool        at_menu = !event.m_state->m_loading && !event.m_state->m_map[ 0 ];
		const menu_step_t step    = m_start.frame( at_menu );
		if( m_start.pending( ) )
			return;

		events( ).remove_listener< frame_event_t >( member_callback< &DemoFromMap::on_leaving >, this );

		if( step == menu_step_t::expired ) {
			console_print( "[p2sr] playdemo: the game didn't reach its menu; %s doesn't play\n", m_start.name( ) );
			return;
		}

		// the map is gone, so this one goes through.
		game( ).run_command( ( std::string{ "playdemo \"" } + m_start.name( ) + "\"" ).c_str( ) );
	}

}
