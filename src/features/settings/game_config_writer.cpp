#include "game_config_writer.h"

#include "bridge/engine_bridge.h"
#include "client.h"
#include "client_callbacks.h"
#include "game_options/cvar_rows.h"
#include "game_options/kept_options.h"
#include "held_values.h"
#include "settings_screen.h"
#include "ui.h"
#include "values_by_place.h"

#include <iterator>
#include <utility>
#include <vector>

namespace p2sr::settings {
	namespace {
		// in a menu, how often a change is looked for; and how long after it closes, so the commands its last
		// edits queued have run.
		constexpr float resting_wait{ 1.0f };
		constexpr float closing_wait{ 0.1f };

		// the cvars the client's rows set that the game doesn't archive (game_options/cvar_rows.h).
		constexpr const char* row_cvars[]{
		    "cl_forwardspeed",
		    "cl_backspeed",
		    "cl_sidespeed",
		    "mat_ambient_light_r",
		    "mat_ambient_light_g",
		    "mat_ambient_light_b",
		    "sv_player_funnel_into_portals",
		    "ss_pipsplit",
		};
	}

	GameConfigWriter::GameConfigWriter( ) : SelfAdding{ "game_config", stage_t::start } {
		after< ValuesByPlace >( );
	}

	void GameConfigWriter::install( ) {
		// a test run never writes the player's own config.
		if( client( ).test_mode( ) )
			game( ).keep_config_out_of_cloud( );

		game( ).game_config( ).set_held( component_callback< &GameConfigWriter::add_held_cvars >, &client( ) );

		// a savestate's load leaves these too: the options the client keeps, and its rows' cvars.
		std::vector< const char* > names{ std::begin( row_cvars ), std::end( row_cvars ) };

		for( const game_options::kept_option_t& option : game_options::kept_options )
			names.push_back( option.m_option->m_cvar );

		game( ).set_kept_variables( std::move( names ) );

		m_wait    = 0.0f;
		m_resting = false;
		m_closing = false;

		listen< &GameConfigWriter::on_frame >( );
		listen< &GameConfigWriter::on_level_end >( );
		listen< &GameConfigWriter::on_client_shutdown >( );
	}

	void GameConfigWriter::on_frame( const frame_event_t& event ) {
		const game_state_t& state = *event.m_state;

		// a demo may set what it likes; a load is no time to look.
		const bool in_menu = !state.m_map[ 0 ] || state.m_paused ||
		                     ui( ).showing( SettingsScreen::screen_id );
		const bool resting = in_menu && !state.m_loading && !state.m_demo_playback;

		if( resting != m_resting ) {
			m_resting = resting;
			m_closing = !resting;
			m_wait    = 0.0f;
		}

		if( !resting && !m_closing )
			return;

		m_wait += event.m_frame_time;

		if( m_wait < ( resting ? resting_wait : closing_wait ) )
			return;

		m_wait    = 0.0f;
		m_closing = false;

		game( ).game_config( ).write_changes( resting );
	}

	void GameConfigWriter::on_level_end( const level_end_event_t& ) {
		get< HeldValues >( ).look( );

		// the load that follows hides the write. a demo may set what it likes.
		if( !client( ).game_state( ).m_demo_playback )
			game( ).game_config( ).write_changes( false );
	}

	void GameConfigWriter::add_held_cvars( player_cvars_t& held ) {
		game( ).add_held_name( held );
		game( ).captions( ).add_held( held );
		get< HeldValues >( ).add_held( held );
	}

	// the game has written its config already (docs/re/loads.md), and commands sent from here on never run: what
	// goes back now is the client's own. a held option keeps its record for the next start.
	void GameConfigWriter::on_client_shutdown( const client_shutdown_event_t& ) {
		HeldValues& held = get< HeldValues >( );

		held.look( );
		get< game_options::KeptOptions >( ).remember( );

		held.end_rows( );
		get< game_options::CvarRows >( ).restore( );

		config( ).save( );
	}
}
