#pragma once

#include "config.h"
#include "custom_actions/custom_actions.h"
#include "game_options/game_options_screen.h"
#include "settings/menu_sounds.h"
#include "settings/settings_screen.h"
#include "ui.h"

#include <cstdint>
#include <map>
#include <string>

// ui_sandbox --options [video|audio|controls]: the game options pages in
// Settings over a made-up game, its cvars and a config.cfg's worth of binds
// (two actions sharing W, so a conflict shows). Edits change the fake cvars;
// a Settings row's bind is named after its row in the sandbox's config;
// the menu sounds' rows change the sandbox's own settings, which it plays by.
namespace p2sr::sandbox {
	class SampleGameOptions {
	public:
		SampleGameOptions( Ui& ui, Config& config, settings::SettingsScreen& settings,
		                   settings::MenuSounds& menu_sounds );
		SampleGameOptions( const SampleGameOptions& )            = delete;
		SampleGameOptions& operator=( const SampleGameOptions& ) = delete;

		// the settings screen is installed already; this adds the pages and
		// opens the one named (video for anything else).
		bool start( const std::string& page );

		// the rows before a page opened, as the client makes them once the
		// main menu shows (GameOptionsScreen::fill).
		void fill( ) {
			m_screen.fill( );
		}

		// opens the first choice row's dropdown on the page showing
		// (Resolution on Video).
		void open_dropdown( );

		// a Settings row's bind from its menu (#609), as the client hands it over.
		bool capture_setting_bind( const char* command ) {
			return m_screen.capture_setting_bind( command );
		}

		// the player's custom actions (#1061), listed under Controls; before start( ).
		void set_custom_actions( const custom_actions::CustomActions* actions ) noexcept {
			m_actions = actions;
		}

		// a bind of the made-up game's config.cfg, on top of the sample's own.
		void add_bind( const char* key, const char* command );

		game_options::GameOptionsScreen& screen( ) noexcept {
			return m_screen;
		}

	private:
		static bool        variable( void* context, const char* name, float& value );
		static bool        command( void* context, const char* command );
		static bool        video_mode( void* context, game_options::video_mode_t& mode );
		static const char* binding( void* context, std::int32_t code );
		static bool setting_text( void* context, const char* setting, const char*& label, const char*& description );

		Ui&                                   m_ui;
		Config&                               m_config;
		settings::SettingsScreen&             m_settings;
		settings::MenuSounds&                 m_menu_sounds;
		std::map< std::string, float >        m_variables;
		std::map< std::int32_t, std::string > m_binds;
		game_options::GameOptionsScreen       m_screen;
		game_options::page_t                  m_page{ };
		const custom_actions::CustomActions*  m_actions{ };
		std::map< std::string, std::string >  m_extra_binds;
	};
}
