#include "custom_actions.h"

#include "bridge/engine_bridge.h"
#include "client.h"
#include "client_callbacks.h"
#include "console.h"
#include "console_commands.h"
#include "custom_actions_page.h"
#include "demos/demo_stamps.h"
#include "game_options/game_options_screen.h"
#include "key_runs.h"
#include "report.h"
#include "settings/feature_settings.h"
#include "settings/open_settings.h"
#include "step_rows.h"

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

// the custom actions in the client: a step goes in as the row's own control does, a game action as a console command.
namespace p2sr::custom_actions {
	namespace {
		// the player's custom actions by number; the client's console shows their names beside it.
		int complete_actions( const char* line, CompletionLines::lines_t lines ) {
			CompletionLines offered{ line, lines };

			for( const action_t& action : g_client.get< CustomActions >( ).actions( ) )
				offered.offer( std::to_string( action.m_id ) );

			return offered.count( );
		}

		// +p2sr_action <id>: a custom action's key. the engine adds the key's code, and runs the '-' command with
		// the same id when the key goes up.
		void custom_action_command( const sdk::CCommand& command ) {
			const char*       name    = command.Arg( 0 );
			const bool        pressed = name[ 0 ] == '+';
			const std::string bind    = std::string{ press_command } + " " + command.Arg( 1 );
			std::uint32_t     id{ };

			if( !parse_action_bind( bind.c_str( ), id ) ) {
				console_print( "[p2sr] %s: give an action's number: %s <id>\n", name, press_command );
				return;
			}

			const std::int32_t key = std::atoi( command.Arg( 2 ) );

			switch( g_client.get< CustomActions >( ).press( id, pressed, key ) ) {
			case pressed_t::applied:
				console_detail( "[p2sr] custom action %u: set\n", id );
				break;

			case pressed_t::restored:
				console_detail( "[p2sr] custom action %u: put back\n", id );
				break;

			case pressed_t::released:
				console_detail( "[p2sr] custom action %u: let go\n", id );
				break;

			case pressed_t::elsewhere:
				console_detail( "[p2sr] custom action %u: not here (only in...)\n", id );
				break;

			case pressed_t::unknown:
				console_print( "[p2sr] custom action %u: there is no such action\n", id );
				break;

			case pressed_t::nothing:
				break;
			}
		}

		// anything but hold or toggle is press.
		mode_t action_mode( const std::string& name ) {
			if( name == "hold" )
				return mode_t::hold;

			if( name == "toggle" )
				return mode_t::toggle;

			return mode_t::press;
		}

		// p2sr_test_remap <hold|toggle|press> <key> <+action>: makes a custom action with one "Key
		// does..." step, and prints its number for +p2sr_action (tests/game/key_remap.cfg).
		void test_remap_command( const sdk::CCommand& command ) {
			CustomActions& actions = g_client.get< CustomActions >( );

			// the action.
			const std::string   name = actions.free_name( "Test remap" );
			const std::uint32_t id   = actions.add( name.c_str( ) );

			// its step.
			step_t step{ };

			step.m_kind  = step_kind_t::key_remap;
			step.m_row   = command.Arg( 2 );
			step.m_value = command.Arg( 3 );

			const mode_t mode = action_mode( command.Arg( 1 ) );
			const bool   made = id && actions.set_mode( id, mode ) && actions.add_step( id, step );

			console_print(
			    made ? "[p2sr] test remap: action %u\n" : "[p2sr] test remap: couldn't make the action (%u)\n", id );
		}
	}

	// -- the actions --

	void CustomActions::install( ) {
		targets_t targets{ };
		targets.m_context = &client( );

		// a step goes in as the row's own control does, a game action as a console command.
		targets.m_read    = component_callback< &CustomActions::read_step >;
		targets.m_write   = component_callback< &CustomActions::write_step >;
		targets.m_command = component_callback< &CustomActions::run_step_command >;

		// what goes back once a toggle or a hold ends.
		targets.m_sent = component_callback< &CustomActions::sent_text >;
		targets.m_held = &get< settings::HeldValues >( );

		// the keys the actions have themselves, and where the player is, for an action's place.
		targets.m_filter  = component_callback< &KeyRuns::filter_keys >;
		targets.m_here    = component_callback< &settings::FeatureSettings::here >;
		targets.m_playing = component_callback< &KeyRuns::playing >;

		// the demos have each run, and what could run.
		targets.m_ran   = component_callback< &CustomActions::action_ran >;
		targets.m_ready = component_callback< &CustomActions::action_ready >;

		set_targets( targets );

		// load the player's actions.
		if( !install( config( ), client( ).user_data( ) ) ) {
			fail( "the config refused their setting" );
			return;
		}

		// a number's two values, once chosen, wait for their key on Keys & mouse.
		get< settings::OpenSettings >( ).screen( ).set_value_capture(
		    component_callback< &game_options::GameOptionsScreen::capture_setting_bind >, &client( ) );
	}

	bool CustomActions::read_step( const step_t& step, std::string& value ) {
		return custom_actions::read_step( config( ), get< game_options::GameOptionsScreen >( ).model( ), step, value );
	}

	// the actions that are on, and how many could run. what each of those does, and what one did as it ran, are records
	// of their own (docs/verification.md, 0x83).
	void CustomActions::report( Report& report ) const {
		// room for the most there can be, each with its comma.
		char        ids[ max_actions * 11 + 1 ]{ };
		std::size_t size{ };

		for( const active_t& active : m_active ) {
			const int written = std::snprintf( ids + size, sizeof( ids ) - size, size ? ",%u" : "%u", active.m_id );
			size              = std::min( size + static_cast< std::size_t >( written ), sizeof( ids ) - 1 );
		}

		report.state( "custom_actions", m_active.empty( ) ? "none" : "active" );
		report.value( "count", static_cast< int >( m_active.size( ) ) );
		report.value( "actions", ids );
		report.value( "can_run", static_cast< int >( m_ready.size( ) ) );

		m_remaps.report( report );
	}

	command_asker_t CustomActions::step_source( ) const noexcept {
		const std::uint32_t action = running( );

		if( action == 0 )
			return { command_origin_t::client };

		return { command_origin_t::action, static_cast< std::int32_t >( action ) };
	}

	bool CustomActions::run_step_command( const char* command ) {
		const CommandWatch::SourceScope from{ game( ).command_watch( ), step_source( ) };

		return client( ).run_command( command );
	}

	void CustomActions::action_ran( const run_t& run ) {
		get< demos::DemoStamps >( ).action_ran( run.m_action->m_id, run_text( run ) );
	}

	void CustomActions::action_ready( const ready_action_t& action ) {
		get< demos::DemoStamps >( ).action_ran( action.m_id, action.m_text );
	}

	bool CustomActions::write_step( const step_t& step, const char* value ) {
		const CommandWatch::SourceScope from{ game( ).command_watch( ), step_source( ) };

		return custom_actions::write_step( config( ), get< settings::OpenSettings >( ).screen( ).model( ), get< game_options::GameOptionsScreen >( ).model( ), step,
		                                   value );
	}

	bool CustomActions::sent_text( const step_t& step, std::string& text ) {
		return custom_actions::sent_text( config( ), get< game_options::GameOptionsScreen >( ).model( ), step, text );
	}

	void CustomActions::first_frame( ) {
		game( ).add_command( press_command, "Run a custom action, as its key on Keys & mouse does: +p2sr_action <id>.",
		                     &custom_action_command, &complete_actions );

		game( ).add_command( release_command, "Let go of +p2sr_action: a held action puts its values back.",
		                     &custom_action_command );

		if( client( ).test_mode( ) )
			game( ).add_command(
			    "p2sr_test_remap",
			    "Make a custom action of one Key does step (test mode only): p2sr_test_remap <press|toggle|hold> "
			    "<key> <+action>.",
			    &test_remap_command );
	}

	// -- their page, on Keys & mouse --

	void CustomActionsPage::install( ) {
		page_sources_t sources{ };

		// what they work with.
		sources.m_ui      = &ui( );
		sources.m_actions = &get< CustomActions >( );
		sources.m_context = &client( );
		sources.m_rows    = component_callback< &CustomActionsPage::client_rows >;

		// an action's keys, which are bound on the key map.
		sources.m_keys = component_callback< &CustomActionsPage::key_labels >;
		sources.m_capture =
		    component_callback< &game_options::GameOptionsScreen::capture_setting_bind >;
		sources.m_unbind =
		    component_callback< &game_options::GameOptionsScreen::clear_setting_bind >;
		sources.m_set_condition =
		    component_callback< &game_options::GameOptionsScreen::set_action_condition >;

		if( !install( sources ) )
			fail( "the UI refused their data" );
	}

	// every row a step can set, as the page has it. the game isn't read again: a bind just sent is only queued there,
	// so that would bring back the key from before the edit.
	std::vector< step_row_t > CustomActionsPage::client_rows( ) {
		return step_rows( config( ), get< game_options::GameOptionsScreen >( ).model( ) );
	}

	std::string CustomActionsPage::key_labels( const char* command ) {
		return get< game_options::GameOptionsScreen >( ).model( ).key_labels_of( command );
	}
}
