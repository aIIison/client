#include "menus_part.h"

#include "config.h"
#include "coop_part.h"
#include "feature_table.h"
#include "game_part.h"
#include "game_state.h"
#include "loading_part.h"
#include "mods_part.h"
#include "run/rules.h"
#include "run_part.h"
#include "text.h"

#include <cstddef>
#include <cstdio>
#include <filesystem>
#include <string>
#include <system_error>
#include <vector>

// the pre-run check: what keeps an attempt from counting, and the fix for each problem.
namespace p2sr {

	namespace {
		// a loaded mod that keeps a run from showing as verified.
		bool marks_runs( const mods::mod_status_t& mod ) {
			return mod.m_loaded && mods::unverified( mod );
		}
	}

	// any run badge opens it, and it comes up by itself before a Run mode start with problems.
	void MenusPart::install_preflight( ) {
		// nothing can be drawn: every UI feature says so already.
		if( !m_client->game( ).m_render.installed( ) )
			return;

		// is its document there?
		const std::filesystem::path folder   = std::filesystem::u8path( m_client->ui_folder( ) );
		const std::filesystem::path document = folder / preflight::PreflightScreen::document;
		std::error_code             error;

		if( !std::filesystem::is_regular_file( document, error ) ) {
			const std::string why = std::string{ "the pre-run check is unavailable: ui/" } +
			                        preflight::PreflightScreen::document + " is missing";

			m_client->require( false, why.c_str( ) );
			return;
		}

		// start the check.
		preflight::PreflightScreen::sources_t sources{ };

		sources.m_ui      = &m_client->ui( );
		sources.m_events  = &m_client->events( );
		sources.m_state   = &m_client->game_state( );
		sources.m_actions = preflight_actions( );

		if( !m_preflight.install( sources ) ) {
			m_client->require( false, "the pre-run check couldn't start: the UI refused its document or data" );
			return;
		}

		// a click on any screen's run badge opens it.
		g_badge_click.m_open    = menus_callback< &MenusPart::m_preflight, &preflight::PreflightScreen::open >;
		g_badge_click.m_context = m_client;
		g_badge_click.m_restart = member_callback< &Client::loading, &LoadingPart::restart_game >;
	}

	preflight::preflight_actions_t MenusPart::preflight_actions( ) const {
		preflight::preflight_actions_t actions{ };
		actions.m_context = m_client;

		// what it reads, and how it fixes a problem.
		actions.m_read         = menus_callback< &MenusPart::read_setup >;
		actions.m_fix          = menus_callback< &MenusPart::apply_fix >;
		actions.m_set_variable = menus_callback< &MenusPart::set_game_variable >;

		// in a map it opens over the pause menu and goes with it. a restart it holds in a running
		// map pauses the game itself, with no menu over it.
		actions.m_paused  = menus_callback< &MenusPart::over_pause >;
		actions.m_menu_up = menus_callback< &MenusPart::paused_below >;
		actions.m_pause   = menus_callback< &MenusPart::pause_game >;
		actions.m_resume  = menus_callback< &MenusPart::resume_game >;

		return actions;
	}

	bool MenusPart::start_checked( checked_run_t run, const char* target, const char* extra ) {
		preflight::start_t start{ };

		start.m_run     = run;
		start.m_context = m_client;
		start.m_target  = target;
		start.m_extra   = extra;

		return m_preflight.start( start );
	}

	bool MenusPart::over_pause( ) const {
		return m_pause.showing( ) || m_pause_takeover.game_ui_visible( );
	}

	bool MenusPart::paused_below( ) const {
		return m_pause.showing( ) || m_workshop_finish.holding( );
	}

	// -- what it judges: what the badge reads, plus what waits for the next start --

	void MenusPart::read_setup( preflight::setup_t& setup ) {
		const run_mode::RunMode& mode = m_client->run( ).m_run_mode;

		// the mode, the features and what the badge shows.
		setup.m_badge          = mode.badge( );
		setup.m_mode           = m_client->mode( );
		setup.m_values         = m_client->features( );
		setup.m_available      = m_client->available( );
		setup.m_development_on = mode.development_on( );

		// the mods and modpacks.
		read_mods( setup );
		read_modpacks( setup );

		// the host's client clears the session's cheat mark at a level start; a host without the
		// client leaves it to its guest.
		const bool guest       = m_client->game_state( ).m_coop_role == coop_role_t::guest;
		const bool host_clears = m_client->coop( ).m_coop_link.host_leads_mode( );

		setup.m_session_marked = guest && !host_clears && m_client->coop( ).m_match_lobby.cheat_marked( );

		// the game's settings the rules name: now, and as this start found them.
		for( std::size_t index = 0; index < run_mode::rule_count; ++index ) {
			setup.m_rule_values[ index ] = mode.rule_value( index );
			setup.m_rule_starts[ index ] = mode.rule_start( index );
		}
	}

	// whether every unverified mod is switched off already, so gone from the next start.
	void MenusPart::read_mods( preflight::setup_t& setup ) const {
		bool any_unverified{ };
		bool any_enabled{ };

		// which unverified mods run now, and is one of them still switched on?
		for( const mods::mod_status_t& mod : m_client->mods( ).m_mods.status( ) ) {
			if( !marks_runs( mod ) )
				continue;

			any_unverified = true;
			any_enabled    = any_enabled || mod.m_enabled;
		}

		setup.m_mods_next_off = any_unverified && !any_enabled;
	}

	// the modpack Run mode doesn't allow. switched off, its sounds still stay until the map ends.
	void MenusPart::read_modpacks( preflight::setup_t& setup ) const {
		const modpacks::Modpacks& modpacks   = m_client->mods( ).m_modpacks;
		const std::string&        unapproved = m_client->run( ).m_run_mode.unapproved_modpack( );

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

	bool MenusPart::apply_fix( preflight::fix_t fix, feature_t feature ) {
		switch( fix ) {
		case preflight::fix_t::run_mode:
			play_in_run_mode( );

			return in_run_mode( );

		case preflight::fix_t::cheats:
			return m_client->run_command( "sv_cheats 0" );

		case preflight::fix_t::timescale:
			return m_client->run_command( "host_timescale 1" );

		case preflight::fix_t::feature_off:
			return m_client->set_feature( feature, 0 );

		case preflight::fix_t::mods_off:
			return switch_mods_off( );

		case preflight::fix_t::modpacks_off:
			return switch_modpacks_off( );

		case preflight::fix_t::restart:
			return m_client->loading( ).restart_game( false );

		default:
			return false;
		}
	}

	bool MenusPart::switch_mods_off( ) {
		bool any_off{ };

		for( const mods::mod_status_t& mod : m_client->mods( ).m_mods.status( ) ) {
			if( !marks_runs( mod ) || mod.m_switch == invalid_setting )
				continue;

			const bool switched = m_client->config( ).set_toggle( mod.m_switch, false );
			any_off             = any_off || switched;
		}

		return any_off;
	}

	bool MenusPart::switch_modpacks_off( ) {
		modpacks::Modpacks&        modpacks = m_client->mods( ).m_modpacks;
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
	bool MenusPart::set_game_variable( const char* name, float value ) {
		char command[ 64 ];
		std::snprintf( command, sizeof( command ), "%s %g", name, static_cast< double >( value ) );

		return m_client->run_command( command );
	}
}
