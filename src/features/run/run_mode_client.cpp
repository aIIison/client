#include "run_mode.h"

#include "bridge/engine_bridge.h"
#include "client.h"
#include "client_callbacks.h"
#include "components.h"
#include "console.h"
#include "coop/coop_lobby_screen.h"
#include "coop/coop_spawn.h"
#include "fullgame/fullgame.h"
#include "hud/hud_status.h"
#include "latency/frame_limiter.h"
#include "loading/game_restart.h"
#include "loading/load_uncap.h"
#include "loading/loading_screen.h"
#include "menus/menu_screen.h"
#include "menus/pause_screen.h"
#include "menus/screen.h"
#include "mod_loader.h"
#include "modpacks/modpacks.h"
#include "practice/practice_rows.h"
#include "preflight_screen.h"
#include "timer.h"
#include "update_check/semver.h"
#include "update_check/update_check.h"
#include "version.h"

// what run mode judges a run of this client by, and who shows its badge.
namespace p2sr::run_mode {
	namespace {
		void run_mode_command( const sdk::CCommand& command ) {
			RunMode& run_mode = g_client.get< RunMode >( );
			run_mode.mode_command( command.ArgC( ), command.Arg( 1 ), &console_print_line, nullptr );
		}
	}

	RunMode::RunMode( ) : SelfAdding{ "run_mode", stage_t::mods } {
		// it reads the mods and the modpacks, and its badge goes to screens that are there by then.
		after< mods::ModLoader >( );
		after< modpacks::Modpacks >( );
	}

	void RunMode::install( ) {
		sources_t sources{ };
		sources.m_context = &client( );

		// what it reads, and what it tells.
		sources.m_events   = &events( );
		sources.m_engine   = &game( );
		sources.m_set_mode = member_callback< &Client::set_mode >;
		sources.m_badge    = component_callback< &RunMode::show_badge >;
		sources.m_in_lobby = component_callback< &coop_lobby::CoopLobbyScreen::showing >;

		// without it the badge still shows, but knows less.
		client( ).require( install( sources ), "run mode couldn't start: no room for its event listeners; the badge doesn't "
		                                       "see the game's settings" );

		judge_runs( );
	}

	// the badge follows the mode and the features.
	void RunMode::follow( ) {
		const bool begins = in_run_mode( ) && m_mode == run_mode_t::practice;

		update( client( ).mode( ), client( ).features( ), client( ).available( ) );

		// what a development command left on has marked the run by now, and goes no further.
		if( begins )
			end_development( );
	}

	void RunMode::first_frame( ) {
		game( ).add_word_command( "p2sr_mode", "Print the mode and the run badge, or switch between run and practice mode",
		                          "run|practice", &run_mode_command );
	}

	// the badge changed: every place that shows it follows.
	void RunMode::show_badge( const badge_t& badge ) {
		// the chip on the HUD.
		get< hud::StatusElement >( ).set_badge( badge.m_text, badge.m_level );

		// the tag on each screen.
		for( Component* const component : client( ).components( ).in_order( ) ) {
			if( ScreenBase* const screen = component->as_screen( ) )
				screen->set_badge( badge );
		}

		// those that open by themselves aren't among them.
		get< menu::MenuScreen >( ).set_badge( badge );
		get< pause::PauseScreen >( ).set_badge( badge );
		get< loading::LoadingScreen >( ).set_badge( badge );

		// and the pre-run check, which lists the same reasons.
		get< preflight::PreflightScreen >( ).refresh( );
	}

	// what the badge judges a run by, besides the game's settings.
	void RunMode::judge_runs( ) {
		// mods load only at start.
		set_mods_source( member_callback< &mods::ModLoader::unverified_loaded >,
		                 member_callback< &mods::ModLoader::unapproved_content_loaded >,
		                 &get< mods::ModLoader >( ) );

		// a Solo Co-op run keeps sv_cheats on for the robot switch, and only there the rules allow it.
		set_cheats_source( component_callback< &fullgame::Timer::solo_coop_run >, &client( ) );

		// the cap that a load lifts isn't the player's.
		set_load_uncap_source( component_callback< &LoadUncap::lifted >, &client( ) );

		// a game test and a development build are never legal.
		set_test_mode( client( ).test_mode( ) );
		set_development_build( update_check::dev_build( version( ) ) );

		// nor is a session with instant savestates: the badge offers the restart that ends it.
		set_instant_savestates( get< practice::Savestates >( ).in_this_game( ),
		                        get< game_restart::GameRestart >( ).can_restart( ) );

		// Run mode refuses development commands, and one left on from practice marks the run.
		set_development_source( component_callback< &RunMode::commands_left_on >, &client( ) );
		game( ).debug( ).set_gate( component_callback< &RunMode::may_develop >, &client( ),
		                           client( ).test_mode( ) );
	}

	// -- for the rest of the client --

	bool RunMode::in_run_mode( ) const {
		return client( ).mode( ) == run_mode_t::run;
	}

	void RunMode::play_in_run_mode( ) {
		client( ).set_mode( run_mode_t::run );
	}

	bool RunMode::timer_running( ) const {
		const bool attempt = get< timer::Timer >( ).state( ) == timer::timer_state_t::running;
		const bool run     = get< fullgame::Timer >( ).state( ) == timer::timer_state_t::running;

		return attempt || run;
	}

	std::uint32_t RunMode::attempt_reasons( ) const noexcept {
		return m_installed ? reasons( timer_kind_t::challenge_mode ) : reason_bit( reason_t::game_unknown );
	}

	std::uint32_t RunMode::attempt_not_legal( ) const noexcept {
		return counting_reasons( attempt_reasons( ) );
	}

	std::uint32_t RunMode::fullgame_not_legal( ) const noexcept {
		return m_installed ? counting_reasons( reasons( timer_kind_t::fullgame ) ) : reason_bit( reason_t::game_unknown );
	}

	// -- development commands --

	bool RunMode::may_develop( const char* command ) {
		return allow_development( command, &console_print_line, nullptr );
	}

	bool RunMode::commands_left_on( ) const {
		return game( ).debug( ).on( ) || get< CoopSpawn >( ).test( ) ||
		       get< FrameLimiter >( ).forced_pace_interval( ) > 0.0;
	}

	void RunMode::end_development( ) {
		const bool changed = commands_left_on( );
		const bool logged  = game( ).debug( ).stop( );

		get< CoopSpawn >( ).set_test( false );
		get< FrameLimiter >( ).force_pace_interval( 0.0 );

		if( changed || logged )
			console_print( "[p2sr] run mode: what development commands left on is off\n" );
	}
}
