#include "savestate_service.h"

#include "report.h"

namespace p2sr {

	bool SavestateService::connect( const ConsoleCommandRegistry& commands, const savestates::engine_t& engine ) {
		m_threads.connect( commands );

		char error[ 160 ];
		return savestates::attach( engine, error, sizeof( error ) );
	}

	void SavestateService::report( Report& report ) const {
		const char* word = available( ) ? "installed" : "unavailable";

		if( m_pending )
			word = m_op == savestate_op_t::load ? "loading" : "saving";

		// while one waits in a level, the game's own threads are off.
		report.state( "instant_savestate_support", word );
		report.value( "threads_off", m_threads.off( ) );
	}

	bool SavestateService::request( savestate_op_t op, std::size_t slot, bool in_map, savestate_done_fn_t done,
	                                void* context ) {
		if( m_pending || slot >= savestates::slot_limit || !available( ) )
			return false;

		m_op      = op;
		m_slot    = slot;
		m_done    = done;
		m_context = context;
		m_pending = true;
		m_threads.go_idle( in_map );

		return true;
	}

	void SavestateService::drop( const char* why, bool level_gone ) {
		if( !m_pending )
			return;

		m_pending = false;
		m_threads.back_on( );
		finish( savestate_done_t{ m_op, m_slot, false, 0.0, 0, why, level_gone } );
	}

	bool SavestateService::frame_start( const frame_t& frame, savestate_done_t& result ) {
		if( !m_pending )
			return false;

		// a menu or a load: the request goes, unless it waits for a level that comes in.
		result.m_op   = m_op;
		result.m_slot = m_slot;
		if( ( !frame.m_in_map && !frame.m_hold ) || frame.m_refusal ) {
			result.m_worked = false;
			result.m_ms     = 0.0;
			result.m_bytes  = 0;
			result.m_error  = frame.m_in_map ? frame.m_refusal : "it only works in a map";
			m_pending       = false;

			result.m_level_gone = !frame.m_in_map;
			m_threads.back_on( );

			return true;
		}

		// the engine's threads finish what they have.
		if( !m_threads.next_frame( frame.m_in_map ) || frame.m_hold )
			return false;

		// nothing runs any more: save or load.
		m_pending = false;
		if( m_op == savestate_op_t::save )
			result.m_worked = savestates::save( m_slot, frame.m_map, m_outcome );
		else
			result.m_worked = savestates::restore( m_slot, frame.m_map, frame.m_kept, m_outcome );

		m_threads.back_on( );
		result.m_ms    = m_outcome.m_ms;
		result.m_bytes = m_outcome.m_bytes;
		result.m_error = m_outcome.m_error;

		return true;
	}

	void SavestateService::finish( const savestate_done_t& result ) {
		const savestate_done_fn_t done    = m_done;
		void* const               context = m_context;
		m_done                            = nullptr;

		if( done )
			done( context, result );
	}

	void SavestateService::frame_end( ) {
		m_threads.keep_off( );
	}

	void SavestateService::level_shutdown( ) {
		drop( "the level changed", true );

		if( available( ) )
			savestates::level_shutdown( );
	}

	void SavestateService::shutdown( ) {
		if( available( ) )
			savestates::shutdown( );
	}

	void SavestateService::map_loaded( const char* map ) {
		if( available( ) )
			savestates::map_loaded( map );
	}

}
