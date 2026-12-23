#include "tools_part.h"

#include "boards/playback.h"
#include "clock.h"
#include "coop/chat.h"
#include "coop/coop_link.h"
#include "coop/coop_lobby_screen.h"
#include "coop/host_swap.h"
#include "demos/demo_commands.h"
#include "demos/demo_stamps.h"
#include "demos/demos.h"
#include "demos/demos_screen.h"
#include "demos/engine_demo_recorder.h"
#include "feature_table.h"
#include "game_part.h"
#include "hud/crosshair.h"
#include "hud/hud.h"
#include "hud/hud_editor.h"
#include "import/livesplit_import.h"
#include "import/sar_import_screen.h"
#include "loading/boot_screen.h"
#include "loading/loading_screen.h"
#include "match_lobby.h"
#include "menus_part.h"
#include "mod_loader.h"
#include "modpacks/modpacks_page.h"
#include "mods_screen.h"
#include "recorded_partner/recorded_partner.h"
#include "run_part.h"
#include "settings_part.h"
#include "ui.h"
#include "version.h"

namespace p2sr {

	namespace {
		// a set was saved: the matcher reads it at once, for the next attempt.
		void reload_triggers( void* context ) {
			auto& client = *static_cast< Client* >( context );
			client.run( ).map_loaded( client.game_state( ).m_map );
			client.tools( ).m_trigger_tools.refresh_view( );
		}
	}

	void ToolsPart::install_triggers( ) {
		// split triggers split that timer. a map's set is read when the map
		// loads: the user's file, else the base set (docs/triggers.md).
		const bool timer_ready = m_client->feature_available( feature_t::cm_timer );

		m_client->require( feature_t::triggers,
		                   timer_ready && m_triggers.install( m_client->events( ),
		                                                      triggers::timer_listener( m_client->run( ).m_timer ) ),
		                   timer_ready ? "triggers couldn't start: no room for their event listeners"
		                               : "triggers unavailable: they split the CM timer, which couldn't start" );
	}

	void ToolsPart::install_base_sets( ) {
		// the shipped base sets are copied into user data on a worker; user/ is never touched.
		// then, unless the setting is off, newer upstream sets are fetched online once a day.
		const upstream::options_t update{ nullptr, nullptr, user_agent( ), unix_time( ), nullptr };
		m_base_triggers.start( ( Client::core_folder( ) + "/triggers/base" ).c_str( ), m_client->user_data( ).c_str( ),
		                       triggers::base_updates_enabled( m_client->config( ) ) ? &update : nullptr );

		// the viewsnap base routes the same way (srconfigs); a new set is read at the next start.
		m_base_viewsnaps.start( ( Client::core_folder( ) + "/viewsnaps/base" ).c_str( ),
		                        m_client->user_data( ).c_str( ),
		                        viewsnaps::base_updates_enabled( m_client->config( ) ) ? &update : nullptr );
	}

	// the trigger editor and the trigger view: zones drawn in the world
	// through the bridge, p2sr_trigger from the game's binds, and a save that the
	// matcher reads at once (map_loaded again), so the next attempt uses
	// it. the Triggers page joins Settings and works in both modes.
	void ToolsPart::install_trigger_tools( ) {
		triggers::tools_sources_t trigger_sources{ };
		trigger_sources.m_events    = &m_client->events( );
		trigger_sources.m_binding   = member_callback< &Client::game, &GamePart::m_engine, &EngineBridge::key_binding >;
		trigger_sources.m_ui        = m_client->game( ).m_render.installed( ) ? &m_client->ui( ) : nullptr;
		trigger_sources.m_state     = &m_client->game_state( );
		trigger_sources.m_user_data = m_client->user_data( ).c_str( );
		trigger_sources.m_draw = m_client->game( ).m_screen_lines ? &m_client->game( ).m_engine.world_draw( ) : nullptr;
		trigger_sources.m_config   = &m_client->config( );
		trigger_sources.m_view     = member_callback< &Client::game, &GamePart::m_engine, &EngineBridge::view >;
		trigger_sources.m_mode     = member_callback< &Client::mode >;
		trigger_sources.m_set_view = []( void* context, bool on ) {
			return static_cast< Client* >( context )->set_feature( feature_t::trigger_view, on ? 1 : 0 );
		};
		trigger_sources.m_reload = &reload_triggers;
		trigger_sources.m_map_entities =
		    member_callback< &Client::game, &GamePart::m_engine, &EngineBridge::map_entities >;
		trigger_sources.m_context = m_client;
		const bool tools_ready    = m_trigger_tools.install( trigger_sources );

		m_client->require( feature_t::trigger_editor, tools_ready,
		                   "trigger_editor couldn't start: its keys, listener or panel were refused" );

		m_client->require( feature_t::trigger_view, tools_ready,
		                   "trigger_view couldn't start: the trigger editor's tools were refused" );
		if( m_client->feature_available( feature_t::settings_screen ) ) {
			triggers::page_sources_t page_sources{ };
			page_sources.m_ui        = &m_client->ui( );
			page_sources.m_events    = &m_client->events( );
			page_sources.m_settings  = &m_client->settings( ).m_settings;
			page_sources.m_user_data = m_client->user_data( ).c_str( );
			page_sources.m_state     = &m_client->game_state( );
			page_sources.m_reload    = &reload_triggers;
			page_sources.m_edit      = member_callback< &Client::tools, &ToolsPart::open_trigger_editor >;
			page_sources.m_context   = m_client;
			m_client->require( m_triggers_page.install( page_sources ),
			                   "the Triggers page couldn't start: the UI refused its document or data" );
		}
	}

	bool ToolsPart::open_trigger_editor( ) {
		if( !m_trigger_tools.edit( ) )
			return false;

		if( m_client->menus( ).m_pause.showing( ) )
			m_client->menus( ).m_pause.close( );
		if( m_client->ui( ).showing( settings::SettingsScreen::screen_id ) )
			m_client->settings( ).m_settings.close( );
		m_triggers_page.close( );
		m_client->menus( ).resume_game( );
		return true;
	}
}
