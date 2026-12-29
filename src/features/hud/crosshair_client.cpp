#include "crosshair.h"

#include "bridge/engine_bridge.h"
#include "client.h"
#include "client/game_part.h"
#include "client/part_callbacks.h"
#include "client/settings_part.h"
#include "report.h"
#include "visuals/crosshair_scale.h"
#include "visuals/stock_crosshair_dots.h"

// what the crosshair asks of the client: the game it draws over, its rows in Settings, and the stock crosshair it takes
// the place of.
namespace p2sr::crosshair {
	namespace {
		Client& client_of( void* context ) {
			return *static_cast< Client* >( context );
		}

		// -- the game --

		// the portal gun this split-screen player holds.
		bool held_portal_gun( void* context, std::int32_t slot, quickhud_state_t& out ) {
			portal_gun_t gun{ };

			if( !client_of( context ).game( ).m_engine.portal_gun( slot, gun ) )
				return false;

			out.m_held = gun.m_held;

			// blue, then orange.
			for( std::size_t side = 0; side < 2; ++side ) {
				out.m_can_fire[ side ] = gun.m_can_fire[ side ];
				out.m_placed[ side ]   = gun.m_placed[ side ];
			}

			return true;
		}

		float window_height( void* context ) {
			view_matrix_t matrix{ };
			float         width{ };
			float         height{ };

			return client_of( context ).game( ).m_engine.view( matrix, width, height ) ? height : 0.0f;
		}

		// yes while the game doesn't say.
		bool stock_draws( void* context, std::int32_t slot ) {
			bool shown = true;
			client_of( context ).game( ).m_engine.crosshair_drawn( slot, shown );

			return shown;
		}

		// the player's hud_quickinfo, only read.
		bool quickinfo_on( void* context ) {
			static const sdk::ConVar* quickinfo{ };

			// find it once.
			if( !quickinfo )
				quickinfo = client_of( context ).game( ).m_engine.find_variable( "hud_quickinfo" );

			return !quickinfo || quickinfo->GetInt( ) != 0;
		}

		// -- Settings --

		void set_preview( void* context, const char* picture ) {
			client_of( context ).settings( ).m_settings.set_row_image( "feature_custom_crosshair", picture );
		}

		bool settings_open( void* context ) {
			return client_of( context ).ui( ).showing( settings::SettingsScreen::screen_id );
		}

		void open_pictures( void* context, std::int32_t ) {
			client_of( context ).get< Crosshair >( ).open_folder( );
		}
	}

	Crosshair::Crosshair( )
	    : Feature{ "custom_crosshair",
	               "draw your own crosshair in place of the game's dots: its style, size, gap, thickness, outline, "
	               "colour and opacity are set in the Crosshair section" } {
		row( section, "Crosshair", "Your own crosshair in place of the game's four dots." );
		off_by_default( );
		goes_in( stage_t::menus );
	}

	void Crosshair::install( ) {
		// it draws with the screen lines.
		if( !client( ).game( ).m_screen_lines ) {
			fail( "world drawing is unavailable" );
			return;
		}

		if( !install( client_sources( ) ) ) {
			fail( "its settings or listeners were refused" );
			return;
		}

		add_row_tools( );
	}

	crosshair_sources_t Crosshair::client_sources( ) const {
		GamePart&           part = client( ).game( );
		crosshair_sources_t sources{ };

		// what the crosshair works with. it draws no pictures without the UI.
		sources.m_events    = &events( );
		sources.m_config    = &config( );
		sources.m_draw      = &game( ).world_draw( );
		sources.m_ui        = part.m_render.installed( ) ? &ui( ) : nullptr;
		sources.m_user_data = client( ).user_data( ).c_str( );
		sources.m_context   = &client( );

		// the game: the portal gun held, and whether the stock crosshair would show.
		sources.m_portal_gun = &held_portal_gun;
		sources.m_game_draws = &stock_draws;
		sources.m_quickinfo  = &quickinfo_on;

		// the window, and each split-screen player's view in it.
		sources.m_window_height   = &window_height;
		sources.m_controlled_slot = engine_callback< &EngineBridge::controlled_slot >;
		sources.m_view_centre     = engine_callback< &EngineBridge::split_view_centre >;

		// Settings: the preview under the crosshair's row, and the pictures read again while it is open.
		sources.m_set_preview   = &set_preview;
		sources.m_settings_open = &settings_open;

		// the stock crosshair follows the custom one.
		sources.m_stock_changed = component_callback< &Crosshair::update_stock >;

		return sources;
	}

	void Crosshair::add_row_tools( ) {
		settings::SettingsScreen& settings = client( ).settings( ).m_settings;

		// a button beside both styles opens the folder of the player's own pictures; a line under each names the ones
		// it can't list.
		if( m_sources.m_ui && !m_folder.empty( ) ) {
			settings::row_tool_t folder{ };
			folder.m_setting    = style_setting;
			folder.m_icons[ 0 ] = "folder";
			folder.m_tips[ 0 ]  = "Open pictures folder";
			folder.m_act        = &open_pictures;
			folder.m_note       = component_callback< &Crosshair::left_out_pictures >;
			folder.m_context    = &client( );
			folder.m_beside     = true;
			settings.set_row_tool( folder );

			folder.m_setting = quickhud_style_setting;
			folder.m_note    = component_callback< &Crosshair::left_out_sets >;
			settings.set_row_tool( folder );
		}

		// the colours take two more digits for their opacity, which the picker's alpha strip edits.
		for( const char* colour : { colour_setting, blue_setting, orange_setting } )
			settings.set_colour_alpha( colour, nullptr );
	}

	void Crosshair::follow( ) {
		update_stock( );
	}

	void Crosshair::update_stock( ) {
		const int height = resolution( ) ? static_cast< int >( resolution_height ) : 0;

		get< StockCrosshairDots >( ).set_hidden( drawing_crosshair( ) );

		CrosshairScale& stock = get< CrosshairScale >( );
		stock.set_hide_brackets( hiding_brackets( ) );
		stock.set_reference_height( height );
	}

	void Crosshair::report( Report& report ) const {
		// the options and the pictures' hashes have records of their own. these say what of them is drawn.
		const char* word = drawing_crosshair( ) ? "custom" : "stock";

		report.state( "custom_crosshair", m_installed ? word : "unavailable" );
		report.value( "picture", crosshair_picture( ) );
		report.value( "scale", static_cast< double >( m_scale ) );
		report.value( "shown", m_slot_draws[ 0 ] || ( m_split && m_slot_draws[ 1 ] ) );

		word = hiding_brackets( ) ? "custom" : "stock";

		if( hiding_brackets( ) && quickhud_hidden( ) )
			word = "hidden";

		report.state( "custom_quickhud", m_installed ? word : "unavailable" );
		report.value( "pictures", quickhud_pictures( ) );
	}

	// -- the portal indicator's row --

	CustomQuickhud::CustomQuickhud( )
	    : Feature{ "custom_quickhud",
	               "draw your own portal indicator in place of the game's brackets: a side for each portal, filled while "
	               "it is placed, in a style and colours set in the Crosshair section" } {
		row( section, "Portal indicator", "Which portals are placed, on the left and right of the crosshair." );
		off_by_default( );
		goes_in( stage_t::menus );
		needs< Crosshair >( );
	}

	void CustomQuickhud::set_enabled( bool enabled ) {
		get< Crosshair >( ).set_quickhud( enabled );
	}
}
