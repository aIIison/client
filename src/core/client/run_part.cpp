#include "run_part.h"

#include "console.h"
#include "coop_part.h"
#include "demos_part.h"
#include "events.h"
#include "feature_table.h"
#include "game_part.h"
#include "game_state.h"
#include "hud_part.h"
#include "loading_part.h"
#include "menus_part.h"
#include "mods_part.h"
#include "part_callbacks.h"
#include "tools_part.h"
#include "ui.h"
#include "update_check/semver.h"
#include "update_check/update_check.h"
#include "version.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <string>
#include <system_error>

namespace p2sr {

	namespace {
		// what keeps an attempt or a run from counting: run mode's badge,
		// which remembers the game's settings for the run going on. without
		// run mode nothing vouches for it.
		std::uint32_t not_legal( void* context ) {
			const run_mode::RunMode& run_mode = static_cast< Client* >( context )->run( ).m_run_mode;
			return run_mode.installed( ) ? run_mode::counting_reasons( run_mode.badge( ).m_reasons )
			                             : 1u << static_cast< std::uint32_t >( run_mode::reason_t::game_unknown );
		}

		// the leaderboard guard asks: whether the game may upload this finish.
		bool may_upload( void* context, const char*& why ) {
			return cm::may_upload( static_cast< const Client* >( context )->run( ).upload_check( ), why );
		}

		void guard_failed( void* context, const char* why ) {
			static_cast< Client* >( context )->require( false,
			                                            ( std::string{ "leaderboard guard: " } + why ).c_str( ) );
		}

		// a fullgame reset's start from a run save in the client folder's
		// saves/; false when the save isn't there.
		bool load_run_save( void* context, const char* save ) {
			std::error_code error;
			if( !std::filesystem::is_regular_file(
			        std::filesystem::u8path( Client::run_saves_folder( ) ) / ( std::string{ save } + ".sav" ), error ) )
				return false;

			char command[ 96 ];
			return fullgame::load_line( save, command, sizeof( command ) ) &&
			       static_cast< Client* >( context )->run_command( command );
		}

		// a fullgame reset's start at a map: out of challenge mode, and a coop partner stays.
		bool start_run_map( void* context, const char* map ) {
			return static_cast< Client* >( context )->run( ).start_map( map, false );
		}

		// the boards' answer about a run's demo, as the ghost knows it.
		ghost::demo_state_t ghost_demo( void* context, const char* map, timer::comparison_t comparison, robot_t robot,
		                                char* path, std::size_t size ) {
			switch(
			    static_cast< Client* >( context )->menus( ).m_boards.run_demo( map, comparison, robot, path, size ) ) {
			case boards::run_status_t::ready:
				return ghost::demo_state_t::ready;
			case boards::run_status_t::downloading:
				return ghost::demo_state_t::downloading;
			case boards::run_status_t::no_demo:
				return ghost::demo_state_t::no_demo;
			case boards::run_status_t::unknown:
				return ghost::demo_state_t::unknown;
			default:
				return ghost::demo_state_t::failed;
			}
		}

		void on_map_loaded( void* context, const map_loaded_event_t& event ) {
			static_cast< Client* >( context )->run( ).map_loaded( event.m_map );
		}

		void on_level_start( void* context, const level_start_event_t& event ) {
			static_cast< Client* >( context )->run( ).level_started( event.m_map );
		}

		// a chapter run's setups go to the server's player through the bridge.
		bool give_chapter_setup( void* context, const fullgame::chapter_setup_t& setup, const char*& why ) {
			return static_cast< Client* >( context )->game( ).m_engine.give_chapter_setup( setup.m_betsrighter,
			                                                                               setup.m_fly, why );
		}

		// the badge changed: every place that shows it gets the new one.
		void show_badge( void* context, const run_mode::badge_t& badge ) {
			auto& client = *static_cast< Client* >( context );
			client.hud( ).m_hud.set_badge( badge.m_text, badge.m_level );
			client.menus( ).m_menu.set_badge( badge );
			client.menus( ).m_cm.set_badge( badge );
			client.menus( ).m_fullgame_menu.set_badge( badge );
			client.menus( ).m_practice.set_badge( badge );
			client.demos( ).m_demos_screen.set_badge( badge );
			client.menus( ).m_pause.set_badge( badge );
			client.loading( ).m_loading.set_badge( badge );
			client.menus( ).m_preflight.refresh( );
		}

		// a development command left on from practice, which marks the run.
		bool development_on( void* context ) {
			const auto& client = *static_cast< const Client* >( context );
			return client.game( ).m_engine.development_on( ) || client.game( ).m_fixes.coop_spawn( ).test( );
		}

		// Run mode refuses development commands and says so in the console.
		bool allow_development( void* context, const char* command ) {
			return static_cast< Client* >( context )->run( ).m_run_mode.allow_development( command, &console_print_line,
			                                                                               nullptr );
		}
	}

	void RunPart::install_attempts( ) {
		// this session's attempt stats count the timer's attempts as it ends them.
		m_client->require( m_attempts.install( { &m_client->events( ), &m_timer } ),
		                   "session attempt stats unavailable: no room for their event listeners" );

		// the challenge mode timer follows the bridge's cm_timer events and
		// records each attempt with its splits in the store. its splits
		// compare against what timer_compare picks; a board run (the WR or
		// the run chosen on the Board tab) comes from what the boards
		// (installed later) know when an attempt starts, and again whenever
		// its splits or path arrive.
		timer::timer_sources_t timer_sources{ &m_client->events( ), &m_client->store( ), nullptr };
		timer_sources.m_config    = &m_client->config( );
		timer_sources.m_triggers  = &m_client->tools( ).m_triggers;
		timer_sources.m_board_run = member_callback< &Client::menus, &MenusPart::m_boards, &boards::Boards::board_run >;
		timer_sources.m_view_board_run =
		    member_callback< &Client::menus, &MenusPart::m_boards, &boards::Boards::view_run >;
		timer_sources.m_board_revision =
		    member_callback< &Client::menus, &MenusPart::m_boards, &boards::Boards::runs_revision >;

		// an attempt counts only while run mode's badge is legal.
		timer_sources.m_not_legal = &not_legal;
		timer_sources.m_context   = m_client;

		m_client->require( feature_t::cm_timer, m_timer.install( timer_sources ),
		                   "cm_timer couldn't start: no room for its event listeners" );
	}

	void RunPart::install_guard( ) {
		// the game's own leaderboard upload runs only for a finish that
		// counts, and never in test mode. not a row: it can't be
		// switched off. found out on the game thread: when the upload can't
		// be guarded, p2sr_status and the run-finished panel say so.
		LeaderboardGuard::sources_t guard_sources{ };
		guard_sources.m_events  = &m_client->events( );
		guard_sources.m_context = m_client;
		guard_sources.m_allowed = &may_upload;
		guard_sources.m_failed  = &guard_failed;

		// on an OS without its signature it stays off,
		// which p2sr_status and the panel already say.
		if( LeaderboardGuard::supported( ) )
			m_leaderboard_guard.install( guard_sources );
	}

	void RunPart::install_restart( ) {
		// p2sr_restart always works (a game bind runs it); the row
		// switches auto-restart.
		// it listens after the timer, so the timer has loaded the PB at a start.
		restart::restart_sources_t restart_sources{ };
		restart_sources.m_events      = &m_client->events( );
		restart_sources.m_config      = &m_client->config( );
		restart_sources.m_timer       = &m_timer;
		restart_sources.m_state       = &m_client->game_state( );
		restart_sources.m_run         = member_callback< &Client::run_command >;
		restart_sources.m_run_context = m_client;
		restart_sources.m_print       = &console_print_line;

		// out of challenge mode it resets the fullgame run and starts the
		// category as the Fullgame screen's Play does, in the mode the player is in.
		restart_sources.m_fullgame        = &m_fullgame;
		restart_sources.m_reset.m_load    = &load_run_save;
		restart_sources.m_reset.m_start   = &start_run_map;
		restart_sources.m_reset.m_context = m_client;

		// a coop run's progress reset, as the coop lobby's.
		restart_sources.m_reset.m_coop = {
		    member_callback< &Client::run_command >,
		    member_callback< &Client::game, &GamePart::m_engine, &EngineBridge::set_server_global >, m_client };

		// and what says that it arrived, before the course starts.
		restart_sources.m_reset.m_coop_wait = {
		    &CoopPart::coop_progress, member_callback< &Client::coop, &CoopPart::m_coop_link, &coop::Link::send_reset >,
		    member_callback< &Client::coop, &CoopPart::m_coop_link, &coop::Link::reset_confirmed >, m_client };
		restart_sources.m_reset.m_partner =
		    member_callback< &Client::game, &GamePart::m_engine, &EngineBridge::coop_partner >;

		restart_sources.m_mode         = member_callback< &Client::mode >;
		restart_sources.m_mode_context = m_client;

		// a coop guest's run reset is asked of the host's client.
		restart_sources.m_ask_host =
		    member_callback< &Client::coop, &CoopPart::m_coop_link, &coop::Link::request_restart >;
		restart_sources.m_ask_context   = m_client;
		restart_sources.m_toast         = &show_toast< toast_t::info >;
		restart_sources.m_toast_context = m_client;

		m_client->require( feature_t::auto_restart, m_restart.install( restart_sources ),
		                   "restart unavailable: its settings or listeners couldn't be added" );
	}

	void RunPart::install_ghost( ) {
		// the ghost listens after the timer, so the timer has judged the
		// attempt when the ghost sees it end. it draws into the world while an
		// attempt races it: the run the splits compare against, from the
		// boards' demo of it unless it is the local PB (the boards
		// install later, before any frame).
		const bool timer_ready = m_client->feature_available( feature_t::cm_timer );

		ghost::ghost_sources_t ghost_sources{
		    &m_client->events( ), &m_timer, m_client->user_data( ).c_str( ),
		    m_client->game( ).m_screen_lines ? &m_client->game( ).m_engine.world_draw( ) : nullptr };
		ghost_sources.m_run_demo = &ghost_demo;
		ghost_sources.m_board_revision =
		    member_callback< &Client::menus, &MenusPart::m_boards, &boards::Boards::runs_revision >;
		ghost_sources.m_robot = member_callback< &Client::game, &GamePart::m_engine, &EngineBridge::robot >;
		ghost_sources.m_model = member_callback< &Client::game, &GamePart::m_engine, &EngineBridge::show_ghost_model >;
		ghost_sources.m_context = m_client;

		m_client->require( feature_t::pb_ghost, timer_ready && m_ghost.install( ghost_sources ),
		                   timer_ready
		                       ? "pb_ghost couldn't start: no memory for its buffers or no room for its listeners"
		                       : "pb_ghost unavailable: it needs the CM timer, which couldn't start" );
	}

	void RunPart::follow_maps( ) {
		m_client->require( m_client->events( ).add_listener< map_loaded_event_t >( &on_map_loaded, m_client ),
		                   "map loads go unheard: no trigger set loads" );
	}

	void RunPart::follow_levels( ) {
		m_client->require(
		    m_client->events( ).add_listener< level_start_event_t >( &on_level_start, m_client ),
		    "level starts go unheard: the main menu's Continue loads its chamber outside challenge mode" );
	}

	void RunPart::install_fullgame( ) {
		// the fullgame timer is the autosplitter row: its category's rules
		// start and end a run across maps, and it splits on map changes.
		// load_removal is how it counts the time between maps.
		fullgame::fullgame_sources_t fullgame_sources{ &m_client->events( ), &m_client->store( ), &m_client->config( ),
		                                               nullptr };
		fullgame_sources.m_give_setup   = &give_chapter_setup;
		fullgame_sources.m_give_context = m_client;

		// a fullgame run counts the same way as a cm attempt.
		fullgame_sources.m_not_legal         = &not_legal;
		fullgame_sources.m_not_legal_context = m_client;

		m_client->require( feature_t::autosplitter, m_fullgame.install( fullgame_sources ),
		                   "autosplitter couldn't start: no room for its event listeners" );

		m_client->require( feature_t::load_removal, m_client->feature_available( feature_t::autosplitter ),
		                   "load_removal unavailable: the fullgame timer couldn't start" );
	}

	// run mode: the badge goes to the HUD chip and the menu tag whenever
	// it changes (apply_enabled_state, or a game setting it reads), and
	// p2sr_mode switches through set_mode.
	void RunPart::install_run_mode( ) {
		run_mode::RunMode::sources_t run_sources{ };
		run_sources.m_events   = &m_client->events( );
		run_sources.m_engine   = &m_client->game( ).m_engine;
		run_sources.m_context  = m_client;
		run_sources.m_set_mode = member_callback< &Client::set_mode >;
		run_sources.m_badge    = &show_badge;

		m_client->require(
		    m_run_mode.install( run_sources ),
		    "run mode couldn't start: no room for its event listeners; the badge doesn't see the game's settings" );

		judge_runs( );
	}

	// what the badge judges a run by besides the game's settings.
	void RunPart::judge_runs( ) {
		// a loaded native mod makes the badge "unverified mods" (plan section
		// 4). mods load and unload only at start, so it's read once here.
		m_run_mode.set_mods_source( member_callback< &mods::ModLoader::unverified_loaded >, &m_client->mods( ).m_mods );

		// a Solo Co-op run keeps sv_cheats on for the robot switch, which
		// the rules allow for that category only: in a splitscreen
		// coop map, out of challenge mode, with a Solo Co-op category chosen.
		m_run_mode.set_cheats_source( member_callback< &Client::solo_coop_run >, m_client );

		// a game test run is never legal; its demos say so too.
		m_run_mode.set_test_mode( m_client->test_mode( ) );

		// a development build is never legal either.
		m_run_mode.set_development_build( update_check::is_dev_build( version( ) ) );

		// nor a session with instant savestates' hooks; the badge
		// offers the restart that changes them.
		m_client->loading( ).offer_restart( );

		m_client->require( !m_client->loading( ).m_resumed || m_client->events( ).add_listener< frame_event_t >(
		                                                          &LoadingPart::resume_frame, m_client ),
		                   "the restart can't go back where you were: no room for its frame listener" );

		// development commands: refused in Run mode, and one left on
		// from practice marks the run.
		m_run_mode.set_development_source( &development_on, m_client );
		m_client->game( ).m_engine.set_development_gate( &allow_development, m_client );
	}

	cm::upload_check_t RunPart::upload_check( ) const noexcept {
		return { m_client->test_mode( ), m_timer.state( ) != timer::timer_state_t::idle, m_timer.practice( ),
		         m_timer.not_legal( ) };
	}

	void RunPart::finish_opened( ) {
		// the stock scoreboard shows when hide_cm_popup is off; a demo's
		// finish isn't the player's.
		if( !m_client->feature_active( feature_t::hide_cm_popup ) || m_client->game_state( ).m_demo_playback ||
		    m_timer.state( ) != timer::timer_state_t::finished )
			return;

		cm::finish_input_t input{ };
		input.m_map         = m_timer.map( );
		input.m_ticks       = m_timer.ticks( );
		input.m_previous_pb = m_timer.pb_ticks( );
		input.m_splits      = m_timer.checkpoints( );
		input.m_split_count = m_timer.checkpoint_count( );

		// each split's coop players against the same players compared.
		std::array< timer::row_players_t, cm::max_finish_splits > players{ };
		for( std::size_t index = 0; index < players.size( ) && index < input.m_split_count; ++index )
			m_timer.players( input.m_splits[ index ].m_split.m_name, players[ index ] );
		input.m_players     = players.data( );
		input.m_sum_of_best = m_timer.chamber_sum_of_best( );
		input.m_check       = upload_check( );

		// only this game's server reads its session's mark; a guest's copy decides nothing.
		input.m_cheat_session = m_client->game_state( ).m_server_visible &&
		                        m_client->coop( ).m_match_lobby.cheat_marked( );
		input.m_saved       = m_timer.saved( );
		input.m_guarded     = m_leaderboard_guard.hooked( );
		input.m_board_known = m_client->feature_available( feature_t::leaderboards ) &&
		                      m_client->menus( ).m_boards.lookup( input.m_map, input.m_board );
		input.m_coop       = m_client->game_state( ).m_coop_role != coop_role_t::none;
		input.m_coop_guest = m_timer.following( );

		// the recorded partner's wait for the player.
		input.m_partner_waited = m_client->coop( ).m_recorded_partner.waited( );

		// and each of its waits.
		if( m_client->coop( ).m_recorded_partner.armed( ) )
			input.m_partner_sync = &m_client->coop( ).m_partner_waits;

		cm::finish_view_t view{ };
		cm::build_finish( input, view );

		// the attempt's demo was filed at the game's finish, just before this.
		const bool can_watch = !m_client->demos( ).m_demos.finished_demo( ).empty( );
		console_detail( "[p2sr] run finished: %s %s, %s; %s%s%s\n", view.m_name, view.m_time, view.m_status,
		                view.m_boards, view.m_partner_waited ? "; recorded partner waited " : "", view.m_partner_wait );
		m_client->menus( ).m_cm_finish.open( view, can_watch );
	}

	bool RunPart::timer_running( ) const noexcept {
		return m_timer.state( ) == timer::timer_state_t::running ||
		       m_fullgame.state( ) == timer::timer_state_t::running;
	}
}
