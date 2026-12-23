#include "tools_part.h"

#include "clock.h"
#include "feature_table.h"
#include "game_part.h"
#include "menus_part.h"
#include "part_callbacks.h"
#include "run_part.h"
#include "settings_part.h"
#include "ui.h"
#include "version.h"

// split triggers, their editor and page, and the sets the client ships.
namespace p2sr {

	// -- split triggers --

	// a map's set is read when the map loads: the user's file, else the shipped one (docs/triggers.md).
	void ToolsPart::install_triggers( ) {
		if( !m_client->feature_available( feature_t::cm_timer ) ) {
			m_client->require( feature_t::triggers, false,
			                   "triggers unavailable: they split the CM timer, which couldn't start" );
			return;
		}

		timer::Timer& timer     = m_client->run( ).m_timer;
		const bool    installed = m_triggers.install( m_client->events( ), triggers::timer_listener( timer ) );

		m_client->require( feature_t::triggers, installed,
		                   "triggers couldn't start: no room for their event listeners" );
	}

	// the shipped sets are copied into user data by a worker, which never touches user/.
	// newer ones are then fetched once a day, unless the setting is off.
	void ToolsPart::install_base_sets( ) {
		const std::string core      = Client::core_folder( );
		const std::string triggers  = core + "/triggers/base";
		const std::string viewsnaps = core + "/viewsnaps/base";
		const char*       user_data = m_client->user_data( ).c_str( );

		const upstream::options_t online{ nullptr, nullptr, user_agent( ), unix_time( ), nullptr };

		const bool update_triggers = triggers::base_updates_enabled( m_client->config( ) );
		m_base_triggers.start( triggers.c_str( ), user_data, update_triggers ? &online : nullptr );

		// a new set of viewsnap routes is read at the next start.
		const bool update_viewsnaps = viewsnaps::base_updates_enabled( m_client->config( ) );
		m_base_viewsnaps.start( viewsnaps.c_str( ), user_data, update_viewsnaps ? &online : nullptr );
	}

	// -- the trigger editor --

	void ToolsPart::install_trigger_tools( ) {
		const bool installed = m_trigger_tools.install( trigger_sources( ) );

		m_client->require( feature_t::trigger_editor, installed,
		                   "trigger_editor couldn't start: its keys, listener or panel were refused" );
		m_client->require( feature_t::trigger_view, installed,
		                   "trigger_view couldn't start: the trigger editor's tools were refused" );

		if( m_client->feature_available( feature_t::settings_screen ) )
			install_triggers_page( );
	}

	triggers::tools_sources_t ToolsPart::trigger_sources( ) const {
		GamePart& game = m_client->game( );

		triggers::tools_sources_t sources{ };
		sources.m_context = m_client;

		sources.m_events    = &m_client->events( );
		sources.m_config    = &m_client->config( );
		sources.m_state     = &m_client->game_state( );
		sources.m_user_data = m_client->user_data( ).c_str( );
		sources.m_ui        = game.m_render.installed( ) ? &m_client->ui( ) : nullptr;
		sources.m_draw      = game.m_screen_lines ? &game.m_engine.world_draw( ) : nullptr;

		sources.m_binding      = engine_callback< &EngineBridge::key_binding >;
		sources.m_view         = engine_callback< &EngineBridge::view >;
		sources.m_map_entities = engine_callback< &EngineBridge::map_entities >;

		sources.m_mode     = member_callback< &Client::mode >;
		sources.m_set_view = tools_callback< &ToolsPart::set_trigger_view >;
		sources.m_reload   = tools_callback< &ToolsPart::reload_triggers >;

		return sources;
	}

	bool ToolsPart::set_trigger_view( bool on ) {
		return m_client->set_feature( feature_t::trigger_view, on ? 1 : 0 );
	}

	// a set was saved: it is read at once, for the next attempt.
	void ToolsPart::reload_triggers( ) {
		m_client->run( ).map_loaded( m_client->game_state( ).m_map );
		m_trigger_tools.refresh_view( );
	}

	bool ToolsPart::open_trigger_editor( ) {
		if( !m_trigger_tools.edit( ) )
			return false;

		close_pause_and_settings( );
		m_triggers_page.close( );

		m_client->menus( ).resume_game( );
		return true;
	}

	// an editor shows over the running game.
	void ToolsPart::close_pause_and_settings( ) {
		pause::PauseScreen&       pause    = m_client->menus( ).m_pause;
		settings::SettingsScreen& settings = m_client->settings( ).m_settings;

		if( pause.showing( ) )
			pause.close( );

		if( m_client->ui( ).showing( settings::SettingsScreen::screen_id ) )
			settings.close( );
	}

	// -- the Triggers page in Settings --

	void ToolsPart::install_triggers_page( ) {
		const bool installed = m_triggers_page.install( triggers_page_sources( ) );

		m_client->require( installed, "the Triggers page couldn't start: the UI refused its document or data" );
	}

	triggers::page_sources_t ToolsPart::triggers_page_sources( ) const {
		triggers::page_sources_t sources{ };
		sources.m_context = m_client;

		sources.m_ui        = &m_client->ui( );
		sources.m_events    = &m_client->events( );
		sources.m_settings  = &m_client->settings( ).m_settings;
		sources.m_state     = &m_client->game_state( );
		sources.m_user_data = m_client->user_data( ).c_str( );

		sources.m_edit   = tools_callback< &ToolsPart::open_trigger_editor >;
		sources.m_reload = tools_callback< &ToolsPart::reload_triggers >;

		return sources;
	}
}
