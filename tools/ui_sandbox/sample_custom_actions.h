#pragma once

#include "config.h"
#include "custom_actions/custom_actions.h"
#include "custom_actions/custom_actions_page.h"
#include "sample_game_options.h"
#include "settings/settings_screen.h"
#include "ui.h"

#include <string>

// ui_sandbox --custom-actions: the Custom actions page over made-up actions, two of them on keys of the made-up
// game. keys do nothing here: the steps go nowhere.
namespace p2sr::sandbox {
	class SampleCustomActions {
	public:
		SampleCustomActions( Ui& ui, Config& config, SampleGameOptions& options );
		SampleCustomActions( const SampleCustomActions& )            = delete;
		SampleCustomActions& operator=( const SampleCustomActions& ) = delete;

		// the actions and their keys, before Keys & mouse starts,
		// so Your keys lists them, with the model their page binds. false when
		// the config or the UI refused them.
		bool prepare( );

		// joins Keys & mouse, once that is there, and shows the state: list; editor, the step editor with its step
		// search open and a second game action refused; remap_key and remap, the "Key does..." step; keys, the end
		// of Your keys; map, the key map over a runner's keys.
		bool start( const std::string& state );

	private:
		// prepare's actions.
		bool add_zoom( std::uint32_t id );
		bool add_crouch_toggle( std::uint32_t id );
		bool add_quiet_music( std::uint32_t id );
		bool add_scroll_jump( std::uint32_t id );

		// start's steps.
		bool install_page( );
		void set_owners( );
		bool show_keys( );
		bool show_map( );
		void show_editor( );
		bool show_remap( bool search );

		// the page's and Your keys' questions.
		std::vector< custom_actions::step_row_t > step_rows( );
		std::string                               key_labels( const char* command );
		bool                                      capture_key( const char* command );
		bool                                      clear_key( const char* command );
		bool                                      set_condition( std::uint32_t action, settings::condition_t condition );
		setting_id_t                              setting_named( const char* name ) const;

		Ui&                               m_ui;
		Config&                           m_config;
		SampleGameOptions&                m_options;
		custom_actions::CustomActions     m_actions;
		custom_actions::CustomActionsPage m_page;
	};
}
