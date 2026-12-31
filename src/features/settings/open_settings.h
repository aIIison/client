#pragma once

#include "config.h"
#include "events.h"
#include "feature.h"
#include "row_menu.h"
#include "settings_screen.h"

#include <cstddef>
#include <cstdint>
#include <memory>

// Settings, the switch over it, and how the rest of the client opens it.
namespace p2sr::settings {
	class OpenSettings : public Feature< OpenSettings > {
	public:
		OpenSettings( );

		void install( ) override;
		void follow( ) override;

		// the screen itself, there from its first use: a feature adds to its row whether the UI works or not.
		SettingsScreen& screen( );

		// over the main menu its picture stays. in a map the game shows behind Settings.
		bool open( );

		// at the row with that label, as the search finds it.
		bool open_row( const char* label );

		// a match of Settings' search whose row is set on another screen: that screen, for a section one has. false when
		// nothing opened.
		bool open_elsewhere( const char* section );

		bool in_map( ) const;

	private:
		void preload_pages( const frame_event_t& );

		// -- each row's menu: its values by place and its binds (row_menu_client.cpp) --

		void connect_rows( );

		std::uint32_t row_offers( setting_id_t row );
		bool          list_place( setting_id_t setting, std::size_t index, char* label, std::size_t size );
		void          edit_place( setting_id_t setting, std::int32_t index );
		void          bind_row( setting_id_t setting, bind_kind_t kind );
		bool          bound_keys( setting_id_t setting, bind_kind_t kind, char* keys, std::size_t size );
		bool          unbind_row( setting_id_t setting, bind_kind_t kind );

		std::unique_ptr< SettingsScreen > m_screen;
	};
}
