#include "tools_part.h"

#include "boards/demo_watch.h"
#include "boards/playback.h"
#include "chat_takeover.h"
#include "config.h"
#include "coop/chat.h"
#include "coop/coop_lobby_screen.h"
#include "coop/host_swap.h"
#include "demos/demo_commands.h"
#include "demos/demo_start.h"
#include "demos/demo_values.h"
#include "demos/demos_screen.h"
#include "demos/watched_run.h"
#include "feature_table.h"
#include "fullgame/fullgame.h"
#include "game_part.h"
#include "game_state.h"
#include "hud_part.h"
#include "import/livesplit_import.h"
#include "import/sar_import_screen.h"
#include "leaderboard_guard.h"
#include "loading/boot_screen.h"
#include "loading/loading_screen.h"
#include "match_lobby.h"
#include "menus_part.h"
#include "modpacks/modpacks_page.h"
#include "mods_screen.h"
#include "recorded_partner/recorded_partner.h"
#include "run/run_mode.h"
#include "run/timer.h"
#include "settings/settings_model.h"
#include "settings_part.h"
#include "ui.h"
#include "ui_backend.h"

#include <cstddef>
#include <cstdint>
#include <string>

namespace p2sr {

	namespace {
		// where the player is, for the routes and rows by place.
		void where_player( void* client, settings::here_t& here, bool& challenge, std::string& category ) {
			const Client&       self  = *static_cast< const Client* >( client );
			const game_state_t& state = self.game_state( );
			settings::play_t    play{ };
			play.m_in_level = state.m_map[ 0 ] != '\0';
			play.m_coop = play.m_in_level && ( cm::coop_map( state.m_map ) || state.m_coop_role != coop_role_t::none );
			play.m_blue = state.m_coop_role != coop_role_t::guest;
			play.m_orange         = state.m_coop_role == coop_role_t::guest || state.m_splitscreen;
			play.m_challenge_mode = state.m_challenge_mode;
			play.m_practice       = self.mode( ) == run_mode_t::practice;
			here.m_possible       = settings::possible_conditions( play );
			here.m_map            = state.m_map;
			challenge             = state.m_challenge_mode;
			category = viewsnaps::srconfigs_category( state.m_challenge_mode, play.m_coop, self.solo_coop_run( ) );
		}

		// what the game would get of these raw reads.
		bool divide_reads( void* client, const std::int32_t* raw, std::size_t reads, std::int32_t* game ) {
			const RawMouse& mouse = static_cast< const Client* >( client )->game( ).m_fixes.raw_mouse( );
			CountDivider    probe = mouse.count_divider( );
			for( std::size_t read = 0; read < reads; ++read ) {
				int x = raw[ read * 2 ];
				int y = raw[ read * 2 + 1 ];
				probe.apply( x, y );
				game[ read * 2 ]     = x;
				game[ read * 2 + 1 ] = y;
			}
			return mouse.divider_installed( );
		}
	}

	void ToolsPart::install_viewsnaps( ) {
		// viewsnaps (docs/viewsnaps-plan.md): the count divider is the game's
		// mouse read's (platform/raw_mouse.h).
		viewsnaps::sources_t snap_sources{ };
		const std::string    user_routes = m_client->user_data( ) + "/viewsnaps/user";
		snap_sources.m_events            = &m_client->events( );
		snap_sources.m_config            = &m_client->config( );
		snap_sources.m_context           = m_client;
		snap_sources.m_base_folder       = viewsnap_base( ).c_str( );
		snap_sources.m_user_folder       = user_routes.c_str( );
		snap_sources.m_run               = member_callback< &Client::run_command >;
		snap_sources.m_cvar              = member_callback< &Client::game, &GamePart::variable_value >;
		snap_sources.m_cvar_text         = member_callback< &Client::game, &GamePart::variable_text >;
		snap_sources.m_toast             = []( void* client, const char* text, bool warning ) {
            static_cast< Client* >( client )->ui( ).toast( text, warning ? toast_t::warning : toast_t::info );
		};
		snap_sources.m_where = &where_player;

		// +zoom (IN_ZOOM, 1 << 19 in the public SDK's in_buttons.h).
		snap_sources.m_zoomed = []( void* client ) {
			return ( static_cast< const Client* >( client )->game_state( ).m_player.m_buttons & ( 1u << 19 ) ) != 0;
		};

		// the fixes install at the first frame (fixes_installed): until the
		// read is hooked the row is unavailable, so these aren't called.
		snap_sources.m_set_divider = []( void* client, std::uint32_t x, std::uint32_t y ) {
			static_cast< Client* >( client )->game( ).m_fixes.raw_mouse( ).set_count_divider( x, y );
		};
		snap_sources.m_divide = &divide_reads;
		snap_sources.m_view   = []( void* client, float& pitch, float& yaw ) {
            const game_state_t& state = static_cast< const Client* >( client )->game_state( );
            pitch                     = state.m_player.m_angles.m_x;
            yaw                       = state.m_player.m_angles.m_y;
            return state.m_map[ 0 ] != '\0' && state.m_player.m_known;
		};
		snap_sources.m_hint = []( void* client, const viewsnaps::hint_view_t& view ) {
			static_cast< Client* >( client )->hud( ).m_viewsnap_hud.show( view );
		};
		m_viewsnaps_ready = m_viewsnaps.install( snap_sources );

		m_client->require( m_viewsnaps_ready,
		                   "viewsnaps couldn't start: their settings or listeners couldn't be added" );
	}

	const std::string& ToolsPart::viewsnap_base( ) {
		if( m_viewsnap_base.empty( ) )
			m_viewsnap_base = viewsnaps::base_to_read( ( Client::core_folder( ) + "/viewsnaps/base" ).c_str( ),
			                                           m_client->user_data( ).c_str( ) );
		return m_viewsnap_base;
	}

	bool ToolsPart::open_viewsnap_editor( ) {
		if( !m_viewsnaps_panel.open( ) )
			return false;

		m_client->menus( ).m_session_panel.close( );
		if( m_client->menus( ).m_pause.showing( ) )
			m_client->menus( ).m_pause.close( );
		if( m_client->ui( ).showing( settings::SettingsScreen::screen_id ) )
			m_client->settings( ).m_settings.close( );
		m_client->menus( ).resume_game( );
		return true;
	}

	void ToolsPart::install_viewsnaps_pages( ) {
		// the viewsnap route editor panel (docs/viewsnaps-plan.md): the routes and Record
		// snap from this view; Edit viewsnaps on Session settings' Practice tools heading opens it.
		m_client->require( m_viewsnaps_panel.install(
		                       { &m_client->ui( ), &m_viewsnaps,
		                         member_callback< &Client::game, &GamePart::m_engine, &EngineBridge::key_binding >,
		                         m_client, m_client->user_data( ).c_str( ) } ),
		                   "the viewsnap route editor couldn't start: the UI refused its document or data" );

		// the Viewsnaps page, like the Triggers page: the viewsnap rows, then every map's routes.
		const std::string         user_routes = m_client->user_data( ) + "/viewsnaps/user";
		viewsnaps::page_sources_t page{ };
		page.m_ui          = &m_client->ui( );
		page.m_events      = &m_client->events( );
		page.m_settings    = &m_client->settings( ).m_settings;
		page.m_config      = &m_client->config( );
		page.m_viewsnaps   = &m_viewsnaps;
		page.m_base_folder = viewsnap_base( ).c_str( );
		page.m_user_folder = user_routes.c_str( );
		page.m_state       = &m_client->game_state( );
		page.m_edit        = member_callback< &Client::tools, &ToolsPart::open_viewsnap_editor >;
		page.m_context     = m_client;
		m_client->require( m_viewsnaps_page.install( page ),
		                   "the Viewsnaps page couldn't start: the UI refused its document or data" );
	}
}
