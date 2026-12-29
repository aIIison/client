#pragma once

#include "callback.h"
#include "components.h"
#include "config.h"
#include "events.h"
#include "feature_table.h"
#include "game_state.h"
#include "settings/feature_settings.h"
#include "store.h"
#include "ui.h"

#include <memory>
#include <string>
#include <vector>

namespace p2sr {

	// the client's parts, one per area (client/<area>_part.h).
	struct GamePart;
	struct LoadingPart;
	struct SettingsPart;
	struct ModsPart;
	struct RunPart;
	struct ToolsPart;
	struct HudPart;
	struct MenusPart;
	struct DemosPart;
	struct CoopPart;
	struct ImportPart;

	namespace demos::stamp {
		struct place_t;
	}

	namespace settings {
		class FeatureSettings;
		struct exception_t;
	}

	namespace game_restart {
		struct resume_t;
	}

	// how the boot step started the client.
	struct startup_t {
		const char* m_user_data;  // the user data folder; never inside the game install
		bool        m_safe_mode;  // -p2sr_safe: start with every mod disabled
		bool        m_test_mode;  // -p2sr_test: a scripted check; nothing goes to the boards
	};

	// the client: owns the services and the parts that own the features, installs and removes them, and serves
	// p2sr_status. a feature that fails to install stays off and is listed; it never stops the others. the core library
	// has exactly one, g_client; tests make their own.
	class Client {
	public:
		Client( );
		~Client( );
		Client( const Client& )            = delete;
		Client& operator=( const Client& ) = delete;

		// install every feature. false only when the client can't run at all (no user data folder); partial failures
		// are collected instead.
		bool startup( const startup_t& startup );

		// remove every feature in an explicit order; safe to call twice.
		void shutdown( );

		bool started( ) const noexcept {
			return m_started;
		}

		Events& events( ) noexcept {
			return m_events;
		}

		Config& config( ) noexcept {
			return m_config;
		}

		Store& store( ) noexcept {
			return m_store;
		}

		Ui& ui( ) noexcept {
			return m_ui;
		}

		// the parts. each has one overload, so a member_callback path can go through it.
		GamePart& game( ) const noexcept {
			return *m_game;
		}

		LoadingPart& loading( ) const noexcept {
			return *m_loading;
		}

		SettingsPart& settings( ) const noexcept {
			return *m_settings;
		}

		ModsPart& mods( ) const noexcept {
			return *m_mods;
		}

		RunPart& run( ) const noexcept {
			return *m_run;
		}

		ToolsPart& tools( ) const noexcept {
			return *m_tools;
		}

		HudPart& hud( ) const noexcept {
			return *m_hud;
		}

		MenusPart& menus( ) const noexcept {
			return *m_menus;
		}

		DemosPart& demos( ) const noexcept {
			return *m_demos;
		}

		CoopPart& coop( ) const noexcept {
			return *m_coop;
		}

		ImportPart& imports( ) const noexcept {
			return *m_imports;
		}

		// what adds itself (component.h), and one of them by its class. made at the first use: the client itself is
		// there before every class is known.
		Components& components( ) const;

		template < typename component_t >
		component_t& get( ) const {
			return static_cast< component_t& >( components( ).at( component_t::entry( ) ) );
		}

		// what the components work with, and the parts that work like them.
		services_t services( ) noexcept;

		// a console command line through the engine bridge, as if typed into the console. game thread only; false
		// before the engine is up.
		bool run_command( const char* command );

		// a row's value by place as a demo records it: its value now, the place holding (null: none) and what made it.
		static demos::stamp::place_t place_stamp( const Config& config, const settings::FeatureSettings& rows,
		                                          setting_id_t setting, const settings::exception_t* place,
		                                          const std::string& trigger );

		// the snapshot the engine bridge refreshes every tick.
		const game_state_t& game_state( ) const noexcept {
			return m_game_state;
		}

		// a Solo Co-op run is going on: a splitscreen coop map out of challenge mode, with a Solo Co-op category
		// chosen.
		bool solo_coop_run( ) const noexcept;

		run_mode_t mode( ) const noexcept {
			return m_mode;
		}

		// switch run and practice mode, reapply every feature, and fire mode_changed. a coop guest whose P2SR host
		// leads the mode can't: a toast says the host picks it.
		void set_mode( run_mode_t mode );

		// the switch itself. the host's mode is its guest's too, so the coop link calls it as well.
		void apply_mode( run_mode_t mode );

		// a feature's value, as set by p2sr_feature or the settings screen.
		int feature( feature_t which ) const noexcept;

		// false for a value out of the row's range, a non-zero value for a feature that failed to install, 0 for a
		// timer, or a row whose section is locked.
		bool set_feature( feature_t which, int value );

		// the feature's install succeeded.
		bool feature_available( feature_t which ) const noexcept;

		// switched on, installed and allowed in the current mode.
		bool feature_active( feature_t which ) const noexcept;

		// the strictest status among active features: the run-mode badge.
		run_status_t run_status( ) const noexcept;

		// every install failure, in install order.
		const std::vector< std::string >& errors( ) const noexcept {
			return m_errors;
		}

		// p2sr_status: one call per line, without the trailing newline. the console prints them; tests read them.
		void print_status( print_fn_t print, void* context ) const;

		// p2sr_feature [name] [value]: without a name every row; with one, that row and what it does; with a value, the
		// row is set first. arguments counts the command itself, as the console's does. lines go out like
		// print_status's.
		void feature_command( int arguments, const char* name, const char* value, print_fn_t print, void* context );

		// a restart's resume file, which the core reads before startup: once the menu is up the client goes back where
		// the player was. call it before startup.
		void resume_after_restart( const game_restart::resume_t& resume );

		// whether this start has instant savestates: the resume file's, else the boot step's answer. call it before
		// startup.
		void start_instant( bool instant ) noexcept;

		// how this start was asked for, and where its files are.
		const std::string& user_data( ) const noexcept {
			return m_user_data;
		}

		bool safe_mode( ) const noexcept {
			return m_safe_mode;
		}

		bool test_mode( ) const noexcept {
			return m_test_mode;
		}

		// the UI's documents, next to the core.
		const std::string& ui_folder( ) const noexcept {
			return m_ui_folder;
		}

		// -- the rest is for the parts --

		// the rows' values and what installed, by feature_t. after changing one of them while the client runs, call
		// apply_enabled_state.
		feature_values_t& features( ) noexcept {
			return m_features;
		}

		feature_flags_t& available( ) noexcept {
			return m_available;
		}

		// every feature follows its row and the mode.
		void apply_enabled_state( ) noexcept;

		// an install failed: p2sr_status lists why, and the row goes off.
		void require( bool installed, const char* error );
		void require( feature_t which, bool installed, const char* error );

		// a UI feature installs only when the UI can draw and its document is next to the core; otherwise its row says
		// why it's off.
		void require_ui( feature_t which, const char* document, bool ( *install )( Client& client ) );

		// a feature found out on the game thread that it can't work: its row goes off and p2sr_status says why.
		void feature_failed( feature_t which, const char* why );

		// the same as a failure callback of the void* context shape.
		template < feature_t which >
		static void row_failed( void* client, const char* why ) {
			static_cast< Client* >( client )->feature_failed( which, why );
		}

		// the folder the core library is in: ui/ (the documents and the theme), triggers/base/ and the first-party mods
		// sit there.
		static std::string core_folder( );

		// the game's folder, which holds bin (the maps are under it); "" before the engine is loaded.
		static std::string game_root( );

		// the approved run saves the packages and install.ps1 bundle in the client folder (scripts/lib/run_saves.ps1);
		// only read.
		static std::string run_saves_folder( ) {
			return core_folder( ) + "/saves";
		}

	private:
		// client.cpp: the install order. features need each other in it, and their listeners run in it.
		void install_features( );
		void install_config( );
		void install_store( );
		void install_engine( );
		void install_run( );
		void install_menus( );
		void install_settings_pages( );

		// client_shutdown.cpp: shutdown's steps, in order.
		void remove_game_side( );
		void remove_pages_and_tools( );
		void remove_mods_and_fixes( );
		void remove_level_screens( );
		void remove_menus( );
		void remove_run( );
		void remove_services( );

		// the first frame, when the engine bridge has reached the console: the client's own commands go into its
		// registry.
		void connect_console( const frame_event_t& event );
		void tell_blocked_plugins( );

		// Console > Client details follows its row.
		void follow_console_details( setting_id_t setting );

		// the settings files are the Client's to save (docs/settings-format-plan.md): once a second when something
		// changed, at a map load and at shutdown.
		void                   save_settings( const frame_event_t& event );
		static constexpr float save_interval{ 1.0f };  // seconds

		// the settings screens' row went off.
		void close_settings_screens( );

		// how this start was asked for.
		std::string m_user_data;
		bool        m_safe_mode{ };
		bool        m_test_mode{ };

		// the services every feature uses.
		Events       m_events;
		Config       m_config;
		setting_id_t m_console_details{ invalid_setting };  // Console > Client details
		float        m_save_wait{ };                        // seconds since the settings were last saved
		Store        m_store;
		Ui           m_ui;
		std::string  m_ui_folder;

		// the feature rows, the mode, and what failed to install.
		game_state_t               m_game_state{ };
		feature_values_t           m_features{ };
		feature_flags_t            m_available{ };
		run_mode_t                 m_mode{ run_mode_t::run };
		bool                       m_started{ };
		std::vector< std::string > m_errors;

		// the parts. they go in the reverse of this order: the leaderboard (menus) before the update check (settings),
		// which runs on its worker.
		std::unique_ptr< GamePart >     m_game;
		std::unique_ptr< LoadingPart >  m_loading;
		std::unique_ptr< SettingsPart > m_settings;
		std::unique_ptr< ModsPart >     m_mods;
		std::unique_ptr< RunPart >      m_run;
		std::unique_ptr< ToolsPart >    m_tools;
		std::unique_ptr< HudPart >      m_hud;
		std::unique_ptr< MenusPart >    m_menus;
		std::unique_ptr< DemosPart >    m_demos;
		std::unique_ptr< CoopPart >     m_coop;
		std::unique_ptr< ImportPart >   m_imports;

		mutable std::unique_ptr< Components > m_components;
	};

	extern Client g_client;

}
