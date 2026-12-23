#include "hud_part.h"

#include "coop_part.h"
#include "demos_part.h"
#include "feature_table.h"
#include "game_part.h"
#include "game_state.h"
#include "import/livesplit_import.h"
#include "import/sar_import_screen.h"
#include "loading/boot_screen.h"
#include "loading/loading_screen.h"
#include "menus_part.h"
#include "modpacks/modpacks.h"
#include "modpacks/modpacks_page.h"
#include "mods_screen.h"
#include "run_part.h"
#include "screen_input.h"
#include "settings/settings_model.h"
#include "settings_part.h"
#include "shell.h"
#include "tools_part.h"
#include "ui.h"
#include "vulkan_layer.h"

#include <cstddef>
#include <cstdint>

namespace p2sr {

	namespace {
		// the HUD's timer element; without it the HUD has nothing to show.
		constexpr const char* hud_document{ "screens/hud/timer.rml" };

		std::size_t take_latencies( void* context, bool delay, bool render, latency_reading_t* out, std::size_t max ) {
			FrameMetrics* metrics = static_cast< Client* >( context )->game( ).m_frame_metrics.get( );
			if( metrics )
				metrics->set_live( delay );
			vulkan_layer( ).set_live_timings( render );
			const std::size_t count = metrics && delay ? metrics->take_latencies( out, max ) : 0;
			return count + ( render ? vulkan_layer( ).take_render_times( out + count, max - count ) : 0 );
		}

		// what the HUD reads.
		bool start_hud( Client& client ) {
			hud::hud_sources_t sources{ };
			sources.m_ui       = &client.ui( );
			sources.m_config   = &client.config( );
			sources.m_events   = &client.events( );
			sources.m_store    = &client.store( );
			sources.m_timer    = client.feature_available( feature_t::cm_timer ) ? &client.run( ).m_timer : nullptr;
			sources.m_attempts = &client.run( ).m_attempts;
			sources.m_link = client.feature_available( feature_t::coop_link ) ? &client.coop( ).m_coop_link : nullptr;
			sources.m_triggers  = &client.tools( ).m_triggers;
			sources.m_user_data = client.user_data( ).c_str( );
			// the coop connection element reads the engine's net channel.
			sources.m_connection =
			    member_callback< &Client::game, &GamePart::m_engine, &EngineBridge::coop_connection >;
			sources.m_connection_context = &client;
			// a demo's values come from its file, when the client started it.
			sources.m_demo_player_context = &client;
			sources.m_demo_player         = []( void* context ) {
                auto& client = *static_cast< Client* >( context );
                return client.demos( ).m_playback.own_demo( )
				                   ? client.demos( ).m_demo_values.at( client.demos( ).m_demo_start_engine.playback_tick( ) )
				                   : player_state_t{ };
			};
			// the position's eye: the view offset of the player it shows.
			sources.m_view_offset =
			    member_callback< &Client::game, &GamePart::m_engine, &EngineBridge::player_view_offset >;
			sources.m_view_offset_context = &client;
			// the performance overlay's latencies: the frame trace's
			// input delay and the Vulkan layer's render time, timed only
			// while the overlay shows them.
			sources.m_latency_context = &client;
			sources.m_latency         = &take_latencies;
			return client.hud( ).m_hud.install( sources );
		}

		// the portal gun this split-screen player holds.
		bool held_portal_gun( void* context, std::int32_t slot, crosshair::quickhud_state_t& out ) {
			EngineBridge::portal_gun_t gun{ };
			if( !static_cast< Client* >( context )->game( ).m_engine.portal_gun( slot, gun ) )
				return false;
			out.m_held          = gun.m_held;
			out.m_can_fire[ 0 ] = gun.m_can_fire[ 0 ];
			out.m_can_fire[ 1 ] = gun.m_can_fire[ 1 ];
			out.m_placed[ 0 ]   = gun.m_placed[ 0 ];
			out.m_placed[ 1 ]   = gun.m_placed[ 1 ];
			return true;
		}

		// the screens open_hud_editor closed come back.
		void hud_editor_closed( void* context, bool ) {
			auto& client = *static_cast< Client* >( context );
			// the menu only while the game is still at it; the pause menu
			// closes itself at its next frame if the game was resumed meanwhile.
			if( ( client.hud( ).m_hud_editor_return & 1u ) && client.game_state( ).m_map[ 0 ] == '\0' )
				client.ui( ).open( menu::MenuScreen::screen_id );
			if( client.hud( ).m_hud_editor_return & 2u )
				client.menus( ).m_pause.open( );
			if( client.hud( ).m_hud_editor_return & 4u )
				client.settings( ).m_settings.open( );
			client.hud( ).m_hud_editor_return = 0;
		}
	}

	// the custom crosshair and portal indicator: screen rects in the
	// overlay, the held portal gun from the bridge (each split-screen
	// robot's, and each view's centre), the window's height, and a live preview
	// on the Crosshair section's heading.
	void HudPart::update_stock_crosshair( ) {
		m_client->game( ).m_fixes.stock_crosshair(
		    m_crosshair.drawing_crosshair( ), m_crosshair.hiding_brackets( ),
		    m_crosshair.resolution( ) ? static_cast< int >( crosshair::resolution_height ) : 0 );
	}

	void HudPart::install_crosshair( ) {
		crosshair::crosshair_sources_t sources{ };
		sources.m_events     = &m_client->events( );
		sources.m_config     = &m_client->config( );
		sources.m_draw       = m_client->game( ).m_screen_lines ? &m_client->game( ).m_engine.world_draw( ) : nullptr;
		sources.m_portal_gun = &held_portal_gun;

		// Scale with resolution scales with the window's height.
		sources.m_window_height = []( void* context ) {
			view_matrix_t matrix{ };
			float         width{ }, height{ };
			return static_cast< Client* >( context )->game( ).m_engine.view( matrix, width, height ) ? height : 0.0f;
		};
		sources.m_game_draws = []( void* context, std::int32_t slot ) {
			bool shown = true;
			static_cast< Client* >( context )->game( ).m_engine.crosshair_drawn( slot, shown );
			return shown;
		};

		// the player's hud_quickinfo, only read; found once.
		sources.m_quickinfo = []( void* context ) {
			static const con_var_t* quickinfo{ };
			if( !quickinfo )
				quickinfo = static_cast< const Client* >( context )->game( ).m_engine.find_variable( "hud_quickinfo" );
			return !quickinfo || quickinfo->value_integer( ) != 0;
		};
		sources.m_set_preview = []( void* context, const char* source ) {
			static_cast< Client* >( context )->settings( ).m_settings.set_heading_image( crosshair::section, source );
		};

		// the pictures: PNGs from <user data>/crosshairs, drawn by a
		// HUD document; the folder is listed again while Settings is open.
		sources.m_settings_open = []( void* context ) {
			return static_cast< Client* >( context )->ui( ).showing( settings::SettingsScreen::screen_id );
		};

		// hiding the portal indicator hides the stock brackets too, and
		// Scale with resolution sizes the stock crosshair too.
		sources.m_stock_changed = []( void* context ) {
			static_cast< Client* >( context )->hud( ).update_stock_crosshair( );
		};
		sources.m_controlled_slot =
		    member_callback< &Client::game, &GamePart::m_engine, &EngineBridge::controlled_slot >;
		sources.m_view_centre = member_callback< &Client::game, &GamePart::m_engine, &EngineBridge::split_view_centre >;
		sources.m_ui          = m_client->game( ).m_render.installed( ) ? &m_client->ui( ) : nullptr;
		sources.m_user_data   = m_client->user_data( ).c_str( );
		sources.m_context     = m_client;
		const bool  ready     = m_crosshair.install( sources );
		const char* why       = m_client->game( ).m_screen_lines
		                            ? "the custom crosshair couldn't start: its settings or listeners were refused"
		                            : "the custom crosshair is unavailable: world drawing is";
		m_client->require( feature_t::custom_crosshair, ready, why );

		m_client->require( feature_t::custom_quickhud, ready, why );
		if( ready && sources.m_ui && !m_crosshair.folder( ).empty( ) )
			m_client->settings( ).m_settings.set_heading_button(
			    crosshair::section, "Open folder",
			    member_callback< &Client::hud, &HudPart::m_crosshair, &crosshair::Crosshair::open_folder >, m_client );

		// the colours take two more digits for their opacity: the
		// picker's alpha strip edits them.
		for( const char* colour : { crosshair::colour_setting, crosshair::blue_setting, crosshair::orange_setting } )
			m_client->settings( ).m_settings.set_colour_alpha( colour, nullptr );
	}

	void HudPart::install_hud( ) {
		// the HUD draws the timer, speed, inputs and run status over gameplay.
		m_client->require_ui( feature_t::hud, hud_document, &start_hud );

		// the fullgame timer's own HUD element joins the HUD's registry.
		if( m_client->feature_available( feature_t::hud ) && m_client->feature_available( feature_t::autosplitter ) )
			m_client->require( m_fullgame_hud.install( m_client->ui( ), m_client->events( ), m_hud.registry( ),
			                                           m_client->run( ).m_fullgame ),
			                   "the fullgame HUD element couldn't start: the UI refused its document or data" );

		// the viewsnap hint joins the HUD's registry.
		if( m_client->feature_available( feature_t::hud ) )
			m_client->require( m_viewsnap_hud.install( m_client->ui( ), m_hud.registry( ) ),
			                   "the viewsnap hint couldn't start: the UI refused its document or data" );
	}

	void HudPart::install_editor( ) {
		// the HUD layout editor moves the HUD's elements, mods' included;
		// Settings' HUD section, the pause menu and p2sr_hud_edit open it.
		if( m_client->feature_available( feature_t::hud ) ) {
			m_client->require( m_hud_editor.install( { &m_client->ui( ), &m_client->events( ), &m_hud,
			                                           m_client->user_data( ).c_str( ) } ),
			                   "the HUD layout editor couldn't start: the UI refused its document or data" );
			m_client->settings( ).m_settings.set_heading_button(
			    "HUD", "Edit layout", member_callback< &Client::hud, &HudPart::open_hud_editor >, m_client );
		}
	}

	bool HudPart::open_hud_editor( ) {
		if( m_hud_editor.showing( ) )
			return true;
		if( !m_client->feature_available( feature_t::hud ) )
			return false;

		// the main menu stays open for itself (its frame check would open it
		// again at once), so only its document closes; the pause menu and
		// Settings close the usual way and open again the usual way.
		m_hud_editor_return = 0;
		if( m_client->ui( ).showing( menu::MenuScreen::screen_id ) ) {
			m_hud_editor_return |= 1u;
			m_client->ui( ).close( menu::MenuScreen::screen_id );
		}
		if( m_client->menus( ).m_pause.showing( ) ) {
			m_hud_editor_return |= 2u;
			m_client->menus( ).m_pause.close( );
		}
		if( m_client->ui( ).showing( settings::SettingsScreen::screen_id ) ) {
			m_hud_editor_return |= 4u;
			m_client->settings( ).m_settings.close( );
		}

		if( m_hud_editor.open( &hud_editor_closed, m_client ) )
			return true;

		hud_editor_closed( m_client, false );
		return false;
	}
}
