#include "held_values.h"

#include "client.h"
#include "client_callbacks.h"
#include "custom_actions/custom_actions.h"
#include "custom_actions/step_rows.h"
#include "game_options/game_options_screen.h"
#include "text.h"

#include <string>

namespace p2sr::settings {
	void HeldValues::install( ) {
		const held_sources_t sources{ &client( ), component_callback< &HeldValues::read_held >,
		                              component_callback< &HeldValues::send_held > };

		if( !install( config( ), sources ) )
			fail( "the config refused their setting" );

		listen< &HeldValues::on_frame >( );
		listen< &HeldValues::on_level_start >( );
	}

	void HeldValues::on_frame( const frame_event_t& event ) {
		frame( event.m_state->m_loading );
	}

	// the config has run for good.
	void HeldValues::on_level_start( const level_start_event_t& ) {
		end_record( );
	}

	// what a snap or a custom action held as the last game ended.
	void HeldValues::first_frame( ) {
		put_back_record( );
	}

	bool HeldValues::read_held( held_kind_t kind, const char* name, std::string& text ) {
		using custom_actions::CustomActions;

		if( kind == held_kind_t::row )
			return get< CustomActions >( ).read_step( { custom_actions::step_kind_t::setting, name, "" }, text );

		if( const sdk::ConVar* const variable = game( ).find_variable( name ) ) {
			text = variable->GetString( );
			return true;
		}

		// a row with a command of the client's behind it.
		float value{ };

		if( !client( ).variable_value( name, value ) )
			return false;

		text = format_decimal( value );
		return true;
	}

	bool HeldValues::send_held( held_kind_t kind, const char* name, const char* text, bool locks ) {
		custom_actions::CustomActions& actions = get< custom_actions::CustomActions >( );

		if( kind == held_kind_t::row ) {
			const custom_actions::step_t step{ custom_actions::step_kind_t::setting, name, "" };

			return locks ? actions.write_step( step, text ) : custom_actions::store_row( config( ), step, text );
		}

		const std::string command = std::string{ name } + " \"" + text + "\"";

		if( !actions.run_step_command( command.c_str( ) ) )
			return false;

		// the video options are in a file of their own.
		const game_options::GameOptionsModel& options = get< game_options::GameOptionsScreen >( ).model( );

		if( options.in_video_config( options.find( name ) ) )
			client( ).run_command( "mat_savechanges" );

		return true;
	}
}
