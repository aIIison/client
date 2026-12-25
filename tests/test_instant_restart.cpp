#include "bridge/start_hold.h"
#include "config.h"
#include "run/instant_restart.h"
#include "run/start_moment.h"
#include "test_support.h"
#include "tests.h"
#include "text.h"

#include <string>
#include <vector>

namespace p2sr::tests {
	namespace {
		using instant_restart::InstantRestart;
		using instant_restart::landing_ticks;
		using instant_restart::lets_go;
		using instant_restart::StartMoment;

		using calls_t = std::vector< std::string >;

		constexpr const char* elevator_map{ "sp_a1_intro3" };
		constexpr const char* other_map{ "sp_a2_bridge_intro" };
		constexpr const char* coop_map{ "mp_coop_doors" };

		constexpr const char* mute{ "soundfade 100 10 0 0" };
		constexpr const char* unmute{ "soundfade 100 0 0 0.2" };

		constexpr std::int32_t spawn_tick{ 70 };
		constexpr std::int32_t door_tick{ 252 };
		constexpr std::int32_t run_tick{ 240 };
		constexpr std::int32_t drop_tick{ 312 };

		entity_input_event_t entity_input( const char* target, const char* class_name, const char* input ) {
			entity_input_event_t event{ };
			event.m_target_name = target;
			event.m_class_name  = class_name;
			event.m_input_name  = input;
			event.m_parameter   = "";
			event.m_tick        = door_tick;

			return event;
		}

		entity_input_event_t door_opens( ) {
			return entity_input( "arrival_elevator-open", "logic_relay", "Trigger" );
		}

		// the inputs that let a held player go, and their neighbours that don't.
		bool test_go_inputs( ) {
			return lets_go( door_opens( ) ) &&
			       lets_go( entity_input( "room-arrival_elevator-open", "logic_relay", "Trigger" ) ) &&
			       lets_go( entity_input( "old_entrance_lift_door_1_movelinear", "func_movelinear", "Open" ) ) &&
			       lets_go( entity_input( "a-entrance_lift_doortop_movelinear", "func_movelinear", "open" ) ) &&
			       lets_go( entity_input( "camera", "point_viewcontrol", "Disable" ) ) &&

			       !lets_go( entity_input( "arrival_elevator-open", "logic_relay", "EnableRefire" ) ) &&
			       !lets_go( entity_input( "departure_elevator-open", "logic_relay", "Trigger" ) ) &&
			       !lets_go( entity_input( "exit_lift_door_movelinear", "func_movelinear", "Open" ) ) &&
			       !lets_go( entity_input( "camera", "point_viewcontrol", "Enable" ) );
		}

		// a player who walks was free from the spawn on; one who only rides down wasn't.
		bool test_moment( ) {
			player_state_t player{ };
			StartMoment    moment;
			moment.watch( false );
			moment.frame( player, spawn_tick );

			player.m_known = true;
			moment.frame( player, spawn_tick );

			// down with the elevator.
			player.m_position.m_z = -500.0f;
			moment.frame( player, spawn_tick );
			if( moment.known( ) )
				return false;

			moment.input( door_opens( ) );
			if( !moment.known( ) || moment.watching( ) || moment.ticks( ) != door_tick - spawn_tick )
				return false;

			moment.forget( );
			moment.watch( false );
			moment.frame( player, spawn_tick );
			player.m_position.m_x = 30.0f;
			moment.frame( player, spawn_tick );
			player.m_position.m_x = 60.0f;
			moment.frame( player, spawn_tick );

			return moment.known( ) && moment.ticks( ) == 0;
		}

		// a bookmark or a savestate takes the player far away in one frame: this start says nothing.
		bool test_teleport( ) {
			player_state_t player{ };
			player.m_known = true;

			StartMoment moment;
			moment.watch( false );
			moment.frame( player, spawn_tick );
			player.m_position.m_x = 500.0f;
			moment.frame( player, spawn_tick );

			return !moment.known( ) && !moment.watching( );
		}

		// in coop only the drop counts: not the way into the tube, nor an elevator. alone a spawn says nothing.
		bool test_drop( ) {
			player_state_t player{ };
			player.m_known = true;

			StartMoment moment;
			moment.watch( true );
			moment.frame( player, spawn_tick );
			player.m_position.m_x = 500.0f;
			moment.frame( player, spawn_tick );
			moment.input( door_opens( ) );
			if( moment.known( ) )
				return false;

			// the timer counts, then starts again with the run.
			moment.run_started( spawn_tick );
			moment.run_started( run_tick );
			moment.drop( drop_tick );
			if( !moment.known( ) || moment.ticks( ) != drop_tick - spawn_tick ||
			    moment.run_ticks( ) != run_tick - spawn_tick )
				return false;

			moment.forget( );
			moment.watch( false );
			moment.frame( player, spawn_tick );
			moment.drop( drop_tick );

			return !moment.known( ) && moment.watching( );
		}

		bool test_landing( ) {
			return landing_ticks( 182, 180 ) == 2 && landing_ticks( 182, 60 ) == 122 && landing_ticks( 0, 180 ) == 0;
		}

		// the savestate waits for its tick, and the game hurries only while it is far away.
		bool test_hold( ) {
			StartHold hold;
			if( hold.held( ) || hold.waits( 0 ) || hold.take_late( ) )
				return false;

			hold.hold( );
			if( !hold.held( ) || !hold.waits( 1000 ) || hold.hurries( 1000, 12 ) )
				return false;

			hold.hold_until( 200 );
			if( !hold.hurries( 100, 12 ) || !hold.waits( 195 ) || hold.hurries( 195, 12 ) || hold.waits( 200 ) )
				return false;

			// a frame of a slow computer could run past it.
			if( !hold.hurries( 100, 99 ) || hold.hurries( 100, 100 ) )
				return false;

			hold.let_go( );

			return !hold.held( ) && hold.take_late( ) && !hold.take_late( );
		}

		// the client's side, with what the feature asks for collected in order.
		struct instant_rig_t {
			Events         m_events;
			Config         m_config;
			game_state_t   m_state{ };
			calls_t        m_calls;
			calls_t        m_notices;
			InstantRestart m_restart;
			bool           m_works{ true };
			bool           m_kept{ };
			bool           m_can_save{ true };
			bool           m_flies{ };
			std::int32_t   m_until{ };
			std::int32_t   m_run_start{ -1 };
			std::int32_t   m_player{ };
			std::int32_t   m_held_player{ -1 };

			static instant_rig_t& from( void* context ) {
				return *static_cast< instant_rig_t* >( context );
			}

			static bool works( void* context ) {
				return from( context ).m_works;
			}

			static bool kept( void* context ) {
				return from( context ).m_kept;
			}

			// not in m_calls: a start that isn't there is dropped too.
			static void drop( void* context ) {
				from( context ).m_kept = false;
			}

			static std::int32_t run_start( void* context ) {
				return from( context ).m_run_start;
			}

			static std::int32_t player( void* context ) {
				return from( context ).m_player;
			}

			static std::int32_t came_at( void* ) {
				return spawn_tick;
			}

			static bool noclip( void* context ) {
				return from( context ).m_flies;
			}

			static bool save( void* context ) {
				from( context ).m_calls.emplace_back( "save" );

				return from( context ).m_can_save;
			}

			static bool load( void* context ) {
				from( context ).m_calls.emplace_back( "load" );

				return true;
			}

			static void hold( void* context ) {
				from( context ).m_calls.emplace_back( "hold" );
			}

			static void hold_until( void* context, std::int32_t tick ) {
				from( context ).m_until = tick;
			}

			static void let_go( void* context ) {
				from( context ).m_calls.emplace_back( "let go" );
			}

			static bool view( void*, std::int32_t, vector_t& ) {
				return true;
			}

			static bool set_view( void*, std::int32_t, const vector_t& ) {
				return true;
			}

			static bool set_commands( void* context, std::int32_t player, command_source_fn_t source, void* ) {
				from( context ).m_calls.emplace_back( source ? "keys off" : "keys on" );
				from( context ).m_held_player = player;

				return true;
			}

			static bool run( void* context, const char* command ) {
				from( context ).m_calls.emplace_back( command );

				return true;
			}

			static void fade_in( void* context ) {
				from( context ).m_calls.emplace_back( "fade in" );
			}

			static void notice( void* context, const char* text ) {
				from( context ).m_notices.emplace_back( text );
			}

			bool install( const char* folder ) {
				m_state.m_interval_per_tick = 1.0f / 60.0f;
				m_state.m_challenge_mode    = true;

				instant_restart::sources_t sources{ };
				sources.m_events       = &m_events;
				sources.m_config       = &m_config;
				sources.m_state        = &m_state;
				sources.m_context      = this;
				sources.m_works        = works;
				sources.m_kept         = kept;
				sources.m_drop         = drop;
				sources.m_save         = save;
				sources.m_load         = load;
				sources.m_hold         = hold;
				sources.m_hold_until   = hold_until;
				sources.m_let_go       = let_go;
				sources.m_run_start    = run_start;
				sources.m_player       = player;
				sources.m_spawn_tick   = came_at;
				sources.m_noclip       = noclip;
				sources.m_view         = view;
				sources.m_set_view     = set_view;
				sources.m_set_commands = set_commands;
				sources.m_run          = run;
				sources.m_fade_in      = fade_in;
				sources.m_notice       = notice;

				return m_config.load( folder ) && m_restart.install( sources );
			}

			void frame( std::int32_t tick ) {
				m_state.m_tick = tick;
				m_events.dispatch( frame_event_t{ 0, 1.0f / 60.0f, &m_state } );
			}

			// a level comes in, up to its first frame with the player.
			void load_map( const char* map ) {
				if( m_state.m_map[ 0 ] )
					m_events.dispatch( level_end_event_t{ m_state.m_map, door_tick } );

				copy_text( m_state.m_map, map );
				m_state.m_player = { };
				m_events.dispatch( map_loaded_event_t{ map } );
				frame( spawn_tick - 2 );

				m_state.m_player.m_known = true;
			}

			void start_level( ) {
				m_events.dispatch( level_start_event_t{ m_state.m_map, spawn_tick } );
				frame( spawn_tick );
			}

			// the level's first attempt, which shows when the player can go.
			void first_attempt( const char* map ) {
				load_map( map );
				start_level( );
				m_events.dispatch( door_opens( ) );
			}

			// the same in coop, up to the drop.
			void first_coop_attempt( ) {
				m_state.m_coop_role   = coop_role_t::host;
				m_state.m_splitscreen = true;

				load_map( coop_map );
				start_level( );
				m_events.dispatch( cm_timer_start_event_t{ spawn_tick } );
				m_events.dispatch( cm_timer_start_event_t{ run_tick } );
				m_events.dispatch( player_spawn_event_t{ 0, drop_tick } );
			}

			// a real restart up to the savestate that is asked for on the way.
			void restart_level( ) {
				load_map( std::string{ m_state.m_map }.c_str( ) );
				frame( spawn_tick + 4 );  // a slow frame: the landing counts from the spawn all the same
			}

			void start_saved( ) {
				m_kept = true;
				m_restart.saved( true, nullptr );
				start_level( );
			}

			// what was asked for since the last time.
			bool asked( const calls_t& calls ) {
				const bool same = m_calls == calls;
				m_calls.clear( );

				return same;
			}

			// up to a kept start.
			bool keep_start( ) {
				first_attempt( elevator_map );
				if( m_restart.restart( ) )
					return false;

				restart_level( );
				start_saved( );

				return asked( { "hold", "keys off", mute, "save", "keys on", unmute, "let go" } );
			}
		};

		// the first restart is a real one that keeps the start 3 s before the door; the next ones load it.
		bool test_restarts( ) {
			const TempFolder folder{ "instant_restart" };
			instant_rig_t    rig;
			if( !rig.install( folder.path( ) ) || !rig.keep_start( ) || rig.m_until != door_tick - 180 )
				return false;

			if( rig.m_restart.busy( ) || !rig.m_restart.restart( ) || !rig.asked( { "load" } ) ||
			    !rig.m_restart.busy( ) )
				return false;

			// the picture is ready before the level starts.
			rig.m_restart.loaded( true, nullptr );

			return rig.asked( { "fade in", unmute, "let go" } ) && rig.m_notices.empty( );
		}

		// the savestate is asked for before the player is there, so its few frames of waiting don't make the start late.
		// a level that goes in these frames keeps nothing, and the next one starts as always.
		bool test_first_frames( ) {
			const TempFolder folder{ "instant_restart_first_frames" };
			instant_rig_t    rig;
			if( !rig.install( folder.path( ) ) )
				return false;

			rig.first_attempt( elevator_map );
			if( rig.m_restart.restart( ) )
				return false;

			// without a player nothing says yet until when it waits.
			rig.load_map( elevator_map );
			if( !rig.asked( { "hold", "keys off", mute, "save" } ) || rig.m_until != 0 )
				return false;

			// the level ends, and the bridge drops the savestate with it.
			rig.m_events.dispatch( level_end_event_t{ elevator_map, spawn_tick } );
			rig.m_restart.left( );
			if( !rig.asked( { "keys on", unmute, "let go" } ) || rig.m_restart.busy( ) )
				return false;

			rig.load_map( elevator_map );
			rig.start_level( );
			if( !rig.asked( { } ) || rig.m_kept || rig.m_until != 0 )
				return false;

			// the restart after it keeps its start as always.
			if( rig.m_restart.restart( ) )
				return false;

			rig.restart_level( );

			return rig.m_until == door_tick - 180;
		}

		// another lead-in, map or modpack makes the kept start old: the next restart is real and keeps a new one.
		bool test_old_starts( ) {
			const TempFolder folder{ "instant_restart_old" };
			instant_rig_t    rig;
			if( !rig.install( folder.path( ) ) || !rig.keep_start( ) )
				return false;

			rig.m_config.set_decimal( rig.m_config.find( instant_restart::lead_setting ), 1.0f );
			if( rig.m_restart.restart( ) )
				return false;

			rig.restart_level( );
			rig.start_saved( );
			if( rig.m_until != door_tick - 60 || !rig.m_restart.restart( ) )
				return false;

			rig.m_restart.loaded( true, nullptr );
			rig.m_restart.forget( );
			if( rig.m_kept || rig.m_restart.restart( ) )
				return false;

			// another map: when its player can go isn't known yet, so its first restart only watches.
			rig.m_calls.clear( );
			rig.load_map( other_map );
			rig.start_level( );

			return !rig.m_restart.restart( ) && rig.asked( { } );
		}

		// Solo Co-op beside a blue partner: the start is kept as the run starts, with the second player's keys off,
		// and it is of no use to another run's partner or without one.
		bool test_partner( ) {
			const TempFolder folder{ "instant_restart_partner" };
			instant_rig_t    rig;
			rig.m_run_start = 240;
			rig.m_player    = 1;
			if( !rig.install( folder.path( ) ) )
				return false;

			rig.first_coop_attempt( );
			if( rig.m_restart.restart( ) )
				return false;

			rig.restart_level( );
			rig.start_saved( );
			if( rig.m_until != run_tick || rig.m_held_player != 1 || !rig.m_restart.restart( ) )
				return false;

			rig.m_restart.loaded( true, nullptr );
			rig.start_level( );

			// the partner is gone: the level loads, and tells when the player can go now.
			rig.m_run_start = -1;
			rig.m_calls.clear( );
			if( rig.m_restart.restart( ) )
				return false;

			rig.restart_level( );
			rig.start_level( );
			if( !rig.asked( { } ) || rig.m_kept )
				return false;

			// a savestate of the player's own from after the drop loads: that is no drop.
			rig.m_restart.player_placed( );
			rig.m_events.dispatch( player_spawn_event_t{ 0, drop_tick } );
			if( rig.m_restart.restart( ) )
				return false;

			rig.restart_level( );
			rig.start_level( );
			if( !rig.asked( { } ) )
				return false;

			// it comes back before the drop: that drop says nothing about its run's.
			rig.m_run_start = 240;
			rig.m_events.dispatch( player_spawn_event_t{ 0, drop_tick } );
			if( rig.m_restart.restart( ) )
				return false;

			rig.restart_level( );
			return rig.asked( { } );
		}

		// a coop level's start that doesn't load is restarted as coop levels are.
		bool test_coop_failed_load( ) {
			const TempFolder folder{ "instant_restart_coop_failed" };
			instant_rig_t    rig;
			if( !rig.install( folder.path( ) ) )
				return false;

			rig.first_coop_attempt( );
			if( rig.m_restart.restart( ) )
				return false;

			rig.restart_level( );
			rig.start_saved( );
			rig.m_calls.clear( );
			if( !rig.m_restart.restart( ) )
				return false;

			rig.m_restart.loaded( false, "out of memory" );

			return rig.asked( { "load", "mp_restart_level" } );
		}

		// a full game practice level isn't the challenge mode one of the same map, and the other way round.
		bool test_challenge_mode( ) {
			const TempFolder folder{ "instant_restart_mode" };
			instant_rig_t    rig;
			if( !rig.install( folder.path( ) ) || !rig.keep_start( ) )
				return false;

			rig.m_state.m_challenge_mode = false;
			rig.load_map( elevator_map );
			rig.start_level( );
			if( rig.m_kept || rig.m_restart.restart( ) )
				return false;

			// each mode's first restart keeps a start of its own.
			rig.restart_level( );
			rig.start_saved( );
			if( !rig.m_restart.restart( ) )
				return false;

			rig.m_restart.loaded( true, nullptr );
			rig.m_state.m_challenge_mode = true;
			rig.load_map( elevator_map );
			rig.start_level( );

			return !rig.m_kept && !rig.m_restart.restart( );
		}

		// the player leaves before the kept start is there: nothing loads the level, and the next one is no restart's.
		bool test_left( ) {
			const TempFolder folder{ "instant_restart_left" };
			instant_rig_t    rig;
			if( !rig.install( folder.path( ) ) || !rig.keep_start( ) || !rig.m_restart.restart( ) )
				return false;

			rig.m_restart.left( );
			if( rig.m_restart.busy( ) || !rig.asked( { "load" } ) )
				return false;

			rig.load_map( elevator_map );
			rig.start_level( );

			// a start from before a load is no use.
			return rig.asked( { } ) && !rig.m_kept && !rig.m_restart.restart( );
		}

		// switched off, or in Run mode, its memory is free again.
		bool test_switched_off( ) {
			const TempFolder folder{ "instant_restart_switched_off" };
			instant_rig_t    rig;
			if( !rig.install( folder.path( ) ) || !rig.keep_start( ) )
				return false;

			rig.m_works = false;
			rig.frame( spawn_tick + 2 );

			return !rig.m_kept;
		}

		// put back halfway down the elevator after a restart of the game, the player walks off early. the next attempt
		// from the start still finds the door.
		bool test_placed( ) {
			const TempFolder folder{ "instant_restart_placed" };
			instant_rig_t    rig;
			if( !rig.install( folder.path( ) ) )
				return false;

			rig.load_map( elevator_map );
			rig.start_level( );
			rig.m_restart.player_placed( );
			for( int step = 1; step <= 4; ++step ) {
				rig.m_state.m_player.m_position.m_x = 20.0f * static_cast< float >( step );
				rig.frame( spawn_tick + step );
			}

			// nothing is known yet, so this restart loads the level and keeps no start.
			if( rig.m_restart.restart( ) )
				return false;

			rig.m_state.m_player.m_position = { };
			rig.first_attempt( elevator_map );
			if( !rig.m_calls.empty( ) || rig.m_restart.restart( ) )
				return false;

			// the one after it is kept, the chosen time before the door.
			rig.load_map( elevator_map );
			rig.frame( spawn_tick );

			return rig.m_until == door_tick - 180;
		}

		// who flies away wasn't free to go.
		bool test_noclip( ) {
			const TempFolder folder{ "instant_restart_noclip" };
			instant_rig_t    rig;
			if( !rig.install( folder.path( ) ) )
				return false;

			rig.load_map( elevator_map );
			rig.start_level( );
			rig.m_flies = true;
			rig.frame( spawn_tick + 2 );
			rig.m_events.dispatch( door_opens( ) );
			if( rig.m_restart.restart( ) )
				return false;

			// nothing is known yet, so nothing is kept.
			rig.restart_level( );

			return rig.asked( { } );
		}

		// without memory: one notice, and every restart on this map loads the level.
		bool test_no_memory( ) {
			const TempFolder folder{ "instant_restart_memory" };
			instant_rig_t    rig;
			if( !rig.install( folder.path( ) ) )
				return false;

			rig.first_attempt( elevator_map );
			if( rig.m_restart.restart( ) )
				return false;

			rig.restart_level( );
			rig.m_restart.saved( false, "not enough memory" );
			rig.start_level( );
			if( !rig.asked( { "hold", "keys off", mute, "save", "keys on", unmute, "let go" } ) ||
			    rig.m_restart.restart( ) )
				return false;

			rig.restart_level( );

			return rig.asked( { } ) && rig.m_notices.size( ) == 1;
		}

		// a load that fails loads the level in the same call, and keeps its start again.
		bool test_failed_load( ) {
			const TempFolder folder{ "instant_restart_failed" };
			instant_rig_t    rig;
			if( !rig.install( folder.path( ) ) || !rig.keep_start( ) || !rig.m_restart.restart( ) )
				return false;

			rig.m_restart.loaded( false, "out of memory" );
			if( !rig.asked( { "load", "restart_level" } ) )
				return false;

			rig.restart_level( );

			return rig.asked( { "hold", "keys off", mute, "save" } );
		}

		// where it doesn't work, in Run mode or switched off, nothing is watched, held or asked for.
		bool test_off( ) {
			const TempFolder folder{ "instant_restart_off" };
			instant_rig_t    rig;
			if( !rig.install( folder.path( ) ) )
				return false;

			rig.m_works = false;
			rig.first_attempt( elevator_map );
			if( rig.m_restart.restart( ) )
				return false;

			rig.restart_level( );
			rig.start_level( );

			return rig.asked( { } );
		}

		// Run mode in the middle of it: the level is let go and loads again, for an attempt of its own.
		bool test_run_mode( ) {
			const TempFolder folder{ "instant_restart_run" };
			instant_rig_t    rig;
			if( !rig.install( folder.path( ) ) )
				return false;

			rig.first_attempt( elevator_map );
			if( rig.m_restart.restart( ) )
				return false;

			rig.restart_level( );
			rig.m_works = false;
			rig.frame( spawn_tick + 2 );

			return rig.asked( { "hold", "keys off", mute, "save", "keys on", unmute, "let go", "restart_level" } ) &&
			       rig.m_notices.empty( );
		}

		constexpr test_t tests[]{
		    { "instant restart go inputs", test_go_inputs },
		    { "instant restart moment", test_moment },
		    { "instant restart teleport", test_teleport },
		    { "instant restart drop", test_drop },
		    { "instant restart landing", test_landing },
		    { "instant restart hold", test_hold },
		    { "instant restart", test_restarts },
		    { "instant restart first frames", test_first_frames },
		    { "instant restart old starts", test_old_starts },
		    { "instant restart with a partner", test_partner },
		    { "instant restart failed coop load", test_coop_failed_load },
		    { "instant restart challenge mode", test_challenge_mode },
		    { "instant restart left", test_left },
		    { "instant restart switched off", test_switched_off },
		    { "instant restart placed", test_placed },
		    { "instant restart noclip", test_noclip },
		    { "instant restart no memory", test_no_memory },
		    { "instant restart failed load", test_failed_load },
		    { "instant restart off", test_off },
		    { "instant restart run mode", test_run_mode },
		};
	}

	test_table_t instant_restart_tests( ) noexcept {
		return make_table( tests );
	}
}
