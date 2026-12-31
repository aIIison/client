#include "engine_threads.h"

#include "console_commands.h"
#include "report.h"

namespace p2sr {

	namespace {
		constexpr std::array names{ "mat_queue_mode", "host_thread_mode", "snd_mix_async", "net_queued_packet_thread" };

		// frames the threads get to finish what they have.
		constexpr std::uint32_t drain_frames{ 4 };
	}

	void EngineThreads::connect( const ConsoleCommandRegistry& commands ) {
		static_assert( std::tuple_size_v< decltype( m_variables ) > == names.size( ) );

		for( std::size_t index = 0; index < names.size( ); ++index ) {
			sdk::ConVar* const variable     = commands.find_variable( names[ index ] );
			m_variables[ index ].m_variable = variable ? &variable->holder( ) : nullptr;
		}
	}

	void EngineThreads::go_idle( bool in_map ) {
		m_frames = drain_frames;

		if( in_map )
			turn_off( );
	}

	bool EngineThreads::next_frame( bool in_map ) {
		// a level comes in: the frames count from its first one.
		if( !in_map ) {
			back_on( );
			m_frames = drain_frames;

			return false;
		}

		// the frame before this one had them off?
		if( m_off && m_frames )
			--m_frames;

		turn_off( );
		return m_frames == 0;
	}

	void EngineThreads::keep_off( ) {
		if( m_off )
			turn_off( );
	}

	void EngineThreads::turn_off( ) {
		for( variable_t& each : m_variables ) {
			if( !each.m_variable )
				continue;

			if( !m_off ) {
				each.m_integer = each.m_variable->m_nValue;
				each.m_float   = each.m_variable->m_fValue;
			}

			each.m_variable->m_nValue = 0;
			each.m_variable->m_fValue = 0.0f;
		}

		m_off = true;
	}

	void EngineThreads::back_on( ) {
		if( !m_off )
			return;

		for( const variable_t& each : m_variables ) {
			if( !each.m_variable )
				continue;

			each.m_variable->m_nValue = each.m_integer;
			each.m_variable->m_fValue = each.m_float;
		}

		m_off = false;
	}

	void EngineThreads::report( Report& report ) const {
		report.value( "threads_off", m_off );

		for( std::size_t index = 0; index < names.size( ); ++index ) {
			const sdk::ConVar* const variable = m_variables[ index ].m_variable;

			if( variable )
				report.value( names[ index ], variable->m_nValue );
			else
				report.value( names[ index ], "missing" );
		}
	}

}
