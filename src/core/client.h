#pragma once

#include "config.h"
#include "demos/demos.h"
#include "engine_bridge.h"
#include "events.h"
#include "feature_table.h"
#include "fixes.h"
#include "game_state.h"
#include "hide_workshop.h"
#include "render_hook.h"
#include "store.h"
#include "ui.h"

#include <string>
#include <vector>

namespace p2sr {

	// how the boot step started the client.
	struct startup_t {
		const char* m_user_data;  // the user data folder; never inside the game install
		bool        m_safe_mode;  // -p2sr_safe: start with every mod disabled
	};

	// the demos feature's recorder: the engine bridge records into
	// <user data>/demos/recording, outside the game folder, and Demos moves
	// each finished file into <user data>/demos under its final name.
	class EngineDemoRecorder final : public demos::DemoRecorder {
	public:
		void connect( EngineBridge* engine, const std::string& folder ) {
			m_engine = engine;
			m_folder = folder;
		}

		bool        start( const char* name ) override;
		void        stop( ) override;
		std::string finished_path( const char* name ) override;

	private:
		EngineBridge* m_engine{ };
		std::string   m_folder;
	};

	// the client: owns every feature as a member, installs them at startup,
	// routes engine events to them, and serves p2sr_status. a feature that
	// fails to install stays off and is listed; it never stops the others.
	// the core library has exactly one, g_client; tests make their own.
	class Client {
	public:
		~Client( );
		Client( )                          = default;
		Client( const Client& )            = delete;
		Client& operator=( const Client& ) = delete;

		// install every feature. false only when the client can't run at all
		// (no user data folder); partial failures are collected instead.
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

		// the snapshot the engine bridge refreshes every tick.
		const game_state_t& game_state( ) const noexcept {
			return m_game_state;
		}

		run_mode_t mode( ) const noexcept {
			return m_mode;
		}

		// switch run and practice mode, reapply every feature, and fire mode_changed.
		void set_mode( run_mode_t mode );

		// a feature's value, as set by p2sr_feature or the settings screen.
		int feature( feature_t which ) const noexcept;

		// false for a value out of the row's range, or a non-zero value for a
		// feature that failed to install.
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

		// p2sr_status: one call per line, without the trailing newline. the
		// console prints them; tests read them.
		using print_fn_t = void ( * )( void* context, const char* line );
		void print_status( print_fn_t print, void* context ) const;

	private:
		// client.cpp
		void install_features( );
		void require( bool installed, const char* error );
		void require( feature_t which, bool installed, const char* error );
		void apply_enabled_state( ) noexcept;

		// client.cpp: the performance fixes and their commands.
		void fixes_installed( );
		void set_performance( bool on );
		void feature_command( const sdk::CCommand& command );
		void performance_command( const sdk::CCommand& command );

		std::string                m_user_data;
		bool                       m_safe_mode{ };
		Events                     m_events;
		Config                     m_config;
		Store                      m_store;
		Ui                         m_ui;
		RenderHook                 m_render;
		EngineBridge               m_engine;
		Fixes                      m_fixes;
		EngineDemoRecorder         m_demo_recorder;
		demos::Demos               m_demos;
		HideWorkshop               m_hide_workshop;
		game_state_t               m_game_state{ };
		feature_values_t           m_features{ default_features( ) };
		feature_values_t           m_performance_saved{ };  // the rows p2sr_performance 0 switched off
		bool                       m_performance_off{ };
		feature_flags_t            m_available{ };
		run_mode_t                 m_mode{ run_mode_t::run };
		bool                       m_started{ };
		std::vector< std::string > m_errors;
	};

	extern Client g_client;

}
