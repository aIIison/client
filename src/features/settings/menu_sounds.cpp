#include "menu_sounds.h"

#include "bridge/engine_bridge.h"
#include "callback.h"
#include "client.h"
#include "client_callbacks.h"
#include "console.h"
#include "text.h"
#include "ui_backend.h"

#include <algorithm>
#include <cstdio>
#include <cstring>

// the menus' sounds as settings, what the Audio page's rows read and set, who plays them, and their commands.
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

	MenuSounds::MenuSounds( ) : SelfAdding{ "menu_sounds", stage_t::settings } {
	}

	void MenuSounds::install( ) {
		UiBackend::instance( ).sounds( ).set_player( component_callback< &MenuSounds::play >, &client( ) );

		// on by default.
		setting_info_t enabled{ };
		enabled.m_name        = menu_sounds_setting;
		enabled.m_owner       = "client";
		enabled.m_section     = "Audio";
		enabled.m_label       = "Menu sounds";
		enabled.m_description = "The client's menus play the game's own UI sounds.";
		enabled.m_type        = setting_type_t::toggle;
		enabled.m_default     = 1.0;
		m_enabled             = config( ).add( enabled );

		// its own volume.
		setting_info_t volume{ };
		volume.m_name        = menu_volume_setting;
		volume.m_owner       = "client";
		volume.m_section     = "Audio";
		volume.m_label       = "Menu sound volume";
		volume.m_description = "How loud the menu sounds are, on top of the master volume.";
		volume.m_type        = setting_type_t::decimal;
		volume.m_default     = default_menu_volume;
		volume.m_maximum     = 1.0;
		m_volume             = config( ).add( volume );

		const bool added = m_enabled != invalid_setting && m_volume != invalid_setting;
		if( !added || !config( ).add_listener( member_callback< &MenuSounds::on_change >, this ) ) {
			fail( "their settings couldn't be added" );
			return;
		}

		apply( );
	}

	void MenuSounds::remove( ) {
		config( ).remove_listener( member_callback< &MenuSounds::on_change >, this );

		m_enabled = invalid_setting;
		m_volume  = invalid_setting;
	}

	bool MenuSounds::value( const char* name, float& value ) const {
		if( m_enabled == invalid_setting || !name )
			return false;

		if( std::strcmp( name, enabled_command ) == 0 ) {
			value = config( ).toggle( m_enabled ) ? 1.0f : 0.0f;
			return true;
		}

		if( std::strcmp( name, volume_command ) != 0 )
			return false;

		value = config( ).decimal( m_volume );
		return true;
	}

	bool MenuSounds::set( const char* name, const char* text ) {
		double number{ };
		if( m_enabled == invalid_setting || !name || !text )
			return false;

		if( !parse_decimal( text, number ) )
			return false;

		if( std::strcmp( name, enabled_command ) == 0 )
			return config( ).set_toggle( m_enabled, number != 0.0 );

		if( std::strcmp( name, volume_command ) == 0 )
			return config( ).set_decimal( m_volume, static_cast< float >( std::clamp( number, 0.0, 1.0 ) ) );

		return false;
	}

	void MenuSounds::on_change( setting_id_t setting ) {
		if( setting == m_enabled || setting == m_volume )
			apply( );
	}

	void MenuSounds::apply( ) {
		UiSounds& sounds = UiBackend::instance( ).sounds( );

		sounds.set_enabled( config( ).toggle( m_enabled ) );
		sounds.set_volume( config( ).decimal( m_volume ) );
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
