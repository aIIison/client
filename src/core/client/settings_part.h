#pragma once

#include "client.h"
#include "custom_actions/custom_actions.h"
#include "custom_actions/custom_actions_page.h"
#include "game_options/cvar_rows.h"
#include "game_options/game_options_screen.h"
#include "game_options/held_keys.h"
#include "game_options/remembered_cvar.h"
#include "settings/about_page.h"
#include "settings/feature_settings.h"
#include "settings/menu_sounds.h"
#include "settings/session_rows.h"
#include "settings/settings_screen.h"
#include "update_check/update_check.h"

#include <array>
#include <cstdint>

namespace p2sr {

	// Settings: the screen and its pages, the feature rows' settings, the
	// game's own options and the player's custom actions.
	struct SettingsPart {
		explicit SettingsPart( Client* client ) : m_client( client ) {
		}

		// the install steps, in the order Client runs them.
		void install_options( );
		void install_rows( );
		void install_row_menu( );
		void install_custom_actions( );
		void follow_places( );
		void install_screen( );
		void add_import_button( );
		void install_menu_sounds( );
		void install_game_options( );
		void install_custom_actions_page( );
		void follow_held_keys( );
		// Settings > About, after every other page, and the update check that fills its line.
		void install_about_page( );
		void install_preload( );
		void add_commands( );

		// settings_options.cpp: keeps the live values of the options the game
		// doesn't (game_options::kept_options) in the client's config, and sets
		// them again once the fixes installed, and the ones the client owns at
		// every level start too.
		void remember_options( );
		void restore_options( bool owned_only );
		// a Video page row set variable: kept at once, not only at the next
		// level start (load_uncap's 0 can still hold fps_max then).
		void option_changed( const char* variable, float value );
		bool keeps( const game_options::kept_option_t& option ) const;

		// a kept option's value by place goes to its cvar as it starts or stops
		// standing in for the player's, which comes back, once a load is over
		// (placed_options_frame, listening only until then).
		static void follow_placed_option( void* client, setting_id_t setting );
		static void placed_options_frame( void* client, const frame_event_t& event );

		// a key that runs several commands lets go of all of them; in a Run mode
		// demo each press and release that ran Action commands is recorded with
		// them (stamp_key).
		static void held_keys_frame( void* client, const frame_event_t& event );
		void        stamp_key( std::int32_t code, bool pressed );

		// settings_pages.cpp: the Session settings rows of the tools that act when used.
		bool add_tool_rows( );
		bool add_switch_rows( );
		bool add_slot_rows( );
		// Run mode: Switch to Practice on each Settings section with
		// practice-only rows; Practice takes them away.
		void        practice_headings( );
		static void preload_frame( void* client, const frame_event_t& event );

		// the player funnel follows its row, the mode and the map.
		void follow_funnel( );

		// the Crosshair section's lock: locked while a map is loaded, and for a
		// whole Run mode attempt, whose rows keep the place they had
		// (crosshair_attempt) across its maps until it ends. called at the map
		// events (in_map, map_change: a map loaded or a level ended), the timer's
		// reset and finish and mode changes (the state's).
		bool crosshair_attempt( ) const noexcept;
		void follow_crosshair_lock( bool in_map, bool map_change );
		void follow_crosshair_lock( );

		Client* m_client{ };

		// the switchable feature rows as settings rows, saved with the config.
		settings::FeatureSettings m_feature_settings;
		settings::SessionRows     m_session_rows{ m_client->config( ) };  // the Session settings panel's values
		settings::SettingsScreen  m_settings{ m_client->config( ), m_client->ui( ) };
		settings::MenuSounds      m_menu_sounds;
		settings::AboutPage       m_about_page;  // the version and the client folder
		update_check::UpdateCheck m_update_check;
		bool                      m_crosshair_lock{ true };  // off only for game tests
		bool                      m_old_keys_moved{ };       // the old key settings became game binds this session

		// the game's own options (video, audio, controls) as Settings pages;
		// values, binds and the video mode come from the engine bridge.
		game_options::GameOptionsScreen m_game_options;
		// cl_fov, cl_viewmodelfov, fps_max, Render scale and Intensity across
		// game restarts, in game_options::kept_options' order.
		std::array< game_options::RememberedCvar, game_options::kept_option_count > m_remembered;

		// which of them a value by place holds now, and which still go to the
		// game: a few frames after a load, once load_uncap gave the FPS cap back
		// (its command runs after any queued before it).
		std::array< bool, game_options::kept_option_count > m_placed_options{ };
		std::array< bool, game_options::kept_option_count > m_placed_pending{ };
		static constexpr std::uint32_t                      placed_settle_frames{ 4 };
		std::uint32_t                                       m_placed_frames{ };
		static constexpr std::uint32_t                      placed_wait_frames{ 600 };
		std::uint32_t                                       m_placed_waited{ };

		// slow walk, fullbright and the funnel: the game's cvars the rows set
		// while they differ from the default, and give back.
		game_options::CvarRows m_cvar_rows;

		// the player's own actions, bound on Controls, and their page; each step
		// goes through Settings' and the game options' own models.
		custom_actions::CustomActions     m_custom_actions;
		custom_actions::CustomActionsPage m_custom_actions_page;
	};

}
