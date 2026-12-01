#include "config.h"
#include "hotkeys/hotkeys.h"
#include "restart/restart.h"
#include "test_support.h"
#include "tests.h"
#include "text.h"
#include "timer/timer.h"

#include <string>
#include <vector>

namespace p2sr::tests {
	namespace {
		using namespace restart;

		timer::live_split_t split( std::int32_t pb_delta ) {
			timer::live_split_t live{ };
			live.m_pb_delta = pb_delta;
			return live;
		}

		// the pure decision: time past PB + margin, or a split behind by more.
		bool test_behind_pace( ) {
			const timer::live_split_t ahead[]{ split( -10 ), split( 20 ) };
			const timer::live_split_t behind[]{ split( -10 ), split( 31 ) };
			const timer::live_split_t unknown[]{ split( no_time ) };
			return !behind_pace( 999999, no_time, behind, 2, 30 )  // never without a PB
			       && !behind_pace( 630, 600, ahead, 2, 30 )       // exactly PB + margin is still in
			       && behind_pace( 631, 600, nullptr, 0, 30 )      // past it
			       && !behind_pace( 100, 600, ahead, 2, 30 )       // splits within the margin
			       && behind_pace( 100, 600, behind, 2, 30 )       // a split further behind
			       && !behind_pace( 100, 600, unknown, 1, 30 )     // a split the PB doesn't have
			       && margin_ticks( 0.5f, 1.0f / 60.0f ) == 30 && margin_ticks( -1.0f, 1.0f / 60.0f ) == 0 && margin_ticks( 1.0f, 0.0f ) == 0;
		}

		struct actions_t {
			int  m_runs{ };
			bool m_gate{ true };
		};

		// a bound key runs once per press, only through the gate, and the game
		// doesn't see it; other keys pass; rebinding follows the setting.
		bool test_hotkeys( ) {
			const TempFolder folder{ "hotkeys" };
			Config           config;
			if( !config.load( folder.path( ) ) )
				return false;
			setting_info_t key{ };
			key.m_name            = "test_key";
			key.m_owner           = "client";
			key.m_section         = "Test";
			key.m_label           = "Test";
			key.m_description     = "A test key.";
			key.m_type            = setting_type_t::key;
			key.m_default         = 28;
			const setting_id_t id = config.add( key );
			actions_t          actions;
			hotkeys::Hotkeys   keys;
			const auto         gate = []( void* context ) {
                return static_cast< actions_t* >( context )->m_gate;
			};
			if( !keys.install( config, gate, &actions ) || !keys.bind( id, []( void* context ) { ++static_cast< actions_t* >( context )->m_runs; }, &actions ) )
				return false;

			// a press, its repeat and its release: one action, every event taken.
			if( !keys.key( 28, true ) || !keys.key( 28, true ) || !keys.key( 28, false ) || actions.m_runs != 1 )
				return false;
			// another key and nonsense codes pass through.
			if( keys.key( 29, true ) || keys.key( 0, true ) || keys.key( 5000, true ) || keys.key( -3, true ) )
				return false;
			// closed gate (console open, menu): the game gets the key.
			actions.m_gate = false;
			if( keys.key( 28, true ) || keys.key( 28, false ) || actions.m_runs != 1 )
				return false;
			actions.m_gate = true;

			// the player binds it to another key.
			if( !config.set_key( id, 29 ) || keys.key( 28, true ) || !keys.key( 29, true ) || actions.m_runs != 2 )
				return false;
			// the release got lost in a map load: after release_all the next press acts.
			if( !keys.key( 29, true ) || actions.m_runs != 2 )
				return false;
			keys.release_all( );
			if( !keys.key( 29, true ) || actions.m_runs != 3 )
				return false;
			keys.key( 29, false );
			// press (p2sr_hotkey) runs it by its setting, through the gate.
			if( !keys.press( id ) || actions.m_runs != 4 || keys.press( invalid_setting ) )
				return false;
			actions.m_gate = false;
			if( keys.press( id ) || actions.m_runs != 4 )
				return false;
			actions.m_gate = true;
			keys.unbind( &actions );
			return !keys.key( 29, true ) && !keys.press( id ) && actions.m_runs == 4;
		}

		// the client's parts restart needs, with commands collected instead of run.
		struct rig_t {
			Events                     m_events;
			Store                      m_store;
			Config                     m_config;
			timer::Timer               m_timer;
			hotkeys::Hotkeys           m_keys;
			Restart                    m_restart;
			game_state_t               m_state{ };
			std::vector< std::string > m_commands;

			bool install( const char* folder ) {
				m_state.m_interval_per_tick = 1.0f / 60.0f;
				m_state.m_challenge_mode    = true;
				copy_text( m_state.m_map, "sp_a1_intro3" );
				const restart_sources_t sources{ &m_events,
				                                 &m_config,
				                                 &m_timer,
				                                 &m_keys,
				                                 &m_state,
				                                 []( void* context, const char* command ) {
					                                 static_cast< rig_t* >( context )->m_commands.emplace_back( command );
					                                 return true;
				                                 },
				                                 this,
				                                 nullptr,
				                                 nullptr };
				return m_store.open( folder ) && m_config.load( folder ) && m_timer.install( { &m_events, &m_store, nullptr } ) && m_keys.install( m_config, nullptr, nullptr ) &&
				       m_restart.install( sources );
			}

			void settle( ) {
				std::string  body;
				std::int64_t fetched_at{ };
				m_store.cached_response( "flush", body, fetched_at );
			}

			void frames( std::int32_t from, std::int32_t to ) {
				for( std::int32_t tick = from; tick <= to; ++tick ) {
					m_state.m_tick = tick;
					m_events.dispatch( frame_event_t{ 0, 1.0f / 60.0f, &m_state } );
				}
			}
		};

		// the key and the command restart through the stock command, refuse
		// outside challenge mode and on a coop guest, and auto-restart fires
		// once per attempt, only behind a PB.
		bool test_restart( ) {
			const TempFolder folder{ "restart" };
			rig_t            rig;
			if( !rig.install( folder.path( ) ) )
				return false;
			rig.m_events.dispatch( map_loaded_event_t{ "sp_a1_intro3" } );

			// the default key is R, and it restarts through restart_level.
			if( !rig.m_keys.key( default_restart_key, true ) || rig.m_commands != std::vector< std::string >{ "restart_level" } )
				return false;
			rig.m_keys.key( default_restart_key, false );

			rig.m_state.m_coop_role = coop_role_t::host;
			if( !rig.m_restart.request( ) || rig.m_commands.back( ) != "mp_restart_level" )
				return false;
			rig.m_state.m_coop_role = coop_role_t::guest;
			if( rig.m_restart.request( ) || rig.m_commands.size( ) != 2 )
				return false;
			rig.m_state.m_coop_role      = coop_role_t::none;
			rig.m_state.m_challenge_mode = false;
			if( rig.m_restart.request( ) || rig.m_commands.size( ) != 2 )
				return false;
			rig.m_state.m_challenge_mode = true;

			// auto-restart: off does nothing; without a PB it never fires.
			rig.m_events.dispatch( cm_timer_start_event_t{ 1000 } );
			rig.frames( 1000, 1700 );
			rig.m_events.dispatch( cm_timer_stop_event_t{ 1600, 600, true } );
			rig.settle( );
			rig.m_restart.set_auto( true );
			rig.m_events.dispatch( cm_timer_start_event_t{ 2000 } );
			rig.frames( 2000, 2630 );  // PB 600 + 30 ticks of margin: not yet
			if( rig.m_restart.auto_restarts( ) != 0 || rig.m_commands.size( ) != 2 )
				return false;
			rig.frames( 2631, 2700 );  // past it: one restart, not one per frame
			if( rig.m_restart.auto_restarts( ) != 1 || rig.m_commands.size( ) != 3 )
				return false;

			// switched off again, a slow attempt runs on.
			rig.m_events.dispatch( cm_timer_stop_event_t{ 2700, 700, false } );
			rig.m_restart.set_auto( false );
			rig.m_events.dispatch( cm_timer_start_event_t{ 3000 } );
			rig.frames( 3000, 3800 );
			return rig.m_restart.auto_restarts( ) == 1 && rig.m_commands.size( ) == 3;
		}

		constexpr test_t tests[]{
		    { "restart behind pace", test_behind_pace },
		    { "restart hotkeys", test_hotkeys },
		    { "restart requests", test_restart },
		};
	}

	// restart tests go here, in this file only.
	test_table_t restart_tests( ) noexcept {
		return make_table( tests );
	}
}
