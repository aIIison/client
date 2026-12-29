#include "multicore.h"

#include "bridge/command_watch.h"
#include "console.h"
#include "engine/engine_client.h"
#include "fixes.h"
#include "fps/queued_frames.h"
#include "report.h"

#include <string>

namespace p2sr {

	Multicore::Multicore( ) : Feature{ "multicore", "keep mat_queue_mode 2 (multicore rendering)" } {
		row( "Rendering", "Keep multicore rendering",
		     "Keeps multicore rendering on where the game would turn it off." );
		performance( "performance_rendering" );
		goes_in( stage_t::first_frame );
		needs< Fixes >( );

		// at quit the game's own mode comes back before that one lets go of the render thread.
		after< QueuedFrames >( );
	}

	void Multicore::install( ) {
		Fixes& fixes    = get< Fixes >( );
		m_queue_mode    = fixes.commands( ).find_variable( "mat_queue_mode" );
		m_engine_client = fixes.interfaces( ).engine_client( );

		if( !m_queue_mode || !m_engine_client ) {
			fail( "mat_queue_mode or the engine client wasn't found" );
			return;
		}

		listen< &Multicore::on_frame >( );
		listen< &Multicore::on_map_loaded >( );
	}

	void Multicore::remove( ) {
		restore( );
	}

	void Multicore::set_enabled( bool on ) {
		if( on )
			enforce( );
		else
			restore( );
	}

	std::string Multicore::detail( ) const {
		return "mat_queue_mode " + std::to_string( m_queue_mode->GetInt( ) );
	}

	void Multicore::report( Report& report ) const {
		const char* const word = m_held ? "held" : "enforcing";

		report.state( "multicore", on( ) ? word : state_word( ) );
		report.value( "queue_mode", m_queue_mode ? m_queue_mode->GetInt( ) : -1 );
		report.value( "own_queue_mode", m_forced ? m_original : -1 );
	}

	// the map may have set it back since the last frame.
	void Multicore::on_frame( const frame_event_t& ) {
		enforce( );
	}

	void Multicore::on_map_loaded( const map_loaded_event_t& ) {
		enforce( );
	}

	void Multicore::enforce( ) {
		const int before = m_queue_mode->GetInt( );
		if( m_held || before >= 2 )
			return;

		// remember the game's own setting once, to put it back later.
		if( !m_forced ) {
			m_original = before;
			m_forced   = true;
		}

		CommandWatch::run_now( m_engine_client, "mat_queue_mode 2" );

		// say what came of it, each time it replaces a value or fails to.
		const int after = m_queue_mode->GetInt( );
		if( after != 2 )
			console_print( "[p2sr] mat_queue_mode %d -> 2 failed\n", before );
		else if( before != m_last_seen )
			console_detail( "[p2sr] mat_queue_mode %d -> 2 (multicore rendering enabled)\n", before );

		m_last_seen = after;
	}

	void Multicore::restore( ) {
		if( !m_forced )
			return;

		CommandWatch::run_now( m_engine_client, ( "mat_queue_mode " + std::to_string( m_original ) ).c_str( ) );

		// the next time it is forced counts as the first again.
		m_forced    = false;
		m_last_seen = -1;
		console_detail( "[p2sr] mat_queue_mode restored to %d\n", m_original );
	}

}
