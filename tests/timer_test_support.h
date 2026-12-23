#pragma once

#include "events.h"
#include "store.h"
#include "run/timer.h"

#include <cstdio>
#include <cstring>
#include <string>

// what the test files split from test_timer.cpp share.
namespace p2sr::tests {
	// hands a canned run's splits to the timer, as many as it has room for.
	inline void give_splits( timer::board_run_t& run, const split_t* splits, std::size_t count ) {
		run.m_split_count = run.m_split_capacity < count ? run.m_split_capacity : count;

		for( std::size_t index = 0; index < run.m_split_count; ++index )
			run.m_splits[ index ] = splits[ index ];
	}

	// drives a Timer with synthetic engine events the way the engine bridge will.
	struct rig_t {
		Events        m_events;
		Store         m_store;
		timer::Timer  m_timer;
		game_state_t  m_state{ };
		std::uint64_t m_frame{ };
		std::uint32_t m_not_legal{ };  // run mode's reasons right now

		static std::int64_t fixed_clock( ) {
			return 1700000000;
		}

		static std::uint32_t read_not_legal( void* context ) {
			return static_cast< rig_t* >( context )->m_not_legal;
		}

		bool install( const char* folder ) {
			m_state.m_interval_per_tick = default_interval_per_tick;
			m_state.m_challenge_mode    = true;
			timer::timer_sources_t sources{ &m_events, &m_store, &fixed_clock };
			sources.m_not_legal = read_not_legal;
			sources.m_context   = this;

			return m_store.open( folder ) && m_timer.install( sources );
		}

		void load( const char* map ) {
			const std::size_t length = std::strlen( map ) < sizeof( m_state.m_map ) ? std::strlen( map )
			                                                                        : sizeof( m_state.m_map ) - 1;
			std::memcpy( m_state.m_map, map, length );
			m_state.m_map[ length ] = '\0';
			m_events.dispatch( map_loaded_event_t{ map } );
			m_events.dispatch( level_start_event_t{ map, m_state.m_tick } );
		}

		// a frame at this tick; the wall-clock frame time is deliberately
		// nonsense, since the timer must never use it.
		void frame( std::int32_t tick ) {
			m_state.m_tick = tick;
			m_events.dispatch( frame_event_t{ ++m_frame, 123.0f, &m_state } );
		}

		void start( std::int32_t tick ) {
			frame( tick );
			m_events.dispatch( cm_timer_start_event_t{ tick } );
		}

		void stop( std::int32_t tick, std::int32_t ticks, bool finished ) {
			frame( tick );
			m_events.dispatch( cm_timer_stop_event_t{ tick, ticks, finished } );
		}

		// the store's writes land on its worker; reopening waits for them.
		bool flush( const char* folder ) {
			m_store.close( );
			return m_store.open( folder );
		}
	};

	// what a mod sees of the client's timers, as text.
	struct timer_events_t {
		std::string m_seen;

		static void on_start( void* context, const timer_start_event_t& event ) {
			static_cast< timer_events_t* >( context )->add( "start %d %s %s %d", static_cast< int >( event.m_timer ),
			                                                event.m_map, event.m_category, event.m_tick );
		}

		static void on_split( void* context, const timer_split_event_t& event ) {
			static_cast< timer_events_t* >( context )->add(
			    "split %d %s %d %d %d %d", static_cast< int >( event.m_timer ), event.m_name, event.m_index,
			    event.m_ticks, event.m_segment, event.m_trigger ? 1 : 0 );
		}

		static void on_reset( void* context, const timer_reset_event_t& event ) {
			static_cast< timer_events_t* >( context )->add( "reset %d %d", static_cast< int >( event.m_timer ),
			                                                event.m_ticks );
		}

		static void on_finish( void* context, const timer_finish_event_t& event ) {
			static_cast< timer_events_t* >( context )->add( "finish %d %d %.2f", static_cast< int >( event.m_timer ),
			                                                event.m_ticks, event.m_seconds );
		}

		void listen( Events& events ) {
			events.add_listener< timer_start_event_t >( on_start, this );
			events.add_listener< timer_split_event_t >( on_split, this );
			events.add_listener< timer_reset_event_t >( on_reset, this );
			events.add_listener< timer_finish_event_t >( on_finish, this );
		}

		template < typename... arguments_t >
		void add( const char* format, arguments_t... arguments ) {
			char line[ 160 ];
			std::snprintf( line, sizeof( line ), format, arguments... );
			m_seen += std::string( line ) + ";";
		}
	};
}
