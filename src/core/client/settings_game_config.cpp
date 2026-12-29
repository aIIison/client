#include "settings_part.h"

#include "config.h"
#include "events.h"
#include "game_options/cvar_rows.h"
#include "game_options/kept_options.h"
#include "game_part.h"
#include "game_state.h"
#include "settings/held_values.h"
#include "ui.h"

#include <iterator>
#include <utility>
#include <vector>

// the game's config.cfg: when it is written, and what the client holds only for a while, which stays out of it.
namespace p2sr {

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

	bool SettingsPart::install_game_config( ) {
		EngineBridge& engine = m_client->game( ).m_engine;

		engine.game_config( ).set_held( settings_callback< &SettingsPart::add_held_cvars >, m_client );

		// a savestate's load leaves these too: the options the client keeps, and its rows' cvars.
		std::vector< const char* > names{ std::begin( row_cvars ), std::end( row_cvars ) };

		for( const game_options::kept_option_t& option : game_options::kept_options )
			names.push_back( option.m_option->m_cvar );

		engine.set_kept_variables( std::move( names ) );

		Events& events = m_client->events( );

		return events.add_listener< frame_event_t >( settings_callback< &SettingsPart::write_game_config >,
		                                             m_client ) &&
		       events.add_listener< client_shutdown_event_t >( settings_callback< &SettingsPart::end_game_config >,
		                                                       m_client );
	}

	void SettingsPart::write_game_config( const frame_event_t& event ) {
		const game_state_t& state = *event.m_state;

		m_client->get< settings::HeldValues >( ).frame( state.m_loading );

		// a demo may set what it likes; a load is no time to look.
		const bool in_menu = !state.m_map[ 0 ] || state.m_paused ||
		                     m_client->ui( ).showing( settings::SettingsScreen::screen_id );
		const bool resting = in_menu && !state.m_loading && !state.m_demo_playback;

		if( resting != m_config_resting ) {
			m_config_resting = resting;
			m_config_closing = !resting;
			m_config_wait    = 0.0f;
		}

		if( !resting && !m_config_closing )
			return;

		m_config_wait += event.m_frame_time;

		if( m_config_wait < ( resting ? resting_wait : closing_wait ) )
			return;

		m_config_wait    = 0.0f;
		m_config_closing = false;

		m_client->game( ).m_engine.game_config( ).write_changes( resting );
	}

	void SettingsPart::add_held_cvars( player_cvars_t& held ) {
		m_client->game( ).m_engine.add_held_name( held );
		m_client->game( ).m_engine.captions( ).add_held( held );
		m_client->get< settings::HeldValues >( ).add_held( held );
	}

	// the game has written its config already (docs/re/loads.md), and commands sent from here on never run: what
	// goes back now is the client's own. a held option keeps its record for the next start.
	void SettingsPart::end_game_config( const client_shutdown_event_t& ) {
		settings::HeldValues& held = m_client->get< settings::HeldValues >( );

		held.look( );
		m_client->get< game_options::KeptOptions >( ).remember( );

		held.end_rows( );
		m_client->get< game_options::CvarRows >( ).restore( );

		m_client->config( ).save( );
	}
}
