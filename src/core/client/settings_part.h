#pragma once

#include "client.h"
#include "custom_actions/custom_actions.h"
#include "custom_actions/custom_actions_page.h"
#include "game_options/cvar_rows.h"
#include "game_options/game_options_screen.h"
#include "game_options/held_keys.h"
#include "game_options/remembered_cvar.h"
#include "settings/about_rows.h"
#include "settings/feature_settings.h"
#include "settings/held_values.h"
#include "settings/menu_sounds.h"
#include "settings/session_rows.h"
#include "settings/settings_screen.h"
#include "update_check/update_check.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace p2sr {

	// Settings: the screen and its pages, the feature rows' settings, the
	// game's own options and the player's custom actions.
	struct SettingsPart {
		explicit SettingsPart( Client* client ) : m_client( client ) {
		}

		// -- the install steps, in the order Client runs them --

		void install_options( );
		void install_rows( );
		void install_row_menu( );
		void install_custom_actions( );
		void follow_places( );
		void install_screen( );
		void add_import_row( );
		void install_menu_sounds( );
		void install_about( );
		void install_preload( );
		void install_game_options( );
		void install_custom_actions_page( );  // before the page's document loads, which binds its model
		void follow_held_keys( );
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
		void        heading_note( const char* section, char* note, std::size_t size );

		// -- each row's menu: its values by place and its binds (settings_part.cpp) --

		// what a row's binds call it: the setting's name, or the game option's.
		std::string row_name( setting_id_t row ) const;

		std::uint32_t row_offers( setting_id_t row );
		bool          list_place( setting_id_t setting, std::size_t index, char* label, std::size_t size );
		void          edit_place( setting_id_t setting, std::int32_t index );
		void          bind_row( setting_id_t setting, settings::bind_kind_t kind );
		bool          bound_keys( setting_id_t setting, settings::bind_kind_t kind, char* keys, std::size_t size );
		bool          unbind_row( setting_id_t setting, settings::bind_kind_t kind );

		// -- the custom actions' steps, and the imports' (settings_part.cpp) --

		bool read_step( const custom_actions::step_t& step, std::string& value );
		bool write_step( const custom_actions::step_t& step, const char* value );
		bool sent_text( const custom_actions::step_t& step, std::string& text );

		// what a snap or a custom action sets for a while, and its way back.
		bool read_held( settings::held_kind_t kind, const char* name, std::string& text );
		bool send_held( settings::held_kind_t kind, const char* name, const char* text, bool locks );

		void filter_keys( bool active );  // the custom actions see the keys only while they have some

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

		// a savestate brought its own options and keys back.
		void put_options_back( );

		void wait_load_delay( const char* map );

		// the player funnel follows its row, the mode and the map.
		void follow_funnel( );

		// the Crosshair section is locked while a map is loaded, and for a whole Run mode attempt,
		// whose rows keep the place they had across its maps (crosshair_attempt). map_change: a map
		// loaded or a level ended.
		bool crosshair_attempt( ) const noexcept;
		void follow_crosshair_lock( bool in_map, bool map_change );
		void follow_crosshair_lock( );

		// -- the options the game forgets, which the client keeps (settings_options.cpp) --

		// the live values go into the client's config, and come back once the fixes installed.
		// owned_only: at a level start, only the ones the client owns.
		void remember_options( );
		void restore_options( bool owned_only );
		bool keeps( const game_options::kept_option_t& option ) const;
		bool held( const game_options::RememberedCvar& option ) const;

		// a Video page row set variable: kept at once, not only at the next level start.
		void option_changed( const char* variable, float value );

		// a kept option's value by place goes to its cvar as it starts or stops standing in for the
		// player's, once a load is over (send_placed_options, listening only until then).
		void place_option( setting_id_t setting );
		void keep_players_value( std::size_t index );
		void send_placed_options( const frame_event_t& event );

		// -- the keys (settings_options.cpp) --

		// a key that runs several commands lets go of all of them, and a Run mode demo records the
		// Action commands it ran (stamp_key).
		void release_keys( const frame_event_t& event );
		void key_moved( std::int32_t code, bool pressed, bool stamps );
		bool playing( ) const;

		// what the custom actions did with a key event, until its frame stamps it.
		struct key_run_t {
			std::int32_t                 m_code{ };
			bool                         m_pressed{ };
			bool                         m_taken{ };    // the game didn't see it
			std::vector< std::uint32_t > m_actions;  // that it ran
		};

		bool      filter_key( std::int32_t code, bool pressed );
		key_run_t take_key_run( std::int32_t code, bool pressed );
		void      stamp_key( const key_run_t& run );

		// -- the Session settings rows of the tools that act when used (settings_pages.cpp) --

		bool add_tool_rows( );
		bool add_savestates_row( );
		bool add_editors_row( );
		bool add_switch_rows( );
		bool add_slot_rows( );
		bool add_tool_row( settings::row_tool_t tool );

		// Run mode: Switch to Practice on each page with practice-only rows.
		void practice_headings( );
		bool in_run_mode( ) const;

		// Instant savestates' row: the game started with them, and the restart that changes it.
		bool instant_savestates( ) const;
		bool can_restart( ) const;
		void restart_savestates( std::int32_t );

		void import_board_times( std::int32_t );

		bool restart_segment( );
		void toggle_noclip( std::int32_t );
		void toggle_timescale( std::int32_t );
		void toggle_split_loop( std::int32_t );
		void toggle_bookmark_loop( std::int32_t );
		void savestate_action( std::int32_t action );
		void bookmark_action( std::int32_t action );
		void set_slot_serial( std::int32_t );
		void toggle_partner( std::int32_t );
		bool partner_plays( ) const;

		// -- the pages (settings_pages.cpp) --

		game_options::sources_t game_option_sources( );

		bool        video_mode( game_options::video_mode_t& mode ) const;
		bool        setting_text( const char* setting, const char*& label, const char*& description ) const;
		const char* setting_section( const char* setting ) const;

		std::vector< custom_actions::step_row_t > step_rows( );
		std::string                               key_labels( const char* command );

		void play_menu_sound( ui_sound_t sound, const char* file, float volume );
		void preload_pages( );

		// -- the listeners Client removes by name at shutdown --

		static void follow_placed_option( void* client, setting_id_t setting );
		static void held_keys_frame( void* client, const frame_event_t& event );
		static void preload_frame( void* client, const frame_event_t& event );

		Client* m_client{ };

		// the switchable feature rows as settings rows, saved with the config.
		settings::FeatureSettings m_feature_settings;
		settings::SessionRows     m_session_rows{ m_client->config( ) };  // the Session settings panel's values
		settings::SettingsScreen  m_settings{ m_client->config( ), m_client->ui( ) };
		settings::MenuSounds      m_menu_sounds;
		settings::AboutRows       m_about;  // the version and the client folder
		update_check::UpdateCheck m_update_check;
		bool                      m_crosshair_lock{ true };  // off only for game tests
		bool                      m_old_keys_moved{ };       // the old key settings became game binds this session

		// the game's own options on Settings' pages, and Keys & mouse; values,
		// binds and the video mode come from the engine bridge.
		game_options::GameOptionsScreen m_game_options;

		// cl_fov, cl_viewmodelfov, fps_max, Render scale and Intensity across
		// game restarts, in game_options::kept_options' order.
		std::array< game_options::RememberedCvar, game_options::kept_option_count > m_remembered;

		// which of them a value by place holds now, and which still go to the game: a few frames after
		// a load, once load_uncap gave the FPS cap back (its command runs after any queued before it).
		std::array< bool, game_options::kept_option_count > m_placed_options{ };
		std::array< bool, game_options::kept_option_count > m_placed_pending{ };
		static constexpr std::uint32_t                      placed_settle_frames{ 4 };
		std::uint32_t                                       m_placed_frames{ };
		static constexpr std::uint32_t                      placed_wait_frames{ 600 };
		std::uint32_t                                       m_placed_waited{ };

		// slow walk, fullbright and the funnel: the game's cvars the rows set
		// while they differ from the default, and give back.
		game_options::CvarRows m_cvar_rows;

		// when the game's config is looked at again.
		float m_config_wait{ };
		bool  m_config_resting{ };  // the player was in a menu or a pause
		bool  m_config_closing{ };  // and has just left it

		// the player's own values of what an armed snap or a custom action holds.
		settings::HeldValues m_held_values;

		// the player's own actions and their section of Keys & mouse; each step
		// goes through Settings' and the game options' own models.
		custom_actions::CustomActions     m_custom_actions;
		std::vector< key_run_t >          m_key_runs;
		custom_actions::CustomActionsPage m_custom_actions_page;
	};

	// a callback that calls the settings: settings_callback< &SettingsPart::read_step >.
	template < auto... path >
	inline constexpr auto settings_callback = member_callback< &Client::settings, path... >;

}
