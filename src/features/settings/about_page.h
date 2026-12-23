#pragma once

#include "settings_screen.h"
#include "ui.h"

// Settings > About: the client's version (core/version.h, from the release
// tag) and whether a newer one is out (update_check/), the folder it runs from and its licenses. The "about" data model
// and screen (screens/settings/about.rml), a page in Settings' navigation after the others. All calls on the game
// thread, never per frame.
namespace p2sr::settings {
	class AboutPage {
	public:
		static constexpr const char* page_id    = "about";
		static constexpr const char* screen_id  = "about";
		static constexpr const char* model_name = "about";
		static constexpr const char* document   = "screens/settings/about.rml";

		AboutPage( ) = default;
		~AboutPage( );
		AboutPage( const AboutPage& )            = delete;
		AboutPage& operator=( const AboutPage& ) = delete;

		// registers the screen and its model and adds the page to Settings;
		// version and folder are copied. false when the UI or Settings
		// refused any of it.
		bool install( Ui& ui, SettingsScreen& settings, const char* version, const char* folder );
		void remove( );

		const char* version( ) const noexcept {
			return m_version;
		}

		const char* folder( ) const noexcept {
			return m_folder;
		}

		// the update check's line, and the release page its button
		// opens in the browser; an empty page hides the button. copied.
		void set_update( const char* line, const char* page );

		const char* update( ) const noexcept {
			return m_update;
		}

		const char* release_page( ) const noexcept {
			return m_page;
		}

	private:
		void open_release( );
		void key( std::int32_t key );

		void close( );

		// the page's place, and what it shows.
		Ui*             m_ui{ };
		SettingsScreen* m_settings{ };
		ui_model_t      m_model{ invalid_model };
		char            m_version[ 48 ]{ };
		char            m_folder[ 260 ]{ };
		char            m_update[ 320 ]{ };
		char            m_page[ 256 ]{ };
		bool            m_has_page{ };
		bool            m_has_update{ };
	};
}
