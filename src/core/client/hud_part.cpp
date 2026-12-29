#include "hud_part.h"

#include "coop_part.h"
#include "demos_part.h"
#include "feature_table.h"
#include "game_part.h"
#include "game_state.h"
#include "menus/screen.h"
#include "menus_part.h"
#include "part_callbacks.h"
#include "run_part.h"
#include "settings_part.h"
#include "tools_part.h"
#include "ui.h"
#include "visuals/crosshair_scale.h"
#include "visuals/stock_crosshair_dots.h"
#include "vulkan_layer.h"

#include <cstddef>
#include <cstdint>

// the HUD, its layout editor and the custom crosshair: what they read from the client.
namespace p2sr {

	namespace {
		// the HUD's timer element; without it the HUD has nothing to show.
		constexpr const char* hud_document{ "screens/hud/timer.rml" };
	}

	// -- the HUD --

	void HudPart::install_hud( ) {
		// the timer, speed, inputs and run status over gameplay.
		m_client->require_ui( feature_t::hud, hud_document,
		                      []( Client& client ) { return client.hud( ).start_hud( ); } );

		// the elements below join the HUD, so they need it.
		if( !m_client->feature_available( feature_t::hud ) )
			return;

		// the fullgame timer's own element.
		if( m_client->feature_available( feature_t::autosplitter ) ) {
			const bool installed = m_fullgame_hud.install( m_client->ui( ), m_client->events( ), m_hud.registry( ),
			                                               m_client->run( ).m_fullgame );

			m_client->require( installed,
			                   "the full game HUD element couldn't start: the UI refused its document or data" );
		}

		// the viewsnap hint.
		const bool hint_installed = m_viewsnap_hud.install( m_client->ui( ), m_hud.registry( ) );

		m_client->require( hint_installed, "the viewsnap hint couldn't start: the UI refused its document or data" );

		// the takeover's line and cover.
		const bool line_installed = m_takeover_hud.install( m_client->ui( ), m_hud.registry( ) );

		m_client->require( line_installed, "the takeover's line couldn't start: the UI refused its document or data" );

		install_subtitles( );
	}

	void HudPart::install_subtitles( ) {
		subtitles::subtitle_sources_t sources{ };
		sources.m_events     = &m_client->events( );
		sources.m_hud        = &m_subtitle_hud;
		sources.m_game_root  = &Client::game_root;
		sources.m_times_file = m_client->ui_folder( ) + "/screens/hud/subtitle_times.txt";
		sources.m_language   = engine_callback< &EngineBridge::captions, &Captions::language >;
		sources.m_context    = m_client;

		const bool installed = m_subtitle_hud.install( m_client->ui( ), m_hud.registry( ) ) &&
		                       m_subtitles.install( sources );
		m_client->require( feature_t::karaoke_subtitles, installed,
		                   "karaoke_subtitles couldn't start: the UI refused its document or data" );
	}

	void HudPart::enable_subtitles( bool enabled ) {
		m_subtitles.set_enabled( enabled );

		Captions& captions = m_client->game( ).m_engine.captions( );
		if( enabled )
			captions.listen( member_callback< &subtitles::Subtitles::on_caption >, &m_subtitles );
		else
			captions.listen( nullptr, nullptr );
	}

	bool HudPart::start_hud( ) {
		return m_hud.install( hud_sources( ) );
	}

	hud::hud_sources_t HudPart::hud_sources( ) {
		hud::hud_sources_t sources{ };

		// what the HUD works with.
		sources.m_ui        = &m_client->ui( );
		sources.m_config    = &m_client->config( );
		sources.m_events    = &m_client->events( );
		sources.m_store     = &m_client->store( );
		sources.m_user_data = m_client->user_data( ).c_str( );

		// the run and its split triggers.
		sources.m_attempts = &m_client->run( ).m_attempts;
		sources.m_triggers = &m_client->tools( ).m_triggers;

		// the timer and the coop link, when they started.
		if( m_client->feature_available( feature_t::cm_timer ) )
			sources.m_timer = &m_client->run( ).m_timer;

		if( m_client->feature_available( feature_t::coop_link ) )
			sources.m_link = &m_client->coop( ).m_coop_link;

		// the coop connection element.
		sources.m_connection         = engine_callback< &EngineBridge::coop_connection >;
		sources.m_connection_context = m_client;
		sources.m_warning            = engine_callback< &EngineBridge::connection_warning >;
		sources.m_warning_context    = m_client;

		// the player's values while a demo plays.
		sources.m_demo_player         = hud_callback< &HudPart::demo_player >;
		sources.m_demo_player_context = m_client;

		// the position element's eye height.
		sources.m_view_offset         = engine_callback< &EngineBridge::player_view_offset >;
		sources.m_view_offset_context = m_client;

		// the pause menu, which stands over the paused game.
		sources.m_covered         = hud_callback< &HudPart::pause_menu_up >;
		sources.m_covered_context = m_client;

		// the performance overlay's latencies.
		sources.m_latency         = hud_callback< &HudPart::take_latencies >;
		sources.m_latency_context = m_client;

		sources.m_names = m_client->menus( ).workshop_names( );

		return sources;
	}

	// from the pause menu's opening until the game goes on, so the HUD doesn't come back for a screen opened from it.
	bool HudPart::pause_menu_up( ) {
		const MenusPart& menus = m_client->menus( );

		m_pause_menu_up = menus.m_pause_takeover.game_ui_visible( ) && ( m_pause_menu_up || menus.m_pause.showing( ) );
		return m_pause_menu_up;
	}

	// a demo's values come from its file, when the client started it.
	player_state_t HudPart::demo_player( ) const {
		DemosPart& demos = m_client->demos( );

		if( !demos.m_playback.own_demo( ) )
			return player_state_t{ };

		return demos.m_demo_values.at( demos.m_demo_start_engine.playback_tick( ) );
	}

	// the frame trace's input delay, then the Vulkan layer's render time.
	std::size_t HudPart::take_latencies( bool delay, bool render, latency_reading_t* out, std::size_t max ) {
		FrameMetrics* metrics = m_client->game( ).m_frame_metrics.get( );

		// each is timed only while the overlay shows it.
		if( metrics )
			metrics->set_live( delay );

		vulkan_layer( ).set_live_timings( render );

		// take the readings since the last call.
		std::size_t count{ };

		if( metrics && delay )
			count += metrics->take_latencies( out, max );

		if( render )
			count += vulkan_layer( ).take_render_times( out + count, max - count );

		return count;
	}

	// -- the layout editor --

	// it moves the HUD's elements, mods' included.
	void HudPart::install_editor( ) {
		if( !m_client->feature_available( feature_t::hud ) )
			return;

		hud::HudEditor::sources_t sources{ };

		// what the editor works with.
		sources.m_ui        = &m_client->ui( );
		sources.m_events    = &m_client->events( );
		sources.m_hud       = &m_hud;
		sources.m_user_data = m_client->user_data( ).c_str( );

		const bool installed = m_hud_editor.install( sources );

		m_client->require( installed, "the HUD layout editor couldn't start: the UI refused its document or data" );

		// a button beside the HUD's switch opens it.
		settings::row_tool_t edit{ };
		edit.m_setting     = "feature_hud";
		edit.m_labels[ 0 ] = "Edit layout";
		edit.m_act         = hud_callback< &HudPart::edit_layout >;
		edit.m_context     = m_client;
		edit.m_beside      = true;

		m_client->settings( ).m_settings.set_row_tool( edit );
	}

	void HudPart::edit_layout( std::int32_t ) {
		open_hud_editor( );
	}

	bool HudPart::open_hud_editor( ) {
		if( m_hud_editor.showing( ) )
			return true;

		if( !m_client->feature_available( feature_t::hud ) )
			return false;

		close_covering_screens( );

		if( m_hud_editor.open( hud_callback< &HudPart::hud_editor_closed >, m_client ) )
			return true;

		// it didn't open, so the screens come back at once.
		hud_editor_closed( false );
		return false;
	}

	void HudPart::close_covering_screens( ) {
		Ui&                       ui       = m_client->ui( );
		pause::PauseScreen&       pause    = m_client->menus( ).m_pause;
		settings::SettingsScreen& settings = m_client->settings( ).m_settings;

		// only the main menu's document: the menu stays open for itself, or its frame check would
		// open it again at once.
		m_reopen_menu = ui.showing( menu::MenuScreen::screen_id );

		if( m_reopen_menu )
			ui.close( menu::MenuScreen::screen_id );

		// the pause menu.
		m_reopen_pause = pause.showing( );

		if( m_reopen_pause )
			pause.close( );

		for( Component* const component : m_client->components( ).in_order( ) ) {
			if( ScreenBase* const screen = component->as_screen( ) )
				screen->step_aside( );
		}

		// Settings.
		m_reopen_settings = ui.showing( settings::SettingsScreen::screen_id );

		if( m_reopen_settings )
			settings.close( );
	}

	// the screens it closed come back.
	void HudPart::hud_editor_closed( bool ) {
		// the main menu, only while the game is still at it.
		const bool at_menu = m_client->game_state( ).m_map[ 0 ] == '\0';

		if( m_reopen_menu && at_menu )
			m_client->ui( ).open( menu::MenuScreen::screen_id );

		// the pause menu, which closes itself again if the game was resumed meanwhile.
		if( m_reopen_pause )
			m_client->menus( ).m_pause.open( );

		// Settings.
		if( m_reopen_settings )
			m_client->settings( ).m_settings.open( );

		// the screens over them.
		for( Component* const component : m_client->components( ).in_order( ) ) {
			if( ScreenBase* const screen = component->as_screen( ) )
				screen->come_back( );
		}

		m_reopen_menu     = false;
		m_reopen_pause    = false;
		m_reopen_settings = false;
	}

	// -- the custom crosshair --

	void HudPart::install_crosshair( ) {
		settings::SettingsScreen& settings = m_client->settings( ).m_settings;

		const crosshair::crosshair_sources_t sources   = crosshair_sources( );
		const bool                           installed = m_crosshair.install( sources );

		// the crosshair and the portal indicator are one feature behind two rows.
		const char* why = m_client->game( ).m_screen_lines
		                      ? "the custom crosshair couldn't start: its settings or listeners were refused"
		                      : "the custom crosshair is unavailable: world drawing is";

		m_client->require( feature_t::custom_crosshair, installed, why );
		m_client->require( feature_t::custom_quickhud, installed, why );

		// a button beside both styles opens the folder of the player's own pictures; a line under each names the ones
		// it can't list.
		if( installed && sources.m_ui && !m_crosshair.folder( ).empty( ) ) {
			settings::row_tool_t folder{ };
			folder.m_setting    = crosshair::style_setting;
			folder.m_icons[ 0 ] = "folder";
			folder.m_tips[ 0 ]  = "Open pictures folder";
			folder.m_act        = hud_callback< &HudPart::open_crosshair_folder >;
			folder.m_note       = hud_callback< &HudPart::m_crosshair, &crosshair::Crosshair::left_out_pictures >;
			folder.m_context    = m_client;
			folder.m_beside     = true;
			settings.set_row_tool( folder );

			folder.m_setting = crosshair::quickhud_style_setting;
			folder.m_note    = hud_callback< &HudPart::m_crosshair, &crosshair::Crosshair::left_out_sets >;
			settings.set_row_tool( folder );
		}

		// the colours take two more digits for their opacity, which the picker's alpha strip edits.
		for( const char* colour : { crosshair::colour_setting, crosshair::blue_setting, crosshair::orange_setting } )
			settings.set_colour_alpha( colour, nullptr );
	}

	void HudPart::open_crosshair_folder( std::int32_t ) {
		m_crosshair.open_folder( );
	}

	crosshair::crosshair_sources_t HudPart::crosshair_sources( ) const {
		GamePart&                      game = m_client->game( );
		crosshair::crosshair_sources_t sources{ };

		// what the crosshair works with. it draws nothing without the screen lines, and no pictures
		// without the UI.
		sources.m_events    = &m_client->events( );
		sources.m_config    = &m_client->config( );
		sources.m_draw      = game.m_screen_lines ? &game.m_engine.world_draw( ) : nullptr;
		sources.m_ui        = game.m_render.installed( ) ? &m_client->ui( ) : nullptr;
		sources.m_user_data = m_client->user_data( ).c_str( );
		sources.m_context   = m_client;

		// the game: the portal gun held, and whether the stock crosshair would show.
		sources.m_portal_gun = hud_callback< &HudPart::held_portal_gun >;
		sources.m_game_draws = hud_callback< &HudPart::game_draws_crosshair >;
		sources.m_quickinfo  = hud_callback< &HudPart::quickinfo_on >;

		// the window, and each split-screen player's view in it.
		sources.m_window_height   = hud_callback< &HudPart::window_height >;
		sources.m_controlled_slot = engine_callback< &EngineBridge::controlled_slot >;
		sources.m_view_centre     = engine_callback< &EngineBridge::split_view_centre >;

		// Settings: the preview under the crosshair's row, and the pictures read again while it is open.
		sources.m_set_preview   = hud_callback< &HudPart::set_crosshair_preview >;
		sources.m_settings_open = hud_callback< &HudPart::settings_open >;

		// the stock crosshair follows the custom one.
		sources.m_stock_changed = hud_callback< &HudPart::update_stock_crosshair >;

		return sources;
	}

	void HudPart::update_stock_crosshair( ) {
		const int height = m_crosshair.resolution( ) ? static_cast< int >( crosshair::resolution_height ) : 0;

		m_client->get< StockCrosshairDots >( ).set_hidden( m_crosshair.drawing_crosshair( ) );

		CrosshairScale& stock = m_client->get< CrosshairScale >( );
		stock.set_hide_brackets( m_crosshair.hiding_brackets( ) );
		stock.set_reference_height( height );
	}

	// the portal gun this split-screen player holds.
	bool HudPart::held_portal_gun( std::int32_t slot, crosshair::quickhud_state_t& out ) const {
		portal_gun_t gun{ };

		if( !m_client->game( ).m_engine.portal_gun( slot, gun ) )
			return false;

		out.m_held = gun.m_held;

		// blue, then orange.
		for( std::size_t side = 0; side < 2; ++side ) {
			out.m_can_fire[ side ] = gun.m_can_fire[ side ];
			out.m_placed[ side ]   = gun.m_placed[ side ];
		}

		return true;
	}

	float HudPart::window_height( ) const {
		view_matrix_t matrix{ };
		float         width{ };
		float         height{ };

		return m_client->game( ).m_engine.view( matrix, width, height ) ? height : 0.0f;
	}

	// yes while the game doesn't say.
	bool HudPart::game_draws_crosshair( std::int32_t slot ) const {
		bool shown = true;
		m_client->game( ).m_engine.crosshair_drawn( slot, shown );

		return shown;
	}

	// the player's hud_quickinfo, only read.
	bool HudPart::quickinfo_on( ) const {
		static const sdk::ConVar* quickinfo{ };

		// find it once.
		if( !quickinfo )
			quickinfo = m_client->game( ).m_engine.find_variable( "hud_quickinfo" );

		return !quickinfo || quickinfo->GetInt( ) != 0;
	}

	void HudPart::set_crosshair_preview( const char* picture ) {
		m_client->settings( ).m_settings.set_row_image( "feature_custom_crosshair", picture );
	}

	bool HudPart::settings_open( ) const {
		return m_client->ui( ).showing( settings::SettingsScreen::screen_id );
	}
}
