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
		using instant_restart::start_t;
		using instant_restart::StartMoment;

		using calls_t = std::vector< std::string >;

		constexpr const char* elevator_map{ "sp_a1_intro3" };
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

			// until the player is there.
			hold.hold( );
			if( !hold.held( ) || !hold.waits( 1000 ) || hold.hurries( 1000, 12 ) || hold.step( 1000 ) != 1 )
				return false;

			hold.player_came( 90 );
			if( hold.waits( 90 ) || hold.step( 90 ) != 0 || hold.lands( ) || hold.spawn_tick( ) != 90 )
				return false;

			// and on, until a tick of their wait.
			hold.hold_until( 200 );
			if( !hold.lands( ) || hold.step( 100 ) != 10 || hold.step( 185 ) != 3 || hold.step( 199 ) != 1 || hold.step( 200 ) != 0 )
				return false;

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
			bool           m_arrival{ };  // the savestates there are
			bool           m_landing{ };
			bool           m_fresh{ };
			bool           m_run_waits{ };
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

			bool& kept_start( start_t start ) {
				return start == start_t::arrival ? m_arrival : m_landing;
			}

			static bool kept( void* context, start_t start ) {
				return from( context ).kept_start( start );
			}

			// not in m_calls: a start that isn't there is dropped too.
			static void drop( void* context, start_t start ) {
				from( context ).kept_start( start ) = false;
			}

			static bool fresh( void* context ) {
				return from( context ).m_fresh;
			}

			static bool run_waits( void* context ) {
				return from( context ).m_run_waits;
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

			static bool save( void* context, start_t start ) {
				from( context ).m_calls.emplace_back( start == start_t::arrival ? "save arrival" : "save landing" );

				return from( context ).m_can_save;
			}

			static bool load( void* context, start_t start ) {
				from( context ).m_calls.emplace_back( start == start_t::arrival ? "load arrival" : "load landing" );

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

			static void hold_picture( void* context, bool held ) {
				from( context ).m_calls.emplace_back( held ? "picture held" : "picture runs" );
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
				sources.m_fresh        = fresh;
				sources.m_run_start    = run_start;
				sources.m_run_waits    = run_waits;
				sources.m_player       = player;
				sources.m_spawn_tick   = came_at;
				sources.m_noclip       = noclip;
				sources.m_view         = view;
				sources.m_set_view     = set_view;
				sources.m_set_commands = set_commands;
				sources.m_run          = run;
				sources.m_fade_in      = fade_in;
				sources.m_hold_picture = hold_picture;
				sources.m_notice       = notice;

				return m_config.load( folder ) && m_restart.install( sources );
			}

			void frame( std::int32_t tick ) {
				m_state.m_tick = tick;
				m_events.dispatch( frame_event_t{ 0, 1.0f / 60.0f, &m_state } );
			}

			// a level comes in, up to its first frame.
			void load_map( const char* map ) {
				if( m_state.m_map[ 0 ] )
					m_events.dispatch( level_end_event_t{ m_state.m_map, door_tick } );

				copy_text( m_state.m_map, map );
				m_state.m_player = { };
				m_events.dispatch( map_loaded_event_t{ map } );
				frame( spawn_tick - 2 );

				m_state.m_player.m_known = true;
			}

			// the same map once more, as a restart loads it.
			void load_again( ) {
				load_map( std::string{ m_state.m_map }.c_str( ) );
			}

			// the savestate that was asked for worked.
			void save_works( start_t start ) {
				kept_start( start ) = true;
				m_restart.saved( true, nullptr );
			}

			// the player comes in, and that is kept where it was asked for.
			void arrive( ) {
				frame( spawn_tick );

				if( m_restart.busy( ) )
					save_works( start_t::arrival );
			}

			void start_level( std::int32_t tick = spawn_tick ) {
				m_events.dispatch( level_start_event_t{ m_state.m_map, tick } );
				frame( tick );
			}

			// a level up to its start.
			void play_map( const char* map ) {
				load_map( map );
				arrive( );
				start_level( );
			}

			// the level's first attempt, which shows when the player can go.
			void first_attempt( const char* map ) {
				play_map( map );
				m_events.dispatch( door_opens( ) );
			}

			// a coop attempt, up to the drop.
			void drop_in( ) {
				m_events.dispatch( cm_timer_start_event_t{ spawn_tick } );
				m_events.dispatch( cm_timer_start_event_t{ run_tick } );
				m_events.dispatch( player_spawn_event_t{ 0, drop_tick } );
			}

			void first_coop_attempt( ) {
				m_state.m_coop_role   = coop_role_t::host;
				m_state.m_splitscreen = true;

				play_map( coop_map );
				drop_in( );
			}

			void set_lead( float seconds ) {
				m_config.set_decimal( m_config.find( instant_restart::lead_setting ), seconds );
			}

			// what was asked for since the last time.
			bool asked( const calls_t& calls ) {
				const bool same = m_calls == calls;
				m_calls.clear( );

				return same;
			}

			// the Restart key loads that start, and nothing else.
			bool restarts_at( start_t start ) {
				m_calls.clear( );

				return m_restart.restart( ) && m_restart.busy( ) &&
				       asked( { start == start_t::arrival ? "load arrival" : "load landing" } );
			}

			// one loaded, from which the level starts.
			bool starts_from_load( ) {
				m_restart.loaded( true, nullptr );
				const bool started = asked( { "fade in", unmute, "let go" } ) && !m_restart.busy( );
				start_level( );

				return started;
			}

			// the arrival loaded, from which the landing is made.
			bool lands_from_load( std::int32_t tick ) {
				m_restart.loaded( true, nullptr );
				if( !asked( { "fade in", "picture held", "keys off", mute, "save landing" } ) || m_until != tick )
					return false;

				save_works( start_t::landing );
				const bool started = asked( { "keys on", unmute, "picture runs", "let go" } ) && !m_restart.busy( );
				start_level( tick );

				return started;
			}
		};

		const calls_t arrival_made{ "hold", "keys off", mute, "save arrival", "keys on", unmute, "picture runs", "let go" };

		// the first load keeps the arrival, asked for before the player is there. a restart is instant from the first one
		// on, however early.
		bool test_first_restart( ) {
			const TempFolder folder{ "instant_restart" };
			instant_rig_t    rig;
			if( !rig.install( folder.path( ) ) )
				return false;

			rig.load_map( elevator_map );
			if( !rig.m_restart.busy( ) || !rig.asked( { "hold", "keys off", mute, "save arrival" } ) )
				return false;

			rig.arrive( );
			rig.start_level( );
			if( rig.m_restart.busy( ) || !rig.asked( { "keys on", unmute, "picture runs", "let go" } ) )
				return false;

			// twice, before anybody knows when the player can go.
			for( int count = 0; count < 2; ++count ) {
				if( !rig.restarts_at( start_t::arrival ) || !rig.starts_from_load( ) )
					return false;
			}

			// the door opens 3.03 s after the arrival: that is where they land with 3 s.
			rig.m_events.dispatch( door_opens( ) );

			return rig.restarts_at( start_t::arrival ) && rig.starts_from_load( ) && !rig.m_landing &&
			       rig.m_notices.empty( );
		}

		// a shorter wait lands later: made once from the arrival, then loaded. another wait needs no level load either.
		bool test_landing_start( ) {
			const TempFolder folder{ "instant_restart_landing" };
			instant_rig_t    rig;
			if( !rig.install( folder.path( ) ) )
				return false;

			rig.set_lead( 1.0f );
			rig.first_attempt( elevator_map );
			if( !rig.restarts_at( start_t::arrival ) || !rig.lands_from_load( door_tick - 60 ) )
				return false;

			if( !rig.restarts_at( start_t::landing ) || !rig.starts_from_load( ) )
				return false;

			// the old one is gone before the arrival loads.
			rig.set_lead( 2.0f );
			if( !rig.restarts_at( start_t::arrival ) || rig.m_landing || !rig.lands_from_load( door_tick - 120 ) )
				return false;

			return rig.restarts_at( start_t::landing );
		}

		// a landing that can't be kept is played from all the same, and made again by the next restart.
		bool test_landing_fails( ) {
			const TempFolder folder{ "instant_restart_landing_fails" };
			instant_rig_t    rig;
			if( !rig.install( folder.path( ) ) )
				return false;

			rig.set_lead( 1.0f );
			rig.first_attempt( elevator_map );
			if( !rig.restarts_at( start_t::arrival ) )
				return false;

			rig.m_restart.loaded( true, nullptr );
			rig.m_calls.clear( );
			rig.m_restart.saved( false, "not enough memory" );
			rig.start_level( door_tick - 60 );

			return rig.asked( { "keys on", unmute, "picture runs", "let go" } ) && rig.m_notices.empty( ) &&
			       rig.restarts_at( start_t::arrival ) && rig.lands_from_load( door_tick - 60 );
		}

		// a restart that has to load the level goes on to the landing behind the loading screen.
		bool test_restart_loads( ) {
			const TempFolder folder{ "instant_restart_loads" };
			instant_rig_t    rig;
			if( !rig.install( folder.path( ) ) )
				return false;

			rig.set_lead( 1.0f );
			rig.first_attempt( elevator_map );

			// another modpack.
			rig.m_restart.forget( );
			if( rig.m_arrival || rig.m_restart.restart( ) )
				return false;

			rig.m_calls.clear( );
			rig.load_again( );
			rig.arrive( );
			if( !rig.asked( { "hold", "keys off", mute, "save arrival", "save landing" } ) ||
			    rig.m_until != door_tick - 60 )
				return false;

			rig.save_works( start_t::landing );
			rig.start_level( door_tick - 60 );

			return rig.asked( { "keys on", unmute, "picture runs", "let go" } ) &&
			       rig.restarts_at( start_t::landing );
		}

		// a level that goes in its first frames keeps nothing, whether the player leaves or it loads again.
		bool test_first_frames( ) {
			const TempFolder folder{ "instant_restart_first_frames" };
			instant_rig_t    rig;
			if( !rig.install( folder.path( ) ) )
				return false;

			// the level ends, and the bridge drops the savestate with it.
			rig.load_map( elevator_map );
			rig.m_calls.clear( );
			rig.m_events.dispatch( level_end_event_t{ elevator_map, spawn_tick } );
			rig.m_restart.left( );
			if( !rig.asked( { "keys on", unmute, "picture runs", "let go" } ) || rig.m_restart.busy( ) ||
			    rig.m_arrival )
				return false;

			// the next one keeps its start as always.
			rig.play_map( elevator_map );

			return rig.asked( arrival_made ) && rig.restarts_at( start_t::arrival );
		}

		// a level that goes while the player's landing is made keeps nothing either.
		bool test_left_landing( ) {
			const TempFolder folder{ "instant_restart_left_landing" };
			instant_rig_t    rig;
			if( !rig.install( folder.path( ) ) )
				return false;

			rig.set_lead( 1.0f );
			rig.first_attempt( elevator_map );
			if( !rig.restarts_at( start_t::arrival ) )
				return false;

			rig.m_restart.loaded( true, nullptr );
			rig.m_calls.clear( );
			rig.m_events.dispatch( level_end_event_t{ elevator_map, spawn_tick } );
			rig.m_restart.left( );

			return rig.asked( { "keys on", unmute, "picture runs", "let go" } ) && !rig.m_restart.busy( ) &&
			       !rig.m_arrival && !rig.m_landing;
		}

		// Solo Co-op beside a blue partner: the player lands as the run starts, with the second player's keys off. another
		// partner, or none, starts from the arrival, as the run hadn't begun there.
		bool test_partner( ) {
			const TempFolder folder{ "instant_restart_partner" };
			instant_rig_t    rig;
			rig.m_run_start = run_tick;
			rig.m_run_waits = true;
			rig.m_player    = 1;
			if( !rig.install( folder.path( ) ) )
				return false;

			rig.first_coop_attempt( );
			if( !rig.restarts_at( start_t::arrival ) || !rig.lands_from_load( run_tick ) || rig.m_held_player != 1 ||
			    !rig.restarts_at( start_t::landing ) || !rig.starts_from_load( ) )
				return false;

			// the partner is gone: when the player can go is to be seen anew.
			rig.m_run_start = -1;
			if( !rig.restarts_at( start_t::arrival ) || !rig.starts_from_load( ) || rig.m_landing )
				return false;

			// a savestate of the player's own from after the drop loads: that is no drop.
			rig.m_restart.player_placed( );
			rig.m_events.dispatch( player_spawn_event_t{ 0, drop_tick } );
			if( !rig.restarts_at( start_t::arrival ) || !rig.starts_from_load( ) )
				return false;

			// it comes back before the drop: that drop says nothing about its run's.
			rig.m_run_start = run_tick;
			rig.m_events.dispatch( player_spawn_event_t{ 0, drop_tick } );

			return rig.restarts_at( start_t::arrival ) && rig.starts_from_load( );
		}

		// a partner switched on needs a level load only when the run may have begun before the arrival.
		bool test_new_partner( ) {
			const TempFolder folder{ "instant_restart_new_partner" };
			instant_rig_t    rig;
			if( !rig.install( folder.path( ) ) )
				return false;

			rig.m_state.m_coop_role   = coop_role_t::host;
			rig.m_state.m_splitscreen = true;
			rig.play_map( coop_map );

			// nobody has seen it begin yet.
			rig.m_run_start = run_tick + 100;
			if( rig.m_restart.restart( ) )
				return false;

			rig.m_run_start = -1;
			rig.drop_in( );
			rig.m_run_start = run_tick + 100;
			if( !rig.restarts_at( start_t::arrival ) || !rig.starts_from_load( ) )
				return false;

			// that is still known once the level has loaded again.
			rig.m_run_start = -1;
			rig.play_map( coop_map );
			rig.m_run_start = run_tick + 100;

			return rig.restarts_at( start_t::arrival );
		}

		// a coop level's start that doesn't load is restarted as coop levels are.
		bool test_coop_failed_load( ) {
			const TempFolder folder{ "instant_restart_coop_failed" };
			instant_rig_t    rig;
			if( !rig.install( folder.path( ) ) )
				return false;

			rig.first_coop_attempt( );
			if( !rig.restarts_at( start_t::arrival ) )
				return false;

			rig.m_restart.loaded( false, "out of memory" );

			return rig.asked( { "mp_restart_level" } );
		}

		// out of challenge mode a level started by itself keeps its start, and one from a save doesn't, until a restart
		// loads it.
		bool test_from_save( ) {
			const TempFolder folder{ "instant_restart_save" };
			instant_rig_t    rig;
			if( !rig.install( folder.path( ) ) )
				return false;

			rig.m_state.m_challenge_mode = false;
			rig.m_fresh                  = true;
			rig.play_map( elevator_map );
			if( !rig.restarts_at( start_t::arrival ) || !rig.starts_from_load( ) )
				return false;

			rig.m_fresh = false;
			rig.play_map( elevator_map );
			rig.m_events.dispatch( door_opens( ) );
			if( !rig.asked( { } ) || rig.m_arrival || rig.m_restart.restart( ) )
				return false;

			rig.load_again( );
			rig.arrive( );

			return rig.asked( arrival_made );
		}

		// the player leaves before the kept start is there: nothing loads the level, and the next one is no restart's.
		bool test_left( ) {
			const TempFolder folder{ "instant_restart_left" };
			instant_rig_t    rig;
			if( !rig.install( folder.path( ) ) )
				return false;

			rig.set_lead( 1.0f );
			rig.first_attempt( elevator_map );
			if( !rig.restarts_at( start_t::arrival ) )
				return false;

			rig.m_restart.left( );
			if( rig.m_restart.busy( ) || !rig.asked( { } ) || rig.m_arrival )
				return false;

			// it starts at its arrival, not where a restart lands.
			rig.play_map( elevator_map );

			return rig.asked( arrival_made );
		}

		// switched off, or in Run mode, its memory is free again.
		bool test_switched_off( ) {
			const TempFolder folder{ "instant_restart_switched_off" };
			instant_rig_t    rig;
			if( !rig.install( folder.path( ) ) )
				return false;

			rig.set_lead( 1.0f );
			rig.first_attempt( elevator_map );
			if( !rig.restarts_at( start_t::arrival ) || !rig.lands_from_load( door_tick - 60 ) || !rig.m_landing )
				return false;

			rig.m_works = false;
			rig.frame( door_tick );

			return !rig.m_arrival && !rig.m_landing;
		}

		// put back halfway down the elevator after a restart of the game, the player walks off early. the next attempt
		// from the start still finds the door.
		bool test_placed( ) {
			const TempFolder folder{ "instant_restart_placed" };
			instant_rig_t    rig;
			if( !rig.install( folder.path( ) ) )
				return false;

			rig.set_lead( 1.0f );
			rig.play_map( elevator_map );
			rig.m_restart.player_placed( );
			for( int step = 1; step <= 4; ++step ) {
				rig.m_state.m_player.m_position.m_x = 20.0f * static_cast< float >( step );
				rig.frame( spawn_tick + step );
			}

			// nothing is known yet, so this restart goes to the arrival.
			rig.m_state.m_player.m_position = { };
			if( !rig.restarts_at( start_t::arrival ) || !rig.starts_from_load( ) )
				return false;

			// the one after it lands the chosen time before the door.
			rig.m_events.dispatch( door_opens( ) );

			return rig.restarts_at( start_t::arrival ) && rig.lands_from_load( door_tick - 60 );
		}

		// who flies away wasn't free to go.
		bool test_noclip( ) {
			const TempFolder folder{ "instant_restart_noclip" };
			instant_rig_t    rig;
			if( !rig.install( folder.path( ) ) )
				return false;

			rig.set_lead( 1.0f );
			rig.play_map( elevator_map );
			rig.m_flies = true;
			rig.frame( spawn_tick + 2 );
			rig.m_events.dispatch( door_opens( ) );

			// nothing is known yet, so the player stands at the arrival.
			return rig.restarts_at( start_t::arrival ) && rig.starts_from_load( );
		}

		// without memory: one notice, and every restart on this map loads the level.
		bool test_no_memory( ) {
			const TempFolder folder{ "instant_restart_memory" };
			instant_rig_t    rig;
			if( !rig.install( folder.path( ) ) )
				return false;

			rig.load_map( elevator_map );
			rig.m_restart.saved( false, "not enough memory" );
			rig.start_level( );
			if( !rig.asked( arrival_made ) || rig.m_restart.restart( ) )
				return false;

			rig.load_again( );

			return rig.asked( { } ) && rig.m_notices.size( ) == 1;
		}

		// a load that fails loads the level in the same call, and keeps its start again.
		bool test_failed_load( ) {
			const TempFolder folder{ "instant_restart_failed" };
			instant_rig_t    rig;
			if( !rig.install( folder.path( ) ) )
				return false;

			rig.first_attempt( elevator_map );
			if( !rig.restarts_at( start_t::arrival ) )
				return false;

			rig.m_restart.loaded( false, "out of memory" );
			if( !rig.asked( { "restart_level" } ) || rig.m_arrival )
				return false;

			rig.load_again( );

			return rig.asked( { "hold", "keys off", mute, "save arrival" } );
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

			rig.load_again( );
			rig.start_level( );

			return rig.asked( { } );
		}

		// Run mode in the middle of it: the level is let go and loads again, for an attempt of its own.
		bool test_run_mode( ) {
			const TempFolder folder{ "instant_restart_run" };
			instant_rig_t    rig;
			if( !rig.install( folder.path( ) ) )
				return false;

			rig.load_map( elevator_map );
			rig.m_works = false;
			rig.frame( spawn_tick );

			calls_t reloads = arrival_made;
			reloads.emplace_back( "restart_level" );

			return rig.asked( reloads ) && !rig.m_arrival && rig.m_notices.empty( );
		}

		constexpr test_t tests[]{
		    { "instant restart go inputs", test_go_inputs },
		    { "instant restart moment", test_moment },
		    { "instant restart teleport", test_teleport },
		    { "instant restart drop", test_drop },
		    { "instant restart landing", test_landing },
		    { "instant restart hold", test_hold },
		    { "instant restart from the first one on", test_first_restart },
		    { "instant restart landing start", test_landing_start },
		    { "instant restart landing fails", test_landing_fails },
		    { "instant restart loads the level", test_restart_loads },
		    { "instant restart first frames", test_first_frames },
		    { "instant restart left while landing", test_left_landing },
		    { "instant restart with a partner", test_partner },
		    { "instant restart with a new partner", test_new_partner },
		    { "instant restart failed coop load", test_coop_failed_load },
		    { "instant restart from a save", test_from_save },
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
