#include "run_part.h"

#include "boards/boards.h"
#include "challenge_mode/cm_finish_screen.h"
#include "components.h"
#include "console.h"
#include "coop/coop_spawn.h"
#include "coop/workshop_partner.h"
#include "demos/demos.h"
#include "events.h"
#include "feature_table.h"
#include "fullgame/fullgame.h"
#include "game_part.h"
#include "game_state.h"
#include "hide_cm_popup.h"
#include "hud/hud_status.h"
#include "latency/frame_limiter.h"
#include "loading/load_uncap.h"
#include "loading_part.h"
#include "match_lobby.h"
#include "menus/menu_screen.h"
#include "menus/pause_screen.h"
#include "menus/screen.h"
#include "mod_loader.h"
#include "part_callbacks.h"
#include "recorded_partner/recorded_partner.h"
#include "run/preflight_screen.h"
#include "run/timer.h"
#include "update_check/semver.h"
#include "update_check/update_check.h"
#include "version.h"
#include "workshop/map_download.h"
#include "workshop/workshop_finish.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <string>

// the run's features: what each one is given, and what it asks of the client.
namespace p2sr {

	// -- the attempts --

	// the session's stats count attempts as the timer ends them, so they listen before it does.
	void RunPart::install_attempts( ) {
		const bool counted = m_attempts.install( { &m_client->events( ), &m_client->get< timer::Timer >( ) } );

		m_client->require( counted, "session attempt stats unavailable: no room for their event listeners" );
	}

	// why an attempt or a full game run doesn't count. without run mode nothing vouches for one.
	std::uint32_t RunPart::not_legal( timer_kind_t timer ) const {
		if( !m_run_mode.installed( ) )
			return run_mode::reason_bit( run_mode::reason_t::game_unknown );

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
		const timer::Timer& timer   = m_client->get< timer::Timer >( );
		const bool          attempt = timer.state( ) != timer::timer_state_t::idle;

		return { m_client->test_mode( ), attempt, timer.practice( ), timer.not_legal( ) };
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

		m_client->require( followed, "map loads go unheard: a recorded partner's session goes on where it should end" );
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
		m_client->get< workshop::MapDownload >( ).played( event.m_map );
		level_started( event.m_map );
	}

	bool RunPart::timer_running( ) const noexcept {
		const bool attempt = m_client->get< timer::Timer >( ).state( ) == timer::timer_state_t::running;
		const bool run     = m_client->get< fullgame::Timer >( ).state( ) == timer::timer_state_t::running;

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
		sources.m_show      = component_callback< &workshop::FinishScreen::open >;

		m_client->require( m_workshop.install( sources ),
		                   "workshop maps aren't timed: no room for their event listeners" );
	}

	// its demo ends with it, and a partner's client hears of it.
	void RunPart::workshop_finished( const workshop::result_t& result ) {
		const bool faster = result.m_previous_pb == no_time || result.m_ticks < result.m_previous_pb;
		m_client->get< demos::Demos >( ).finish_workshop( result.m_ticks, result.m_saved && faster, result.m_last_part );

		if( !result.m_coop )
			return;

		// the next map is asked about when the panel opens.
		coop::WorkshopPartner& partner = m_client->get< coop::WorkshopPartner >( );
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
		// the chip on the HUD.
		m_client->get< hud::StatusElement >( ).set_badge( badge.m_text, badge.m_level );

		// the tag on each screen.
		for( Component* const component : m_client->components( ).in_order( ) ) {
			if( ScreenBase* const screen = component->as_screen( ) )
				screen->set_badge( badge );
		}

		// those that open by themselves aren't among them.
		m_client->get< menu::MenuScreen >( ).set_badge( badge );
		m_client->get< pause::PauseScreen >( ).set_badge( badge );
		m_client->loading( ).m_loading.set_badge( badge );

		// and the pre-run check, which lists the same reasons.
		m_client->get< preflight::PreflightScreen >( ).refresh( );
	}

	// what the badge judges a run by, besides the game's settings.
	void RunPart::judge_runs( ) {
		// mods load only at start.
		m_run_mode.set_mods_source( member_callback< &mods::ModLoader::unverified_loaded >,
		                            member_callback< &mods::ModLoader::unapproved_content_loaded >,
		                            &m_client->get< mods::ModLoader >( ) );

		// a Solo Co-op run keeps sv_cheats on for the robot switch, and only there the rules allow it.
		m_run_mode.set_cheats_source( member_callback< &Client::solo_coop_run >, m_client );

		// the cap that a load lifts isn't the player's.
		m_run_mode.set_load_uncap_source( component_callback< &LoadUncap::lifted >, m_client );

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
		return m_client->game( ).m_engine.debug( ).on( ) || m_client->get< CoopSpawn >( ).test( ) ||
		       m_client->get< FrameLimiter >( ).forced_pace_interval( ) > 0.0;
	}

	void RunPart::end_development( ) {
		const bool changed = development_on( );
		const bool logged  = m_client->game( ).m_engine.debug( ).stop( );

		m_client->get< CoopSpawn >( ).set_test( false );
		m_client->get< FrameLimiter >( ).force_pace_interval( 0.0 );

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
		const bool can_watch = !m_client->get< demos::Demos >( ).finished_demo( ).empty( );

		// say it in the console, then show it.
		console_detail( "[p2sr] run finished: %s %s, %s; %s%s%s\n", view.m_name, view.m_time, view.m_status,
		                view.m_boards, view.m_partner_waited ? "; recorded partner waited " : "", view.m_partner_wait );

		cm::CmFinishScreen& panel = m_client->get< cm::CmFinishScreen >( );
		panel.open( view, can_watch );

		// it starts at the player's own pick, and a takeover compares with the WR.
		panel.choose_comparison( static_cast< std::int32_t >( m_client->get< timer::Timer >( ).comparison( ) ) );
	}

	bool RunPart::finish_shows( ) const {
		// the stock scoreboard shows instead when hide_cm_popup is off.
		if( !m_client->get< HideCmPopup >( ).on( ) )
			return false;

		// a demo's finish isn't the player's.
		if( m_client->game_state( ).m_demo_playback )
			return false;

		// the timer may have ended the attempt another way.
		return m_client->get< timer::Timer >( ).state( ) == timer::timer_state_t::finished;
	}

	void RunPart::split_players( finish_players_t& players ) {
		const timer::Timer&        timer  = m_client->get< timer::Timer >( );
		const timer::live_split_t* splits = timer.checkpoints( );
		const std::size_t          count  = std::min< std::size_t >( players.size( ), timer.checkpoint_count( ) );

		for( std::size_t index = 0; index < count; ++index )
			timer.players( splits[ index ].m_split.m_name, players[ index ] );
	}

	cm::finish_input_t RunPart::finish_input( const finish_players_t& players ) {
		// where the facts come from.
		const game_state_t& state   = m_client->game_state( );
		const timer::Timer& timer   = m_client->get< timer::Timer >( );
		boards::Boards&     boards  = m_client->get< boards::Boards >( );
		const auto&         partner = m_client->get< recorded_partner::RecordedPartner >( );

		cm::finish_input_t input{ };

		// the attempt.
		input.m_map         = timer.map( );
		input.m_ticks       = timer.ticks( );
		input.m_previous_pb = timer.pb_ticks( );
		input.m_saved       = timer.saved( );

		// its splits.
		input.m_splits      = timer.checkpoints( );
		input.m_split_count = timer.checkpoint_count( );
		input.m_players     = players.data( );
		input.m_sum_of_best = timer.chamber_sum_of_best( );

		// whether it goes to the boards. only this game's server reads its
		// session's cheat mark: a guest's copy decides nothing.
		input.m_check         = upload_check( );
		input.m_cheat_session = state.m_server_visible && m_client->get< MatchLobby >( ).cheat_marked( );
		input.m_guarded       = m_leaderboard_guard.hooked( );

		// its place on the board.
		const bool boards_on = boards.works( );
		input.m_board_known  = boards_on && boards.lookup( input.m_map, input.m_board );

		// who played it.
		input.m_coop           = state.m_coop_role != coop_role_t::none;
		input.m_coop_guest     = timer.following( );
		input.m_partner_waited = partner.waited( );
		input.m_partner_sync   = partner.armed( ) ? &partner.waits( ) : nullptr;

		return input;
	}
}
