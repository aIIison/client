#include "game_options_screen.h"

#include "bridge/engine_bridge.h"
#include "client.h"
#include "client/command_arguments.h"
#include "client/game_part.h"
#include "client/part_callbacks.h"
#include "client/settings_part.h"
#include "console.h"
#include "custom_actions/custom_actions.h"
#include "custom_actions/custom_actions_page.h"
#include "kept_options.h"
#include "keyboard_layout.h"
#include "old_keys.h"
#include "settings/keyboard.h"

#include <cstddef>
#include <cstdint>

// the game's own options on Settings' pages, and Keys & mouse. their values are the game's cvars and binds, changed
// through console commands as the stock menu does; the game writes its config itself.
namespace p2sr::game_options {
	namespace {
		// what the player's keyboard says on its keys. the game reads the layout once at its start too.
		void read_keyboard( ) {
			os::layout_key_t  layout[ os::typing_place_count ];
			const std::size_t keys = os::keyboard_layout( layout, os::typing_place_count );

			settings::set_keyboard( layout, keys );
		}

		// p2sr_options: the game options pages' reads and edits (tests/game/options.cfg).
		void options_command( const sdk::CCommand& command ) {
			const auto arguments = arguments_of< 5 >( command );

			g_client.get< GameOptionsScreen >( ).command( command.ArgC( ), arguments.data( ), &console_print_line,
			                                              nullptr );
		}
	}

	void GameOptionsScreen::install( ) {
		read_keyboard( );

		if( !install( client_sources( ), ui( ), client( ).settings( ).m_settings ) ) {
			fail( "the UI refused their document or data" );
			return;
		}

		// Your keys' Go to opens the Settings row or the custom action behind a key.
		owners_t owners{ };
		owners.m_setting = member_callback< &Client::config, &Config::find >;
		owners.m_context = &client( );

		// the custom actions are the page's last section.
		owners.m_action_entries = component_callback< &custom_actions::CustomActionsPage::search_entries >;
		owners.m_show_action    = component_callback< &custom_actions::CustomActionsPage::show_action >;
		owners.m_actions_opened = component_callback< &custom_actions::CustomActionsPage::refresh >;
		owners.m_actions_escape = component_callback< &custom_actions::CustomActionsPage::escape >;
		owners.m_action_steps   = component_callback< &custom_actions::CustomActionsPage::steps_text >;

		set_owners( owners );
	}

	void GameOptionsScreen::first_frame( ) {
		// SDL has the player's layout only once the game's window is there.
		read_keyboard( );

		game( ).add_word_command( "p2sr_options", "Check or change the game options pages",
		                          "refresh|check|set|bind|clear|keys|give", &options_command );
	}

	// the client's old key settings become game binds, and a first start gives Restart its key. at the first frame it
	// would be too early: the game's config runs a second time a little later and starts with unbindall.
	void GameOptionsScreen::move_old_keys( ) {
		// once per session.
		if( m_old_keys_moved )
			return;

		m_old_keys_moved = true;

		// how to read a bind and set one.
		sources_t binds{ };
		binds.m_context = &client( );
		binds.m_binding = engine_callback< &EngineBridge::key_binding >;
		binds.m_command = member_callback< &Client::run_command >;

		// move them.
		move_old_commands( binds );
		const std::size_t moved = game_options::move_old_keys( config( ), binds );

		// tell the player how many keys changed.
		if( moved > 0 )
			console_detail( "[p2sr] binds: %u key%s got the client's commands (the Keys & mouse page lists them)\n",
			                static_cast< unsigned >( moved ), moved == 1 ? "" : "s" );
	}

	sources_t GameOptionsScreen::client_sources( ) const {
		sources_t sources{ };
		sources.m_context = &client( );

		// the game's variables, binds and video mode.
		sources.m_variable   = member_callback< &Client::game, &GamePart::variable_value >;
		sources.m_command    = member_callback< &Client::run_command >;
		sources.m_binding    = engine_callback< &EngineBridge::key_binding >;
		sources.m_video_mode = component_callback< &GameOptionsScreen::video_mode >;
		sources.m_changed    = component_callback< &GameOptionsScreen::option_changed >;

		// the binds of the client's own Settings rows.
		sources.m_setting_text    = component_callback< &GameOptionsScreen::setting_text >;
		sources.m_setting_section = component_callback< &GameOptionsScreen::setting_section >;

		// the player's custom actions get a key row each, and what they do with keys joins Your keys.
		sources.m_actions = &get< custom_actions::CustomActions >( );

		return sources;
	}

	bool GameOptionsScreen::video_mode( video_mode_t& mode ) const {
		const EngineBridge& engine = game( );
		bool                windowed{ };
		bool                borderless{ };

		// does the material system know it?
		if( engine.video_mode( mode.m_width, mode.m_height, windowed, borderless ) ) {
			if( !windowed )
				mode.m_display = display_mode_t::fullscreen;
			else if( borderless )
				mode.m_display = display_mode_t::borderless;
			else
				mode.m_display = display_mode_t::windowed;

			return true;
		}

		// without it (p2sr_status says why), the screen's size.
		view_matrix_t matrix{ };
		float         width{ };
		float         height{ };

		if( !engine.view( matrix, width, height ) )
			return false;

		mode.m_width   = static_cast< std::int32_t >( width );
		mode.m_height  = static_cast< std::int32_t >( height );
		mode.m_display = display_mode_t::unknown;

		return true;
	}

	// a Settings row's binds show its label and description.
	bool GameOptionsScreen::setting_text( const char* setting, const char*& label, const char*& description ) const {
		const Config&         config = this->config( );
		const setting_info_t* info   = config.info( config.find( setting ) );

		if( !info )
			return false;

		label       = info->m_label;
		description = info->m_description;

		return true;
	}

	// the section that holds the row, as its heading says it, for Your keys.
	const char* GameOptionsScreen::setting_section( const char* setting ) const {
		const Config&         config = this->config( );
		const setting_info_t* info   = config.info( config.find( setting ) );

		return info ? settings::section_label( settings::shown_section( *info ) ) : nullptr;
	}

	// a Video page row set variable: kept at once, not only at the next level start.
	void GameOptionsScreen::option_changed( const char* variable, float value ) {
		get< KeptOptions >( ).option_changed( variable, value );
	}
}
