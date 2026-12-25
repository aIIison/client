#include "tools_part.h"

#include "core_start.h"
#include "feature_table.h"
#include "game_part.h"
#include "game_state.h"
#include "hud_part.h"
#include "menus_part.h"
#include "part_callbacks.h"
#include "run/run_mode.h"
#include "settings_part.h"
#include "ui.h"

#include <cstddef>
#include <cstdint>
#include <string>

// viewsnaps, their route editor and their page (docs/viewsnaps-plan.md).
namespace p2sr {

	void ToolsPart::install_viewsnaps( ) {
		m_user_routes     = m_client->user_data( ) + "/viewsnaps/user";
		m_viewsnaps_ready = m_viewsnaps.install( viewsnap_sources( ) );

		m_client->require( m_viewsnaps_ready,
		                   "viewsnaps couldn't start: their settings or listeners couldn't be added" );

		// the player's own files that can't be read, as the Viewsnaps page names them.
		for( const viewsnaps::broken_file_t& file : m_viewsnaps.broken_files( ) )
			early_log( "[p2sr] viewsnaps: %s", viewsnaps::broken_text( file ).c_str( ) );
	}

	viewsnaps::sources_t ToolsPart::viewsnap_sources( ) {
		viewsnaps::sources_t sources{ };
		sources.m_context = m_client;

		// what they follow, and where the routes are.
		sources.m_events      = &m_client->events( );
		sources.m_config      = &m_client->config( );
		sources.m_base_folder = viewsnap_base( ).c_str( );
		sources.m_user_folder = m_user_routes.c_str( );

		// the game's console.
		sources.m_run  = member_callback< &Client::run_command >;
		sources.m_cvar = member_callback< &Client::game, &GamePart::variable_value >;
		sources.m_held = &m_client->settings( ).m_held_values;

		// the player.
		sources.m_where    = tools_part_callback< &ToolsPart::where_player >;
		sources.m_view     = tools_part_callback< &ToolsPart::player_view >;
		sources.m_zoomed   = tools_part_callback< &ToolsPart::zoom_held >;
		sources.m_run_mode = tools_part_callback< &ToolsPart::in_run_mode >;

		// what they show.
		sources.m_toast = tools_part_callback< &ToolsPart::viewsnap_toast >;
		sources.m_hint  = member_callback< &Client::hud, &HudPart::m_viewsnap_hud, &viewsnaps::ViewsnapHud::show >;

		// the key a load needs to arm.
		sources.m_arm_key_set = tools_part_callback< &ToolsPart::arm_key_set >;

		// the game's mouse read (platform/raw_mouse.h). until the fixes hook it at
		// the first frame the row is unavailable, so nobody calls these.
		sources.m_set_divider = tools_part_callback< &ToolsPart::set_count_divider >;
		sources.m_divide      = tools_part_callback< &ToolsPart::divide_reads >;

		return sources;
	}

	const std::string& ToolsPart::viewsnap_base( ) {
		// it was chosen already.
		if( !m_viewsnap_base.empty( ) )
			return m_viewsnap_base;

		// the newest set, fetched or shipped.
		const std::string shipped = Client::core_folder( ) + "/viewsnaps/base";

		m_viewsnap_base = viewsnaps::base_to_read( shipped.c_str( ), m_client->user_data( ).c_str( ) );
		return m_viewsnap_base;
	}

	// -- what viewsnaps ask of the client --

	// the place that picks a route.
	void ToolsPart::where_player( settings::here_t& here, bool& challenge, std::string& category ) const {
		const game_state_t&    state = m_client->game_state( );
		const settings::play_t play  = play_now( );

		// the conditions that may hold, and the map.
		here.m_possible = viewsnaps::route_conditions( play );
		here.m_map      = state.m_map;

		// the kind of run.
		challenge = state.m_challenge_mode;
		category  = viewsnaps::srconfigs_category( state.m_challenge_mode, play.m_coop, m_client->solo_coop_run( ) );
	}

	settings::play_t ToolsPart::play_now( ) const {
		const game_state_t& state    = m_client->game_state( );
		const bool          guest    = state.m_coop_role == coop_role_t::guest;
		const bool          in_level = state.m_map[ 0 ] != '\0';
		const bool          coop     = cm::coop_map( state.m_map ) || state.m_coop_role != coop_role_t::none;

		// the level.
		settings::play_t play{ };
		play.m_in_level = in_level;
		play.m_coop     = in_level && coop;

		// the robots played here.
		play.m_blue   = !guest;
		play.m_orange = guest || state.m_splitscreen;

		// the kind of play.
		play.m_challenge_mode = state.m_challenge_mode;
		play.m_practice       = m_client->mode( ) == run_mode_t::practice;

		return play;
	}

	// false when no level runs, or the player isn't known yet.
	bool ToolsPart::player_view( float& pitch, float& yaw ) const {
		const game_state_t& state = m_client->game_state( );

		pitch = state.m_player.m_angles.m_x;
		yaw   = state.m_player.m_angles.m_y;

		return state.m_map[ 0 ] != '\0' && state.m_player.m_known;
	}

	bool ToolsPart::in_run_mode( ) const {
		return m_client->mode( ) == run_mode_t::run;
	}

	bool ToolsPart::zoom_held( ) const {
		return ( m_client->game_state( ).m_player.m_buttons & sdk::IN_ZOOM ) != 0;
	}

	bool ToolsPart::arm_key_set( ) const {
		const SettingsPart& part = m_client->settings( );

		return viewsnaps::arm_key_set( engine_callback< &EngineBridge::key_binding >, m_client,
		                               part.m_custom_actions.actions( ), part.m_feature_settings.here( ) );
	}

	void ToolsPart::viewsnap_toast( const char* text, bool warning ) {
		m_client->ui( ).toast( text, warning ? toast_t::warning : toast_t::info );
	}

	// -- the count divider --

	void ToolsPart::set_count_divider( std::uint32_t x, std::uint32_t y ) {
		m_client->game( ).m_fixes.raw_mouse( ).set_count_divider( x, y );
	}

	// what the game would get of these raw reads, an x and a y each. false while the read isn't hooked.
	bool ToolsPart::divide_reads( const std::int32_t* raw, std::size_t reads, std::int32_t* game ) const {
		const Fixes&    fixes = m_client->game( ).m_fixes;
		const RawMouse& mouse = fixes.raw_mouse( );

		// a copy, so the game's own divider doesn't move.
		CountDivider divider = mouse.count_divider( );

		// feed it every read.
		for( std::size_t read = 0; read < reads; ++read ) {
			int x = raw[ read * 2 ];
			int y = raw[ read * 2 + 1 ];

			divider.apply( x, y );

			game[ read * 2 ]     = x;
			game[ read * 2 + 1 ] = y;
		}

		// the answer only means something while the read is hooked.
		return mouse.divider_installed( );
	}

	// -- the route editor and the page --

	void ToolsPart::install_viewsnaps_pages( ) {
		// the route editor.
		viewsnaps::panel_sources_t panel{ };
		panel.m_context   = m_client;
		panel.m_ui        = &m_client->ui( );
		panel.m_viewsnaps = &m_viewsnaps;
		panel.m_binding   = engine_callback< &EngineBridge::key_binding >;
		panel.m_user_data = m_client->user_data( ).c_str( );

		const bool panel_installed = m_viewsnaps_panel.install( panel );

		m_client->require( panel_installed,
		                   "the viewsnap route editor couldn't start: the UI refused its document or data" );

		// the page.
		const bool page_installed = m_viewsnaps_page.install( viewsnaps_page_sources( ) );

		m_client->require( page_installed, "the Viewsnaps page couldn't start: the UI refused its document or data" );
	}

	viewsnaps::page_sources_t ToolsPart::viewsnaps_page_sources( ) {
		viewsnaps::page_sources_t sources{ };
		sources.m_context = m_client;

		// where it shows.
		sources.m_ui       = &m_client->ui( );
		sources.m_events   = &m_client->events( );
		sources.m_config   = &m_client->config( );
		sources.m_settings = &m_client->settings( ).m_settings;
		sources.m_state    = &m_client->game_state( );

		// the routes it lists.
		sources.m_viewsnaps   = &m_viewsnaps;
		sources.m_base_folder = viewsnap_base( ).c_str( );
		sources.m_user_folder = m_user_routes.c_str( );

		// its Edit button.
		sources.m_edit = tools_part_callback< &ToolsPart::open_viewsnap_editor >;

		return sources;
	}

	bool ToolsPart::open_viewsnap_editor( ) {
		// it shows over the running game.
		if( !m_viewsnaps_panel.open( ) )
			return false;

		// close what covers the game.
		m_client->menus( ).m_session_panel.close( );
		close_pause_and_settings( );

		// the player tries the route.
		m_client->menus( ).resume_game( );
		return true;
	}
}
