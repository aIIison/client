#include "config.h"
#include "coop/progress_reset.h"
#include "fullgame/fullgame.h"
#include "config_file.h"
#include "files.h"
#include "loading/instant_launch.h"
#include "loading/resume.h"
#include "match_lobby_state.h"
#include "report_test_support.h"
#include "run/restart.h"
#include "test_support.h"
#include "tests.h"
#include "text.h"
#include "ticks.h"
#include "timer_test_support.h"

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <string>
#include <vector>

namespace p2sr::tests {
	namespace {
		using restart::behind_pace;
		using restart::margin_ticks;
		using restart::plan_reset;
		using restart::reset_kind_t;
		using restart::reset_plan_t;
		using restart::resets_run;
		using restart::Restart;
		using restart::restart_sources_t;

		// the partners' Steam IDs.
		constexpr std::uint64_t atlas{ 76561190000000001 };
		constexpr std::uint64_t p_body{ 76561190000000002 };

		timer::live_split_t split( std::int32_t pb_delta ) {
			timer::live_split_t live{ };
			live.m_pb_delta = pb_delta;

			return live;
		}

		// behind pace means past PB + margin, or one split further behind than the margin.
		bool test_behind_pace( ) {
			const timer::live_split_t ahead[]{ split( -10 ), split( 20 ) };
			const timer::live_split_t behind[]{ split( -10 ), split( 31 ) };
			const timer::live_split_t unknown[]{ split( no_time ) };

			return !behind_pace( 999999, no_time, behind, 2, 30 )            // never without a PB
			       && !behind_pace( 630, 600, ahead, 2, 30 )                 // exactly PB + margin is still in
			       && behind_pace( 631, 600, nullptr, 0, 30 )                // past it
			       && !behind_pace( 100, 600, ahead, 2, 30 )                 // splits within the margin
			       && behind_pace( 100, 600, behind, 2, 30 )                 // a split further behind
			       && !behind_pace( 100, 600, unknown, 1, 30 )               // a split the PB doesn't have
			       && margin_ticks( 0.5f, default_interval_per_tick ) == 30  //
			       && margin_ticks( -1.0f, default_interval_per_tick ) == 0  //
			       && margin_ticks( 1.0f, 0.0f ) == 0;
		}

		// the client's parts restart needs, with commands collected instead of run.
		struct rig_t {
			TestClient                 m_client;
			Events&                    m_events{ m_client.events( ) };
			Store&                     m_store{ m_client.store( ) };
			Config&                    m_config{ m_client.config( ) };
			timer::Timer&              m_timer{ m_client.get< timer::Timer >( ) };
			Restart                    m_restart;
			game_state_t&              m_state{ m_client.game( ).m_state };
			std::vector< std::string > m_commands;
			std::vector< std::string > m_toasts;
			bool                       m_instant{ };  // the level's start is kept
			bool                       m_taken_over{ };

			static bool instant( void* context ) {
				return static_cast< rig_t* >( context )->m_instant;
			}

			static bool taken_over( void* context ) {
				return static_cast< rig_t* >( context )->m_taken_over;
			}

			static bool collect_command( void* context, const char* command ) {
				static_cast< rig_t* >( context )->m_commands.emplace_back( command );

				return true;
			}

			static void collect_toast( void* context, const char* text ) {
				static_cast< rig_t* >( context )->m_toasts.emplace_back( text );
			}

			bool install( const char* folder ) {
				// a challenge mode chamber at 60 ticks a second.
				m_state.m_interval_per_tick = default_interval_per_tick;
				m_state.m_challenge_mode    = true;
				copy_text( m_state.m_map, "sp_a1_intro3" );

				restart_sources_t sources{ &m_events, &m_config, &m_timer, &m_state,
				                           collect_command, this, nullptr, nullptr };
				sources.m_toast           = collect_toast;
				sources.m_toast_context   = this;
				sources.m_instant         = instant;
				sources.m_instant_context = this;

				sources.m_taken_over         = taken_over;
				sources.m_taken_over_context = this;

				return m_store.open( folder ) && m_config.load( folder ) && start_timer( m_client ) &&
				       m_restart.install( sources );
			}

			void frames( std::int32_t from, std::int32_t to ) {
				for( std::int32_t tick = from; tick <= to; ++tick ) {
					m_state.m_tick = tick;
					m_events.dispatch( frame_event_t{ 0, 1.0f / 60.0f, &m_state } );
				}
			}
		};

		// alone and hosting it restarts at once, a guest waits for the level to end, and outside challenge mode it
		// can't.
		bool restarts_by_role( rig_t& rig ) {
			// it restarts through restart_level.
			if( !rig.m_restart.request( ) || rig.m_commands != std::vector< std::string >{ "restart_level" } )
				return false;

			rig.m_state.m_coop_role = coop_role_t::host;

			if( !rig.m_restart.request( ) || rig.m_commands.back( ) != "mp_restart_level" )
				return false;

			// a guest: the host's server takes the same command, and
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

			return true;
		}

		// auto-restart fires once per attempt, only when switched on and behind a PB.
		bool auto_restart_fires_once( rig_t& rig ) {
			// auto-restart: off does nothing; without a PB it never fires.
			rig.m_events.dispatch( cm_timer_start_event_t{ 1000 } );
			rig.frames( 1000, 1700 );
			rig.m_events.dispatch( cm_timer_stop_event_t{ 1600, 600, true } );
			flush( rig.m_store );
			rig.m_restart.set_enabled( true );
			rig.m_events.dispatch( cm_timer_start_event_t{ 2000 } );
			rig.frames( 2000, 2630 );  // PB 600 + 30 ticks of margin: not yet

			if( rig.m_restart.auto_restarts( ) != 0 || rig.m_commands.size( ) != 2 )
				return false;

			rig.frames( 2631, 2700 );  // past it: one restart, not one per frame

			if( rig.m_restart.auto_restarts( ) != 1 || rig.m_commands.size( ) != 3 )
				return false;

			// switched off again, a slow attempt runs on.
			rig.m_events.dispatch( cm_timer_stop_event_t{ 2700, 700, false } );
			rig.m_restart.set_enabled( false );
			rig.m_events.dispatch( cm_timer_start_event_t{ 3000 } );
			rig.frames( 3000, 3800 );

			return rig.m_restart.auto_restarts( ) == 1 && rig.m_commands.size( ) == 3;
		}

		// where the level's start is kept, the key and auto-restart need no load; a restart asked for in full does.
		bool restarts_instantly( rig_t& rig ) {
			const std::size_t commands = rig.m_commands.size( );
			rig.m_instant              = true;

			if( !rig.m_restart.request_quick( ) || rig.m_commands.size( ) != commands )
				return false;

			// auto-restart, past the PB.
			rig.m_events.dispatch( cm_timer_stop_event_t{ 3800, 800, false } );
			rig.m_restart.set_enabled( true );
			rig.m_events.dispatch( cm_timer_start_event_t{ 4000 } );
			rig.frames( 4000, 4700 );

			if( rig.m_restart.auto_restarts( ) != 2 || rig.m_commands.size( ) != commands )
				return false;

			if( !rig.m_restart.request( ) || rig.m_commands.size( ) != commands + 1 )
				return false;

			// no start is kept: the key loads the level.
			rig.m_instant = false;

			return rig.m_restart.request_quick( ) && rig.m_commands.size( ) == commands + 2;
		}

		// an attempt a takeover started goes on however late it is, also once the takeover has ended.
		bool auto_restart_leaves_takeovers( rig_t& rig ) {
			rig.m_restart.set_enabled( true );
			rig.m_taken_over = true;
			rig.m_events.dispatch( cm_timer_start_event_t{ 4000 } );
			rig.m_taken_over = false;
			rig.frames( 4000, 4800 );

			if( rig.m_restart.auto_restarts( ) != 2 )
				return false;

			// the next one is the player's own.
			rig.m_events.dispatch( cm_timer_start_event_t{ 5000 } );
			rig.frames( 5000, 5800 );

			return rig.m_restart.auto_restarts( ) == 3;
		}

		// p2sr_restart, what the Restart bind runs, restarts through the stock command, and auto-restart fires once
		// per attempt, only behind a PB.
		bool test_restart( ) {
			const TempFolder folder{ "restart" };
			rig_t            rig;

			if( !rig.install( folder.path( ) ) )
				return false;

			rig.m_events.dispatch( map_loaded_event_t{ "sp_a1_intro3" } );

			// each step goes on from the one before.
			return restarts_by_role( rig ) && auto_restart_fires_once( rig ) && restarts_instantly( rig ) &&
			       auto_restart_leaves_takeovers( rig );
		}

		bool plans( const reset_plan_t& plan, reset_kind_t kind, const char* target ) {
			if( plan.m_kind != kind )
				return false;

			if( !target )
				return !plan.m_target;

			return plan.m_target && std::string{ plan.m_target } == target;
		}

		// the fullgame categories and start choices the plans are made from.
		struct plan_choices_t {
			const fullgame::category_t*     m_full    = fullgame::find_category( "sp", false );
			const fullgame::category_t*     m_chapter = fullgame::find_category( "sp_ch2", false );
			const fullgame::category_t*     m_amc     = fullgame::find_category( "coop_amc", false );
			const fullgame::category_t*     m_solo    = fullgame::find_category( "solo", true );
			const fullgame::start_choice_t* m_fresh   = fullgame::find_start_choice( "new_game" );
			const fullgame::start_choice_t* m_vault   = fullgame::find_start_choice( "vault" );
			const fullgame::start_choice_t* m_ride    = fullgame::find_start_choice( "container_ride" );

			bool found( ) const {
				return m_full && m_chapter && m_amc && m_solo && m_fresh && m_vault && m_ride;
			}
		};

		// a challenge mode chamber restarts as before; a coop guest asks the host's server.
		bool chamber_plans( const plan_choices_t& c ) {
			game_state_t chamber{ };
			copy_text( chamber.m_map, "sp_a1_intro3" );
			chamber.m_challenge_mode = true;

			// alone.
			if( !plans( plan_reset( chamber, c.m_full, c.m_fresh ), reset_kind_t::chamber, "restart_level" ) )
				return false;

			if( !plans( plan_reset( chamber, nullptr, nullptr ), reset_kind_t::chamber, "restart_level" ) )
				return false;

			// hosting.
			chamber.m_coop_role = coop_role_t::host;

			if( !plans( plan_reset( chamber, c.m_full, c.m_fresh ), reset_kind_t::chamber, "mp_restart_level" ) )
				return false;

			// a guest.
			chamber.m_coop_role = coop_role_t::guest;

			if( !plans( plan_reset( chamber, c.m_full, c.m_fresh ), reset_kind_t::host_level, "mp_restart_level" ) )
				return false;

			return plans( plan_reset( chamber, nullptr, nullptr ), reset_kind_t::host_level, "mp_restart_level" );
		}

		// out of challenge mode each start kind of the fullgame category starts again.
		bool level_plans( const plan_choices_t& c, const game_state_t& level ) {
			// without a fullgame timer only levels restart.
			if( !plans( plan_reset( level, nullptr, nullptr ), reset_kind_t::unavailable, nullptr ) )
				return false;

			// a new game starts its map; the save starts load their saves.
			if( !plans( plan_reset( level, c.m_full, c.m_fresh ), reset_kind_t::start_map,
			            fullgame::start_plan( *c.m_full, *c.m_fresh ).m_map ) )
				return false;

			if( !plans( plan_reset( level, c.m_full, c.m_vault ), reset_kind_t::load_save, "p2sr_vault" ) )
				return false;

			if( !plans( plan_reset( level, c.m_full, c.m_ride ), reset_kind_t::load_save, "p2sr_containerride" ) )
				return false;

			// a chapter starts on its first map, whatever the start choice.
			if( !plans( plan_reset( level, c.m_chapter, c.m_vault ), reset_kind_t::start_map, "sp_a2_laser_intro" ) )
				return false;

			// in the menu too: the category starts.
			const game_state_t menu{ };

			return plans( plan_reset( menu, c.m_chapter, c.m_fresh ), reset_kind_t::start_map, "sp_a2_laser_intro" );
		}

		// coop: the host restarts both, a guest asks the host, alone it can't.
		bool coop_plans( const plan_choices_t& c, game_state_t& coop ) {
			if( !plans( plan_reset( coop, c.m_amc, c.m_fresh ), reset_kind_t::unavailable, nullptr ) )
				return false;

			// hosting.
			coop.m_coop_role = coop_role_t::host;

			if( !plans( plan_reset( coop, c.m_amc, c.m_fresh ), reset_kind_t::coop_map,
			            fullgame::start_plan( *c.m_amc, *c.m_fresh ).m_map ) )
				return false;

			// a guest.
			coop.m_coop_role = coop_role_t::guest;

			if( !plans( plan_reset( coop, c.m_amc, c.m_fresh ), reset_kind_t::host_run, nullptr ) )
				return false;

			return plans( plan_reset( coop, nullptr, nullptr ), reset_kind_t::unavailable, nullptr );
		}

		// an online host whose category isn't a coop one restarts the level for both, whatever its run starts from.
		bool online_host_plans( const plan_choices_t& c, const game_state_t& coop ) {
			game_state_t hosting = coop;
			hosting.m_coop_role  = coop_role_t::host;

			return plans( plan_reset( hosting, c.m_full, c.m_fresh ), reset_kind_t::chamber, "mp_restart_level" ) &&
			       plans( plan_reset( hosting, c.m_full, c.m_vault ), reset_kind_t::chamber, "mp_restart_level" ) &&
			       plans( plan_reset( hosting, c.m_full, c.m_ride ), reset_kind_t::chamber, "mp_restart_level" ) &&
			       plans( plan_reset( hosting, c.m_chapter, c.m_fresh ), reset_kind_t::chamber, "mp_restart_level" ) &&
			       plans( plan_reset( hosting, c.m_solo, c.m_fresh ), reset_kind_t::chamber, "mp_restart_level" );
		}

		// a Solo Co-op run starts its first map again, from the menu, single player and its own splitscreen session.
		// there this game hosts both robots, and a coop category still resets them both.
		bool solo_plans( const plan_choices_t& c, const game_state_t& level, const game_state_t& coop ) {
			const char*        first = fullgame::start_plan( *c.m_solo, *c.m_fresh ).m_map;
			const game_state_t menu{ };

			game_state_t split  = coop;
			split.m_coop_role   = coop_role_t::host;
			split.m_splitscreen = true;

			if( !plans( plan_reset( menu, c.m_solo, c.m_fresh ), reset_kind_t::start_map, first ) ||
			    !plans( plan_reset( level, c.m_solo, c.m_fresh ), reset_kind_t::start_map, first ) ||
			    !plans( plan_reset( split, c.m_solo, c.m_fresh ), reset_kind_t::start_map, first ) )
				return false;

			// in practice the level.
			if( !plans( plan_reset( split, c.m_solo, c.m_fresh, true ), reset_kind_t::chamber, "mp_restart_level" ) )
				return false;

			return plans( plan_reset( split, c.m_amc, c.m_fresh ), reset_kind_t::coop_map,
			              fullgame::start_plan( *c.m_amc, *c.m_fresh ).m_map );
		}

		// in practice any map restarts as a level, with or without a fullgame timer; the menu has nothing.
		bool practice_plans( const plan_choices_t& c, const game_state_t& level, game_state_t& coop ) {
			game_state_t chamber{ };
			copy_text( chamber.m_map, "sp_a1_intro3" );
			chamber.m_challenge_mode = true;
			chamber.m_coop_role      = coop_role_t::guest;

			// alone, and a guest in a chamber.
			if( !plans( plan_reset( level, c.m_full, c.m_fresh, true ), reset_kind_t::chamber, "restart_level" ) )
				return false;

			if( !plans( plan_reset( level, nullptr, nullptr, true ), reset_kind_t::chamber, "restart_level" ) )
				return false;

			if( !plans( plan_reset( chamber, c.m_full, c.m_fresh, true ), reset_kind_t::host_level, "mp_restart_level" ) )
				return false;

			// a coop host for both, a guest through the host's server.
			coop.m_coop_role = coop_role_t::host;

			if( !plans( plan_reset( coop, c.m_amc, c.m_fresh, true ), reset_kind_t::chamber, "mp_restart_level" ) )
				return false;

			coop.m_coop_role = coop_role_t::guest;

			if( !plans( plan_reset( coop, c.m_amc, c.m_fresh, true ), reset_kind_t::host_level, "mp_restart_level" ) )
				return false;

			// Solo Co-op restarts its level too.
			coop.m_coop_role = coop_role_t::none;

			if( !plans( plan_reset( coop, c.m_solo, c.m_fresh, true ), reset_kind_t::chamber, "restart_level" ) )
				return false;

			const game_state_t menu{ };

			return plans( plan_reset( menu, c.m_chapter, c.m_fresh, true ), reset_kind_t::start_map, "sp_a2_laser_intro" );
		}

		// a workshop map restarts as a level, alone and in coop, whatever category is picked, also without a fullgame timer.
		bool workshop_plans( const plan_choices_t& c ) {
			game_state_t workshop{ };
			copy_text( workshop.m_map, "workshop/1789036384593120/1737396944" );

			if( !plans( plan_reset( workshop, c.m_full, c.m_fresh ), reset_kind_t::chamber, "restart_level" ) ||
			    !plans( plan_reset( workshop, c.m_full, c.m_vault ), reset_kind_t::chamber, "restart_level" ) ||
			    !plans( plan_reset( workshop, nullptr, nullptr ), reset_kind_t::chamber, "restart_level" ) )
				return false;

			workshop.m_coop_role = coop_role_t::host;

			if( !plans( plan_reset( workshop, c.m_amc, c.m_fresh ), reset_kind_t::chamber, "mp_restart_level" ) )
				return false;

			// a guest asks the host for it.
			workshop.m_coop_role = coop_role_t::guest;

			return plans( plan_reset( workshop, c.m_amc, c.m_fresh ), reset_kind_t::host_level, "mp_restart_level" );
		}

		// what the restart key does in each place the player can be.
		bool test_reset_plans( ) {
			const plan_choices_t choices{ };

			if( !choices.found( ) )
				return false;

			game_state_t level{ };
			copy_text( level.m_map, "sp_a2_laser_stairs" );

			game_state_t coop{ };
			copy_text( coop.m_map, "mp_coop_doors" );

			return chamber_plans( choices ) && level_plans( choices, level ) && coop_plans( choices, coop ) &&
			       online_host_plans( choices, coop ) && solo_plans( choices, level, coop ) &&
			       practice_plans( choices, level, coop ) && workshop_plans( choices );
		}

		// which of them start the run again: Reload level and the pause menu's name for Restart ask this.
		bool test_resets_run( ) {
			return resets_run( reset_kind_t::load_save ) && resets_run( reset_kind_t::start_map ) &&
			       resets_run( reset_kind_t::coop_map ) && resets_run( reset_kind_t::host_run ) &&
			       !resets_run( reset_kind_t::chamber ) && !resets_run( reset_kind_t::host_level ) &&
			       !resets_run( reset_kind_t::unavailable );
		}

		// the parts the fullgame reset needs, with what it does collected.
		struct reset_rig_t {
			TestClient                 m_client;
			Events&                    m_events{ m_client.events( ) };
			Store&                     m_store{ m_client.store( ) };
			Config&                    m_config{ m_client.config( ) };
			timer::Timer&              m_timer{ m_client.get< timer::Timer >( ) };
			fullgame::Timer            m_fullgame;
			Restart                    m_restart;
			game_state_t&              m_state{ m_client.game( ).m_state };
			std::vector< std::string > m_commands;
			std::vector< std::string > m_started;
			std::vector< std::string > m_loaded;
			std::vector< std::string > m_toasts;
			std::vector< std::string > m_globals;  // the server global states set, "name=counter"
			std::string                m_refused_global;
			bool                       m_save_there{ true };
			run_mode_t                 m_mode{ run_mode_t::run };
			bool                       m_p2sr_host{ };  // a guest's host runs the client
			std::uint32_t              m_asked{ };
			std::uint32_t              m_resets{ };

			// this player's coop progress, as the game has it.
			coop_lobby::coop_progress_t m_progress{ coop_lobby::coop_progress_t::kept };

			// the partner, and whether their client answers a reset.
			coop_partner_t m_partner{ coop_partner_t::splitscreen };
			std::uint64_t  m_partner_id{ no_partner };
			bool           m_answers{ };

			void frames( std::int32_t count ) {
				for( std::int32_t frame = 0; frame < count; ++frame )
					m_events.dispatch( frame_event_t{ static_cast< std::uint64_t >( frame ), 1.0f / 60.0f, &m_state } );
			}

			static reset_rig_t& from( void* context ) {
				return *static_cast< reset_rig_t* >( context );
			}

			static bool collect_command( void* context, const char* command ) {
				from( context ).m_commands.emplace_back( command );

				return true;
			}

			static bool load_save( void* context, const char* save ) {
				reset_rig_t& rig = from( context );

				if( !rig.m_save_there )
					return false;

				rig.m_loaded.emplace_back( save );

				return true;
			}

			static bool start_map( void* context, const char* map ) {
				from( context ).m_started.emplace_back( map );

				return true;
			}

			static bool set_global( void* context, const char* name, std::int32_t counter ) {
				reset_rig_t& rig = from( context );
				rig.m_globals.emplace_back( std::string{ name } + "=" + std::to_string( counter ) );

				return rig.m_refused_global != name;
			}

			static coop_lobby::coop_progress_t coop_progress( void* context ) {
				return from( context ).m_progress;
			}

			static bool answers( void* context, std::uint32_t ) {
				return from( context ).m_answers;
			}

			static run_mode_t mode( void* context ) {
				return from( context ).m_mode;
			}

			// only a P2SR host can be asked.
			static bool ask_host( void* context ) {
				reset_rig_t& rig = from( context );
				rig.m_asked += rig.m_p2sr_host ? 1 : 0;

				return rig.m_p2sr_host;
			}

			static void collect_toast( void* context, const char* text ) {
				from( context ).m_toasts.emplace_back( text );
			}

			static void count_reset( void* context, const timer_reset_event_t& event ) {
				if( event.m_timer == timer_kind_t::fullgame )
					++from( context ).m_resets;
			}

			bool install( const char* folder ) {
				m_state.m_interval_per_tick = default_interval_per_tick;

				// everything restart does to the game is collected by the functions above.
				restart_sources_t sources{ &m_events, &m_config, &m_timer, &m_state,
				                           collect_command, this, nullptr, nullptr };
				sources.m_fullgame           = &m_fullgame;
				sources.m_reset              = { load_save, start_map, this, { collect_command, set_global, this } };
				sources.m_reset.m_coop_wait  = { coop_progress, []( void*, std::uint32_t ) { return true; }, answers, this };
				sources.m_reset.m_partner    = []( void* context ) { return from( context ).m_partner; };
				sources.m_reset.m_partner_id = []( void* context ) { return from( context ).m_partner_id; };
				sources.m_mode               = mode;
				sources.m_mode_context       = this;
				sources.m_ask_host           = ask_host;
				sources.m_ask_context        = this;
				sources.m_toast              = collect_toast;
				sources.m_toast_context      = this;

				return m_store.open( folder ) && m_config.load( folder ) && start_timer( m_client ) &&
				       m_fullgame.install( { &m_events, &m_store, &m_config, nullptr } ) && m_restart.install( sources ) &&
				       m_events.add_listener< timer_reset_event_t >( count_reset, this );
			}
		};

		// a chapter 2 run is going: the key ends it as a reset and starts its first map.
		bool reset_ends_chapter_run( reset_rig_t& rig ) {
			copy_text( rig.m_state.m_map, "sp_a2_laser_stairs" );

			if( !rig.m_fullgame.set_category( "sp_ch2", false ) )
				return false;

			rig.m_fullgame.set_enabled( true );
			rig.m_fullgame.start( 100 );

			if( rig.m_fullgame.state( ) != timer::timer_state_t::running || !rig.m_restart.request( ) )
				return false;

			return rig.m_fullgame.state( ) == timer::timer_state_t::idle && rig.m_resets == 1 &&
			       rig.m_started == std::vector< std::string >{ "sp_a2_laser_intro" } && rig.m_commands.empty( );
		}

		// the full game from the Vault save loads it again; without the save nothing starts.
		bool reset_loads_vault_save( reset_rig_t& rig ) {
			rig.m_fullgame.set_category( "sp", false );
			rig.m_fullgame.set_start_choice( "vault" );

			if( !rig.m_restart.request( ) || rig.m_loaded != std::vector< std::string >{ "p2sr_vault" } )
				return false;

			rig.m_save_there = false;

			return !rig.m_restart.request( ) && rig.m_loaded.size( ) == 1;
		}

		std::vector< std::string > expected_reset_commands( ) {
			std::vector< std::string > commands;

			for( const char* command : coop_lobby::reset_progress_commands )
				commands.emplace_back( command );

			return commands;
		}

		std::vector< std::string > expected_cleared_globals( ) {
			std::vector< std::string > cleared;

			for( const char* name : coop_lobby::reset_progress_globals )
				cleared.emplace_back( std::string{ name } + "=0" );

			return cleared;
		}

		// a coop host resets both players' progress and the server's dialogue flags, and starts the course only
		// once the reset arrived: the level change would drop it.
		bool reset_as_coop_host( reset_rig_t& rig ) {
			const std::vector< std::string > reset_commands = expected_reset_commands( );
			const std::vector< std::string > cleared        = expected_cleared_globals( );

			copy_text( rig.m_state.m_map, "mp_coop_doors" );
			rig.m_state.m_coop_role = coop_role_t::host;
			rig.m_fullgame.set_category( "coop_c1", false );

			// the key sends the reset.
			const std::size_t started = rig.m_started.size( );

			if( !rig.m_restart.request( ) || !rig.m_restart.resetting( ) )
				return false;

			if( rig.m_commands != reset_commands || rig.m_globals != cleared )
				return false;

			// the key again meanwhile resets nothing twice, and Reload level doesn't stop it.
			rig.frames( 20 );

			if( !rig.m_restart.request( ) || !rig.m_restart.request_reload( ) )
				return false;

			if( rig.m_commands != reset_commands || rig.m_started.size( ) != started )
				return false;

			// a run that began meanwhile goes on until the progress is cleared: then the course starts again.
			rig.m_fullgame.start( 50 );
			const bool began = rig.m_fullgame.state( ) == timer::timer_state_t::running;
			rig.m_progress   = coop_lobby::coop_progress_t::cleared;
			rig.frames( 1 );

			if( !began || rig.m_fullgame.state( ) != timer::timer_state_t::idle || rig.m_restart.resetting( ) ||
			    rig.m_started.size( ) != started + 1 || rig.m_started.back( ) != "mp_coop_doors" )
				return false;

			// a level that ends meanwhile takes the start with it.
			rig.frames( 90 );
			rig.m_progress = coop_lobby::coop_progress_t::kept;
			rig.m_restart.request( );
			rig.m_events.dispatch( level_end_event_t{ "mp_coop_doors", 10 } );
			rig.frames( 90 );

			const bool ended = !rig.m_restart.resetting( ) && rig.m_started.size( ) == started + 1;
			rig.m_commands.resize( reset_commands.size( ) );
			rig.m_globals.resize( cleared.size( ) );

			return ended;
		}

		// a guest never resets on its own: a stock host means only the host can, a P2SR host is asked, and the guest
		// is told when it answers busy or not at all.
		bool reset_as_coop_guest( reset_rig_t& rig ) {
			rig.m_state.m_coop_role  = coop_role_t::guest;
			const std::size_t before = rig.m_started.size( );

			// a stock host.
			if( rig.m_restart.request( ) || rig.m_asked != 0 || rig.m_toasts.size( ) != 1 ||
			    rig.m_toasts[ 0 ].find( "host" ) == std::string::npos )
				return false;

			// a P2SR host is asked.
			rig.m_p2sr_host = true;

			if( !rig.m_restart.request( ) || rig.m_asked != 1 || !rig.m_restart.waiting( ) )
				return false;

			// it answers busy, and a second answer is not told again.
			rig.m_restart.host_answered( coop::restart_answer_t::busy );

			if( rig.m_restart.waiting( ) || rig.m_toasts.size( ) != 2 ||
			    rig.m_toasts[ 1 ].find( "menu" ) == std::string::npos )
				return false;

			rig.m_restart.host_answered( coop::restart_answer_t::refused );

			if( rig.m_toasts.size( ) != 2 )
				return false;

			// no answer for about a second: told once.
			rig.m_restart.request( );
			rig.frames( 120 );

			if( rig.m_restart.waiting( ) || rig.m_toasts.size( ) != 3 ||
			    rig.m_toasts[ 2 ].find( "didn't answer" ) == std::string::npos )
				return false;

			// done: nothing to say.
			rig.m_restart.request( );
			rig.m_restart.host_answered( coop::restart_answer_t::done );

			if( rig.m_restart.waiting( ) || rig.m_toasts.size( ) != 3 )
				return false;

			// and nothing was started or reset here.
			return rig.m_started.size( ) == before && rig.m_commands.size( ) == expected_reset_commands( ).size( ) &&
			       rig.m_globals.size( ) == expected_cleared_globals( ).size( ) &&
			       rig.m_fullgame.state( ) == timer::timer_state_t::idle;
		}

		// a Solo Co-op run that has gone on for 300 ticks in its splitscreen session.
		bool play_solo_run( reset_rig_t& rig ) {
			copy_text( rig.m_state.m_map, "mp_coop_doors" );
			rig.m_state.m_coop_role   = coop_role_t::host;
			rig.m_state.m_splitscreen = true;
			rig.m_state.m_tick        = 100;

			if( !rig.m_fullgame.set_category( "solo_c1", false ) )
				return false;

			// its first level starts, and the run at its resume.
			rig.m_fullgame.set_enabled( true );
			rig.frames( 1 );
			rig.m_events.dispatch( map_loaded_event_t{ "mp_coop_doors" } );
			rig.m_events.dispatch( level_start_event_t{ "mp_coop_doors", 100 } );
			rig.m_events.dispatch( coop_level_resume_event_t{ "mp_coop_doors", 100 } );

			rig.m_state.m_tick = 400;
			rig.frames( 1 );

			return rig.m_fullgame.state( ) == timer::timer_state_t::running && rig.m_fullgame.ticks( ) == 300;
		}

		// Restart ends a Solo Co-op run as a reset, back at 0, and starts its first map again. the coop runs' reset of
		// both players' progress isn't its own. in Practice only the level restarts.
		bool test_solo_reset( ) {
			const TempFolder folder{ "restart_solo" };
			reset_rig_t      rig;

			if( !rig.install( folder.path( ) ) || !play_solo_run( rig ) )
				return false;

			if( !rig.m_restart.request( ) || rig.m_fullgame.state( ) != timer::timer_state_t::idle ||
			    rig.m_fullgame.ticks( ) != 0 || rig.m_resets != 1 )
				return false;

			if( rig.m_started != std::vector< std::string >{ "mp_coop_doors" } || !rig.m_commands.empty( ) ||
			    !rig.m_globals.empty( ) || rig.m_restart.resetting( ) )
				return false;

			// in Practice.
			rig.m_mode = run_mode_t::practice;

			return play_solo_run( rig ) && rig.m_restart.request( ) &&
			       rig.m_commands == std::vector< std::string >{ "mp_restart_level" } && rig.m_started.size( ) == 1 &&
			       rig.m_resets == 1 && rig.m_fullgame.state( ) == timer::timer_state_t::running;
		}

		// an online host with a single player category restarts the level for both: the session stays, and so does the
		// host's own run.
		bool test_online_host_restart( ) {
			const TempFolder folder{ "restart_online_host" };
			reset_rig_t      rig;

			if( !rig.install( folder.path( ) ) || !rig.m_fullgame.set_category( "sp", false ) )
				return false;

			rig.m_fullgame.set_enabled( true );
			rig.m_fullgame.start( 100 );
			copy_text( rig.m_state.m_map, "mp_coop_race_2" );
			rig.m_state.m_coop_role = coop_role_t::host;

			return rig.m_restart.request( ) &&
			       rig.m_commands == std::vector< std::string >{ "mp_restart_level" } && rig.m_started.empty( ) &&
			       rig.m_loaded.empty( ) && rig.m_resets == 0 &&
			       rig.m_fullgame.state( ) == timer::timer_state_t::running;
		}

		// Reload level leaves a single player run as it is and says on the screen where it works.
		bool reload_refuses( reset_rig_t& rig ) {
			if( !rig.m_fullgame.set_category( "sp", false ) )
				return false;

			rig.m_fullgame.set_enabled( true );
			rig.m_fullgame.start( 100 );
			copy_text( rig.m_state.m_map, "sp_a1_intro3" );

			if( rig.m_restart.request_reload( ) || rig.m_fullgame.state( ) != timer::timer_state_t::running )
				return false;

			return rig.m_commands.empty( ) && rig.m_started.empty( ) && rig.m_loaded.empty( ) && rig.m_toasts.size( ) == 1 &&
			       rig.m_toasts[ 0 ] == "Reload level works in challenge mode, workshop maps, Practice and coop. Restart "
			                            "starts your run again.";
		}

		// the same level again, 50 ticks after the key and with its resume at tick 20.
		void level_restarts( reset_rig_t& rig ) {
			rig.m_events.dispatch( level_end_event_t{ "mp_coop_doors", 450 } );

			rig.m_events.dispatch( map_loaded_event_t{ "mp_coop_doors" } );
			rig.m_events.dispatch( level_start_event_t{ "mp_coop_doors", 10 } );
			rig.m_events.dispatch( coop_level_resume_event_t{ "mp_coop_doors", 20 } );

			rig.m_state.m_tick = 120;
			rig.frames( 1 );
		}

		// in a coop run it restarts only the level: the run, its splits and its id stay, and its time goes on.
		bool reload_keeps_coop_run( reset_rig_t& rig ) {
			// its levels count from their resume, as in the game.
			rig.m_events.set_available( event_t::coop_level_resume, true );
			rig.m_events.set_available( event_t::coop_level_transition, true );

			if( !play_solo_run( rig ) )
				return false;

			// the single player run before it ended.
			rig.m_resets = 0;

			const fullgame::Timer& timer  = rig.m_fullgame;
			const run_id_t         id     = timer.run_id( );
			const std::size_t      splits = timer.split_count( );

			if( !rig.m_restart.request_reload( ) || rig.m_commands != std::vector< std::string >{ "mp_restart_level" } )
				return false;

			level_restarts( rig );

			return timer.state( ) == timer::timer_state_t::running && timer.run_id( ) == id && timer.split_count( ) == splits &&
			       timer.ticks( ) == 350 + 100 && rig.m_resets == 0 && rig.m_started.empty( ) && rig.m_globals.empty( ) &&
			       !rig.m_restart.resetting( );
		}

		// the guest's key sends the same command, and never asks the host's client to start the run again. it needs no
		// run here, as a guest of a host without the client has none.
		bool reload_as_guest( reset_rig_t& rig ) {
			rig.m_state.m_splitscreen = false;
			rig.m_state.m_coop_role   = coop_role_t::guest;
			rig.m_p2sr_host           = true;
			rig.m_fullgame.reset_run( );
			rig.m_commands.clear( );

			const bool sent = rig.m_restart.request_reload( ) && rig.m_restart.waiting( );

			// the level ends: it showed.
			rig.m_events.dispatch( level_end_event_t{ "mp_coop_doors", 150 } );

			rig.m_state.m_coop_role   = coop_role_t::host;
			rig.m_state.m_splitscreen = true;

			return sent && !rig.m_restart.waiting( ) && rig.m_asked == 0 &&
			       rig.m_commands == std::vector< std::string >{ "mp_restart_level" };
		}

		// in a workshop map both restart the level, and a run that waits meanwhile stays.
		bool workshop_map_restarts( reset_rig_t& rig ) {
			copy_text( rig.m_state.m_map, "workshop/1789036384593120/1737396944" );
			rig.m_state.m_coop_role   = coop_role_t::none;
			rig.m_state.m_splitscreen = false;
			const bool restarted      = rig.m_restart.request( ) && rig.m_restart.request_reload( );

			return restarted && rig.m_commands == std::vector< std::string >{ "restart_level", "restart_level" } &&
			       rig.m_fullgame.state( ) == timer::timer_state_t::running && rig.m_resets == 0 &&
			       rig.m_started.empty( ) && rig.m_loaded.empty( ) && rig.m_toasts.empty( );
		}

		bool test_restart_workshop_map( ) {
			const TempFolder folder{ "restart_workshop" };
			reset_rig_t      rig;

			return rig.install( folder.path( ) ) && play_solo_run( rig ) && workshop_map_restarts( rig );
		}

		// in a coop run, in challenge mode and in Practice Reload level restarts the level, and says nothing.
		bool test_reload_level( ) {
			const TempFolder folder{ "restart_reload" };
			reset_rig_t      rig;

			if( !rig.install( folder.path( ) ) || !reload_refuses( rig ) || !reload_keeps_coop_run( rig ) ||
			    !reload_as_guest( rig ) )
				return false;

			rig.m_commands.clear( );

			// in Practice.
			rig.m_mode = run_mode_t::practice;

			if( !rig.m_restart.request_reload( ) || rig.m_commands.size( ) != 1 )
				return false;

			// in a challenge mode chamber.
			rig.m_mode                   = run_mode_t::run;
			rig.m_state.m_challenge_mode = true;

			return rig.m_restart.request_reload( ) &&
			       rig.m_commands == std::vector< std::string >{ "mp_restart_level", "mp_restart_level" } &&
			       rig.m_toasts.size( ) == 1 && rig.m_started.empty( );
		}

		// a timeout with completed maps must not start the course. an unreadable game gets a warning.
		bool test_restart_progress_timeout( ) {
			const TempFolder folder{ "restart_progress_timeout" };
			reset_rig_t      rig;
			if( !rig.install( folder.path( ) ) )
				return false;

			copy_text( rig.m_state.m_map, "mp_coop_doors" );
			rig.m_state.m_coop_role = coop_role_t::host;
			rig.m_fullgame.set_category( "coop_c1", false );
			rig.m_fullgame.set_enabled( true );
			if( !rig.m_restart.request( ) )
				return false;

			rig.frames( 90 );
			if( rig.m_restart.resetting( ) || !rig.m_started.empty( ) || rig.m_toasts.size( ) != 1 ||
			    rig.m_toasts.back( ).find( "completed maps" ) == std::string::npos )
				return false;

			rig.m_progress = coop_lobby::coop_progress_t::unknown;
			if( !rig.m_restart.request( ) )
				return false;

			rig.frames( 90 );
			return !rig.m_restart.resetting( ) && rig.m_started.size( ) == 1 && rig.m_toasts.size( ) == 2 &&
			       rig.m_toasts.back( ).find( "confirm" ) != std::string::npos;
		}

		// out of challenge mode the key ends the fullgame run and starts the category again.
		bool test_fullgame_reset( ) {
			const TempFolder folder{ "restart_fullgame" };
			reset_rig_t      rig;

			if( !rig.install( folder.path( ) ) )
				return false;

			// each step goes on from the one before.
			return reset_ends_chapter_run( rig ) && reset_loads_vault_save( rig ) && reset_as_coop_host( rig ) &&
			       reset_as_coop_guest( rig );
		}

		// the level a coop host's Restart starts, or any other.
		std::string progress_at_load( reset_rig_t& rig ) {
			rig.m_events.dispatch( level_end_event_t{ "mp_coop_doors", 10 } );
			rig.m_events.dispatch( map_loaded_event_t{ "mp_coop_doors" } );

			return states_of( rig.m_restart )[ "coop_run_reset" ];
		}

		// a coop host in a first map that just loaded for both, with a partner on the client.
		bool load_first_map( reset_rig_t& rig, const char* folder, const char* category, const char* map ) {
			if( !rig.install( folder ) || !rig.m_fullgame.set_category( category, false ) )
				return false;

			rig.m_fullgame.set_enabled( true );
			copy_text( rig.m_state.m_map, map );
			rig.m_state.m_coop_role = coop_role_t::host;
			rig.m_partner           = coop_partner_t::p2sr;
			rig.m_partner_id        = atlas;
			rig.m_progress          = coop_lobby::coop_progress_t::cleared;

			// the server has their player.
			rig.m_state.m_partner.m_known = true;

			return true;
		}

		// both games confirm their reset before the run begins: it begins in the level that is loaded, whose demo has the
		// reset, and the next level's has none.
		bool run_starts_in_loaded_level( ) {
			const TempFolder folder{ "restart_one_load" };
			reset_rig_t      rig;

			if( !load_first_map( rig, folder.path( ), "coop_amc", "mp_coop_start" ) || !rig.m_restart.reset_before_start( ) )
				return false;

			// the game's commands go out at once, and nothing counts before the partner's answer.
			rig.frames( 30 );
			const bool waits = rig.m_commands == expected_reset_commands( ) && rig.m_globals == expected_cleared_globals( ) &&
			                   rig.m_restart.resetting( );

			rig.m_answers = true;
			rig.frames( 1 );
			const bool confirmed = !rig.m_restart.resetting( ) && rig.m_started.empty( ) && rig.m_toasts.empty( ) &&
			                       states_of( rig.m_restart )[ "coop_run_reset" ] == "off own=reset partner=answered";

			// the level's start input.
			rig.m_fullgame.start( 130 );
			rig.frames( 800 );
			const bool runs = rig.m_fullgame.state( ) == timer::timer_state_t::running && rig.m_started.empty( );

			return waits && confirmed && runs && progress_at_load( rig ) == "off own=none partner=none";
		}

		// the partner is still on the way into the level: the server would reset only the host, so it waits for them.
		bool test_reset_waits_for_partner( ) {
			const TempFolder folder{ "restart_partner_loads" };
			reset_rig_t      rig;
			if( !load_first_map( rig, folder.path( ), "coop_amc", "mp_coop_race_2" ) )
				return false;

			rig.m_answers                 = true;
			rig.m_state.m_partner.m_known = false;
			if( !rig.m_restart.request( ) )
				return false;

			// however long they load.
			rig.frames( 3000 );
			const bool waits = rig.m_commands.empty( ) && rig.m_started.empty( ) && rig.m_restart.resetting( ) &&
			                   rig.m_toasts.size( ) == 1;

			rig.m_state.m_partner.m_known = true;
			rig.frames( 20 );
			const bool started = rig.m_commands == expected_reset_commands( ) && !rig.m_restart.resetting( ) &&
			                     rig.m_started == std::vector< std::string >{ "mp_coop_start" } && rig.m_toasts.size( ) == 1;

			// a level that ends meanwhile takes the restart with it, and nobody in the session is nobody to wait for.
			rig.m_state.m_partner.m_known = false;
			rig.m_restart.request( );
			rig.m_events.dispatch( level_end_event_t{ "mp_coop_race_2", 10 } );
			const bool ended = !rig.m_restart.resetting( );

			rig.m_commands.clear( );
			rig.m_partner_id = no_partner;
			rig.frames( 90 );
			rig.m_restart.request( );

			return waits && started && ended && rig.m_commands == expected_reset_commands( );
		}

		// the run began before the partner's answer, or the answer never comes: the map loads again.
		bool late_answer_loads_again( bool answers ) {
			const TempFolder folder{ "restart_late_answer" };
			reset_rig_t      rig;

			if( !load_first_map( rig, folder.path( ), "coop_amc", "mp_coop_start" ) || !rig.m_restart.reset_before_start( ) )
				return false;

			rig.frames( 60 );
			rig.m_fullgame.start( 130 );
			rig.m_answers = answers;
			rig.frames( 800 );

			return rig.m_fullgame.state( ) == timer::timer_state_t::idle && rig.m_resets == 1 &&
			       rig.m_started == std::vector< std::string >{ "mp_coop_start" } && rig.m_toasts.empty( ) == answers;
		}

		// a stock partner can't confirm anything, and a silent one doesn't.
		bool unconfirmed_loads_again( coop_partner_t partner ) {
			const TempFolder folder{ "restart_unconfirmed" };
			reset_rig_t      rig;

			if( !load_first_map( rig, folder.path( ), "coop_amc", "mp_coop_start" ) )
				return false;

			rig.m_partner = partner;
			rig.m_restart.reset_before_start( );
			rig.frames( 800 );

			return rig.m_started.size( ) == 1 && rig.m_toasts.size( ) == 1;
		}

		// a course's run begins as its level resumes, and one under way is past its start: both need the map again, however
		// quick the answer is.
		bool begun_run_loads_again( const char* category, const char* map, bool under_way ) {
			const TempFolder folder{ "restart_begun" };
			reset_rig_t      rig;

			if( !load_first_map( rig, folder.path( ), category, map ) )
				return false;

			if( under_way )
				rig.m_fullgame.start( 130 );

			rig.m_answers = true;
			rig.m_restart.reset_before_start( );
			rig.frames( 20 );

			return rig.m_started == std::vector< std::string >{ map };
		}

		bool test_reset_before_start( ) {
			return run_starts_in_loaded_level( ) && late_answer_loads_again( true ) && late_answer_loads_again( false ) &&
			       unconfirmed_loads_again( coop_partner_t::stock ) && unconfirmed_loads_again( coop_partner_t::p2sr ) &&
			       begun_run_loads_again( "coop_c1", "mp_coop_doors", false ) &&
			       begun_run_loads_again( "coop_amc", "mp_coop_start", true );
		}

		// what a demo that opens on the course the reset started has of the dialogue.
		std::string dialogue_after_restart( reset_rig_t& rig, const char* refused ) {
			rig.m_state.m_coop_role = coop_role_t::host;
			rig.m_progress          = coop_lobby::coop_progress_t::cleared;
			rig.m_refused_global    = refused;
			rig.m_restart.request( );
			rig.frames( 90 );

			rig.m_events.dispatch( level_end_event_t{ "mp_coop_doors", 10 } );
			rig.m_events.dispatch( map_loaded_event_t{ "mp_coop_doors" } );

			return states_of( rig.m_restart )[ "coop_run_dialogue_reset" ];
		}

		// Restart's own reset has each flag's outcome in the course's first demo, and in no other.
		bool test_dialogue_after_restart( ) {
			const TempFolder folder{ "restart_dialogue" };
			reset_rig_t      rig;

			if( !rig.install( folder.path( ) ) )
				return false;

			copy_text( rig.m_state.m_map, "mp_coop_doors" );
			rig.m_state.m_coop_role = coop_role_t::host;
			rig.m_fullgame.set_category( "coop_c1", false );

			const std::string partial = dialogue_after_restart( rig, "glados_spoken_flags1" );
			const bool        failed  = partial == "kept glados_spoken_flags0=cleared glados_spoken_flags1=failed "
			                                       "glados_spoken_flags2=cleared glados_spoken_flags3=cleared "
			                                       "have_seen_dlc_tubes_reveal=cleared";

			// a later reset has its own.
			const bool all = dialogue_after_restart( rig, "" ).rfind( "reset glados_spoken_flags0=cleared ", 0 ) == 0;

			// a guest's demo says nothing of its host's server, and the next level had no reset.
			rig.m_state.m_coop_role = coop_role_t::guest;
			const bool guest        = states_of( rig.m_restart )[ "coop_run_dialogue_reset" ] == "unknown";

			rig.m_state.m_coop_role = coop_role_t::host;
			rig.m_events.dispatch( map_loaded_event_t{ "mp_coop_race_2" } );
			const bool later = states_of( rig.m_restart )[ "coop_run_dialogue_reset" ].rfind( "none ", 0 ) == 0;

			if( !failed )
				std::printf( "\n  %s\n", partial.c_str( ) );

			return failed && all && guest && later;
		}

		// Restart with this partner, long enough for a silent one.
		void restart_with( reset_rig_t& rig, coop_partner_t partner, std::uint64_t id, bool answers ) {
			rig.m_partner    = partner;
			rig.m_partner_id = id;
			rig.m_answers    = answers;

			rig.m_state.m_partner.m_known = partner != coop_partner_t::splitscreen;
			rig.m_restart.request( );
			rig.frames( 800 );
		}

		// the course's first demo says how Restart's reset showed on both sides. a later level, one with somebody else
		// and one after a reset that was cut short have no confirmation.
		bool test_progress_after_restart( ) {
			const TempFolder folder{ "restart_progress" };
			reset_rig_t      rig;

			if( !rig.install( folder.path( ) ) )
				return false;

			copy_text( rig.m_state.m_map, "mp_coop_doors" );
			rig.m_state.m_coop_role = coop_role_t::host;
			rig.m_progress          = coop_lobby::coop_progress_t::cleared;
			rig.m_fullgame.set_category( "coop_c1", false );

			// on one computer.
			restart_with( rig, coop_partner_t::splitscreen, no_partner, false );
			const std::string together = progress_at_load( rig );

			// a partner whose client answers, and the level after it.
			restart_with( rig, coop_partner_t::p2sr, atlas, true );
			const std::string answered = progress_at_load( rig );
			const std::string later    = progress_at_load( rig );

			// one that stays silent.
			restart_with( rig, coop_partner_t::p2sr, atlas, false );
			const std::string silent = progress_at_load( rig );

			// somebody else in the level, and somebody the session doesn't identify.
			restart_with( rig, coop_partner_t::p2sr, atlas, true );
			rig.m_partner_id        = p_body;
			const std::string other = progress_at_load( rig );

			restart_with( rig, coop_partner_t::p2sr, unknown_partner, true );
			const std::string untold = progress_at_load( rig );

			// there is no session to ask.
			restart_with( rig, coop_partner_t::p2sr, no_partner, true );
			const std::string no_session = progress_at_load( rig );

			// the level ends before anything showed.
			rig.m_partner_id = atlas;
			rig.m_restart.request( );
			const std::string cut_short = progress_at_load( rig );

			const bool told = together == "off own=reset partner=same_game" && answered == "off own=reset partner=answered" &&
			                  silent == "off own=reset partner=no_answer";

			const bool dropped = later == "off own=none partner=none" && other == "off own=reset partner=none" &&
			                     untold == "off own=reset partner=unknown" && no_session == untold &&
			                     cut_short == "off own=unconfirmed partner=unknown";

			if( !told || !dropped )
				std::printf( "\n  %s\n  %s\n  %s\n  %s\n  %s\n  %s\n  %s\n", together.c_str( ), answered.c_str( ),
				             silent.c_str( ), later.c_str( ), other.c_str( ), untold.c_str( ), cut_short.c_str( ) );

			return told && dropped;
		}

		game_restart::resume_t full_resume( ) {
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

			return written;
		}

		bool same_vector( const vector_t& a, const vector_t& b ) {
			return a.m_x == b.m_x && a.m_y == b.m_y && a.m_z == b.m_z;
		}

		bool same_players( const game_restart::resume_t& read, const game_restart::resume_t& written ) {
			if( read.m_player_count != 2 )
				return false;

			for( std::size_t index = 0; index < 2; ++index ) {
				const game_restart::player_t& a = read.m_players[ index ];
				const game_restart::player_t& b = written.m_players[ index ];

				if( !same_vector( a.m_position, b.m_position ) || !same_vector( a.m_angles, b.m_angles ) ||
				    !same_vector( a.m_velocity, b.m_velocity ) )
					return false;
			}

			return true;
		}

		// the resume file says the same after a round trip, is used once, and a stale one is ignored.
		bool test_resume_file( ) {
			const TempFolder             temp{ "game_restart" };
			const game_restart::resume_t written = full_resume( );

			// written and taken back.
			game_restart::resume_t read{ };

			if( !game_restart::put( temp.path( ), written ) || !game_restart::take( temp.path( ), 1010, read ) )
				return false;

			const bool same = read.m_instant && read.m_mode == run_mode_t::practice && read.m_map == written.m_map &&
			                  read.m_challenge && read.m_screen == written.m_screen &&
			                  read.m_chamber == written.m_chamber && read.m_coop == game_restart::coop_t::splitscreen &&
			                  read.m_test_script == written.m_test_script && read.m_written == 1000;

			if( !same || !same_players( read, written ) )
				return false;

			// used once: the file is gone.
			const std::string file = std::string{ temp.path( ) } + "/" + game_restart::file_name;

			if( std::filesystem::exists( std::filesystem::u8path( file ) ) ||
			    game_restart::take( temp.path( ), 1010, read ) )
				return false;

			// one from a restart that never started is ignored, and goes too.
			if( !game_restart::put( temp.path( ), written ) ||
			    game_restart::take( temp.path( ), 1000 + game_restart::max_age_seconds + 1, read ) ||
			    game_restart::take( temp.path( ), 1010, read ) )
				return false;

			// junk is refused.
			game_restart::resume_t junk{ };

			return !game_restart::parse( "{}", junk ) && !game_restart::parse( "not json", junk );
		}

		// a restart lands on the map (in Practice at the players' spots), a menu screen, or the main menu with a
		// note for online coop, which one game can't resume.
		bool test_resume_plan( ) {
			game_restart::resume_t at{ };

			// nothing to go back to: the main menu.
			if( game_restart::plan( at ).m_action != game_restart::action_t::main_menu ||
			    game_restart::plan( at ).m_note )
				return false;

			// a known screen opens; an unknown one is the main menu.
			at.m_screen = "challenge_mode";

			if( game_restart::plan( at ).m_action != game_restart::action_t::open_screen )
				return false;

			at.m_screen = "hud_editor";

			if( game_restart::plan( at ).m_action != game_restart::action_t::main_menu )
				return false;

			// a map wins over the screen.
			at.m_map = "sp_a1_intro3";

			if( game_restart::plan( at ).m_action != game_restart::action_t::start_map ||
			    game_restart::plan( at ).m_note || game_restart::plan( at ).m_place )
				return false;

			// runs start the map from its start; Practice goes back to the spot.
			at.m_player_count = 1;

			if( game_restart::plan( at ).m_place )
				return false;

			at.m_mode = run_mode_t::practice;

			if( !game_restart::plan( at ).m_place )
				return false;

			// online coop: the main menu, with a note.
			at.m_coop = game_restart::coop_t::online;

			if( game_restart::plan( at ).m_action != game_restart::action_t::main_menu ||
			    !game_restart::plan( at ).m_note )
				return false;

			// split screen starts the map and places both.
			at.m_coop         = game_restart::coop_t::splitscreen;
			at.m_player_count = 2;

			if( game_restart::plan( at ).m_action != game_restart::action_t::start_map ||
			    !game_restart::plan( at ).m_place || game_restart::plan( at ).m_note )
				return false;

			// without a map it says why.
			at.m_map.clear( );

			return game_restart::plan( at ).m_action == game_restart::action_t::main_menu &&
			       game_restart::plan( at ).m_note &&
			       std::strstr( game_restart::plan( at ).m_note, "Split screen" ) != nullptr;
		}

		// what the launch dialog answers, and how often it was shown.
		int                    asked;
		game_restart::answer_t answer;

		game_restart::answer_t ask_player( ) {
			++asked;

			return answer;
		}

		game_restart::launch_choice_t choose( const std::string& folder, bool test_mode, const char* test_answer,
		                                      game_restart::answer_t given ) {
			answer = given;

			return game_restart::choose_at_boot( folder, test_mode, test_answer, ask_player );
		}

		// an old config file's instant_savestates line goes at the next save, while a mod's line stays.
		bool old_setting_dropped( const char* folder_path ) {
			const std::string folder = folder_path;

			if( !write_file( folder + "/" + config_file_name,
			                 "version = 2\ninstant_savestates = 1\nmod.speedometer.size = 2\n" ) )
				return false;

			{
				Config config;

				if( !config.load( folder_path ) || config.find( "instant_savestates" ) != invalid_setting ||
				    !config.save( ) )
					return false;
			}

			std::string text;

			return read_file( folder + "/" + settings_file_name, text ) &&
			       text.find( "instant_savestates" ) == std::string::npos &&
			       text.find( "mod.speedometer.size = 2" ) != std::string::npos;
		}

		// after a game without them there is no question; after one with them the player's answer counts for that
		// start only.
		bool asks_after_instant_game( const std::string& folder ) {
			// without them.
			asked                                     = 0;
			const game_restart::launch_choice_t quiet = choose( folder, false, "", game_restart::answer_t::with );

			if( quiet.m_instant || quiet.m_asked || asked != 0 || game_restart::ran_with_instant( folder ) )
				return false;

			// with them.
			if( !game_restart::mark_instant( folder, true ) || !game_restart::ran_with_instant( folder ) )
				return false;

			const game_restart::launch_choice_t with    = choose( folder, false, "", game_restart::answer_t::with );
			const game_restart::launch_choice_t without = choose( folder, false, "", game_restart::answer_t::without );
			const game_restart::launch_choice_t none    = choose( folder, false, "", game_restart::answer_t::unavailable );

			return with.m_instant && with.m_asked && !without.m_instant && without.m_asked && !none.m_instant &&
			       none.m_asked && asked == 3 && game_restart::ran_with_instant( folder );
		}

		// a test run's answer stands in for the dialog, and only in a test run.
		bool test_answer_stands_in( const std::string& folder ) {
			asked = 0;

			const game_restart::launch_choice_t test  = choose( folder, true, "with", game_restart::answer_t::without );
			const game_restart::launch_choice_t plain = choose( folder, false, "with",
			                                                    game_restart::answer_t::without );

			return test.m_instant && asked == 1 && !plain.m_instant &&
			       game_restart::parse_answer( "" ) == game_restart::answer_t::unavailable &&
			       std::strstr( game_restart::question_without, "Start for runs" ) == game_restart::question_without;
		}

		// a restart's resume file decides, so a restart never asks.
		bool restart_never_asks( const std::string& folder ) {
			asked = 0;
			game_restart::resume_t into{ };
			into.m_instant = true;
			into.m_written = 1000;

			// with a resume file waiting.
			if( !game_restart::put( folder, into ) ||
			    choose( folder, false, "", game_restart::answer_t::with ).m_asked || asked != 0 )
				return false;

			// and once it is taken and the game ran without them.
			return game_restart::take( folder, 1010, into ) && game_restart::mark_instant( folder, false ) &&
			       !game_restart::ran_with_instant( folder ) &&
			       !choose( folder, false, "", game_restart::answer_t::with ).m_asked && asked == 0;
		}

		// instant savestates last one game: no setting, and the next start asks only after a game with them.
		bool test_instant_launch( ) {
			const TempFolder  temp{ "instant_launch" };
			const std::string folder = temp.path( );

			return old_setting_dropped( temp.path( ) ) && asks_after_instant_game( folder ) &&
			       test_answer_stands_in( folder ) && restart_never_asks( folder );
		}

		constexpr test_t tests[]{
		    { "restart behind pace", test_behind_pace },
		    { "restart resume file", test_resume_file },
		    { "restart resume plan", test_resume_plan },
		    { "restart instant savestates per launch", test_instant_launch },
		    { "restart requests", test_restart },
		    { "restart reset plans", test_reset_plans },
		    { "restart plans that reset a run", test_resets_run },
		    { "restart fullgame reset", test_fullgame_reset },
		    { "restart dialogue reset in demos", test_dialogue_after_restart },
		    { "restart progress reset in demos", test_progress_after_restart },
		    { "restart progress timeout", test_restart_progress_timeout },
		    { "restart before the run began", test_reset_before_start },
		    { "restart while the partner loads", test_reset_waits_for_partner },
		    { "restart Solo Co-op run", test_solo_reset },
		    { "restart level as an online host", test_online_host_restart },
		    { "restart Reload level", test_reload_level },
		    { "restart workshop map", test_restart_workshop_map },
		};
	}

	// restart tests go here, in this file only.
	const add_tests_t add{ tests };
}
