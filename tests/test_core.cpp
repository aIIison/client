#include "client.h"
#include "events.h"
#include "feature_table.h"
#include "tests.h"
#include "version.h"

#include <cstring>
#include <iterator>
#include <string>
#include <type_traits>

namespace p2sr::tests {
	namespace {
		// the version string comes from CMake and is never empty.
		bool test_version( ) {
			const char* value = version( );
			if( !value || !value[ 0 ] )
				return false;

			return std::strchr( value, '.' ) != nullptr;
		}

		// every row has a unique name, help text, and a default within range.
		bool test_feature_table( ) {
			static_assert( std::size( feature_table ) == feature_count );
			for( std::size_t index = 0; index < feature_count; ++index ) {
				const feature_info_t& info = feature_table[ index ];
				if( !info.m_name || !info.m_name[ 0 ] || !info.m_help || !info.m_help[ 0 ] )
					return false;
				if( info.m_default < 0 || info.m_default > info.m_maximum || info.m_maximum < 1 )
					return false;
				for( std::size_t other = 0; other < index; ++other )
					if( std::strcmp( feature_table[ other ].m_name, info.m_name ) == 0 )
						return false;
				// the plan's rule: every performance fix waits for verifiers.
				if( info.m_group == feature_group_t::performance && info.m_run_status != run_status_t::pending_approval )
					return false;
				if( info.m_group == feature_group_t::practice && info.m_run_status != run_status_t::practice_only )
					return false;
			}

			return default_features( )[ static_cast< std::size_t >( feature_t::partner_view_fps ) ] == 120;
		}

		// practice-only features never act in run mode, and the badge shows the
		// strictest active status.
		bool test_run_status( ) {
			feature_values_t values{ };
			feature_flags_t  available{ };
			values.fill( 0 );
			available.fill( true );
			if( strictest_run_status( values, available, run_mode_t::run ) != run_status_t::allowed )
				return false;

			values[ static_cast< std::size_t >( feature_t::noclip ) ] = 1;
			if( feature_active( feature_t::noclip, 1, true, run_mode_t::run ) || !feature_active( feature_t::noclip, 1, true, run_mode_t::practice ) )
				return false;
			if( strictest_run_status( values, available, run_mode_t::run ) != run_status_t::allowed ||
			    strictest_run_status( values, available, run_mode_t::practice ) != run_status_t::practice_only )
				return false;

			values[ static_cast< std::size_t >( feature_t::frame_limiter ) ] = 1;
			if( strictest_run_status( values, available, run_mode_t::run ) != run_status_t::pending_approval )
				return false;

			// a fix that failed to install doesn't count.
			available[ static_cast< std::size_t >( feature_t::frame_limiter ) ] = false;
			return strictest_run_status( values, available, run_mode_t::run ) == run_status_t::allowed;
		}

		struct counter_t {
			int          m_calls{ };
			std::int32_t m_last_tick{ };
		};

		void count_level_start( void* context, const level_start_event_t& event ) {
			auto* counter = static_cast< counter_t* >( context );
			++counter->m_calls;
			counter->m_last_tick = event.m_tick;
		}

		struct self_removing_t {
			Events* m_events{ };
			int     m_calls{ };
		};

		void remove_self( void* context, const level_start_event_t& ) {
			auto* listener = static_cast< self_removing_t* >( context );
			++listener->m_calls;
			listener->m_events->remove_listener< level_start_event_t >( &remove_self, context );
		}

		// listeners get typed payloads, duplicates and overflow are refused, and
		// a listener may remove itself during dispatch.
		bool test_event_dispatch( ) {
			static_assert( std::is_trivially_copyable_v< entity_input_event_t > );
			static_assert( std::is_trivially_copyable_v< frame_event_t > );
			static_assert( std::size( event_names ) == event_count );

			Events    events;
			counter_t first;
			counter_t second;
			if( !events.add_listener< level_start_event_t >( &count_level_start, &first ) ||
			    !events.add_listener< level_start_event_t >( &count_level_start, &second ) ||
			    events.add_listener< level_start_event_t >( &count_level_start, &first ) )
				return false;

			self_removing_t once{ &events, 0 };
			if( !events.add_listener< level_start_event_t >( &remove_self, &once ) )
				return false;

			events.dispatch( level_start_event_t{ "sp_a1_intro1", 42 } );
			events.dispatch( level_start_event_t{ "sp_a1_intro1", 43 } );
			if( first.m_calls != 2 || second.m_calls != 2 || second.m_last_tick != 43 || once.m_calls != 1 )
				return false;

			// other event types don't reach these listeners.
			events.dispatch( level_end_event_t{ "sp_a1_intro1", 44 } );
			if( first.m_calls != 2 || events.listener_count( event_t::level_start ) != 2 )
				return false;

			events.remove_listeners( &first );
			events.dispatch( level_start_event_t{ "sp_a1_intro1", 45 } );
			if( first.m_calls != 2 || second.m_calls != 3 )
				return false;

			// the table is fixed: it fills up instead of growing.
			counter_t   many[ Events::max_listeners ];
			std::size_t added = 0;
			for( counter_t& counter : many )
				added += events.add_listener< level_start_event_t >( &count_level_start, &counter );
			if( added != Events::max_listeners - 1 )
				return false;

			if( events.available( event_t::entity_input ) )
				return false;

			events.set_available( event_t::entity_input, true );
			return events.available( event_t::entity_input ) && std::strcmp( event_name( event_t::cm_flags ), "cm_flags" ) == 0;
		}

		void collect_line( void* context, const char* line ) {
			auto* text = static_cast< std::string* >( context );
			*text += line;
			*text += '\n';
		}

		void count_mode_change( void* context, const mode_changed_event_t& event ) {
			auto* counter = static_cast< counter_t* >( context );
			++counter->m_calls;
			counter->m_last_tick = static_cast< std::int32_t >( event.m_mode );
		}

		// a client starts only with a user data folder, lists failed installs
		// in p2sr_status, refuses to enable what didn't install, and fires
		// mode_changed.
		bool test_client_lifecycle( ) {
			Client client;
			if( client.startup( { nullptr, false } ) || client.started( ) )
				return false;
			if( !client.startup( { "p2sr_test_data", false } ) || !client.started( ) )
				return false;

			// the store is a stub until task 1.4, so its failure must be listed.
			if( client.errors( ).empty( ) )
				return false;

			std::string status;
			client.print_status( &collect_line, &status );
			if( status.find( "run history unavailable" ) == std::string::npos || status.find( "frame_limiter" ) == std::string::npos )
				return false;

			if( client.set_feature( feature_t::frame_limiter, 1 ) || !client.set_feature( feature_t::frame_limiter, 0 ) ||
			    client.set_feature( feature_t::partner_view_fps, 1001 ) )
				return false;
			if( client.feature_active( feature_t::cm_timer ) || client.run_status( ) != run_status_t::allowed )
				return false;

			counter_t modes;
			client.events( ).add_listener< mode_changed_event_t >( &count_mode_change, &modes );
			client.set_mode( run_mode_t::practice );
			client.set_mode( run_mode_t::practice );
			if( modes.m_calls != 1 || modes.m_last_tick != static_cast< std::int32_t >( run_mode_t::practice ) )
				return false;

			client.shutdown( );
			client.shutdown( );
			return !client.started( );
		}

		constexpr test_t tests[]{
		    { "version", test_version },
		    { "feature_table", test_feature_table },
		    { "run_status", test_run_status },
		    { "event_dispatch", test_event_dispatch },
		    { "client_lifecycle", test_client_lifecycle },
		};
	}

	test_table_t core_tests( ) noexcept {
		return make_table( tests );
	}
}
