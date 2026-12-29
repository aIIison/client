#include "loads.h"

#include "client.h"
#include "console.h"
#include "fixes.h"

#include <cstring>

namespace p2sr {

	Loads::Loads( ) : SelfAdding{ "loads", stage_t::first_frame } {
		needs< Fixes >( );
	}

	void Loads::install( ) {
		get< Fixes >( ).commands( ).add( "p2sr_loads",
		                                 "Print the last loads' phases: p2sr_loads [last|mark|clear]; mark starts the "
		                                 "next load's clock now.",
		                                 &command );

		listen< &Loads::on_frame >( );
		listen< &Loads::on_map_loaded >( );
		listen< &Loads::on_level_end >( );
		listen< &Loads::on_level_start >( );
		listen< &Loads::on_cm_timer_start >( );
	}

	void Loads::on_frame( const frame_event_t& event ) {
		m_trace.frame( event.m_state->m_tick, event.m_state->m_loading );
	}

	void Loads::on_map_loaded( const map_loaded_event_t& event ) {
		m_trace.map_loaded( load_clock_ms( ), event.m_map, client( ).game_state( ).m_tick );
	}

	void Loads::on_level_end( const level_end_event_t& event ) {
		m_trace.level_end( load_clock_ms( ), event.m_tick );
	}

	void Loads::on_level_start( const level_start_event_t& event ) {
		m_trace.level_start( load_clock_ms( ), event.m_tick );
	}

	void Loads::on_cm_timer_start( const cm_timer_start_event_t& event ) {
		m_trace.cm_timer_start( event.m_tick );
	}

	// prints the kept loads or the last one. the load benchmark sends "p2sr_loads mark; restart_level", so the next load
	// counts from the command.
	void Loads::command( const sdk::CCommand& command ) {
		LoadTrace&  trace = g_client.get< Loads >( ).m_trace;
		const char* what  = command.ArgC( ) > 1 ? command.Arg( 1 ) : "";

		// the two that print no loads.
		if( !std::strcmp( what, "mark" ) ) {
			trace.mark( load_clock_ms( ), g_client.game_state( ).m_tick );
			return;
		}

		if( !std::strcmp( what, "clear" ) ) {
			trace.clear( );
			console_print( "[p2sr] loads cleared\n" );

			return;
		}

		// anything but "last" is a mistake.
		const bool last = !std::strcmp( what, "last" );
		if( what[ 0 ] && !last ) {
			console_print( "[p2sr] usage: p2sr_loads [last|mark|clear]\n" );
			return;
		}

		const std::size_t count    = trace.count( );
		const std::size_t finished = trace.finished( );
		console_print( "[p2sr] loads finished: %u\n", static_cast< unsigned >( finished ) );

		// a line for each, numbered from the first load of the session.
		const std::size_t first = last && count ? count - 1 : 0;

		for( std::size_t index = first; index < count; ++index ) {
			char line[ 256 ];
			format_load_record( trace.record( index ), finished - count + index + 1, line, sizeof( line ) );
			console_print( "[p2sr] %s\n", line );
		}
	}

}
