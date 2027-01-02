#pragma once

#include "events.h"
#include "fake_game/test_client.h"
#include "run/run_mode.h"
#include "run/timer.h"
#include "store.h"
#include "test_support.h"
#include "text.h"
#include "ticks.h"

#include <cstdint>
#include <cstdio>
#include <string>

// a running timer, for every test that needs one.
namespace p2sr::tests {
	// the timer, in a game where an attempt counts: Run mode beside it finds sv_cheats and host_timescale on the first
	// frame, which this runs. the attempts go to the client's store once that is open.
	inline bool start_timer( TestClient& client ) {
		FakeGame& game                       = client.game( );
		game.m_variables[ "sv_cheats" ]      = "0";
		game.m_variables[ "host_timescale" ] = "1";

		if( !client.start< timer::Timer, run_mode::RunMode >( ) )
			return false;

		client.frame( );
		return true;
	}

	// that timer in challenge mode, driven with the events of the game.
	struct timer_rig_t {
		TestClient    m_client;
		timer::Timer& m_timer{ m_client.get< timer::Timer >( ) };
		Store&        m_store{ m_client.store( ) };
		Events&       m_events{ m_client.events( ) };
		game_state_t& m_state{ m_client.game( ).m_state };
		std::uint64_t m_frame{ };

		// without a folder its store stays closed.
		bool install( const char* folder = nullptr ) {
			m_state.m_interval_per_tick = default_interval_per_tick;
			m_state.m_challenge_mode    = true;

			return ( !folder || m_store.open( folder ) ) && start_timer( m_client );
		}

		void set_mode( run_mode_t mode ) {
			m_client.client( ).apply_mode( mode );
		}

		void load( const char* map ) {
			copy_text( m_state.m_map, map );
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

		// the map's PB of 900 ticks, with splits a at 300 and b at 600.
		bool make_pb( const char* map, const char* folder ) {
			load( map );
			start( 0 );
			m_timer.split( "a", 300 );
			m_timer.split( "b", 600 );
			stop( 900, 900, true );

			return flush( folder );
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
