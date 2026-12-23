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

// ui_sandbox --options: the game options pages in Settings over a made-up game, its cvars and a config.cfg's
// worth of binds. edits change the fake cvars; the menu sounds' rows change the sandbox's own settings.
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

		// a Settings row's bind from its menu, as the client hands it over.
		bool capture_setting_bind( const char* command ) {
			return m_screen.capture_setting_bind( command );
		}

		// the player's custom actions, listed under Controls; before start( ).
		void set_custom_actions( const custom_actions::CustomActions* actions ) noexcept {
			m_actions = actions;
		}

		// a bind of the made-up game's config.cfg, on top of the sample's own.
		void add_bind( const char* key, const char* command );

		game_options::GameOptionsScreen& screen( ) noexcept {
			return m_screen;
		}

	private:
		// start's steps.
		void set_sample_variables( );
		void set_sample_binds( );
		bool install_screen( );

		// the made-up game's answers to the screen.
		bool        variable( const char* name, float& value ) const;
		bool        command( const char* command );
		void        change_bind( const char* quoted, bool bind );
		const char* binding( std::int32_t code ) const;
		bool        setting_text( const char* setting, const char*& label, const char*& description ) const;
		const char* setting_section( const char* setting ) const;
		bool        custom_action( std::size_t index, char* command, std::size_t command_size, char* name,
		                           std::size_t name_size ) const;
		bool        key_remap( std::size_t index, game_options::key_remap_t& remap ) const;
		static bool video_mode( void* context, game_options::video_mode_t& mode );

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
