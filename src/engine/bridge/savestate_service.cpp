#include "savestate_service.h"

#include "report.h"

namespace p2sr {

	namespace {

		// a thread caught halfway through one of its lock-free structures
		// would leave a savestate inconsistent.
		constexpr const char* thread_variables[]{ "mat_queue_mode", "host_thread_mode", "snd_mix_async",
		                                          "net_queued_packet_thread" };

	}

	bool SavestateService::connect( const ConsoleCommandRegistry& commands, const savestates::engine_t& engine ) {
		for( std::size_t index = 0; index < thread_variable_count; ++index ) {
			sdk::ConVar* const variable = commands.find_variable( thread_variables[ index ] );
			m_variables[ index ]        = variable ? &variable->holder( ) : nullptr;
		}

		char error[ 160 ];
		return savestates::attach( engine, error, sizeof( error ) );
	}

	void SavestateService::report( Report& report ) const {
		const char* word = available( ) ? "installed" : "unavailable";

		if( m_pending )
			word = m_op == savestate_op_t::load ? "loading" : "saving";

		// while one waits, the game's own threads are off.
		report.state( "instant_savestate_support", word );
		report.value( "threads_off", m_forced );
	}

	void SavestateService::force_threading( bool off ) {
		for( std::size_t index = 0; index < thread_variable_count; ++index ) {
			sdk::ConVar* const variable = m_variables[ index ];
			if( !variable )
				continue;

			if( off ) {
				if( !m_forced ) {
					m_saved_integer[ index ] = variable->m_nValue;
					m_saved_float[ index ]   = variable->m_fValue;
				}

				variable->m_nValue = 0;
				variable->m_fValue = 0.0f;
			}
			else {
				variable->m_nValue = m_saved_integer[ index ];
				variable->m_fValue = m_saved_float[ index ];
			}
		}

		m_forced = off;
	}

	bool SavestateService::request( savestate_op_t op, std::size_t slot, savestate_done_fn_t done, void* context ) {
		if( m_pending || slot >= savestates::slot_limit || !available( ) )
			return false;

		m_wait    = drain_frames;
		m_op      = op;
		m_slot    = slot;
		m_done    = done;
		m_context = context;
		m_pending = true;
		force_threading( true );

		return true;
	}

	void SavestateService::drop( const char* why, bool level_gone ) {
		if( !m_pending )
			return;

		m_pending = false;
		force_threading( false );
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
			force_threading( false );

			return true;
		}

		// the worker threads finish what they have.
		force_threading( true );
		if( m_wait )
			--m_wait;

		if( m_wait || frame.m_hold )
			return false;

		// nothing runs any more: save or load.
		m_pending = false;
		if( m_op == savestate_op_t::save )
			result.m_worked = savestates::save( m_slot, frame.m_map, m_outcome );
		else
			result.m_worked = savestates::restore( m_slot, frame.m_map, frame.m_kept, m_outcome );

		force_threading( false );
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
		if( m_pending )
			force_threading( true );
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
