#pragma once

#include "client.h"
#include "player_cvar.h"
#include "settings/feature_settings.h"
#include "settings/session_rows.h"
#include "settings/settings_screen.h"

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace p2sr {

	// Settings itself: its screen, the feature rows' settings and their values by place, and when the game's config is
	// written. its pages, the game's options and the custom actions are classes of their own that add themselves.
	struct SettingsPart {
		explicit SettingsPart( Client* client ) : m_client( client ) {
		}

		// -- the install steps, in the order Client runs them --

		void install_rows( );
		void install_row_menu( );
		void follow_places( );
		void add_commands( );

		// -- the feature rows (settings_part.cpp) --

		settings::FeatureSettings::sources_t row_sources( ) const;

		void        apply_row( feature_t which, int value, bool chosen );
		const char* unavailable_reason( feature_t which ) const;
		const char* row_need( feature_t which ) const;
		const char* row_lock( const char* setting ) const;
		bool        run_allowed( feature_t which ) const;
		void        set_performance( bool on );
		void        follow_coop_session( const frame_event_t& event );

		// -- each row's menu: its values by place and its binds (settings_part.cpp) --

		std::uint32_t row_offers( setting_id_t row );
		bool          list_place( setting_id_t setting, std::size_t index, char* label, std::size_t size );
		void          edit_place( setting_id_t setting, std::int32_t index );
		void          bind_row( setting_id_t setting, settings::bind_kind_t kind );
		bool          bound_keys( setting_id_t setting, settings::bind_kind_t kind, char* keys, std::size_t size );
		bool          unbind_row( setting_id_t setting, settings::bind_kind_t kind );

		// -- where the player is, which the values by place follow (settings_part.cpp) --

		using place_changes_t = std::vector< settings::FeatureSettings::place_change_t >;

		// map: "" at the menu. started: its level runs, so who plays which colour is known.
		settings::play_t play_at( const char* map, bool started ) const noexcept;

		// trigger is what made the values change, for the demo that records them.
		void follow_play( const char* map, bool started, const std::string& trigger );
		void stamp_places( const place_changes_t& changes, const std::string& trigger );

		void map_loaded( const map_loaded_event_t& event );
		void level_started( const level_start_event_t& event );
		void level_ended( const level_end_event_t& );
		void mode_changed( const mode_changed_event_t& );
		void run_reset( const timer_reset_event_t& );
		void run_finished( const timer_finish_event_t& );

		// -- the game's own config (settings_game_config.cpp) --

		// written while the player isn't playing: in a menu or a pause once a change has settled, as it
		// closes, and as a level ends.
		bool install_game_config( );
		void write_game_config( const frame_event_t& event );
		void end_game_config( const client_shutdown_event_t& );

		// the cvars the client holds at another value than the player's now.
		void add_held_cvars( player_cvars_t& held );

		// the Crosshair section is locked while a map is loaded, and for a whole Run mode attempt,
		// whose rows keep the place they had across its maps (crosshair_attempt). map_change: a map
		// loaded or a level ended.
		bool crosshair_attempt( ) const noexcept;
		void follow_crosshair_lock( bool in_map, bool map_change );
		void follow_crosshair_lock( );

		Client* m_client{ };

		// the switchable feature rows as settings rows, saved with the config.
		settings::FeatureSettings m_feature_settings;
		settings::SessionRows     m_session_rows{ m_client->config( ) };  // the Session settings panel's values
		settings::SettingsScreen  m_settings{ m_client->config( ), m_client->ui( ) };
		bool                      m_crosshair_lock{ true };  // off only for game tests

		// when the game's config is looked at again.
		float m_config_wait{ };
		bool  m_config_resting{ };  // the player was in a menu or a pause
		bool  m_config_closing{ };  // and has just left it
	};

	// a callback that calls the settings: settings_callback< &SettingsPart::row_need >.
	template < auto... path >
	inline constexpr auto settings_callback = member_callback< &Client::settings, path... >;

}
