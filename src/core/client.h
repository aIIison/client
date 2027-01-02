#pragma once

#include "callback.h"
#include "components.h"
#include "config.h"
#include "events.h"
#include "feature_table.h"
#include "game_state.h"
#include "store.h"
#include "ui.h"

#include <memory>
#include <string>
#include <vector>

namespace p2sr {

	// how the boot step started the client.
	struct startup_t {
		const char* m_user_data;  // the user data folder; never inside the game install
		bool        m_safe_mode;  // -p2sr_safe: start with every mod disabled

		// -p2sr_test's script, null without one: a scripted check; nothing goes to the boards.
		const char* m_test_script{ };
	};

	// the client: owns the services and the components that work with them (component.h), starts and stops them, and
	// serves p2sr_status. a feature that fails to install stays off and is listed; it never stops the others. the core
	// library has exactly one, g_client; tests make their own.
	class Client {
	public:
		Client( );
		~Client( );
		Client( const Client& )            = delete;
		Client& operator=( const Client& ) = delete;

		// install every feature. false only when the client can't run at all (no user data folder); partial failures
		// are collected instead.
		bool startup( const startup_t& startup );

		// remove every feature, the last one first; safe to call twice.
		void shutdown( );

		bool started( ) const noexcept {
			return m_started;
		}

		// -- the services --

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

		// the running game: its hooks, its interfaces and its console.
		EngineBridge& game( ) const noexcept {
			return *m_game;
		}

		// the snapshot the engine bridge refreshes every tick.
		const game_state_t& game_state( ) const noexcept {
			return m_game_state;
		}

		// -- the components --

		// made at the first use: the client itself is there before every class is known.
		Components& components( ) const;

		// one of them by its class.
		template < typename component_t >
		component_t& get( ) const {
			return static_cast< component_t& >( components( ).at( component_t::entry( ) ) );
		}

		// an install failed: p2sr_status lists why.
		void require( bool installed, const char* error );

		// every install failure, in install order.
		const std::vector< std::string >& errors( ) const noexcept {
			return m_errors;
		}

		// -- the mode --

		run_mode_t mode( ) const noexcept {
			return m_mode;
		}

		// switch run and practice mode, reapply every feature, and fire mode_changed. a coop guest whose P2SR host
		// leads the mode can't: a toast says the host picks it.
		void set_mode( run_mode_t mode );

		// the switch itself. the host's mode is its guest's too, so the coop link calls it as well.
		void apply_mode( run_mode_t mode );

		// -- the feature rows --

		// a feature's value, as set by p2sr_feature or the settings screen.
		int feature( feature_t which ) const noexcept;

		// what every piece of the client is really doing now, for the demos (report.h).
		void report( Report& report ) const;

		// false for a value out of the row's range, a non-zero value for a feature that failed to install, 0 for a
		// timer, or a row whose section is locked.
		bool set_feature( feature_t which, int value );

		// the feature's install succeeded.
		bool feature_available( feature_t which ) const noexcept;

		// switched on, installed and allowed in the current mode.
		bool feature_active( feature_t which ) const noexcept;

		// a feature found out on the game thread that it can't work: its row goes off and p2sr_status says why.
		void feature_failed( feature_t which, const char* why );

		// the strictest status among active features: the run-mode badge.
		run_status_t run_status( ) const noexcept;

		// every row's value, and whether it installed. after changing one while the client runs, call
		// apply_enabled_state: every feature then follows its row and the mode.
		feature_values_t& features( ) noexcept {
			return m_features;
		}

		feature_flags_t& available( ) noexcept {
			return m_available;
		}

		void apply_enabled_state( ) noexcept;

		// -- the console --

		// a command line through the engine bridge, as if typed into the console. game thread only; false before the
		// engine is up.
		bool run_command( const char* command );

		// the value of a game cvar, or of a client setting that goes by such a name; false when there is none.
		bool variable_value( const char* name, float& value ) const;

		// p2sr_status: one call per line, without the trailing newline. the console prints them; tests read them.
		void print_status( print_fn_t print, void* context ) const;

		// p2sr_feature [name] [value]: without a name every row; with one, that row and what it does; with a value, the
		// row is set first. arguments counts the command itself, as the console's does. lines go out like
		// print_status's.
		void feature_command( int arguments, const char* name, const char* value, print_fn_t print, void* context );

		// -- how this start was asked for, and the folders --

		const std::string& user_data( ) const noexcept {
			return m_user_data;
		}

		bool safe_mode( ) const noexcept {
			return m_safe_mode;
		}

		// started with -p2sr_test, and its script (tests/in_game/).
		bool test_mode( ) const noexcept {
			return !m_test_script.empty( );
		}

		const std::string& test_script( ) const noexcept {
			return m_test_script;
		}

		// the folder the core library is in: ui/ (the documents and the theme), triggers/base/ and the first-party mods
		// sit there.
		static std::string core_folder( );

		static std::string ui_folder( ) {
			return core_folder( ) + "/ui";
		}

		// the approved run saves the packages and install.ps1 bundle in the client folder (scripts/lib/run_saves.ps1);
		// only read.
		static std::string run_saves_folder( ) {
			return core_folder( ) + "/saves";
		}

		// the game's folder, which holds bin (the maps are under it); "" before the engine is loaded.
		static std::string game_root( );

	private:
		// the start's steps, in order.
		void load_config( );
		void open_store( );
		void start_engine( );

		// the first frame, once: the game's modules are loaded and its console takes commands.
		void first_frame( const frame_event_t& );

		// the game shuts its client down: what is in the game and on the graphics device goes while both are there.
		void game_quits( const client_shutdown_event_t& );

		// how this start was asked for.
		std::string m_user_data;
		bool        m_safe_mode{ };
		std::string m_test_script;

		// the services every feature uses.
		Events                          m_events;
		Config                          m_config;
		Store                           m_store;
		Ui                              m_ui;
		std::unique_ptr< EngineBridge > m_game;
		game_state_t                    m_game_state{ };

		// the feature rows, the mode, and what failed to install.
		feature_values_t           m_features{ };
		feature_flags_t            m_available{ };
		run_mode_t                 m_mode{ run_mode_t::run };
		bool                       m_started{ };
		std::vector< std::string > m_errors;

		mutable std::unique_ptr< Components > m_components;
	};

	extern Client g_client;

}
