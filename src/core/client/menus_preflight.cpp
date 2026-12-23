#include "menus_part.h"

#include "boards/demo_watch.h"
#include "boards/playback.h"
#include "config.h"
#include "coop_part.h"
#include "custom_actions/custom_actions.h"
#include "custom_actions/custom_actions_page.h"
#include "demos/demo_commands.h"
#include "demos/demo_stamps.h"
#include "demos/demos_screen.h"
#include "events.h"
#include "feature_table.h"
#include "fullgame/fullgame_hud.h"
#include "game_options/game_options_screen.h"
#include "game_part.h"
#include "game_state.h"
#include "hud/crosshair.h"
#include "hud/hud_editor.h"
#include "import/livesplit_import.h"
#include "import/sar_import_screen.h"
#include "loading_part.h"
#include "mods_part.h"
#include "practice/practice.h"
#include "run/rules.h"
#include "run_part.h"
#include "settings/about_page.h"
#include "settings/feature_settings.h"
#include "settings/settings_screen.h"
#include "shell.h"
#include "text.h"
#include "triggers/trigger_tools.h"
#include "triggers/triggers_page.h"
#include "ui.h"
#include "ui_backend.h"
#include "update_check/update_check.h"
#include "viewsnaps/viewsnap_hud.h"
#include "viewsnaps/viewsnaps.h"
#include "viewsnaps/viewsnaps_page.h"
#include "viewsnaps/viewsnaps_panel.h"

#include <cstddef>
#include <cstdio>
#include <filesystem>
#include <string>
#include <system_error>
#include <vector>

namespace p2sr {

	namespace {
		// what the check judges: what the badge reads, plus what waits for the next start.
		void read_setup( void* context, preflight::setup_t& setup ) {
			auto& client      = *static_cast< Client* >( context );
			setup.m_badge     = client.run( ).m_run_mode.badge( );
			setup.m_mode      = client.mode( );
			setup.m_values    = client.features( );
			setup.m_available = client.available( );
			bool unverified{ };
			bool switched_on{ };
			for( const mods::mod_status_t& mod : client.mods( ).m_mods.status( ) ) {
				if( mod.m_loaded && mod.m_native && !mod.m_first_party ) {
					unverified  = true;
					switched_on = switched_on || mod.m_enabled;
				}
			}
			setup.m_mods_next_off = unverified && !switched_on;
			// the modpack Run mode doesn't allow: its switch
			// takes it out; its sounds go when the map ends.
			const std::string& unapproved = client.run( ).m_run_mode.unapproved_modpack( );
			bool               on{ };
			for( const modpacks::pack_info_t& pack : client.mods( ).m_modpacks.packs( ) )
				on = on || ( pack.m_name == unapproved && pack.m_enabled );
			copy_text( setup.m_modpack, unapproved );
			setup.m_modpacks_leaving = !unapproved.empty( ) && ( !client.mods( ).m_modpacks.enabled( ) || !on );
			setup.m_development_on   = client.run( ).m_run_mode.development_on( );
			// the host's client clears the session's cheat mark at a level start
			// (clear_session_cheats); a host without it leaves it to its guest.
			setup.m_session_marked = client.game_state( ).m_coop_role == coop_role_t::guest &&
			                         !client.coop( ).m_coop_link.host_leads_mode( ) &&
			                         client.coop( ).m_match_lobby.cheat_marked( );
			for( std::size_t index = 0; index < run_mode::rule_count; ++index ) {
				setup.m_rule_values[ index ] = client.run( ).m_run_mode.rule_value( index );
				setup.m_rule_starts[ index ] = client.run( ).m_run_mode.rule_start( index );
			}
		}

		// a problem's fix, through the client.
		bool apply_fix( void* context, preflight::fix_t fix, feature_t feature ) {
			auto& client = *static_cast< Client* >( context );
			switch( fix ) {
			case preflight::fix_t::run_mode:
				client.set_mode( run_mode_t::run );
				return client.mode( ) == run_mode_t::run;
			case preflight::fix_t::cheats:
				return client.run_command( "sv_cheats 0" );
			case preflight::fix_t::timescale:
				return client.run_command( "host_timescale 1" );
			case preflight::fix_t::feature_off:
				return client.set_feature( feature, 0 );
			case preflight::fix_t::mods_off: {
				bool off{ };
				for( const mods::mod_status_t& mod : client.mods( ).m_mods.status( ) ) {
					if( mod.m_loaded && mod.m_native && !mod.m_first_party && mod.m_switch != invalid_setting )
						off = client.config( ).set_toggle( mod.m_switch, false ) || off;
				}
				return off;
			}
			case preflight::fix_t::modpacks_off: {
				bool                       off{ };
				std::vector< std::string > names;
				for( const modpacks::pack_info_t& pack : client.mods( ).m_modpacks.packs( ) ) {
					if( pack.m_enabled && !modpacks::run_allowed( pack ) )
						names.push_back( pack.m_name );
				}
				for( const std::string& name : names )
					off = client.mods( ).m_modpacks.set_pack_enabled( name, false ) || off;
				return off;
			}
			case preflight::fix_t::restart:
				return client.loading( ).restart_game( false );
			default:
				return false;
			}
		}
	}

	// the pre-run check: any run badge opens it, over the menus or
	// the pause menu, and it comes up by itself before a Run-mode start
	// with problems (play_chamber, request_restart and the Fullgame
	// screen's starts). it reads what the badge reads, plus what waits for the
	// next start, and fixes through the client: the mode, the game's
	// settings as the console sets them, the feature rows, the Video page's
	// options, the mods' switches and the modpacks.
	void MenusPart::install_preflight( ) {
		std::error_code error;
		if( !m_client->game( ).m_render.installed( ) )
			return;
		if( !std::filesystem::is_regular_file(
		        std::filesystem::u8path( m_client->ui_folder( ) ) / preflight::PreflightScreen::document, error ) ) {
			m_client->require( false, ( std::string{ "the pre-run check is unavailable: ui/" } +
			                            preflight::PreflightScreen::document + " is missing" )
			                              .c_str( ) );
			return;
		}

		preflight::preflight_actions_t actions{ };
		actions.m_context = m_client;
		actions.m_read    = &read_setup;

		// a setting outside the rules: set as the console would.
		actions.m_set_variable = []( void* context, const char* name, float value ) {
			char command[ 64 ];
			std::snprintf( command, sizeof( command ), "%s %g", name, static_cast< double >( value ) );
			return static_cast< Client* >( context )->run_command( command );
		};
		actions.m_fix = &apply_fix;

		// in a map it opens over the pause menu, and goes with it; a start it
		// holds in a running map (a restart) pauses the game the
		// GameUI's way, as the run-finished panel does, with no menu over it.
		actions.m_paused = []( void* context ) {
			const auto& client = *static_cast< const Client* >( context );
			return client.menus( ).m_pause.showing( ) || client.menus( ).m_pause_takeover.game_ui_visible( );
		};
		actions.m_menu_up = member_callback< &Client::menus, &MenusPart::m_pause, &pause::PauseScreen::showing >;
		actions.m_pause   = []( void* context ) {
            auto& client = *static_cast< Client* >( context );
            return client.menus( ).m_pause_takeover.hooked( ) && client.run_command( "gameui_activate" );
		};
		actions.m_resume = member_callback< &Client::menus, &MenusPart::resume_game >;

		preflight::PreflightScreen::sources_t sources{ };
		sources.m_ui      = &m_client->ui( );
		sources.m_events  = &m_client->events( );
		sources.m_state   = &m_client->game_state( );
		sources.m_actions = actions;
		if( !m_preflight.install( sources ) ) {
			m_client->require( false, "the pre-run check couldn't start: the UI refused its document or data" );
			return;
		}

		g_badge_click = { member_callback< &Client::menus, &MenusPart::m_preflight, &preflight::PreflightScreen::open >,
		                  m_client, member_callback< &Client::loading, &LoadingPart::restart_game > };
	}
}
