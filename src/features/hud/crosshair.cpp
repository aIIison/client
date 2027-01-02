#include "crosshair.h"

#include "bridge/engine_bridge.h"
#include "callback.h"
#include "client.h"
#include "console.h"
#include "crosshair_migration.h"
#include "crosshair_styles.h"
#include "game_display.h"
#include "report.h"
#include "settings/open_settings.h"
#include "ui_bind.h"
#include "visuals/crosshair_scale.h"
#include "visuals/stock_crosshair_dots.h"

#include <algorithm>
#include <cstddef>
#include <cstdio>

// the crosshair on the screen: its rows, and what each frame draws.
namespace p2sr::crosshair {
	namespace {
		const ui_field_t picture_fields[]{
		    { "source", ui_value_t::text, offsetof( Crosshair::picture_row_view_t, m_source ),
		      sizeof( Crosshair::picture_row_view_t::m_source ) },
		    { "colour", ui_value_t::text, offsetof( Crosshair::picture_row_view_t, m_colour ),
		      sizeof( Crosshair::picture_row_view_t::m_colour ) },
		    { "left", ui_value_t::integer, offsetof( Crosshair::picture_row_view_t, m_left ), 0 },
		    { "top", ui_value_t::integer, offsetof( Crosshair::picture_row_view_t, m_top ), 0 },
		    { "width", ui_value_t::integer, offsetof( Crosshair::picture_row_view_t, m_width ), 0 },
		    { "height", ui_value_t::integer, offsetof( Crosshair::picture_row_view_t, m_height ), 0 },
		};

		// how a portal of the held gun reads in the log.
		const char* portal_text( const quickhud_state_t& gun, int side ) noexcept {
			if( !gun.m_can_fire[ side ] )
				return "can't fire";

			return gun.m_placed[ side ] ? "placed" : "not placed";
		}
	}

	// -- in and out --

	Crosshair::Crosshair( )
	    : Feature{ "crosshair",
	               "the crosshair, the game's or your own: its style, size, gap, thickness, outline, colour and opacity "
	               "are set in the Crosshair section; off hides both" } {
		row( section, "Crosshair", "The game's own or yours. Off: none at all." );
		goes_in( stage_t::menus );
	}

	void Crosshair::install( ) {
		GameDisplay& display = get< GameDisplay >( );

		// it draws with the screen lines.
		if( !display.draws_world( ) ) {
			fail( "world drawing is unavailable" );
			return;
		}

		// the pictures folder, listed into the styles; without the UI only the shapes.
		const std::string& user_data = client( ).user_data( );
		m_folder                     = user_data.empty( ) ? "" : user_data + "/" + pictures_folder;
		m_ui_draws                   = display.render( ).installed( );
		fill_lists( );

		if( m_ui_draws && !m_folder.empty( ) ) {
			make_folder( );
			scan( );
		}

		// the settings, with the old ones folded in once.
		const bool added = add_settings( );
		if( added && migrate_settings( config( ), m_folder ) )
			console_detail( "[p2sr] crosshair: the crosshair settings were folded into the new set\n" );

		m_folded = true;
		fill_lists( );

		// hear of changes, frames and maps.
		m_installed = true;

		if( !add_listeners( ) || !added ) {
			fail( "its settings or listeners were refused" );
			return;
		}

		// show what is chosen.
		read_options( );
		install_pictures( );
		load_pictures( );
		build_preview( );
		add_row_tools( );
	}

	// with its row off too: the indicator's row is another feature's, and the pictures folder is watched while both are off.
	bool Crosshair::add_listeners( ) {
		Events& heard = events( );

		return config( ).add_listener( member_callback< &Crosshair::on_setting >, this ) &&
		       heard.add_listener< frame_event_t >( member_callback< &Crosshair::on_frame >, this ) &&
		       heard.add_listener< map_loaded_event_t >( member_callback< &Crosshair::on_map_loaded >, this ) &&
		       heard.add_listener< level_start_event_t >( member_callback< &Crosshair::on_level_start >, this ) &&
		       heard.add_listener< level_end_event_t >( member_callback< &Crosshair::on_level_end >, this );
	}

	// the HUD document that draws the pictures, hidden until one shows.
	void Crosshair::install_pictures( ) {
		if( !m_ui_draws )
			return;

		// the UI queues these until its backend attaches.
		m_model = ui( ).create_model( pictures_element );
		if( m_model == invalid_model )
			return;

		// the document draws a list of pictures.
		model_binder_t bind{ ui( ), m_model, this };
		bind.list( "pictures", picture_fields, m_rows.data( ), m_row_count );

		if( !bind.m_bound || !ui( ).add_hud_element( pictures_element, pictures_document ) ) {
			ui( ).destroy_model( m_model );
			m_model = invalid_model;

			return;
		}

		// the element has no size of its own: its top-left corner is the
		// screen's centre, and the pictures are placed from there.
		ui( ).set_hud_element_anchor( pictures_element, 0.0f, 0.0f );
		ui( ).set_hud_element_position( pictures_element, 0.5f, 0.5f );
		ui( ).set_hud_element_visible( pictures_element, false );
		m_element       = true;
		m_element_shown = false;
	}

	void Crosshair::remove( ) {
		if( !m_installed )
			return;

		if( m_shown )
			game( ).world_draw( ).clear( draw_layer_t::crosshair );

		events( ).remove_listeners( this );
		config( ).remove_listener( member_callback< &Crosshair::on_setting >, this );
		remove_preview( );

		// the document lets go of the pictures before they go.
		if( m_element ) {
			m_row_count = 0;
			ui( ).remove_hud_element( pictures_element );
		}

		if( m_model != invalid_model )
			ui( ).destroy_model( m_model );

		drop( m_picture );
		drop_set( );

		flush_retired( );

		m_installed      = false;
		m_crosshair      = false;
		m_quickhud       = false;
		m_in_map         = false;
		m_shown          = false;
		m_element        = false;
		m_element_shown  = false;
		m_model          = invalid_model;
		m_picture_choice = { };
		m_set_choice     = { };
	}

	// -- its rows and options --

	void Crosshair::add_row_tools( ) {
		settings::SettingsScreen& settings = get< settings::OpenSettings >( ).screen( );

		// a button beside both styles opens the folder of the player's own pictures; a line under each names the ones
		// it can't list.
		if( m_ui_draws && !m_folder.empty( ) ) {
			settings::row_tool_t folder{ };
			folder.m_setting    = style_setting;
			folder.m_icons[ 0 ] = "folder";
			folder.m_tips[ 0 ]  = "Open pictures folder";
			folder.m_act        = member_callback< &Crosshair::open_folder >;
			folder.m_note       = member_callback< &Crosshair::left_out_pictures >;
			folder.m_context    = this;
			folder.m_beside     = true;
			settings.set_row_tool( folder );

			folder.m_setting = quickhud_style_setting;
			folder.m_note    = member_callback< &Crosshair::left_out_sets >;
			settings.set_row_tool( folder );
		}

		// the colours take two more digits for their opacity, which the picker's alpha strip edits.
		for( const char* colour : { colour_setting, blue_setting, orange_setting } )
			settings.set_colour_alpha( colour, nullptr );
	}

	void Crosshair::set_enabled( bool crosshair ) {
		set_rows( crosshair, m_quickhud );
	}

	void Crosshair::set_quickhud( bool quickhud ) {
		set_rows( m_crosshair, quickhud );
	}

	void Crosshair::set_rows( bool crosshair, bool quickhud ) {
		if( crosshair == m_crosshair && quickhud == m_quickhud )
			return;

		m_crosshair = crosshair;
		m_quickhud  = quickhud;
		m_dirty     = true;

		// the portal guns are read afresh.
		for( quickhud_state_t& state : m_states )
			state = { };
	}

	void Crosshair::follow( ) {
		update_stock( );
	}

	void Crosshair::update_stock( ) {
		get< StockCrosshairDots >( ).set_hidden( hiding_dots( ) );

		CrosshairScale& stock = get< CrosshairScale >( );
		stock.set_hide_brackets( hiding_brackets( ) );
		stock.set_reference_height( m_resolution ? static_cast< int >( resolution_height ) : 0 );
		stock.set_sized( crosshair_has_width( config( ) ) );
	}

	// the HUD document draws the first count rows; with none it is hidden.
	void Crosshair::show_rows( std::size_t count ) {
		m_row_count = count;

		if( !m_element )
			return;

		ui( ).dirty( m_model, "pictures" );
		const bool shown = count != 0;
		if( shown != m_element_shown ) {
			m_element_shown = shown;
			ui( ).set_hud_element_visible( pictures_element, shown );
		}
	}

	void Crosshair::on_setting( setting_id_t setting ) {
		// is it one of the crosshair's?
		if( std::find( m_settings.begin( ), m_settings.end( ), setting ) == m_settings.end( ) )
			return;

		read_options( );

		// the stock crosshair follows some of them.
		update_stock( );

		// show the change.
		load_pictures( );
		m_dirty = true;
		build_preview( );
	}

	void Crosshair::on_map_loaded( const map_loaded_event_t& ) {
		m_in_map = true;
	}

	// an instant restart loads no map.
	void Crosshair::on_level_start( const level_start_event_t& ) {
		m_in_map = true;
	}

	void Crosshair::on_level_end( const level_end_event_t& ) {
		m_in_map = false;
	}

	// -- what it asks the game --

	// 0 when it isn't known.
	float Crosshair::window_height( ) const {
		view_matrix_t matrix{ };
		float         width{ };
		float         height{ };

		return game( ).view( matrix, width, height ) ? height : 0.0f;
	}

	// the player's hud_quickinfo, only read: with it at 0 the game draws no portal brackets.
	bool Crosshair::quickinfo_on( ) {
		if( !m_quickinfo )
			m_quickinfo = game( ).find_variable( "hud_quickinfo" );

		return !m_quickinfo || m_quickinfo->GetInt( ) != 0;
	}

	// in split screen the gun that slot's robot holds, otherwise the local player's.
	quickhud_state_t Crosshair::held_gun( std::size_t slot ) const {
		portal_gun_t gun{ };
		if( !game( ).portal_gun( static_cast< std::int32_t >( slot ), gun ) )
			return { };

		quickhud_state_t shown{ };
		shown.m_held = gun.m_held;

		for( std::size_t side = 0; side < 2; ++side ) {
			shown.m_can_fire[ side ] = gun.m_can_fire[ side ];
			shown.m_placed[ side ]   = gun.m_placed[ side ];
		}

		return shown;
	}

	// -- a frame --

	void Crosshair::on_frame( const frame_event_t& event ) {
		// with both off nothing has a size.
		if( m_crosshair || m_quickhud )
			follow_window( );

		follow_level( *event.m_state );
	}

	void Crosshair::follow_window( ) {
		const float height = window_height( );
		if( height == m_window_height )
			return;

		m_window_height = height;
		m_scale         = resolution_scale( m_resolution, height );
		m_dirty         = true;
		build_preview( );
	}

	void Crosshair::follow_level( const game_state_t& state ) {
		// a picture put in the folder shows in Settings' lists, while both are
		// off too. in a map this is one branch.
		rescan( );

		// nothing to draw, as with the game's own: it ends here, after one frame
		// that takes the shapes away.
		const bool quickhud = drawing_quickhud( );
		const bool drawing  = drawing_crosshair( ) || quickhud;
		if( !drawing && !m_shown )
			return;

		// split screen starts or ends: the second robot starts over.
		const bool in_level = state.m_map[ 0 ] && !state.m_loading;

		if( state.m_splitscreen != m_split ) {
			m_split           = state.m_splitscreen;
			m_states[ 1 ]     = { };
			m_slot_draws[ 1 ] = true;
			m_dirty           = true;
		}

		// only where the game would draw its own.
		follow_game_draws( in_level, state.m_paused );

		if( !in_level || !m_game_draws || !drawing ) {
			if( m_shown )
				hide( );

			return;
		}

		// what the shapes depend on besides the options.
		if( m_split )
			follow_views( );

		if( quickhud )
			follow_guns( );

		if( m_dirty || !m_shown )
			build( );
	}

	// whether the game would draw its own crosshair in a slot's view: its own check
	// says yes and the game isn't paused, since that check still says yes in the
	// pause menu. outside a level nothing has said no yet.
	bool Crosshair::game_draws( std::size_t slot, bool in_level, bool paused ) const {
		if( !in_level )
			return true;

		if( paused )
			return false;

		// yes while the game doesn't say.
		bool drawn = true;
		game( ).crosshair_drawn( static_cast< std::int32_t >( slot ), drawn );

		return drawn;
	}

	// in split screen each slot's HUD answers for its own view.
	void Crosshair::follow_game_draws( bool in_level, bool paused ) {
		bool any_draws = false;

		for( std::size_t slot = 0; slot < slot_count( ); ++slot ) {
			const bool draws = game_draws( slot, in_level, paused );
			any_draws        = any_draws || draws;

			if( draws == m_slot_draws[ slot ] )
				continue;

			m_slot_draws[ slot ] = draws;
			m_dirty              = true;

			// one line when a view's answer changes; the game tests read it.
			if( m_split )
				console_detail( "[p2sr] crosshair: slot %d: the game %s its crosshair\n",
				                static_cast< int >( slot ), draws ? "draws" : "hides" );
		}

		// one line when it changes; the game tests read it.
		if( any_draws != m_game_draws ) {
			m_game_draws = any_draws;
			console_detail( "[p2sr] crosshair: the game %s its crosshair\n", any_draws ? "draws" : "hides" );
		}
	}

	void Crosshair::hide( ) {
		game( ).world_draw( ).clear( draw_layer_t::crosshair );
		show_rows( 0 );
		flush_retired( );
		m_shown = false;
		m_dirty = true;
	}

	// the split-screen views and their centres. only the pictures need them: a view
	// keeps its shapes centred itself.
	void Crosshair::follow_views( ) {
		const EngineBridge& engine = game( );
		bool                shown[ split_slots ]{ };
		std::int32_t        centres[ split_slots ][ 2 ]{ };

		// which views are on the screen, and where?
		for( std::size_t slot = 0; slot < split_slots; ++slot ) {
			std::int32_t( &centre )[ 2 ] = centres[ slot ];
			shown[ slot ]                = engine.split_view_centre( static_cast< std::int32_t >( slot ), centre[ 0 ], centre[ 1 ] );

			if( !shown[ slot ] )
				centre[ 0 ] = centre[ 1 ] = 0;
		}

		// none known: the controlled robot's, at the screen's centre.
		if( !shown[ 0 ] && !shown[ 1 ] )
			shown[ engine.controlled_slot( ) == 1 ? 1 : 0 ] = true;

		const bool crosshair_drawn = drawing_crosshair( ) && crosshair_picture( );
		const bool indicator_drawn = drawing_quickhud( ) && quickhud_pictures( );
		const bool pictures        = crosshair_drawn || indicator_drawn;

		// did one move, appear or go?
		for( std::size_t slot = 0; slot < split_slots; ++slot ) {
			const bool moved = centres[ slot ][ 0 ] != m_centres[ slot ][ 0 ] ||
			                   centres[ slot ][ 1 ] != m_centres[ slot ][ 1 ];
			if( !moved && shown[ slot ] == m_views_shown[ slot ] )
				continue;

			m_views_shown[ slot ]  = shown[ slot ];
			m_centres[ slot ][ 0 ] = centres[ slot ][ 0 ];
			m_centres[ slot ][ 1 ] = centres[ slot ][ 1 ];
			m_dirty                = m_dirty || pictures;
		}
	}

	// each robot's view shows its own gun.
	void Crosshair::follow_guns( ) {
		// where the game draws no brackets, no side shows.
		const bool quickinfo = quickinfo_on( );

		// what each robot holds, and which portals are placed.
		for( std::size_t slot = 0; slot < slot_count( ); ++slot ) {
			const quickhud_state_t gun = quickinfo ? held_gun( slot ) : quickhud_state_t{ };

			if( gun == m_states[ slot ] )
				continue;

			m_states[ slot ] = gun;
			m_dirty          = true;

			// one line when the portals change; the game tests read it.
			constexpr const char* slot_names[]{ "slot 0: ", "slot 1: " };
			console_detail( "[p2sr] portal_indicator: %sgun %s, blue %s, orange %s\n", m_split ? slot_names[ slot ] : "",
			                gun.m_held ? "held" : "not held", portal_text( gun, 0 ), portal_text( gun, 1 ) );
		}
	}

	// -- what is drawn --

	// everything drawn again: in split screen a set for each robot's view, kept to
	// it and from its own state; otherwise one, in every view.
	void Crosshair::build( ) {
		game( ).world_draw( ).clear( draw_layer_t::crosshair );
		built_t built{ };

		for( std::size_t slot = 0; slot < slot_count( ); ++slot ) {
			if( m_split && !m_slot_draws[ slot ] )
				continue;

			if( drawing_crosshair( ) )
				build_crosshair( slot, built );

			if( drawing_quickhud( ) )
				build_quickhud( slot, built );
		}

		// show the pictures; the ones no row shows any more can go.
		show_rows( built.m_pictures );
		flush_retired( );

		m_shown = true;
		m_dirty = false;
		console_detail( "[p2sr] crosshair: %zu shapes at %.3fx, %zu pictures\n", built.m_shapes, m_scale,
		                built.m_pictures );
	}

	void Crosshair::build_crosshair( std::size_t slot, built_t& built ) {
		// the shapes, without a picture.
		if( !crosshair_picture( ) ) {
			crosshair_rects( m_options, m_scale, m_rects );
			add_rects( slot, built );
			return;
		}

		// is its view on the screen?
		if( m_split && !m_views_shown[ slot ] )
			return;

		picture_layer_t   layers[ max_picture_layers ];
		const std::size_t layer_count = crosshair_picture_layers( m_picture.m_width, m_picture.m_height, m_options,
		                                                          m_scale, layers );

		for( std::size_t index = 0; index < layer_count; ++index )
			add_picture( slot, m_picture, layers[ index ], built );
	}

	void Crosshair::build_quickhud( std::size_t slot, built_t& built ) {
		const quickhud_state_t& state = m_states[ slot ];

		// the shapes, without a picture set.
		if( !quickhud_pictures( ) ) {
			quickhud_rects( m_quickhud_options, state, m_scale, m_rects );
			add_rects( slot, built );
			return;
		}

		// is there a gun, and is its view on the screen?
		if( !state.m_held || ( m_split && !m_views_shown[ slot ] ) )
			return;

		// a picture for each portal it can fire, in its own colours.
		for( int side = 0; side < 2; ++side ) {
			if( !state.m_can_fire[ side ] )
				continue;

			const picture_t&      picture = m_set[ side ][ state.m_placed[ side ] ? 1 : 0 ];
			const picture_place_t place   = side_place( side, picture.m_width, picture.m_height, m_scale );
			add_picture( slot, picture, { place, 0xFFFFFFFFu }, built );
		}
	}

	// m_rects into the layer, for one view in split screen.
	void Crosshair::add_rects( std::size_t slot, built_t& built ) {
		const std::uint8_t view = m_split ? static_cast< std::uint8_t >( slot ) : WorldDraw::every_slot;
		WorldDraw&         draw = game( ).world_draw( );

		for( std::size_t index = 0; index < m_rects.m_count; ++index ) {
			const rect_t& rect = m_rects.m_rects[ index ];
			if( draw.add_screen_rect( draw_layer_t::crosshair, { rect.m_x, rect.m_y, rect.m_width, rect.m_height },
			                          rect.m_colour, rect.m_key, view ) )
				++built.m_shapes;
		}
	}

	// the next row of the HUD document.
	void Crosshair::add_picture( std::size_t slot, const picture_t& picture, const picture_layer_t& layer,
	                             built_t& built ) {
		if( built.m_pictures >= m_rows.size( ) )
			return;

		picture_row_view_t& row = m_rows[ built.m_pictures++ ];
		std::snprintf( row.m_source, sizeof( row.m_source ), "%s", picture.m_source );

		// 0xAARRGGBB as #RRGGBBAA.
		const std::uint32_t tint = layer.m_tint;
		std::snprintf( row.m_colour, sizeof( row.m_colour ), "#%06X%02X", static_cast< unsigned >( tint & 0xFFFFFF ),
		               static_cast< unsigned >( tint >> 24 ) );

		// placed from its view's centre.
		row.m_left   = layer.m_place.m_left + ( m_split ? m_centres[ slot ][ 0 ] : 0 );
		row.m_top    = layer.m_place.m_top + ( m_split ? m_centres[ slot ][ 1 ] : 0 );
		row.m_width  = layer.m_place.m_width;
		row.m_height = layer.m_place.m_height;
	}

	// -- what the demos say --

	const char* Crosshair::drawn_word( bool drawing, bool hiding ) const noexcept {
		if( !m_installed )
			return "unavailable";

		if( drawing )
			return "custom";

		return hiding ? "hidden" : "stock";
	}

	void Crosshair::report( Report& report ) const {
		// the options and the pictures' hashes have records of their own. these say what of them is drawn.
		report.state( "crosshair", drawn_word( drawing_crosshair( ), hiding_dots( ) ) );
		report.value( "picture", crosshair_picture( ) );
		report.value( "scale", static_cast< double >( m_scale ) );
		report.value( "shown", m_slot_draws[ 0 ] || ( m_split && m_slot_draws[ 1 ] ) );

		report.state( "portal_indicator", drawn_word( drawing_quickhud( ), hiding_brackets( ) ) );
		report.value( "pictures", quickhud_pictures( ) );
	}

	// -- the portal indicator's row --

	CustomQuickhud::CustomQuickhud( )
	    : Feature{ "portal_indicator",
	               "the portal indicator, the game's brackets or your own: a side for each portal, filled while it is "
	               "placed, in a style and colours set in the Crosshair section; off hides both" } {
		row( section, "Portal indicator",
		     "Which portals are placed, beside the crosshair: the game's own or yours. Off: none at all." );
		goes_in( stage_t::menus );
		needs< Crosshair >( );
	}

	void CustomQuickhud::set_enabled( bool enabled ) {
		get< Crosshair >( ).set_quickhud( enabled );
	}
}
