#include "restart.h"

#include "bridge/engine_bridge.h"
#include "client.h"
#include "client_callbacks.h"
#include "command_arguments.h"
#include "instant_restart.h"
#include "menus/game_menu.h"
#include "preflight_screen.h"

// p2sr_restart and every button that restarts: the pre-run check comes before the restart.
namespace p2sr::restart {
	namespace {
		// p2sr_restart: what the Restart bind runs; with full, the Reload level bind.
		void restart_command( const sdk::CCommand& command ) {
			const bool reload = argument_is( command, 1, "full" );

			g_client.get< Restart >( ).request_checked( reload ? restart_t::reload : restart_t::quick );
		}
	}

	void Restart::first_frame( ) {
		game( ).add_word_command( "p2sr_restart",
		                          "Restart the level in challenge mode, workshop maps and Practice, and the whole run in a full "
		                          "game run. In Practice it goes back to the start without a load where it can; full always "
		                          "loads the level, and never starts a full game run again: in a coop one the level "
		                          "restarts and the run goes on",
		                          "full", &restart_command );
	}

	bool Restart::request_checked( restart_t how ) {
		// the key again, while the level goes back to its start.
		if( get< instant_restart::InstantRestart >( ).busy( ) )
			return true;

		const reset_kind_t kind = plan( ).m_kind;

		// nothing to restart: the restart says why, and nothing waits.
		if( kind == reset_kind_t::unavailable )
			return request( );

		// Reload level starts no run, so nothing has to be checked first.
		if( how == restart_t::reload && resets_run( kind ) )
			return request_reload( );

		// the check restarts it once nothing holds the run.
		preflight::start_t start{ };
		start.m_context = &client( );

		switch( how ) {
		case restart_t::quick:
			start.m_run = component_callback< &Restart::restart_now >;
			break;
		case restart_t::reload:
			start.m_run = component_callback< &Restart::reload_now >;
			break;
		case restart_t::resume_and_reload:
			start.m_run = component_callback< &Restart::resume_and_restart >;
			break;
		}

		return get< preflight::PreflightScreen >( ).start( start );
	}

	bool Restart::restart_now( const char*, const char* ) {
		return request_quick( );
	}

	bool Restart::reload_now( const char*, const char* ) {
		return request_reload( );
	}

	bool Restart::resume_and_restart( const char*, const char* ) {
		return get< menu::GameMenu >( ).resume_game( ) && request( );
	}
}
