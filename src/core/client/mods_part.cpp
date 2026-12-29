#include "mods_part.h"

#include "console.h"
#include "demos/demo_stamps.h"
#include "feature_table.h"
#include "fullgame/fullgame.h"
#include "game_part.h"
#include "hud_part.h"
#include "menus_part.h"
#include "part_callbacks.h"
#include "run/instant_restart.h"
#include "run/restart.h"
#include "run/timer.h"
#include "run_part.h"
#include "settings_part.h"
#include "ui.h"

#include <string>

// native mods and modpacks: what they get from the client, and their pages in Settings.
namespace p2sr {

	// -- the mods --

	// a mod that fails is listed in p2sr_status and on the Mods page, and turns no client feature off.
	void ModsPart::install_mods( ) {
		const bool started = m_mods.start( mod_services( ) );

		m_client->require( started, "mods unavailable: the loader couldn't start" );

		// a recording follows what the content mods show on the HUD.
		hud::HudRegistry& elements = m_client->hud( ).m_hud.registry( );
		elements.set_mods_listener( member_callback< &demos::DemoStamps::content_hud_changed >,
		                            &m_client->get< demos::DemoStamps >( ) );

		tell_failed_mods( );
	}

	mods::mod_services_t ModsPart::mod_services( ) {
		mods::mod_services_t services{ };

		// what every mod works with.
		services.m_events    = &m_client->events( );
		services.m_config    = &m_client->config( );
		services.m_ui        = &m_client->ui( );
		services.m_state     = &m_client->game_state( );
		services.m_user_data = m_client->user_data( ).c_str( );
		services.m_mode      = m_client->mode( );
		services.m_safe_mode = m_client->safe_mode( );
		services.m_log       = &console_print_line;

		// the mods that ship with the client are in its own mods/ folder.
		static const std::string client_folder = Client::core_folder( );
		services.m_client_folder               = client_folder.c_str( );

		// the rest only when it started: the store, the HUD, the timers and the demos' stamps.
		if( m_client->store( ).opened( ) )
			services.m_store = &m_client->store( );

		if( m_client->feature_available( feature_t::hud ) )
			services.m_hud = &m_client->hud( ).m_hud.registry( );

		if( m_client->get< timer::Timer >( ).works( ) )
			services.m_cm_timer = &m_client->get< timer::Timer >( );

		if( m_client->get< fullgame::Timer >( ).works( ) )
			services.m_fullgame_timer = &m_client->get< fullgame::Timer >( );

		if( m_client->get< demos::DemoStamps >( ).works( ) )
			services.m_demo_data = &m_client->get< demos::DemoStamps >( );

		return services;
	}

	// one toast, however many failed.
	void ModsPart::tell_failed_mods( ) {
		for( const mods::mod_status_t& mod : m_mods.status( ) ) {
			if( mods::mod_state( mod ) != mods::mod_state_t::failed )
				continue;

			m_client->ui( ).toast( "A mod couldn't load; Settings > Mods & modpacks says why", toast_t::warning );
			return;
		}
	}

	// the Mods & modpacks page joins the settings screen's navigation.
	void ModsPart::install_page( ) {
		install_modpacks_list( );

		const std::string    mods_folder = m_client->user_data( ) + "/mods";
		mods::mods_sources_t sources{ };

		// what the page works with.
		sources.m_ui        = &m_client->ui( );
		sources.m_config    = &m_client->config( );
		sources.m_events    = &m_client->events( );
		sources.m_settings  = &m_client->settings( ).m_settings;
		sources.m_folder    = mods_folder.c_str( );
		sources.m_safe_mode = m_client->safe_mode( );

		// the mods and modpacks it lists.
		sources.m_status   = member_callback< &mods::ModLoader::status >;
		sources.m_context  = &m_mods;
		sources.m_modpacks = &m_modpacks_page;

		// a mod's switch applies at the next start, so the page offers to quit.
		sources.m_quit         = menus_callback< &MenusPart::quit_game >;
		sources.m_quit_context = m_client;

		const bool installed = m_mods_screen.install( sources );

		m_client->require( installed, "the Mods & modpacks page couldn't start: the UI refused its document or data" );
	}

	// -- the modpacks --

	// they mount through the engine bridge once the engine is up. whether this OS can is known at the first frame.
	void ModsPart::install_modpacks( ) {
		modpacks::modpacks_sources_t sources{ };
		sources.m_context = m_client;

		// what the modpacks work with.
		sources.m_config    = &m_client->config( );
		sources.m_events    = &m_client->events( );
		sources.m_user_data = m_client->user_data( ).c_str( );
		sources.m_mounts    = member_callback< &Client::game, &GamePart::m_engine, &EngineBridge::asset_mounts >;

		// what follows a change.
		sources.m_changed         = mods_callback< &ModsPart::modpacks_changed >;
		sources.m_changed_context = m_client;

		// a change applied in a map loads the level again: a chamber as the pause menu's Restart does, any
		// other map with its restart command. never on its own while a run's timer goes.
		sources.m_restart   = component_callback< &restart::Restart::request >;
		sources.m_run       = member_callback< &Client::run_command >;
		sources.m_run_going = member_callback< &Client::run, &RunPart::timer_running >;

		const bool installed = m_modpacks.install( sources );

		m_client->require( feature_t::modpacks, installed,
		                   "modpacks unavailable: the config refused their setting or no events" );
	}

	void ModsPart::modpacks_changed( ) {
		m_modpacks_page.refresh( );

		// the run badge marks a mounted modpack Run mode doesn't allow, whatever mounted it.
		m_client->run( ).m_run_mode.set_unapproved_modpack( m_modpacks.unapproved_mounted( ) );

		// a kept level start has the files from before the change, also one that waits for the level's end.
		m_client->get< instant_restart::InstantRestart >( ).forget( );

		// a recording writes what is mounted now.
		m_client->get< demos::DemoStamps >( ).modpacks_changed( );
	}

	// before the page itself, whose document shows its rows. without the feature it says why there are none.
	void ModsPart::install_modpacks_list( ) {
		modpacks::page_sources_t sources{ };

		// the modpacks, and what it says while they are off.
		sources.m_ui         = &m_client->ui( );
		sources.m_modpacks   = &m_modpacks;
		sources.m_off_reason = mods_callback< &ModsPart::modpacks_off_reason >;
		sources.m_context    = m_client;

		const bool installed = m_modpacks_page.install( sources );

		m_client->require( installed, "the modpacks' list couldn't start: the UI refused its data" );
	}

	const char* ModsPart::modpacks_off_reason( ) const {
		if( m_client->feature_active( feature_t::modpacks ) )
			return nullptr;

		if( !m_client->feature_available( feature_t::modpacks ) )
			return "Modpacks aren't available: the client's status lists why.";

		return "Modpacks are switched off for this client.";
	}
}
