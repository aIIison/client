#pragma once

#include "config.h"
#include "settings_model.h"
#include "ui.h"

#include <cstdint>

// the settings screen: binds SettingsModel to the UI as the "settings" data
// model and screen (screens/settings/settings.rml). Whoever owns the Config
// and Ui creates one and opens it (the main menu, #11; ui_sandbox --settings).
// All calls on the game thread.
namespace p2sr::settings {
	class SettingsScreen {
	public:
		static constexpr const char* screen_id = "settings";
		static constexpr const char* document  = "screens/settings/settings.rml";

		SettingsScreen( Config& config, Ui& ui );
		~SettingsScreen( );
		SettingsScreen( const SettingsScreen& )            = delete;
		SettingsScreen& operator=( const SettingsScreen& ) = delete;

		// registers the screen, the data model and its events; false when the
		// UI refused any of them.
		bool install( );

		bool open( );
		void close( );

		const SettingsModel& model( ) const noexcept {
			return m_model;
		}

	private:
		// pushes everything the document shows after the model changed.
		void publish( );

		static void on_config_changed( void* context, setting_id_t setting );

		Config&       m_config;
		Ui&           m_ui;
		SettingsModel m_model;
		ui_model_t    m_handle{ invalid_model };
		bool          m_listening{ };

		// bound scalars.
		std::int32_t m_profile{ };
		bool         m_capturing{ };
		char         m_status[ 64 ]{ };
	};
}
