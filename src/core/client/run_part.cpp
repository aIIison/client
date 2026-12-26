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

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <string>
#include <system_error>

// the run's features: what each one is given, and what it asks of the client.
namespace p2sr {

	namespace {
		template < auto function >
		constexpr auto link_callback = member_callback< &Client::coop, &CoopPart::m_coop_link, function >;
	}

	// -- the challenge mode timer --

	void RunPart::install_attempts( ) {
		// the session's stats count attempts as the timer ends them.
		const bool counted = m_attempts.install( { &m_client->events( ), &m_timer } );

		m_client->require( counted, "session attempt stats unavailable: no room for their event listeners" );

		const bool timed = m_timer.install( timer_sources( ) );

		m_client->require( feature_t::cm_timer, timed, "cm_timer couldn't start: no room for its event listeners" );
	}

	timer::timer_sources_t RunPart::timer_sources( ) const {
		timer::timer_sources_t sources{ };
		sources.m_context = m_client;

		// what it follows, and where it records attempts.
		sources.m_events   = &m_client->events( );
		sources.m_store    = &m_client->store( );
		sources.m_config   = &m_client->config( );
		sources.m_triggers = &m_client->tools( ).m_triggers;

		// the board run that the splits compare against. the boards install
		// later, but nobody asks them before an attempt starts.
		sources.m_board_run      = boards_callback< &boards::Boards::board_run >;
		sources.m_view_board_run = boards_callback< &boards::Boards::view_run >;
		sources.m_board_revision = boards_callback< &boards::Boards::runs_revision >;

		// an attempt counts only while its run badge is legal.
		sources.m_not_legal = run_callback< &RunPart::attempt_not_legal >;

		return sources;
	}

	// why an attempt or a full game run doesn't count. without run mode nothing vouches for one.
	std::uint32_t RunPart::not_legal( timer_kind_t timer ) const {
		if( !m_run_mode.installed( ) )
			return 1u << static_cast< std::uint32_t >( run_mode::reason_t::game_unknown );

		return m_run_mode.not_counting( timer );
	}

	std::uint32_t RunPart::attempt_not_legal( ) const {
		return not_legal( timer_kind_t::challenge_mode );
	}

	std::uint32_t RunPart::fullgame_not_legal( ) const {
		return not_legal( timer_kind_t::fullgame );
	}

	// -- the game's leaderboard upload --

	// the game uploads only a finish that counts, and never in test mode. this
	// isn't a row: nobody can switch it off.
	void RunPart::install_guard( ) {
		// the guard asks before each upload.
		LeaderboardGuard::sources_t sources{ };
		sources.m_context = m_client;
		sources.m_events  = &m_client->events( );
		sources.m_allowed = run_callback< &RunPart::may_upload >;
		sources.m_failed  = run_callback< &RunPart::guard_failed >;

		m_leaderboard_guard.install( sources );
	}

	bool RunPart::may_upload( const char*& why ) const {
		return cm::may_upload( upload_check( ), why );
	}

	void RunPart::guard_failed( const char* why ) {
		// p2sr_status lists it with the other problems.
		const std::string problem = std::string{ "leaderboard guard: " } + why;

		m_client->require( false, problem.c_str( ) );
	}

	cm::upload_check_t RunPart::upload_check( ) const noexcept {
		const bool attempt = m_timer.state( ) != timer::timer_state_t::idle;

		return { m_client->test_mode( ), attempt, m_timer.practice( ), m_timer.not_legal( ) };
	}

	// -- restart --

	// the row switches auto-restart only: p2sr_restart always works, as a game bind runs it.
	void RunPart::install_restart( ) {
		// it listens after the timer, which has loaded the PB by then.
		const bool installed = m_restart.install( restart_sources( ) );

		m_client->require( feature_t::auto_restart, installed,
		                   "restart unavailable: its settings or listeners couldn't be added" );
	}

	restart::restart_sources_t RunPart::restart_sources( ) {
		restart::restart_sources_t sources{ };

		// what it reads, and the two timers it restarts.
		sources.m_events   = &m_client->events( );
		sources.m_config   = &m_client->config( );
		sources.m_state    = &m_client->game_state( );
		sources.m_timer    = &m_timer;
		sources.m_fullgame = &m_fullgame;
		sources.m_reset    = reset_actions( );

		// it restarts through the console.
		sources.m_run         = member_callback< &Client::run_command >;
		sources.m_run_context = m_client;

		// in practice any level restarts.
		sources.m_mode         = member_callback< &Client::mode >;
		sources.m_mode_context = m_client;

		// a coop guest's reset is asked of the host's client.
		sources.m_ask_host    = link_callback< &coop::Link::request_restart >;
		sources.m_ask_context = m_client;

		// an attempt a takeover started doesn't restart by itself.
		sources.m_taken_over         = run_callback< &RunPart::m_takeover, &takeover::Takeover::on >;
		sources.m_taken_over_context = m_client;

		// where it says why it can't.
		sources.m_print         = &console_print_line;
		sources.m_toast         = &show_toast< toast_t::info >;
		sources.m_toast_context = m_client;

		// in practice from a savestate.
		sources.m_instant         = run_callback< &RunPart::restart_at_once >;
		sources.m_instant_context = m_client;

		return sources;
	}

	// out of challenge mode, Restart starts the fullgame category again, in the
	// mode the player is in: from a run save or on the first map.
	restart::reset_actions_t RunPart::reset_actions( ) const {
		restart::reset_actions_t actions{ };
		actions.m_context = m_client;

		// where the run starts again.
		actions.m_load    = run_callback< &RunPart::load_run_save >;
		actions.m_start   = run_callback< &RunPart::start_run_map >;
		actions.m_partner = engine_callback< &EngineBridge::coop_partner >;

		// a coop run resets the players' progress, as the coop lobby does.
		actions.m_coop.m_context    = m_client;
		actions.m_coop.m_command    = member_callback< &Client::run_command >;
		actions.m_coop.m_set_global = engine_callback< &EngineBridge::set_server_global >;

		// the course starts once that reset has arrived.
		actions.m_coop_wait.m_context   = m_client;
		actions.m_coop_wait.m_progress  = coop_callback< &CoopPart::coop_progress >;
		actions.m_coop_wait.m_send      = link_callback< &coop::Link::send_reset >;
		actions.m_coop_wait.m_confirmed = link_callback< &coop::Link::reset_confirmed >;

		return actions;
	}

	bool RunPart::load_run_save( const char* save ) {
		// the save is in the client folder's saves/.
		const std::filesystem::path folder = std::filesystem::u8path( Client::run_saves_folder( ) );
		const std::filesystem::path file   = folder / ( std::string{ save } + ".sav" );

		std::error_code error;

		// is it there?
		if( !std::filesystem::is_regular_file( file, error ) )
			return false;

		char command[ 96 ];

		// load it out of challenge mode.
		if( !fullgame::load_line( save, command, sizeof( command ) ) )
			return false;

		return m_client->run_command( command );
	}

	bool RunPart::start_run_map( const char* map ) {
		CoopPart& coop = m_client->coop( );

		// a Solo Co-op run starts in splitscreen, as from Play.
		return coop.solo_category_chosen( ) ? coop.start_solo_coop( map ) : start_map( map, false );
	}

	// -- the ghost --

	void RunPart::install_ghost( ) {
		// without the timer there is no attempt to race.
		if( !m_client->feature_available( feature_t::cm_timer ) ) {
			m_client->require( feature_t::pb_ghost, false,
			                   "pb_ghost unavailable: it needs the CM timer, which couldn't start" );

			return;
		}

		// it listens after the timer, which has judged an attempt when the ghost sees it end.
		const bool installed = m_ghost.install( ghost_sources( ) );

		m_client->require( feature_t::pb_ghost, installed,
		                   "pb_ghost couldn't start: no memory for its buffers or no room for its listeners" );
	}

	ghost::ghost_sources_t RunPart::ghost_sources( ) const {
		GamePart& game = m_client->game( );

		ghost::ghost_sources_t sources{ };
		sources.m_context = m_client;

		// what it follows, and where it draws.
		sources.m_events    = &m_client->events( );
		sources.m_timer     = &m_timer;
		sources.m_user_data = m_client->user_data( ).c_str( );
		sources.m_draw      = game.m_screen_lines ? &game.m_engine.world_draw( ) : nullptr;

		// the player it stands beside, and the model it wears.
		sources.m_robot = engine_callback< &EngineBridge::robot >;
		sources.m_model = engine_callback< &EngineBridge::show_ghost_model >;

		// the run the splits compare against, unless it is the local PB.
		sources.m_run_demo       = run_callback< &RunPart::ghost_demo >;
		sources.m_board_revision = boards_callback< &boards::Boards::runs_revision >;

		// whether that is the WR, in place of a chosen run its board doesn't have.
		sources.m_record_stands_in = boards_callback< &boards::Boards::record_stands_in >;

		return sources;
	}

	void RunPart::install_route_line( ) {
		// the ghost has the run it leads along.
		if( !m_client->feature_available( feature_t::pb_ghost ) ) {
			m_client->require( feature_t::route_line, false, "route_line unavailable: it needs the ghost's run" );
			return;
		}

		GamePart&  game      = m_client->game( );
		WorldDraw* draw      = game.m_screen_lines ? &game.m_engine.world_draw( ) : nullptr;
		const bool installed = m_route_line.install( m_client->events( ), m_ghost, draw );

		m_client->require( feature_t::route_line, installed, "route_line couldn't start: no room for its listeners" );
	}

	ghost::demo_state_t RunPart::ghost_demo( const char* map, timer::comparison_t comparison, robot_t robot, char* path,
	                                         std::size_t size ) {
		return demo_state( m_client->menus( ).m_boards.run_demo( map, comparison, robot, path, size ) );
	}

	ghost::demo_state_t RunPart::demo_state( boards::run_status_t status ) noexcept {
		switch( status ) {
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

	// -- maps and levels --

	void RunPart::follow_maps( ) {
		const bool followed =
		    m_client->events( ).add_listener< map_loaded_event_t >( run_callback< &RunPart::on_map_loaded >, m_client );

		m_client->require( followed, "map loads go unheard: no trigger set loads" );
	}

	void RunPart::follow_levels( ) {
		const bool followed = m_client->events( ).add_listener< level_start_event_t >(
		    run_callback< &RunPart::on_level_start >, m_client );

		m_client->require(
		    followed, "level starts go unheard: the main menu's Continue loads its chamber outside challenge mode" );
	}

	void RunPart::on_map_loaded( const map_loaded_event_t& event ) {
		map_loaded( event.m_map );
	}

	void RunPart::on_level_start( const level_start_event_t& event ) {
		m_client->menus( ).m_workshop_download.played( event.m_map );
		level_started( event.m_map );
	}

	// -- the fullgame timer --

	// the autosplitter row is the timer, which goes on across maps. the
	// load_removal row is how it counts the time between them.
	void RunPart::install_fullgame( ) {
		fullgame::fullgame_sources_t sources{ };

		// what it follows, and where it records runs.
		sources.m_events = &m_client->events( );
		sources.m_store  = &m_client->store( );
		sources.m_config = &m_client->config( );
		sources.m_state  = &m_client->game_state( );

		// what a chapter run starts with.
		sources.m_give_setup   = run_callback< &RunPart::give_chapter_setup >;
		sources.m_give_context = m_client;

		// a run counts the same way as an attempt.
		sources.m_not_legal         = run_callback< &RunPart::fullgame_not_legal >;
		sources.m_not_legal_context = m_client;

		// the autosplitter row.
		const bool installed = m_fullgame.install( sources );

		m_client->require( feature_t::autosplitter, installed,
		                   "autosplitter couldn't start: no room for its event listeners" );

		// the load_removal row needs that one.
		const bool timed = m_client->feature_available( feature_t::autosplitter );

		m_client->require( feature_t::load_removal, timed,
		                   "load_removal unavailable: the full game timer couldn't start" );
	}

	// what a chapter run starts with goes to the server's player.
	bool RunPart::give_chapter_setup( const fullgame::chapter_setup_t& setup, const char*& why ) {
		return m_client->game( ).m_engine.give_chapter_setup( setup.m_betsrighter, setup.m_fly, why );
	}

	bool RunPart::timer_running( ) const noexcept {
		const bool attempt = m_timer.state( ) == timer::timer_state_t::running;
		const bool run     = m_fullgame.state( ) == timer::timer_state_t::running;

		return attempt || run;
	}

	// -- workshop maps --

	// it has no row: switched off, a workshop map would end on a black picture again.
	void RunPart::install_workshop( ) {
		workshop::sources_t sources{ };
		sources.m_context = m_client;

		// what it follows, and where it records a finished map.
		sources.m_events = &m_client->events( );
		sources.m_store  = &m_client->store( );
		sources.m_state  = &m_client->game_state( );

		// how a level began, and what is in it.
		sources.m_from_save  = engine_callback< &EngineBridge::level_from_save >;
		sources.m_has_entity = engine_callback< &EngineBridge::server_has >;

		// it counts as a chamber's attempt does, and its end opens the panel.
		sources.m_not_legal = run_callback< &RunPart::attempt_not_legal >;
		sources.m_finished  = run_callback< &RunPart::workshop_finished >;
		sources.m_show      = menus_callback< &MenusPart::m_workshop_finish, &workshop::FinishScreen::open >;

		m_client->require( m_workshop.install( sources ),
		                   "workshop maps aren't timed: no room for their event listeners" );
	}

	// its demo ends with it, and a partner's client hears of it.
	void RunPart::workshop_finished( const workshop::result_t& result ) {
		const bool faster = result.m_previous_pb == no_time || result.m_ticks < result.m_previous_pb;
		m_client->demos( ).m_demos.finish_workshop( result.m_ticks, result.m_saved && faster, result.m_last_part );

		if( !result.m_coop )
			return;

		// the next map is asked about when the panel opens.
		coop::WorkshopPartner& partner = m_client->coop( ).m_workshop_partner;
		partner.forget( );
		partner.tell_end( { result.m_ticks, result.m_not_legal, result.m_shown, result.m_can_go_on } );
	}

	// -- run mode --

	void RunPart::install_run_mode( ) {
		run_mode::RunMode::sources_t sources{ };
		sources.m_context = m_client;

		// what it reads, and what it tells.
		sources.m_events   = &m_client->events( );
		sources.m_engine   = &m_client->game( ).m_engine;
		sources.m_set_mode = member_callback< &Client::set_mode >;
		sources.m_badge    = run_callback< &RunPart::show_badge >;

		// without it the badge still shows, but knows less.
		const bool installed = m_run_mode.install( sources );

		m_client->require(
		    installed,
		    "run mode couldn't start: no room for its event listeners; the badge doesn't see the game's settings" );

		judge_runs( );
	}

	// the badge changed: every place that shows it follows.
	void RunPart::show_badge( const run_mode::badge_t& badge ) {
		MenusPart& menus = m_client->menus( );

		// the chip on the HUD.
		m_client->hud( ).m_hud.set_badge( badge.m_text, badge.m_level );

		// the tag on each screen.
		menus.m_menu.set_badge( badge );
		menus.m_cm.set_badge( badge );
		menus.m_fullgame_menu.set_badge( badge );
		menus.m_practice.set_badge( badge );
		menus.m_workshop_page.set_badge( badge );
		m_client->demos( ).m_demos_screen.set_badge( badge );
		menus.m_pause.set_badge( badge );
		m_client->loading( ).m_loading.set_badge( badge );

		// and the pre-run check, which lists the same reasons.
		menus.m_preflight.refresh( );
	}

	// what the badge judges a run by, besides the game's settings.
	void RunPart::judge_runs( ) {
		// mods load only at start.
		m_run_mode.set_mods_source( member_callback< &mods::ModLoader::unverified_loaded >,
		                            member_callback< &mods::ModLoader::unapproved_content_loaded >,
		                            &m_client->mods( ).m_mods );

		// a Solo Co-op run keeps sv_cheats on for the robot switch, and only there the rules allow it.
		m_run_mode.set_cheats_source( member_callback< &Client::solo_coop_run >, m_client );

		// the cap that a load lifts isn't the player's.
		m_run_mode.set_load_uncap_source( member_callback< &Client::game, &GamePart::m_fixes, &Fixes::load_uncapped >,
		                                  m_client );

		// a game test and a development build are never legal.
		m_run_mode.set_test_mode( m_client->test_mode( ) );
		m_run_mode.set_development_build( update_check::dev_build( version( ) ) );

		// nor is a session with instant savestates: the badge offers the restart that ends it.
		LoadingPart& loading = m_client->loading( );
		loading.offer_restart( );

		// a restarted game goes back to where the player was.
		const bool resumes = !loading.m_resumed ||
		                     m_client->events( ).add_listener< frame_event_t >(
		                         member_callback< &Client::loading, &LoadingPart::resume_frame >, m_client );

		m_client->require( resumes, "the restart can't go back where you were: no room for its frame listener" );

		// Run mode refuses development commands, and one left on from practice marks the run.
		m_run_mode.set_development_source( run_callback< &RunPart::development_on >, m_client );
		m_client->game( ).m_engine.debug( ).set_gate( run_callback< &RunPart::allow_development >, m_client,
		                                              m_client->test_mode( ) );
	}

	bool RunPart::development_on( ) const {
		GamePart& game = m_client->game( );

		return game.m_engine.debug( ).on( ) || game.m_fixes.coop_spawn( ).test( ) ||
		       game.m_fixes.frame_limiter( ).forced_pace_interval( ) > 0.0;
	}

	void RunPart::end_development( ) {
		GamePart&  game    = m_client->game( );
		const bool changed = development_on( );
		const bool logged  = game.m_engine.debug( ).stop( );

		game.m_fixes.coop_spawn( ).set_test( false );
		game.m_fixes.frame_limiter( ).force_pace_interval( 0.0 );

		if( changed || logged )
			console_print( "[p2sr] run mode: what development commands left on is off\n" );
	}

	bool RunPart::allow_development( const char* command ) {
		return m_run_mode.allow_development( command, &console_print_line, nullptr );
	}

	// -- the run-finished panel --

	void RunPart::finish_opened( ) {
		if( !finish_shows( ) )
			return;

		// each split's coop players.
		finish_players_t players{ };
		split_players( players );

		// turn the attempt into what the panel shows.
		cm::finish_view_t view{ };
		cm::build_finish( finish_input( players ), view );

		// the attempt's demo was filed at the game's finish, just before this.
		const bool can_watch = !m_client->demos( ).m_demos.finished_demo( ).empty( );

		// say it in the console, then show it.
		console_detail( "[p2sr] run finished: %s %s, %s; %s%s%s\n", view.m_name, view.m_time, view.m_status,
		                view.m_boards, view.m_partner_waited ? "; recorded partner waited " : "", view.m_partner_wait );

		cm::CmFinishScreen& panel = m_client->menus( ).m_cm_finish;
		panel.open( view, can_watch );

		// it starts at the player's own pick, and a takeover compares with the WR.
		panel.choose_comparison( static_cast< std::int32_t >( m_timer.comparison( ) ) );
	}

	bool RunPart::finish_shows( ) const {
		// the stock scoreboard shows instead when hide_cm_popup is off.
		if( !m_client->feature_active( feature_t::hide_cm_popup ) )
			return false;

		// a demo's finish isn't the player's.
		if( m_client->game_state( ).m_demo_playback )
			return false;

		// the timer may have ended the attempt another way.
		return m_timer.state( ) == timer::timer_state_t::finished;
	}

	void RunPart::split_players( finish_players_t& players ) {
		const timer::live_split_t* splits = m_timer.checkpoints( );
		const std::size_t          count  = std::min< std::size_t >( players.size( ), m_timer.checkpoint_count( ) );

		for( std::size_t index = 0; index < count; ++index )
			m_timer.players( splits[ index ].m_split.m_name, players[ index ] );
	}

	cm::finish_input_t RunPart::finish_input( const finish_players_t& players ) {
		// where the facts come from.
		const game_state_t& state   = m_client->game_state( );
		boards::Boards&     boards  = m_client->menus( ).m_boards;
		CoopPart&           coop    = m_client->coop( );
		const auto&         partner = coop.m_recorded_partner;

		cm::finish_input_t input{ };

		// the attempt.
		input.m_map         = m_timer.map( );
		input.m_ticks       = m_timer.ticks( );
		input.m_previous_pb = m_timer.pb_ticks( );
		input.m_saved       = m_timer.saved( );

		// its splits.
		input.m_splits      = m_timer.checkpoints( );
		input.m_split_count = m_timer.checkpoint_count( );
		input.m_players     = players.data( );
		input.m_sum_of_best = m_timer.chamber_sum_of_best( );

		// whether it goes to the boards. only this game's server reads its
		// session's cheat mark: a guest's copy decides nothing.
		input.m_check         = upload_check( );
		input.m_cheat_session = state.m_server_visible && coop.m_match_lobby.cheat_marked( );
		input.m_guarded       = m_leaderboard_guard.hooked( );

		// its place on the board.
		const bool boards_on = m_client->feature_available( feature_t::leaderboards );
		input.m_board_known  = boards_on && boards.lookup( input.m_map, input.m_board );

		// who played it.
		input.m_coop           = state.m_coop_role != coop_role_t::none;
		input.m_coop_guest     = m_timer.following( );
		input.m_partner_waited = partner.waited( );
		input.m_partner_sync   = partner.armed( ) ? &coop.m_partner_waits : nullptr;

		return input;
	}
}
