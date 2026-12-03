#include "savestate_service.h"

namespace p2sr {

	namespace {

		// a thread caught halfway through one of its lock-free structures
		// would leave a savestate inconsistent.
		constexpr const char* thread_variables[]{ "mat_queue_mode", "host_thread_mode", "snd_mix_async", "net_queued_packet_thread" };

		con_var_t* value_of( con_var_t* variable ) noexcept {
			return variable && variable->m_parent ? variable->m_parent : variable;
		}

	}

	bool SavestateService::connect( const ConsoleCommandRegistry& commands, const savestates::engine_t& engine ) {
		for( std::size_t index = 0; index < thread_variable_count; ++index )
			m_variables[ index ] = value_of( commands.find_variable( thread_variables[ index ] ) );
		char error[ 160 ];
		return savestates::attach( engine, error, sizeof( error ) );
	}

	void SavestateService::force_threading( bool off ) {
		for( std::size_t index = 0; index < thread_variable_count; ++index ) {
			con_var_t* const variable = m_variables[ index ];
			if( !variable )
				continue;
			if( off ) {
				if( !m_forced ) {
					m_saved_integer[ index ] = variable->m_integer;
					m_saved_float[ index ]   = variable->m_float;
				}
				variable->m_integer = 0;
				variable->m_float   = 0.0f;
			} else {
				variable->m_integer = m_saved_integer[ index ];
				variable->m_float   = m_saved_float[ index ];
			}
		}
		m_forced = off;
	}

	bool SavestateService::request( savestate_op_t op, std::size_t slot, savestate_done_fn_t done, void* context ) {
		if( m_pending || slot >= savestates::slot_limit || !available( ) )
			return false;

		// already off: the threads are drained, the next frame can run it.
		m_wait    = m_forced ? 1 : drain_frames;
		m_op      = op;
		m_slot    = slot;
		m_done    = done;
		m_context = context;
		m_pending = true;
		force_threading( true );
		return true;
	}

	bool SavestateService::frame_start( bool in_map, const char* map, savestate_done_t& result ) {
		if( !m_pending ) {
			if( m_forced )
				force_threading( false );
			return false;
		}

		// a menu or a load: the request goes.
		if( !in_map ) {
			result    = savestate_done_t{ m_op, m_slot, false, 0.0, 0, "it only works in a map" };
			m_pending = false;
			return true;
		}
		force_threading( true );
		if( m_wait && --m_wait )
			return false;

		m_pending     = false;
		const bool ok = m_op == savestate_op_t::save ? savestates::save( m_slot, map, m_outcome ) : savestates::restore( m_slot, map, m_outcome );
		result        = savestate_done_t{ m_op, m_slot, ok, m_outcome.m_ms, m_outcome.m_bytes, m_outcome.m_error };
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
		if( m_pending ) {
			m_pending = false;
			finish( savestate_done_t{ m_op, m_slot, false, 0.0, 0, "the level changed" } );
		}
		if( m_forced )
			force_threading( false );
		if( available( ) )
			savestates::level_shutdown( );
	}

	void SavestateService::map_loaded( const char* map ) {
		if( available( ) )
			savestates::map_loaded( map );
	}

}
