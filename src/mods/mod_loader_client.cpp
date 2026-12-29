#include "client.h"
#include "client/hud_part.h"
#include "console.h"
#include "demos/demo_stamps.h"
#include "fullgame/fullgame.h"
#include "mod_loader.h"
#include "run/timer.h"
#include "ui.h"

#include <string>

// what the mods get from the client.
namespace p2sr::mods {

	// a mod that fails is listed in p2sr_status and on the Mods page, and turns no client feature off.
	void ModLoader::install( ) {
		if( !start( client_services( ) ) )
			fail( "the loader couldn't start" );

		// a recording follows what the content mods show on the HUD.
		client( ).hud( ).m_hud.registry( ).set_mods_listener(
		    member_callback< &demos::DemoStamps::content_hud_changed >, &get< demos::DemoStamps >( ) );

		tell_failed( );
	}

	mod_services_t ModLoader::client_services( ) const {
		mod_services_t services{ };

		// what every mod works with.
		services.m_events    = &events( );
		services.m_config    = &config( );
		services.m_ui        = &ui( );
		services.m_state     = &client( ).game_state( );
		services.m_user_data = client( ).user_data( ).c_str( );
		services.m_mode      = client( ).mode( );
		services.m_safe_mode = client( ).safe_mode( );
		services.m_log       = &console_print_line;

		// the mods that ship with the client are in its own mods/ folder.
		static const std::string client_folder = Client::core_folder( );
		services.m_client_folder               = client_folder.c_str( );

		// the rest only when it started: the store, the HUD, the timers and the demos' stamps.
		if( store( ).opened( ) )
			services.m_store = &store( );

		if( client( ).feature_available( feature_t::hud ) )
			services.m_hud = &client( ).hud( ).m_hud.registry( );

		if( get< timer::Timer >( ).works( ) )
			services.m_cm_timer = &get< timer::Timer >( );

		if( get< fullgame::Timer >( ).works( ) )
			services.m_fullgame_timer = &get< fullgame::Timer >( );

		if( get< demos::DemoStamps >( ).works( ) )
			services.m_demo_data = &get< demos::DemoStamps >( );

		return services;
	}

	void ModLoader::tell_failed( ) const {
		for( const mod_status_t& mod : mods( ) ) {
			if( mod_state( mod ) != mod_state_t::failed )
				continue;

			ui( ).toast( "A mod couldn't load; Settings > Mods & modpacks says why", toast_t::warning );
			return;
		}
	}
}
