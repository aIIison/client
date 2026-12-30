#include "game_display.h"
#include "menus/game_menu.h"
#include "preflight_screen.h"

#include "client.h"
#include "client_callbacks.h"
#include "console.h"
#include "coop/coop_link.h"
#include "loading/game_restart.h"
#include "match_lobby.h"
#include "menus/pause_screen.h"
#include "mod_loader.h"
#include "modpacks/modpacks.h"
#include "rules.h"
#include "run_mode.h"
#include "text.h"
#include "workshop/workshop_finish.h"

#include <cstdio>
#include <string>
#include <vector>

// what the pre-run check asks of the client: the setup it judges, and the fix for each problem.
namespace p2sr::preflight {
	namespace {
		// a loaded mod that keeps a run from showing as verified.
		bool marks_runs( const mods::mod_status_t& mod ) {
			return mod.m_loaded && mods::unverified( mod );
		}

		// p2sr_preflight: the pre-run check's lines (tests/game/preflight.cfg).
		void print_command( const sdk::CCommand& ) {
			g_client.get< PreflightScreen >( ).print( &console_print_line, nullptr );
		}
	}

	// any run badge opens it, and it comes up by itself before a Run mode start with problems.
	void PreflightScreen::install( ) {
		// it works without the main menu, so it looks for itself whether it can show.
		const std::string problem = get< GameDisplay >( ).ui_problem( "screens/preflight/preflight.rml" );

		if( !problem.empty( ) ) {
			fail( problem );
			return;
		}

		if( !install( client_sources( ) ) )
			return;

		// a click on any screen's run badge opens it.
		g_badge_click.m_open    = component_callback< &PreflightScreen::open >;
		g_badge_click.m_context = &client( );
		g_badge_click.m_restart = component_callback< &game_restart::GameRestart::restart >;
	}

	void PreflightScreen::first_frame( ) {
		game( ).add_command( "p2sr_preflight",
		                     "Print the pre-run check: what keeps an attempt from counting or from showing as verified.",
		                     &print_command );
	}

	PreflightScreen::sources_t PreflightScreen::client_sources( ) const {
		sources_t sources{ };
		sources.m_state = &client( ).game_state( );

		preflight_actions_t& actions = sources.m_actions;
		actions.m_context            = &client( );

		// what it reads, and how it fixes a problem.
		actions.m_read         = component_callback< &PreflightScreen::read_setup >;
		actions.m_fix          = component_callback< &PreflightScreen::apply_fix >;
		actions.m_set_variable = component_callback< &PreflightScreen::set_game_variable >;

		// in a map it opens over the pause menu and goes with it. a restart it holds in a running
		// map pauses the game itself, with no menu over it.
		actions.m_paused  = component_callback< &menu::GameMenu::over_pause >;
		actions.m_menu_up = component_callback< &PreflightScreen::paused_below >;
		actions.m_pause   = component_callback< &menu::GameMenu::pause_game >;
		actions.m_resume  = component_callback< &menu::GameMenu::resume_game >;

		return sources;
	}

	bool PreflightScreen::start_checked( decltype( start_t::m_run ) run, const char* target, const char* extra ) {
		return start( { run, &client( ), target, extra } );
	}

	bool PreflightScreen::paused_below( ) const {
		return get< pause::PauseScreen >( ).showing( ) || get< workshop::FinishScreen >( ).holding( );
	}

	// -- what it judges: what the badge reads, plus what waits for the next start --

	void PreflightScreen::read_setup( setup_t& setup ) {
		const run_mode::RunMode& mode = get< run_mode::RunMode >( );

		// the mode, the features and what the badge shows.
		setup.m_badge          = mode.badge( );
		setup.m_mode           = client( ).mode( );
		setup.m_values         = client( ).features( );
		setup.m_available      = client( ).available( );
		setup.m_development_on = mode.development_on( );

		// the mods and modpacks.
		read_mods( setup );
		read_modpacks( setup );

		// the host's client clears the session's cheat mark at a level start; a host without the
		// client leaves it to its guest.
		const bool guest       = client( ).game_state( ).m_coop_role == coop_role_t::guest;
		const bool host_clears = get< coop::Link >( ).host_leads_mode( );

		setup.m_session_marked = guest && !host_clears && get< MatchLobby >( ).cheat_marked( );

		// the game's settings the rules name: now, and as this start found them.
		for( std::size_t index = 0; index < run_mode::rule_count; ++index ) {
			setup.m_rule_values[ index ] = mode.rule_value( index );
			setup.m_rule_starts[ index ] = mode.rule_start( index );
		}
	}

	// whether every unverified mod is switched off already, so gone from the next start.
	void PreflightScreen::read_mods( setup_t& setup ) const {
		bool any_unverified{ };
		bool any_enabled{ };

		// which unverified mods run now, and is one of them still switched on?
		for( const mods::mod_status_t& mod : get< mods::ModLoader >( ).mods( ) ) {
			if( !marks_runs( mod ) )
				continue;

			any_unverified = true;
			any_enabled    = any_enabled || mod.m_enabled;
		}

		setup.m_mods_next_off = any_unverified && !any_enabled;
	}

	// the modpack Run mode doesn't allow. switched off, its sounds still stay until the map ends.
	void PreflightScreen::read_modpacks( setup_t& setup ) const {
		const modpacks::Modpacks& modpacks   = get< modpacks::Modpacks >( );
		const std::string&        unapproved = get< run_mode::RunMode >( ).unapproved_modpack( );

		// is it still switched on?
		bool switched_on{ };

		for( const modpacks::pack_info_t& pack : modpacks.packs( ) )
			switched_on = switched_on || ( pack.m_name == unapproved && pack.m_enabled );

		// then it stays, unless modpacks are off altogether.
		const bool stays = modpacks.enabled( ) && switched_on;

		copy_text( setup.m_modpack, unapproved );
		setup.m_modpacks_leaving = !unapproved.empty( ) && !stays;
	}

	// -- the fixes --

	bool PreflightScreen::apply_fix( fix_t fix, feature_t feature ) {
		switch( fix ) {
		case fix_t::run_mode:
			get< run_mode::RunMode >( ).play_in_run_mode( );

			return get< run_mode::RunMode >( ).in_run_mode( );

		case fix_t::cheats:
			return client( ).run_command( "sv_cheats 0" );

		case fix_t::timescale:
			return client( ).run_command( "host_timescale 1" );

		case fix_t::feature_off:
			return client( ).set_feature( feature, 0 );

		case fix_t::mods_off:
			return switch_mods_off( );

		case fix_t::modpacks_off:
			return switch_modpacks_off( );

		case fix_t::restart:
			return get< game_restart::GameRestart >( ).restart( false );

		default:
			return false;
		}
	}

	bool PreflightScreen::switch_mods_off( ) {
		bool any_off{ };

		for( const mods::mod_status_t& mod : get< mods::ModLoader >( ).mods( ) ) {
			if( !marks_runs( mod ) || mod.m_switch == invalid_setting )
				continue;

			const bool switched = config( ).set_toggle( mod.m_switch, false );
			any_off             = any_off || switched;
		}

		return any_off;
	}

	bool PreflightScreen::switch_modpacks_off( ) {
		modpacks::Modpacks&        modpacks = get< modpacks::Modpacks >( );
		std::vector< std::string > names;

		// take the names first: switching one off may change the list.
		for( const modpacks::pack_info_t& pack : modpacks.packs( ) ) {
			if( pack.m_enabled && !modpacks::run_allowed( pack ) )
				names.push_back( pack.m_name );
		}

		// then switch them off.
		bool any_off{ };

		for( const std::string& name : names ) {
			const bool switched = modpacks.set_pack_enabled( name, false );
			any_off             = any_off || switched;
		}

		return any_off;
	}

	// a setting outside the rules, set as the console would.
	bool PreflightScreen::set_game_variable( const char* name, float value ) {
		char command[ 64 ];
		std::snprintf( command, sizeof( command ), "%s %g", name, static_cast< double >( value ) );

		return client( ).run_command( command );
	}
}
