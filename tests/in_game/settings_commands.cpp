#include "settings_commands.h"

#include "bridge/engine_bridge.h"
#include "client.h"
#include "console.h"
#include "settings/feature_settings.h"

#include <cstring>

namespace p2sr::settings {
	namespace {
		// p2sr_test_choice <setting> <value>.
		void test_choice_command( const sdk::CCommand& command ) {
			Config& config = g_client.config( );

			if( !config.set_text( config.find( command.Arg( 1 ) ), command.Arg( 2 ) ) )
				console_print( "[p2sr] test: %s takes no %s\n", command.Arg( 1 ), command.Arg( 2 ) );
		}

		// p2sr_test_crosshair_lock 0|1.
		void test_crosshair_lock_command( const sdk::CCommand& command ) {
			const bool locks = std::strcmp( command.Arg( 1 ), "0" ) != 0;

			g_client.get< SettingsCommands >( ).set_crosshair_lock( locks );

			console_print( "[p2sr] test: the Crosshair section %s while a map is loaded\n",
			               locks ? "locks" : "stays free" );
		}
	}

	SettingsCommands::SettingsCommands( ) : SelfAdding{ "settings_commands", stage_t::mods } {
	}

	void SettingsCommands::install( ) {
		if( client( ).test_mode( ) )
			listen< &SettingsCommands::on_frame >( );
	}

	void SettingsCommands::first_frame( ) {
		if( !client( ).test_mode( ) )
			return;

		game( ).add_command( "p2sr_test_crosshair_lock",
		                     "Lock the Crosshair section while a map is loaded, or not (test mode only): "
		                     "p2sr_test_crosshair_lock <0|1>.",
		                     &test_crosshair_lock_command );

		game( ).add_command( "p2sr_test_choice",
		                     "Choose a setting's value by its id, as its list does (test mode only): "
		                     "p2sr_test_choice <setting> <value>.",
		                     &test_choice_command );
	}

	void SettingsCommands::set_crosshair_lock( bool locks ) {
		m_crosshair_locks = locks;

		if( !locks )
			free_crosshair( );
	}

	// a map that loaded since has locked it again (ValuesByPlace).
	void SettingsCommands::on_frame( const frame_event_t& ) {
		if( !m_crosshair_locks )
			free_crosshair( );
	}

	void SettingsCommands::free_crosshair( ) {
		FeatureSettings& rows = get< FeatureSettings >( );

		rows.release_section_places( );
		rows.set_locked_section( nullptr, nullptr );
	}
}
