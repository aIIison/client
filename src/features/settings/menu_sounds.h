#pragma once

#include "component.h"
#include "config.h"
#include "ui_sounds.h"

#include <string>

// the menus' sounds as settings: "Menu sounds" and its volume. they are the client's own settings,
// and Settings > Audio, whose rows are named by console variable, reaches them by the command names
// below: the client serves those names' values like a cvar's.
namespace p2sr::settings {
	class MenuSounds : public SelfAdding< MenuSounds, Component > {
	public:
		static constexpr const char* enabled_setting = "audio.menu_sounds";
		static constexpr const char* volume_setting  = "audio.menu_sounds_volume";
		static constexpr const char* enabled_command = "p2sr_menu_sounds";
		static constexpr const char* volume_command  = "p2sr_menu_sounds_volume";
		static constexpr float       default_volume{ 0.8f };

		MenuSounds( );
		~MenuSounds( ) override;

		// the UI asks for them as it is used, and the game thread plays them through the engine.
		void        install( ) override;
		void        first_frame( ) override;
		std::string status( ) const override;

		// adds the two settings, gives sounds their saved values and follows
		// every change. false when the config refused a setting or the
		// listener. game thread.
		bool install( Config& config, UiSounds& sounds );
		void remove( ) override;

		// a row's value by its command name; false for any other name.
		bool value( const char* name, float& value ) const;

		// the command's argument for that name: 0 or 1, or a volume from 0
		// to 1 (one past an end is moved to it). saved at once. false for
		// any other name or text that isn't a number.
		bool set( const char* name, const char* text );

	private:
		void play( ui_sound_t sound, const char* file, float volume );

		void on_change( setting_id_t setting );
		void apply( );

		Config*      m_config{ };
		UiSounds*    m_sounds{ };
		setting_id_t m_enabled{ invalid_setting };
		setting_id_t m_volume{ invalid_setting };
	};
}
