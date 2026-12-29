#include "menu_sounds.h"

#include "bridge/engine_bridge.h"
#include "client.h"
#include "client/part_callbacks.h"
#include "console.h"
#include "ui_backend.h"

#include <cstdio>
#include <string>

// the menus' sounds in the game: who plays them, and their commands.
namespace p2sr::settings {
	namespace {
		// Settings > Audio's menu sound rows run these, as the game's rows run their cvars.
		void menu_sounds_command( const sdk::CCommand& command ) {
			MenuSounds& sounds    = g_client.get< MenuSounds >( );
			const char* name      = command.Arg( 0 );
			const bool  has_value = command.ArgC( ) >= 2;

			if( has_value && !sounds.set( name, command.Arg( 1 ) ) ) {
				console_print( "[p2sr] usage: %s <0..1>\n", name );
				return;
			}

			// the value it has now.
			float value{ };

			if( sounds.value( name, value ) )
				console_print( "[p2sr] %s = %g\n", name, value );
		}

		// the menus' sounds go through the engine's sound system once the bridge found it, in the pause menu too.
		const char* menu_sounds_state( const UiSounds& sounds, const EngineBridge& engine ) {
			if( !sounds.enabled( ) )
				return "off";

			if( !engine.ui_sound_available( ) )
				return "on, but the engine's sound interface (IEngineSoundClient003) wasn't found";

			return engine.ui_sound_plays_paused( ) ? "on" : "on, but held while the game is paused";
		}
	}

	void MenuSounds::install( ) {
		UiSounds& sounds = UiBackend::instance( ).sounds( );
		sounds.set_player( component_callback< &MenuSounds::play >, &client( ) );

		if( !install( config( ), sounds ) )
			fail( "their settings couldn't be added" );
	}

	void MenuSounds::first_frame( ) {
		game( ).add_word_command( enabled_command, "Menu sounds on or off", "0|1", &menu_sounds_command );

		game( ).add_command( volume_command, "The menu sounds' volume: p2sr_menu_sounds_volume [0..1].",
		                     &menu_sounds_command );
	}

	std::string MenuSounds::status( ) const {
		const UiSounds& sounds = UiBackend::instance( ).sounds( );
		char            line[ 160 ];

		std::snprintf( line, sizeof( line ), "menu sounds: %s, volume %.0f%%", menu_sounds_state( sounds, game( ) ),
		               sounds.volume( ) * 100.0f );

		return line;
	}

	void MenuSounds::play( ui_sound_t sound, const char* file, float volume ) {
		EngineBridge& engine = game( );
		const bool    played = engine.play_ui_sound( file, volume );

		// a game test reads the sounds from the console log.
		if( !client( ).test_mode( ) )
			return;

		const char* problem = "";

		if( !played )
			problem = ", not played: no engine sound interface";
		else if( !engine.ui_sound_plays_paused( ) )
			problem = ", held while paused: no UI sound mark";

		console_detail( "[p2sr] ui sound %s: %s at %.2f%s\n", ui_sound_name( sound ), file, volume, problem );
	}
}
