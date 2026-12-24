#include "demo_from_map.h"

#include "console.h"

#include <cstring>
#include <string>

namespace p2sr {

	DemoFromMap* DemoFromMap::m_instance{ };

	DemoFromMap::~DemoFromMap( ) {
		remove( );
	}

	bool DemoFromMap::install( const sources_t& sources ) {
		remove( );

		m_sources  = sources;
		m_instance = this;

		return m_sources.m_events->add_listener< frame_event_t >( member_callback< &DemoFromMap::on_frame >, this );
	}

	void DemoFromMap::remove( ) {
		if( m_sources.m_events )
			m_sources.m_events->remove_listeners( this );

		m_playdemo.remove( );
		m_start.clear( );

		if( m_instance == this )
			m_instance = nullptr;

		m_sources = { };
	}

	bool DemoFromMap::hook( sdk::ICvar* cvar ) {
		if( m_playdemo.install( cvar, "playdemo", &playdemo ) )
			return true;

		m_sources.m_failed( m_sources.m_context,
		                    "the game's playdemo couldn't be wrapped; run while a map plays, it can end the game" );

		return false;
	}

	void DemoFromMap::on_frame( const frame_event_t& ) {
		sdk::ICvar* cvar = m_sources.m_cvar( m_sources.m_context );
		if( !cvar )
			return;

		// the console is there: wrap the command, and stop looking.
		m_sources.m_events->remove_listener< frame_event_t >( member_callback< &DemoFromMap::on_frame >, this );
		hook( cvar );
	}

	void P2SR_CDECL DemoFromMap::playdemo( const sdk::CCommand& command ) {
		DemoFromMap* self = m_instance;
		if( self && !self->leave_for( command ) )
			self->m_playdemo.call_original( command );
	}

	bool DemoFromMap::leave_for( const sdk::CCommand& command ) {
		// from the menu and over another demo the game plays it well.
		const game_state_t& state = *m_sources.m_state;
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

		if( !m_sources.m_run( m_sources.m_context, "disconnect" ) ) {
			m_start.clear( );
			return false;
		}

		if( !waits )
			m_sources.m_events->add_listener< frame_event_t >( member_callback< &DemoFromMap::on_leaving >, this );

		console_detail( "[p2sr] playdemo: leaving the map first\n" );
		return true;
	}

	void DemoFromMap::on_leaving( const frame_event_t& event ) {
		const bool        at_menu = !event.m_state->m_loading && !event.m_state->m_map[ 0 ];
		const menu_step_t step    = m_start.frame( at_menu );
		if( m_start.pending( ) )
			return;

		m_sources.m_events->remove_listener< frame_event_t >( member_callback< &DemoFromMap::on_leaving >, this );

		if( step == menu_step_t::expired ) {
			console_print( "[p2sr] playdemo: the game didn't reach its menu; %s doesn't play\n", m_start.name( ) );
			return;
		}

		// the map is gone, so this one goes through.
		m_sources.m_run( m_sources.m_context, ( std::string{ "playdemo \"" } + m_start.name( ) + "\"" ).c_str( ) );
	}

}
