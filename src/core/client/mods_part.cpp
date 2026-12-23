#include "mods_part.h"

#include "console.h"
#include "coop/coop_link.h"
#include "coop/coop_lobby_screen.h"
#include "coop/robot_switch.h"
#include "demos/stamp_summary.h"
#include "demos_part.h"
#include "feature_table.h"
#include "game_part.h"
#include "hud_part.h"
#include "import/livesplit_import.h"
#include "match_lobby.h"
#include "menus_part.h"
#include "recorded_partner/recorded_partner.h"
#include "run_part.h"
#include "settings_part.h"
#include "triggers/trigger_tools.h"
#include "triggers/triggers.h"
#include "triggers/triggers_page.h"
#include "ui.h"
#include "ui_backend.h"
#include "viewsnaps/viewsnaps.h"
#include "viewsnaps/viewsnaps_base.h"
#include "viewsnaps/viewsnaps_page.h"
#include "viewsnaps/viewsnaps_panel.h"

#include <string>

namespace p2sr {

	// a mod that fails is listed in p2sr_status and on the Mods page and
	// turns no client feature off; -p2sr_safe loads none. mod commands and
	// cvars wait for the engine's console.
	void ModsPart::install_mods( ) {
		mods::mod_services_t mod_services{ };
		mod_services.m_events    = &m_client->events( );
		mod_services.m_config    = &m_client->config( );
		mod_services.m_store     = m_client->store( ).opened( ) ? &m_client->store( ) : nullptr;
		mod_services.m_ui        = &m_client->ui( );
		mod_services.m_state     = &m_client->game_state( );
		mod_services.m_user_data = m_client->user_data( ).c_str( );
		mod_services.m_mode      = m_client->mode( );
		mod_services.m_safe_mode = m_client->safe_mode( );
		mod_services.m_hud       = m_client->feature_available( feature_t::hud ) ? &m_client->hud( ).m_hud.registry( )
		                                                                         : nullptr;
		mod_services.m_log       = &console_print_line;

		// timer_ticks reads the timers that started.
		mod_services.m_cm_timer = m_client->feature_available( feature_t::cm_timer ) ? &m_client->run( ).m_timer
		                                                                             : nullptr;
		mod_services.m_fullgame_timer =
		    m_client->feature_available( feature_t::autosplitter ) ? &m_client->run( ).m_fullgame : nullptr;

		// first-party mods (the LiveSplit bridge) ship in the client's own mods/ folder.
		static const std::string client_folder = Client::core_folder( );
		mod_services.m_client_folder           = client_folder.c_str( );

		// mods write their demo data through the stamps (1.2).
		mod_services.m_demo_data = m_client->demos( ).m_demo_stamps.installed( ) ? &m_client->demos( ).m_demo_stamps
		                                                                         : nullptr;

		m_client->require( m_mods.start( mod_services ), "mods unavailable: the loader couldn't start" );
		for( const mods::mod_status_t& mod : m_mods.status( ) ) {
			if( mods::mod_state( mod ) == mods::mod_state_t::failed ) {
				m_client->ui( ).toast( "A mod couldn't load; Settings > Mods says why", toast_t::warning );
				break;
			}
		}
	}

	void ModsPart::install_modpacks( ) {
		// modpacks mount through the bridge's file system once the engine is
		// up; whether this OS has the slots for it is known at the first
		// frame (connect_console). the page refreshes when a scan comes back,
		// and the run badge follows what is mounted: a modpack Run
		// mode doesn't allow, whatever mounted it.
		modpacks::modpacks_sources_t modpacks{ };
		modpacks.m_config    = &m_client->config( );
		modpacks.m_events    = &m_client->events( );
		modpacks.m_user_data = m_client->user_data( ).c_str( );
		modpacks.m_mounts    = member_callback< &Client::game, &GamePart::m_engine, &EngineBridge::asset_mounts >;
		modpacks.m_context   = m_client;
		modpacks.m_changed   = []( void* context ) {
            auto& client = *static_cast< Client* >( context );
            client.mods( ).m_modpacks_page.refresh( );
            client.run( ).m_run_mode.set_unapproved_modpack( client.mods( ).m_modpacks.unapproved_mounted( ) );
            // a recording writes what is mounted when that changed.
            client.demos( ).m_demo_stamps.modpacks_changed( );
		};
		modpacks.m_changed_context = m_client;

		// a change applied in a map loads the level again: a chamber
		// the way the Restart key restarts it, any other map with its
		// restart command.
		modpacks.m_restart = member_callback< &Client::run, &RunPart::m_restart, &restart::Restart::request >;
		modpacks.m_run     = member_callback< &Client::run_command >;

		// never while a run's timer goes, for a change found on its own.
		modpacks.m_run_going = member_callback< &Client::run, &RunPart::timer_running >;

		m_client->require( feature_t::modpacks, m_modpacks.install( modpacks ),
		                   "modpacks unavailable: the config refused their setting or no events" );
	}

	void ModsPart::install_page( ) {
		// the Mods page joins the settings screen's navigation.
		const std::string    mods_folder = m_client->user_data( ) + "/mods";
		mods::mods_sources_t mods_sources{ };
		mods_sources.m_ui        = &m_client->ui( );
		mods_sources.m_config    = &m_client->config( );
		mods_sources.m_events    = &m_client->events( );
		mods_sources.m_settings  = &m_client->settings( ).m_settings;
		mods_sources.m_folder    = mods_folder.c_str( );
		mods_sources.m_safe_mode = m_client->safe_mode( );
		mods_sources.m_context   = &m_mods;
		mods_sources.m_status    = member_callback< &mods::ModLoader::status >;

		// a mod's switch applies at the next start: the page offers to quit.
		mods_sources.m_quit         = member_callback< &Client::menus, &MenusPart::quit_game >;
		mods_sources.m_quit_context = m_client;

		m_client->require( m_mods_screen.install( mods_sources ),
		                   "the Mods page couldn't start: the UI refused its document or data" );
	}

	void ModsPart::install_modpacks_page( ) {
		// the Modpacks page, after Mods; it says why modpacks are off.
		if( m_client->feature_available( feature_t::modpacks ) ) {
			modpacks::page_sources_t modpacks{ };
			modpacks.m_ui         = &m_client->ui( );
			modpacks.m_settings   = &m_client->settings( ).m_settings;
			modpacks.m_modpacks   = &m_modpacks;
			modpacks.m_context    = m_client;
			modpacks.m_off_reason = []( void* context ) -> const char* {
				const auto& client = *static_cast< const Client* >( context );
				if( client.feature_active( feature_t::modpacks ) )
					return nullptr;
				if( !client.feature_available( feature_t::modpacks ) )
					return "Modpacks aren't available: the client's status lists why.";
				return "Modpacks are switched off for this client.";
			};
			m_client->require( m_modpacks_page.install( modpacks ),
			                   "the Modpacks page couldn't start: the UI refused its document or data" );
		}
	}
}
