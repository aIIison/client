#pragma once

#include "config.h"
#include "ui_sounds.h"

// the menus' sounds as settings (#584): "Menu sounds" and its volume, rows
// of Settings > Audio. They are the client's own settings (saved in its
// config, dotted names, so the settings list leaves them to the Audio page),
// and the Audio page, whose rows are named by console variable, reaches
// them by the command names below: the client serves those names' values
// like a cvar's, and the commands set them.
namespace p2sr::settings {
	class MenuSounds {
	public:
		static constexpr const char* enabled_setting = "audio.menu_sounds";
		static constexpr const char* volume_setting  = "audio.menu_sounds_volume";
		static constexpr const char* enabled_command = "p2sr_menu_sounds";
		static constexpr const char* volume_command  = "p2sr_menu_sounds_volume";
		static constexpr float       default_volume{ 0.8f };

		MenuSounds( ) = default;
		~MenuSounds( );
		MenuSounds( const MenuSounds& )            = delete;
		MenuSounds& operator=( const MenuSounds& ) = delete;

		// adds the two settings, gives sounds their saved values and follows
		// every change. false when the config refused a setting or the
		// listener. game thread.
		bool install( Config& config, UiSounds& sounds );
		void remove( );

		// a row's value by its command name; false for any other name.
		bool value( const char* name, float& value ) const;

		// the command's argument for that name: 0 or 1, or a volume from 0
		// to 1 (one past an end is moved to it). saved at once. false for
		// any other name or text that isn't a number.
		bool set( const char* name, const char* text );

	private:
		static void on_change( void* context, setting_id_t setting );
		void        apply( );

		Config*      m_config{ };
		UiSounds*    m_sounds{ };
		setting_id_t m_enabled{ invalid_setting };
		setting_id_t m_volume{ invalid_setting };
	};
}
