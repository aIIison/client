#include "config.h"
#include "coop/progress_reset.h"
#include "fullgame/fullgame.h"
#include "config_file.h"
#include "files.h"
#include "loading/instant_launch.h"
#include "loading/resume.h"
#include "run/restart.h"
#include "test_support.h"
#include "tests.h"
#include "text.h"
#include "run/timer.h"

#include <cstring>
#include <filesystem>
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
			       && margin_ticks( 0.5f, 1.0f / 60.0f ) == 30 && margin_ticks( -1.0f, 1.0f / 60.0f ) == 0 &&
			       margin_ticks( 1.0f, 0.0f ) == 0;
		}

		// the client's parts restart needs, with commands collected instead of run.
		struct rig_t {
			Events                     m_events;
			Store                      m_store;
			Config                     m_config;
			timer::Timer               m_timer;
			Restart                    m_restart;
			game_state_t               m_state{ };
			std::vector< std::string > m_commands;
			std::vector< std::string > m_toasts;

			bool install( const char* folder ) {
				m_state.m_interval_per_tick = 1.0f / 60.0f;
				m_state.m_challenge_mode    = true;
				copy_text( m_state.m_map, "sp_a1_intro3" );
				restart_sources_t sources{ &m_events,
				                           &m_config,
				                           &m_timer,
				                           &m_state,
				                           []( void* context, const char* command ) {
					                           static_cast< rig_t* >( context )->m_commands.emplace_back( command );
					                           return true;
				                           },
				                           this,
				                           nullptr,
				                           nullptr };
				sources.m_toast = []( void* context, const char* text ) {
					static_cast< rig_t* >( context )->m_toasts.emplace_back( text );
				};

				sources.m_toast_context = this;
				return m_store.open( folder ) && m_config.load( folder ) &&
				       m_timer.install( { &m_events, &m_store, nullptr } ) && m_restart.install( sources );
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

		// p2sr_restart (what the Restart bind runs) restarts through the
		// stock command, refuses outside challenge mode and on a coop guest,
		// and auto-restart fires once per attempt, only behind a PB.
		bool test_restart( ) {
			const TempFolder folder{ "restart" };
			rig_t            rig;

			if( !rig.install( folder.path( ) ) )
				return false;

			rig.m_events.dispatch( map_loaded_event_t{ "sp_a1_intro3" } );

			// it restarts through restart_level.
			if( !rig.m_restart.request( ) || rig.m_commands != std::vector< std::string >{ "restart_level" } )
				return false;

			rig.m_state.m_coop_role = coop_role_t::host;

			if( !rig.m_restart.request( ) || rig.m_commands.back( ) != "mp_restart_level" )
				return false;

			// a guest (#993): the host's server takes the same command, and
			// the guest waits for the level to end.
			rig.m_state.m_coop_role = coop_role_t::guest;

			if( !rig.m_restart.request( ) || rig.m_commands.size( ) != 3 ||
			    rig.m_commands.back( ) != "mp_restart_level" || !rig.m_restart.waiting( ) )
				return false;

			rig.m_events.dispatch( level_end_event_t{ "sp_a1_intro3", 1 } );

			if( rig.m_restart.waiting( ) || !rig.m_toasts.empty( ) )
				return false;

			rig.m_commands.pop_back( );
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

		// #400: what the key does where. a chamber restarts as before; out
		// of challenge mode each start kind of the fullgame category starts
		// again; a coop guest does nothing; a coop category needs the host;
		// Solo Co-op not yet; without a fullgame timer only chambers restart.
		bool test_reset_plans( ) {
			const auto* full    = fullgame::find_category( "sp", false );
			const auto* chapter = fullgame::find_category( "sp_ch2", false );
			const auto* amc     = fullgame::find_category( "coop_amc", false );
			const auto* solo    = fullgame::find_category( "solo", true );
			const auto* fresh   = fullgame::find_start_choice( "new_game" );
			const auto* vault   = fullgame::find_start_choice( "vault" );

			const auto* ride = fullgame::find_start_choice( "container_ride" );
			if( !full || !chapter || !amc || !solo || !fresh || !vault || !ride )
				return false;

			const auto is = []( const reset_plan_t& plan, reset_kind_t kind, const char* target ) {
				return plan.m_kind == kind &&
				       ( target ? plan.m_target && std::string{ plan.m_target } == target : !plan.m_target );
			};

			game_state_t chamber{ };
			copy_text( chamber.m_map, "sp_a1_intro3" );
			chamber.m_challenge_mode = true;
			bool ok = is( plan_reset( chamber, full, fresh ), reset_kind_t::chamber, "restart_level" ) &&
			          is( plan_reset( chamber, nullptr, nullptr ), reset_kind_t::chamber, "restart_level" );
			chamber.m_coop_role = coop_role_t::host;
			ok = ok && is( plan_reset( chamber, full, fresh ), reset_kind_t::chamber, "mp_restart_level" );

			// a guest asks the host's server (#993).
			chamber.m_coop_role = coop_role_t::guest;
			ok = ok && is( plan_reset( chamber, full, fresh ), reset_kind_t::host_level, "mp_restart_level" ) &&
			     is( plan_reset( chamber, nullptr, nullptr ), reset_kind_t::host_level, "mp_restart_level" );

			game_state_t level{ };
			copy_text( level.m_map, "sp_a2_laser_stairs" );
			ok = ok && is( plan_reset( level, nullptr, nullptr ), reset_kind_t::unavailable, nullptr );
			ok = ok && is( plan_reset( level, full, fresh ), reset_kind_t::start_map,
			               fullgame::start_plan( *full, *fresh ).m_map );
			ok = ok && is( plan_reset( level, full, vault ), reset_kind_t::load_save, "p2sr_vault" );
			ok = ok && is( plan_reset( level, full, ride ), reset_kind_t::load_save, "p2sr_containerride" );

			// a chapter starts on its first map, whatever the start choice.
			ok = ok && is( plan_reset( level, chapter, vault ), reset_kind_t::start_map, "sp_a2_laser_intro" );

			// in the menu too: the category starts.
			const game_state_t menu{ };
			ok = ok && is( plan_reset( menu, chapter, fresh ), reset_kind_t::start_map, "sp_a2_laser_intro" );

			// coop: the host restarts both, a guest asks the host (#993), alone it can't.
			game_state_t coop{ };
			copy_text( coop.m_map, "mp_coop_doors" );
			ok               = ok && is( plan_reset( coop, amc, fresh ), reset_kind_t::unavailable, nullptr );
			coop.m_coop_role = coop_role_t::host;
			ok               = ok && is( plan_reset( coop, amc, fresh ), reset_kind_t::coop_map,
			                             fullgame::start_plan( *amc, *fresh ).m_map );
			ok               = ok && is( plan_reset( coop, solo, fresh ), reset_kind_t::unavailable, nullptr );
			coop.m_coop_role = coop_role_t::guest;
			ok               = ok && is( plan_reset( coop, amc, fresh ), reset_kind_t::host_run, nullptr ) &&
			     is( plan_reset( coop, nullptr, nullptr ), reset_kind_t::unavailable, nullptr );

			// #832: in practice any map restarts as a level, out of challenge
			// mode too, with or without a fullgame timer; a coop host for
			// both, a guest through the host's server (#993); the menu has
			// nothing.
			ok = ok && is( plan_reset( level, full, fresh, true ), reset_kind_t::chamber, "restart_level" ) &&
			     is( plan_reset( level, nullptr, nullptr, true ), reset_kind_t::chamber, "restart_level" ) &&
			     is( plan_reset( chamber, full, fresh, true ), reset_kind_t::host_level, "mp_restart_level" );
			coop.m_coop_role = coop_role_t::host;
			ok = ok && is( plan_reset( coop, amc, fresh, true ), reset_kind_t::chamber, "mp_restart_level" );
			coop.m_coop_role = coop_role_t::guest;
			ok = ok && is( plan_reset( coop, amc, fresh, true ), reset_kind_t::host_level, "mp_restart_level" );
			coop.m_coop_role = coop_role_t::none;
			ok = ok && is( plan_reset( coop, solo, fresh, true ), reset_kind_t::chamber, "restart_level" );

			return ok && is( plan_reset( menu, chapter, fresh, true ), reset_kind_t::start_map, "sp_a2_laser_intro" );
		}

		// the parts the fullgame reset needs, with what it does collected.
		struct reset_rig_t {
			Events                     m_events;
			Store                      m_store;
			Config                     m_config;
			timer::Timer               m_timer;
			fullgame::Timer            m_fullgame;
			Restart                    m_restart;
			game_state_t               m_state{ };
			std::vector< std::string > m_commands;
			std::vector< std::string > m_started;
			std::vector< std::string > m_loaded;
			std::vector< std::string > m_toasts;
			std::vector< std::string > m_globals;  // the server global states set, "name=counter"
			bool                       m_save_there{ true };
			bool                       m_p2sr_host{ };  // a guest's host runs the client (#993)
			std::uint32_t              m_asked{ };
			std::uint32_t              m_resets{ };

			// this player's coop progress, as the game has it (#1376).
			coop_lobby::coop_progress_t m_progress{ coop_lobby::coop_progress_t::kept };

			void frames( std::int32_t count ) {
				for( std::int32_t frame = 0; frame < count; ++frame )
					m_events.dispatch( frame_event_t{ static_cast< std::uint64_t >( frame ), 1.0f / 60.0f, &m_state } );
			}

			bool install( const char* folder ) {
				m_state.m_interval_per_tick = 1.0f / 60.0f;
				restart_sources_t sources{
				    &m_events,
				    &m_config,
				    &m_timer,
				    &m_state,
				    []( void* context, const char* command ) {
					    static_cast< reset_rig_t* >( context )->m_commands.emplace_back( command );
					    return true;
				    },
				    this,
				    nullptr,
				    nullptr };
				sources.m_fullgame          = &m_fullgame;
				sources.m_reset             = { []( void* context, const char* save ) {
                                       auto& rig = *static_cast< reset_rig_t* >( context );
                                       if( !rig.m_save_there )
                                           return false;
                                       rig.m_loaded.emplace_back( save );

                                       return true;
                                   },
				                                []( void* context, const char* map ) {
                                        static_cast< reset_rig_t* >( context )->m_started.emplace_back( map );
                                        return true;
                                    },
				                                this,
				                                { []( void* context, const char* command ) {
                                         static_cast< reset_rig_t* >( context )->m_commands.emplace_back( command );
                                         return true;
                                     },
				                                  []( void* context, const char* name, std::int32_t counter ) {
                                          static_cast< reset_rig_t* >( context )->m_globals.emplace_back(
                                              std::string{ name } + "=" + std::to_string( counter ) );

                                          return true;
                                      },
				                                  this } };
				sources.m_reset.m_coop_wait = {
				    []( void* context ) { return static_cast< reset_rig_t* >( context )->m_progress; }, nullptr,
				    nullptr, this };
				sources.m_reset.m_partner = []( void* ) { return coop_partner_t::splitscreen; };
				sources.m_ask_host        = []( void* context ) {
                    auto& rig = *static_cast< reset_rig_t* >( context );
                    rig.m_asked += rig.m_p2sr_host ? 1 : 0;

                    return rig.m_p2sr_host;
				};

				sources.m_ask_context = this;
				sources.m_toast       = []( void* context, const char* text ) {
                    static_cast< reset_rig_t* >( context )->m_toasts.emplace_back( text );
				};

				sources.m_toast_context = this;
				return m_store.open( folder ) && m_config.load( folder ) &&
				       m_timer.install( { &m_events, &m_store, nullptr } ) &&
				       m_fullgame.install( { &m_events, &m_store, &m_config, nullptr } ) &&
				       m_restart.install( sources ) &&
				       m_events.add_listener< timer_reset_event_t >(
				           []( void* context, const timer_reset_event_t& event ) {
					           if( event.m_timer == timer_kind_t::fullgame )
						           ++static_cast< reset_rig_t* >( context )->m_resets;
				           },
				           this );
			}
		};

		// #400: the key out of challenge mode ends the fullgame run as a
		// reset and starts the category again; a coop host resets progress
		// first; a missing run save starts nothing; a guest asks the host.
		bool test_fullgame_reset( ) {
			const TempFolder folder{ "restart_fullgame" };
			reset_rig_t      rig;

			if( !rig.install( folder.path( ) ) )
				return false;

			// a chapter 2 run going: the key ends it and starts its first map.
			copy_text( rig.m_state.m_map, "sp_a2_laser_stairs" );

			if( !rig.m_fullgame.set_category( "sp_ch2", false ) )
				return false;

			rig.m_fullgame.set_enabled( true );
			rig.m_fullgame.start( 100 );

			if( rig.m_fullgame.state( ) != timer::timer_state_t::running || !rig.m_restart.request( ) )
				return false;

			const bool chapter = rig.m_fullgame.state( ) == timer::timer_state_t::idle && rig.m_resets == 1 &&
			                     rig.m_started == std::vector< std::string >{ "sp_a2_laser_intro" } &&
			                     rig.m_commands.empty( );

			// the full game from the Vault save: it loads again; without the
			// save nothing starts.
			rig.m_fullgame.set_category( "sp", false );
			rig.m_fullgame.set_start_choice( "vault" );
			const bool vault   = rig.m_restart.request( ) && rig.m_loaded == std::vector< std::string >{ "p2sr_vault" };
			rig.m_save_there   = false;
			const bool missing = !rig.m_restart.request( ) && rig.m_loaded.size( ) == 1;

			// a coop host: progress resets for both, the server's dialogue
			// flags clear (#1343), then the course starts, but only once the
			// reset arrived (#1376): the level change would drop it.
			copy_text( rig.m_state.m_map, "mp_coop_doors" );
			rig.m_state.m_coop_role = coop_role_t::host;
			rig.m_fullgame.set_category( "coop_c1", false );
			std::vector< std::string > reset_commands;

			for( const char* command : coop_lobby::reset_progress_commands )
				reset_commands.emplace_back( command );

			std::vector< std::string > cleared;

			for( const char* name : coop_lobby::reset_progress_globals )
				cleared.emplace_back( std::string{ name } + "=0" );

			const std::size_t started = rig.m_started.size( );
			const bool        sent    = rig.m_restart.request( ) && rig.m_restart.resetting( ) &&
			                  rig.m_commands == reset_commands && rig.m_globals == cleared;
			rig.frames( 20 );

			// the key again meanwhile resets nothing twice.
			const bool waits = rig.m_restart.request( ) && rig.m_commands == reset_commands &&
			                   rig.m_started.size( ) == started;
			rig.m_progress = coop_lobby::coop_progress_t::cleared;
			rig.frames( 1 );
			const bool starts = !rig.m_restart.resetting( ) && rig.m_started.size( ) == started + 1 &&
			                    rig.m_started.back( ) == "mp_coop_doors";
			rig.frames( 90 );

			// a level that ends meanwhile takes the start with it.
			rig.m_progress = coop_lobby::coop_progress_t::kept;
			rig.m_restart.request( );
			rig.m_events.dispatch( level_end_event_t{ "mp_coop_doors", 10 } );
			rig.frames( 90 );
			const bool ended = !rig.m_restart.resetting( ) && rig.m_started.size( ) == started + 1;
			rig.m_commands.resize( reset_commands.size( ) );
			rig.m_globals.resize( cleared.size( ) );
			const bool host = sent && waits && starts && ended;

			// a guest (#993) never resets on its own. with a stock host it
			// is told only the host can; a P2SR host is asked, and the guest
			// is told when it answers busy or not at all.
			rig.m_state.m_coop_role  = coop_role_t::guest;
			const std::size_t before = rig.m_started.size( );
			const bool        stock  = !rig.m_restart.request( ) && rig.m_asked == 0 && rig.m_toasts.size( ) == 1 &&
			                   rig.m_toasts[ 0 ].find( "host" ) != std::string::npos;
			rig.m_p2sr_host  = true;
			const bool asked = rig.m_restart.request( ) && rig.m_asked == 1 && rig.m_restart.waiting( );
			rig.m_restart.host_answered( coop::restart_answer_t::busy );
			const bool busy = !rig.m_restart.waiting( ) && rig.m_toasts.size( ) == 2 &&
			                  rig.m_toasts[ 1 ].find( "menu" ) != std::string::npos;
			rig.m_restart.host_answered( coop::restart_answer_t::refused );
			const bool once = rig.m_toasts.size( ) == 2;

			// no answer for about a second: told once.
			rig.m_restart.request( );

			for( std::int32_t frame = 0; frame < 120; ++frame )
				rig.m_events.dispatch(
				    frame_event_t{ static_cast< std::uint64_t >( frame ), 1.0f / 60.0f, &rig.m_state } );

			const bool silent = !rig.m_restart.waiting( ) && rig.m_toasts.size( ) == 3 &&
			                    rig.m_toasts[ 2 ].find( "didn't answer" ) != std::string::npos;

			// done: nothing to say.
			rig.m_restart.request( );
			rig.m_restart.host_answered( coop::restart_answer_t::done );
			const bool done  = !rig.m_restart.waiting( ) && rig.m_toasts.size( ) == 3;
			const bool guest = stock && asked && busy && once && silent && done && rig.m_started.size( ) == before &&
			                   rig.m_commands.size( ) == reset_commands.size( ) &&
			                   rig.m_globals.size( ) == cleared.size( ) &&
			                   rig.m_fullgame.state( ) == timer::timer_state_t::idle;

			return chapter && vault && missing && host && guest;
		}

		// the game restart's resume file (#1019): it says the same after a
		// round trip, players' spots included (#1226), is used once, and a
		// stale one is ignored.
		bool test_resume_file( ) {
			const TempFolder       temp{ "game_restart" };
			game_restart::resume_t written{ };
			written.m_instant      = true;
			written.m_mode         = run_mode_t::practice;
			written.m_map          = "sp_a1_intro3";
			written.m_challenge    = true;
			written.m_screen       = "practice";
			written.m_chamber      = "sp_a2_\"quote\"";
			written.m_coop         = game_restart::coop_t::splitscreen;
			written.m_test_script  = "C:/tests/after restart.cfg";
			written.m_written      = 1000;
			written.m_players[ 0 ] = { { 1.5f, -2.25f, 3.0f }, { 10.0f, 90.0f, 0.0f }, { 0.0f, 0.0f, -300.125f } };
			written.m_players[ 1 ] = { { -4096.0f, 0.1f, 64.0f }, { -5.0f, 180.0f, 0.0f }, { 200.0f, 0.0f, 0.0f } };
			written.m_player_count = 2;

			game_restart::resume_t read{ };
			const bool             same = game_restart::put( temp.path( ), written ) &&
			                  game_restart::take( temp.path( ), 1010, read ) && read.m_instant &&
			                  read.m_mode == run_mode_t::practice && read.m_map == written.m_map && read.m_challenge &&
			                  read.m_screen == written.m_screen && read.m_chamber == written.m_chamber &&
			                  read.m_coop == game_restart::coop_t::splitscreen &&
			                  read.m_test_script == written.m_test_script && read.m_written == 1000;
			const auto same_vector = []( const vector_t& a, const vector_t& b ) {
				return a.m_x == b.m_x && a.m_y == b.m_y && a.m_z == b.m_z;
			};

			bool players = read.m_player_count == 2;
			for( std::size_t index = 0; players && index < 2; ++index ) {
				const game_restart::player_t& a = read.m_players[ index ];
				const game_restart::player_t& b = written.m_players[ index ];
				players = same_vector( a.m_position, b.m_position ) && same_vector( a.m_angles, b.m_angles ) &&
				          same_vector( a.m_velocity, b.m_velocity );
			}

			// used once: the file is gone.
			const bool once = !std::filesystem::exists( std::filesystem::u8path( std::string{ temp.path( ) } + "/" +
			                                                                     game_restart::file_name ) ) &&
			                  !game_restart::take( temp.path( ), 1010, read );

			// one from a restart that never started is ignored, and goes too.
			const bool stale = game_restart::put( temp.path( ), written ) &&
			                   !game_restart::take( temp.path( ), 1000 + game_restart::max_age_seconds + 1, read ) &&
			                   !game_restart::take( temp.path( ), 1010, read );
			game_restart::resume_t junk{ };
			const bool refused = !game_restart::parse( "{}", junk ) && !game_restart::parse( "not json", junk );

			return same && players && once && stale && refused;
		}

		// where a restart lands: the map (split screen's too, #1226, and in
		// Practice at the players' spots), a menu screen, or the main menu
		// with a note for online coop, which one game can't resume.
		bool test_resume_plan( ) {
			game_restart::resume_t at{ };
			const bool             menu = game_restart::plan( at ).m_action == game_restart::action_t::main_menu &&
			                  !game_restart::plan( at ).m_note;
			at.m_screen        = "challenge_mode";
			const bool screen  = game_restart::plan( at ).m_action == game_restart::action_t::open_screen;
			at.m_screen        = "hud_editor";
			const bool unknown = game_restart::plan( at ).m_action == game_restart::action_t::main_menu;
			at.m_map           = "sp_a1_intro3";
			const bool map     = game_restart::plan( at ).m_action == game_restart::action_t::start_map &&
			                 !game_restart::plan( at ).m_note && !game_restart::plan( at ).m_place;

			// runs start the map from its start; Practice goes back to the spot.
			at.m_player_count    = 1;
			const bool run_start = !game_restart::plan( at ).m_place;
			at.m_mode            = run_mode_t::practice;
			const bool spot      = game_restart::plan( at ).m_place;
			at.m_coop            = game_restart::coop_t::online;
			const bool online    = game_restart::plan( at ).m_action == game_restart::action_t::main_menu &&
			                    game_restart::plan( at ).m_note;
			at.m_coop         = game_restart::coop_t::splitscreen;
			at.m_player_count = 2;
			const bool split  = game_restart::plan( at ).m_action == game_restart::action_t::start_map &&
			                   game_restart::plan( at ).m_place && !game_restart::plan( at ).m_note;
			at.m_map.clear( );
			const bool split_no_map = game_restart::plan( at ).m_action == game_restart::action_t::main_menu &&
			                          game_restart::plan( at ).m_note &&
			                          std::strstr( game_restart::plan( at ).m_note, "Split screen" ) != nullptr;

			return menu && screen && unknown && map && run_start && spot && online && split && split_no_map;
		}

		// instant savestates for one game (#1218): no setting, and an old
		// config file's line goes at the next save while a mod's stays. the
		// next start asks only after a game with them, a restart never, and
		// without an answer it starts without them.
		bool test_instant_launch( ) {
			const TempFolder  temp{ "instant_launch" };
			const std::string folder = temp.path( );
			bool              files  = write_file( folder + "/" + config_file_name,
			                                       "version = 2\ninstant_savestates = 1\nmod.speedometer.size = 2\n" );
			{
				Config config;
				files = files && config.load( temp.path( ) ) &&
				        config.find( "instant_savestates" ) == invalid_setting && config.save( );
			}

			std::string text;
			files = files && read_file( folder + "/" + settings_file_name, text ) &&
			        text.find( "instant_savestates" ) == std::string::npos &&
			        text.find( "mod.speedometer.size = 2" ) != std::string::npos;

			static int                    asked;
			static game_restart::answer_t answer;
			const game_restart::ask_fn_t  ask = []( ) {
                ++asked;
                return answer;
			};

			const auto choose = [ & ]( bool test_mode, const char* test_answer, game_restart::answer_t given ) {
				answer = given;
				return game_restart::choose_at_boot( folder, test_mode, test_answer, ask );
			};

			// after a game without them: no question.
			asked                                      = 0;
			const game_restart::launch_choice_t quiet  = choose( false, "", game_restart::answer_t::with );
			const bool                          silent = !quiet.m_instant && !quiet.m_asked && asked == 0 &&
			                    !game_restart::ran_with_instant( folder );

			// after one with them: the player's answer, for this start only.
			const bool marked = game_restart::mark_instant( folder, true ) && game_restart::ran_with_instant( folder );
			const game_restart::launch_choice_t with    = choose( false, "", game_restart::answer_t::with );
			const game_restart::launch_choice_t without = choose( false, "", game_restart::answer_t::without );
			const game_restart::launch_choice_t none    = choose( false, "", game_restart::answer_t::unavailable );
			const bool answers = with.m_instant && with.m_asked && !without.m_instant && without.m_asked &&
			                     !none.m_instant && none.m_asked && asked == 3 &&
			                     game_restart::ran_with_instant( folder );

			// a test run's answer stands in for the dialog; only in a test run.
			asked                                     = 0;
			const game_restart::launch_choice_t test  = choose( true, "with", game_restart::answer_t::without );
			const game_restart::launch_choice_t plain = choose( false, "with", game_restart::answer_t::without );
			const bool                          tests = test.m_instant && asked == 1 && !plain.m_instant &&
			                   game_restart::parse_answer( "" ) == game_restart::answer_t::unavailable &&
			                   std::strstr( game_restart::question_without, "Start for runs" ) ==
			                       game_restart::question_without;

			// a restart's resume file decides, so a restart never asks.
			asked = 0;
			game_restart::resume_t into{ };
			into.m_instant     = true;
			into.m_written     = 1000;
			const bool restart = game_restart::put( folder, into ) &&
			                     !choose( false, "", game_restart::answer_t::with ).m_asked && asked == 0;
			const bool gone = game_restart::take( folder, 1010, into ) && game_restart::mark_instant( folder, false ) &&
			                  !game_restart::ran_with_instant( folder ) &&
			                  !choose( false, "", game_restart::answer_t::with ).m_asked && asked == 0;

			return files && silent && marked && answers && tests && restart && gone;
		}

		constexpr test_t tests[]{
		    { "restart behind pace", test_behind_pace },
		    { "restart resume file", test_resume_file },
		    { "restart resume plan", test_resume_plan },
		    { "restart instant savestates per launch", test_instant_launch },
		    { "restart requests", test_restart },
		    { "restart reset plans", test_reset_plans },
		    { "restart fullgame reset", test_fullgame_reset },
		};
	}

	// restart tests go here, in this file only.
	test_table_t restart_tests( ) noexcept {
		return make_table( tests );
	}
}
