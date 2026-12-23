#include "config.h"
#include "config_file.h"
#include "files.h"
#include "game_options/game_options_model.h"
#include "game_options/game_options_screen.h"
#include "game_options_test_support.h"
#include "screen_input.h"
#include "settings/feature_settings.h"
#include "settings/row_conditions.h"
#include "settings/setting_binds.h"
#include "settings/settings_keys.h"
#include "settings/settings_model.h"
#include "settings/settings_screen.h"
#include "test_support.h"
#include "tests.h"
#include "ui.h"

#include <cmath>
#include <cstdio>
#include <cstring>
#include <vector>

namespace p2sr::tests {
	namespace {
		// a page's client section joins one of its own (no heading of its own).
		bool slot_joined( const GameOptionsModel& model, page_t page, std::size_t section ) {
			std::size_t count{ };
			const auto* slots = model.client_slots( page, count );

			return section < count && slots[ section ].m_place < 0;
		}

		// Settings and the game pages over a sample game, on one UI.
		struct game_pages_t {
			Ui                       m_ui;
			Config                   m_config;
			settings::SettingsScreen m_settings{ m_config, m_ui };
			fake_game_t              m_game = sample_game( );
			GameOptionsScreen        m_screen;

			bool install( ) {
				return m_settings.install( ) && m_screen.install( m_game.sources( ), m_ui, m_settings );
			}
		};

		// a game option is found before its page was opened, and opening it highlights it.
		bool search_opens_game_option( game_pages_t& pages ) {
			auto& [ ui, config, settings, game, screen ] = pages;

			settings.set_query( "anti-aliasing" );
			const settings::SettingsSearch&  search = settings.search( );
			const settings::search_result_t* match  = search.first_match( );
			const bool found = match && match->m_page == 0 && std::strcmp( match->m_label, "Anti-aliasing" ) == 0 &&
			                   std::strcmp( search.results( )[ 0 ].m_label, "Video" ) == 0 &&
			                   std::strcmp( search.results( )[ 1 ].m_label, "Quality" ) == 0;

			// opening the result highlights it.
			const std::size_t  antialias = screen.model( ).find( "mat_antialias" );
			const std::int32_t quality   = screen.model( ).find_section( page_t::video, "Quality" );
			const bool         opened = match && settings.open_result( static_cast< std::size_t >( match->m_index ) ) &&
			                    ui.showing( GameOptionsScreen::screen_ids[ 0 ] ) &&
			                    !ui.showing( settings::SettingsScreen::screen_id ) &&
			                    screen.highlight( ) == static_cast< std::int32_t >( antialias ) && quality > 0;

			return found && opened;
		}

		// other pages' rows are found by help text and by key; picking a section ends the highlight.
		bool search_finds_other_pages( game_pages_t& pages ) {
			auto& [ ui, config, settings, game, screen ] = pages;
			const std::size_t antialias                  = screen.model( ).find( "mat_antialias" );

			// another page's rows, by their help text; the keys on Controls too.
			settings.show( -1 );
			settings.set_query( "music" );
			const settings::search_result_t* music = settings.search( ).first_match( );
			const bool                       audio = music && music->m_page == 1 &&
			                   screen.highlight( ) == static_cast< std::int32_t >( antialias );
			settings.set_query( "jump" );
			const settings::search_result_t* jump  = settings.search( ).first_match( );
			const bool                       binds = jump && jump->m_page == 2 &&
			                   jump->m_item == static_cast< std::int32_t >( screen.model( ).find( "+jump" ) );

			// picking a section ends that.
			screen.select_section( 0 );
			const bool ended = screen.highlight( ) == -1;

			return audio && binds && ended;
		}

		// a search from a game page opens other pages and the list.
		bool search_from_a_page( game_pages_t& pages ) {
			auto& [ ui, config, settings, game, screen ] = pages;

			// a search from one of these pages is the same one: another
			// page's row, by its variable, then a row of the list.
			screen.open( page_t::audio );
			settings.set_query( "fps_max" );
			const settings::search_result_t* cap   = settings.search( ).first_match( );
			const bool                       other = cap && std::strcmp( cap->m_label, "FPS cap" ) == 0 &&
			                   settings.open_result( static_cast< std::size_t >( cap->m_index ) ) &&
			                   ui.showing( GameOptionsScreen::screen_ids[ 0 ] ) &&
			                   !ui.showing( GameOptionsScreen::screen_ids[ 1 ] );
			settings.set_query( "sample scale" );
			const settings::search_result_t* scale = settings.search( ).first_match( );
			const bool                       list  = scale && scale->m_page == -1 &&
			                  settings.open_result( static_cast< std::size_t >( scale->m_index ) ) &&
			                  ui.showing( settings::SettingsScreen::screen_id ) &&
			                  !ui.showing( GameOptionsScreen::screen_ids[ 0 ] ) &&
			                  settings.highlight( ) == static_cast< std::int32_t >( config.find( "sample_scale" ) );

			return other && list;
		}

		// picking a sub-section or leaving the page ends a search.
		bool leaving_ends_search( game_pages_t& pages ) {
			auto& [ ui, config, settings, game, screen ] = pages;

			screen.open( page_t::controls );
			settings.set_query( "jump" );
			screen.select_section( 1 );
			const bool picked = !settings.search( ).searching( );
			settings.set_query( "jump" );
			screen.close( );
			const bool left = !settings.search( ).searching( );

			return picked && left;
		}

		// Settings' search finds every page's rows, before any page
		// was opened: a match opens its page at its sub-section with the row
		// highlighted, and picking a sub-section ends the highlight.
		bool test_settings_search( ) {
			game_pages_t pages;
			pages.m_config.add( { "sample_scale", "client", "Sample", "Sample scale", "A row of the list.",
			                      setting_type_t::toggle, 0.0, 0.0, 0.0, nullptr } );

			// install and open.
			if( !pages.install( ) || !pages.m_settings.open( ) )
				return false;

			const bool opened = search_opens_game_option( pages );
			const bool others = search_finds_other_pages( pages );
			const bool from   = search_from_a_page( pages );
			const bool ended  = leaving_ends_search( pages );
			pages.m_screen.remove( );

			return opened && others && from && ended;
		}

		// arrows step Video's Display rows, and Delete resets one.
		bool keys_step_display_rows( game_pages_t& pages ) {
			auto& [ ui, config, settings, game, screen ] = pages;
			const GameOptionsModel& model                = screen.model( );

			// Video's Display: Resolution first, then Display mode and Render scale.
			screen.key( ui_key::down, false, false );
			const bool first = screen.focus( ) == static_cast< std::int32_t >( option_of( model, "Resolution" ) );
			screen.key( ui_key::down, false, false );
			screen.key( ui_key::down, false, false );
			screen.key( ui_key::left, false, false );
			const bool stepped = screen.focus( ) == static_cast< std::int32_t >( model.find( "mat_viewportscale" ) ) &&
			                     std::fabs( game.m_variables[ "mat_viewportscale" ] - 0.95f ) < 1e-6f;
			screen.key( ui_key::del, false, false );
			const bool reset = game.m_variables[ "mat_viewportscale" ] == 1.0f;

			if( !( first && stepped && reset ) )
				std::printf( "\n  first=%d stepped=%d reset=%d\n", first, stepped, reset );

			return first && stepped && reset;
		}

		// space toggles a switch row, and Right leaves it on.
		bool keys_toggle_switch( game_pages_t& pages ) {
			auto& [ ui, config, settings, game, screen ] = pages;
			const GameOptionsModel& model                = screen.model( );

			const auto vsync = static_cast< std::int32_t >( model.find( "mat_vsync" ) );
			for( int step = 0; step < 10 && screen.focus( ) != vsync; ++step )
				screen.key( ui_key::down, false, false );

			// space toggles it.
			screen.key( ui_key::space, false, false );
			const bool toggled = screen.focus( ) == vsync && game.m_variables[ "mat_vsync" ] == 1.0f;
			screen.key( ui_key::right, false, false );
			const bool stays = game.m_variables[ "mat_vsync" ] == 1.0f && screen.focus( ) == vsync;

			if( !( toggled && stays ) )
				std::printf( "\n  toggled=%d stays=%d\n", toggled, stays );

			return toggled && stays;
		}

		// the page is one list, so Down goes on into the next sub-section; Home and End reach its ends.
		bool keys_walk_the_page( game_pages_t& pages ) {
			auto& [ ui, config, settings, game, screen ] = pages;
			const GameOptionsModel& model                = screen.model( );

			const auto antialias = static_cast< std::int32_t >( model.find( "mat_antialias" ) );
			screen.key( ui_key::down, false, false );
			const bool fov = screen.focus( ) == static_cast< std::int32_t >( model.find( "cl_fov" ) );
			screen.key( ui_key::down, false, false );
			const bool onward = fov && screen.focus( ) == antialias;
			screen.key( ui_key::end, false, false );
			const bool end = screen.focus( ) != antialias && screen.focus( ) >= 0;
			screen.key( ui_key::home, false, false );
			const bool home = screen.focus( ) == static_cast< std::int32_t >( option_of( model, "Resolution" ) );

			if( !( onward && end && home ) )
				std::printf( "\n  onward=%d end=%d home=%d\n", onward, end, home );

			return onward && end && home;
		}

		// Page Down and Up scroll between sub-sections, and picking one does too.
		bool keys_jump_subsections( game_pages_t& pages ) {
			auto& [ ui, config, settings, game, screen ] = pages;
			const auto antialias = static_cast< std::int32_t >( screen.model( ).find( "mat_antialias" ) );

			// Page Down scrolls smoothly to the next sub-section, the focus on
			// its first row; Page Up back. Picking one in the navigation
			// scrolls there too, and the keyboard goes on from it.
			const ui_model_t handle = screen.handle( );
			screen.select_section( 0 );
			screen.key( ui_key::page_down, false, false );
			const settings::page_jump_t down = settings.page_jump( handle );
			const bool paged = settings.subsection( handle ) == 1 && down.m_section == 1 && !down.m_instant &&
			                   screen.focus( ) == antialias;
			screen.key( ui_key::page_up, false, false );
			const bool up = settings.subsection( handle ) == 0 &&
			                settings.page_jump( handle ).m_serial == down.m_serial + 1;
			screen.select_section( 1 );
			screen.key( ui_key::down, false, false );
			const bool picked = settings.subsection( handle ) == 1 && screen.focus( ) == antialias;

			if( !( paged && up && picked ) )
				std::printf( "\n  paged=%d up=%d picked=%d\n", paged, up, picked );

			return paged && up && picked;
		}

		// the keyboard moves between a page's rows and changes them.
		bool test_keyboard( ) {
			game_pages_t pages;

			// install the screen.
			if( !pages.install( ) )
				return false;

			refresh_pages( pages.m_screen );

			// each subject in turn, the focus carrying on.
			const bool stepped = keys_step_display_rows( pages );
			const bool toggled = keys_toggle_switch( pages );
			const bool walked  = keys_walk_the_page( pages );
			const bool jumped  = keys_jump_subsections( pages );
			pages.m_screen.remove( );

			return stepped && toggled && walked && jumped;
		}

		// Key & conditions has no button: a right press on a number
		// row opens its value-bind bar and moves the focus there; a left
		// press, or a right one on a switch, doesn't.
		bool test_row_right_click( ) {
			Ui                       ui;
			Config                   config;
			settings::SettingsScreen settings( config, ui );
			fake_game_t              game = sample_game( );
			GameOptionsScreen        screen;

			// install the screen.
			if( !settings.install( ) || !screen.install( game.sources( ), ui, settings ) )
				return false;

			refresh_pages( screen );
			const auto scale = static_cast< std::int32_t >( screen.model( ).find( "mat_viewportscale" ) );
			const auto vsync = static_cast< std::int32_t >( screen.model( ).find( "mat_vsync" ) );

			// press rows of each kind.
			screen.press_row( scale, 0 );
			const bool left = screen.focus( ) == scale && !screen.values( ).showing( );
			screen.press_row( vsync, 1 );
			const bool switch_row = screen.focus( ) == vsync && !screen.values( ).showing( );
			screen.press_row( scale, 1 );
			const bool number = screen.focus( ) == scale && screen.values( ).showing( );

			// remove the screen.
			screen.remove( );

			// say which part failed.
			if( !( left && switch_row && number ) )
				std::printf( "\n  left=%d switch_row=%d number=%d\n", left, switch_row, number );

			return left && switch_row && number;
		}

		// a row menu's entry by its label; max_items for none.
		std::size_t menu_item( const settings::RowMenu& menu, const char* label ) {
			for( std::size_t index = 0; index < menu.count( ); ++index ) {
				if( !menu.items( )[ index ].m_heading && std::strcmp( menu.items( )[ index ].m_label, label ) == 0 )
					return index;
			}

			return settings::RowMenu::max_items;
		}

		// a game page's client row as Settings shows it; null for none.
		const settings::row_t* page_row( const settings::SettingsScreen& settings, setting_id_t setting ) {
			const settings::SettingsModel& model = settings.page_model( );
			for( std::size_t index = 0; index < *model.row_count( ); ++index ) {
				if( model.rows( )[ index ].m_kind == static_cast< std::int32_t >( settings::row_kind_t::setting ) &&
				    model.rows( )[ index ].m_id == static_cast< std::int32_t >( setting ) )
					return &model.rows( )[ index ];
			}

			return nullptr;
		}

		run_mode_t practice_mode( void* ) {
			return run_mode_t::practice;
		}

		// the client's rows beside Settings and the game pages, and what the row menu last bound.
		struct client_page_t {
			Ui                        m_ui;
			Config                    m_config;
			settings::FeatureSettings m_rows;
			settings::SettingsScreen  m_settings{ m_config, m_ui };
			GameOptionsScreen         m_screen;
			fake_game_t               m_game = sample_game( );
			setting_id_t              m_amount{ invalid_setting };
			setting_id_t              m_sway{ invalid_setting };
			setting_id_t              m_shadow{ invalid_setting };
			setting_id_t              m_bound{ invalid_setting };
			settings::bind_kind_t     m_kind{ };
		};

		std::uint32_t client_offers( void* context, setting_id_t setting ) {
			return static_cast< client_page_t* >( context )->m_rows.offers( setting );
		}

		// the row menu's places.
		bool client_place( void* context, setting_id_t setting, std::size_t index, char* label, std::size_t size ) {
			const auto& wired = *static_cast< client_page_t* >( context );
			return settings::place_item( wired.m_rows.places( setting ), *wired.m_config.info( setting ), index, label,
			                             size );
		}

		void client_edit_place( void* context, setting_id_t setting, std::int32_t index ) {
			static_cast< client_page_t* >( context )->m_settings.places( ).open( setting, index );
		}

		// the place editor's source.
		std::vector< settings::exception_t > client_places( void* context, setting_id_t setting ) {
			return static_cast< settings::FeatureSettings* >( context )->places( setting );
		}

		bool client_set_places( void* context, setting_id_t setting,
		                        const std::vector< settings::exception_t >& exceptions ) {
			return static_cast< settings::FeatureSettings* >( context )->set_places( setting, exceptions );
		}

		// the menu's Bind, as the client does it.
		void client_bind( void* context, setting_id_t setting, settings::bind_kind_t kind ) {
			auto& wired   = *static_cast< client_page_t* >( context );
			wired.m_bound = setting;
			wired.m_kind  = kind;

			if( settings::number_bind( kind ) )
				wired.m_settings.edit_values( setting, kind );
		}

		// an older file's rows, and a number on their page too for its value binds.
		bool load_client_rows( client_page_t& page, TempFolder& folder ) {
			auto& config = page.m_config;
			auto& rows   = page.m_rows;

			write_file( folder.file( config_file_name ),
			            "version = 2\nfeature_no_weapon_sway = 1\nsettings.only_in = "
			            "\"feature_no_viewmodel_shadow=coop\"\nfeature_no_viewmodel_shadow = 1\n" );

			settings::FeatureSettings::sources_t sources{ };
			sources.m_apply     = apply_nothing;
			sources.m_available = always_available;
			sources.m_mode      = practice_mode;

			// load and install.
			if( !config.load( folder.path( ) ) || !rows.install( config, sources ) )
				return false;

			page.m_amount = config.add( { "test_sway_amount", "client", "Portal gun", "Sway amount",
			                              "How far it sways.", setting_type_t::integer, 5.0, 0.0, 10.0, nullptr } );
			rows.rows_added( );
			page.m_sway   = config.find( "feature_no_weapon_sway" );
			page.m_shadow = config.find( "feature_no_viewmodel_shadow" );

			return true;
		}

		// the client's wiring, as core/client.cpp does it: a number's bind
		// opens the value bar, a switch's waits for its key on Controls.
		bool open_client_page( client_page_t& page ) {
			settings::RowMenu::source_t menu{ };
			menu.m_context    = &page;
			menu.m_offers     = client_offers;
			menu.m_place      = client_place;
			menu.m_edit_place = client_edit_place;
			menu.m_bind       = client_bind;

			// the editor saves to the rows.
			settings::PlaceEditor::source_t places{ };
			places.m_context    = &page.m_rows;
			places.m_places     = client_places;
			places.m_set_places = client_set_places;
			page.m_settings.places( ).set_source( places );

			// with the rows' state.
			page.m_settings.set_row_state( &settings::FeatureSettings::row_state, &page.m_rows );
			page.m_settings.set_row_menu( &settings::FeatureSettings::row_menu, &page.m_rows, menu );

			// a sample game.
			page.m_game.m_variables[ "cl_viewmodelfov" ]      = 50.0f;
			page.m_game.m_binds[ settings::key_named( "g" ) ] = settings::setting_bind( settings::bind_kind_t::toggle,
			                                                                            "feature_no_weapon_sway" );

			// install and open.
			return page.m_settings.install( ) &&
			       page.m_screen.install( page.m_game.sources( ), page.m_ui, page.m_settings ) &&
			       page.m_screen.open( page_t::video );
		}

		// the file's rows loaded, and they sit on Video's own Portal gun section.
		bool client_rows_on_video( client_page_t& page ) {
			auto& [ ui, config, rows, settings, screen, game, amount, sway, shadow, bound_row, kind ] = page;
			const GameOptionsModel& model                                                             = screen.model( );

			const settings::row_t* sway_row   = page_row( settings, sway );
			const settings::row_t* shadow_row = page_row( settings, shadow );
			const bool             loaded =
			    sway_row && sway_row->m_on && shadow_row && !shadow_row->m_on &&
			    std::strcmp( shadow_row->m_tag, "Coop: On" ) == 0 && rows.places( shadow ).size( ) == 1 &&
			    model.find(
			        settings::setting_bind( settings::bind_kind_t::toggle, "feature_no_weapon_sway" ).c_str( ) ) >=
			        GameOptionsModel::setting_bind_base;

			// Video's own Portal gun section, after the game's portal gun
			// field of view; off the list.
			const std::int32_t  section = model.find_section( page_t::video, "Portal gun" );
			const option_row_t* fov     = row_of( model, "Portal gun field of view" );
			const bool          placed  = section >= 1 && section == model.own_sections( page_t::video ) - 1 &&
			                    slot_joined( model, page_t::video, 0 ) && fov && fov->m_section == section &&
			                    fov < row_with( model, model.client_option( static_cast< std::int32_t >( sway ) ) ) &&
			                    model.client_option( static_cast< std::int32_t >( sway ) ) >= 0 &&
			                    model.client_setting( model.client_option( static_cast< std::int32_t >( amount ) ) ) ==
			                        static_cast< std::int32_t >( amount ) &&
			                    *settings.page_model( ).section_count( ) == 1 &&
			                    std::strcmp( settings.page_model( ).sections( )[ 0 ].m_label, "Portal gun" ) == 0 &&
			                    !settings.model( ).reveal( sway );

			if( !( loaded && placed ) )
				std::printf( "\n  loaded=%d placed=%d\n", loaded, placed );

			return loaded && placed;
		}

		// the keyboard reaches them after the page's own rows and changes them.
		bool keys_change_client_rows( client_page_t& page ) {
			auto& [ ui, config, rows, settings, screen, game, amount, sway, shadow, bound_row, kind ] = page;
			const GameOptionsModel& model                                                             = screen.model( );

			screen.key( ui_key::end, false, false );
			const bool last = screen.focus( ) == model.client_option( static_cast< std::int32_t >( amount ) ) &&
			                  settings.page_model( ).focused( ) == amount && settings.page_model( ).showing_focus( );
			while( screen.focus( ) != model.client_option( static_cast< std::int32_t >( sway ) ) &&
			       screen.focus( ) >= 0 && settings.page_model( ).focused( ) != invalid_setting )
				screen.key( ui_key::up, false, false );

			// the focus reaches the row.
			const bool focused = settings.page_model( ).focused( ) == sway;
			screen.key( ui_key::left, false, false );
			const bool left = !config.toggle( sway );
			screen.key( ui_key::right, false, false );
			const bool right = config.toggle( sway );
			screen.key( ui_key::enter, false, false );
			const bool enter = !config.toggle( sway );
			screen.key( ui_key::enter, false, false );
			screen.key( ui_key::del, false, false );
			const bool reset = !config.toggle( sway ) && page_row( settings, sway ) &&
			                   !page_row( settings, sway )->m_on;

			if( !( last && focused && left && right && enter && reset ) )
				std::printf( "\n  last=%d focused=%d left=%d right=%d enter=%d reset=%d\n", last, focused, left, right,
				             enter, reset );

			return last && focused && left && right && enter && reset;
		}

		// Shift+Enter's menu adds a place, then hands the bind over.
		bool client_row_menu_works( client_page_t& page ) {
			auto& [ ui, config, rows, settings, screen, game, amount, sway, shadow, bound_row, kind ] = page;

			// Shift+Enter opens its menu: Add a place opens the editor, and the place shows on the row's tag
			// once it names somewhere; Escape closes it. Bind hands over to the page that takes the key.
			screen.key( ui_key::enter, true, false );
			settings::RowMenu& row_menu = settings.menu( );
			const bool         opened = row_menu.showing( ) && row_menu.owner( ) == static_cast< std::int32_t >( sway );
			row_menu.pick( menu_item( row_menu, "Add a place\xE2\x80\xA6" ) );
			settings.places( ).flip( 1 );
			const bool limited = settings.places( ).showing( ) && rows.places( sway ).size( ) == 1 &&
			                     page_row( settings, sway ) &&
			                     std::strcmp( page_row( settings, sway )->m_tag, "Coop: On" ) == 0;
			screen.key( ui_key::escape, false, false );
			screen.key( ui_key::enter, true, false );
			const bool reopened = !settings.places( ).showing( ) && screen.showing( ) && row_menu.showing( );
			row_menu.pick( menu_item( row_menu, settings::bind_kind_label( settings::bind_kind_t::toggle ) ) );
			const bool bound = bound_row == sway && kind == settings::bind_kind_t::toggle && !row_menu.showing( );

			if( !( opened && limited && reopened && bound ) )
				std::printf( "\n  opened=%d limited=%d reopened=%d bound=%d\n", opened, limited, reopened, bound );

			return opened && limited && reopened && bound;
		}

		// a right press on the number opens its menu, and a value bind the value bar.
		bool right_press_binds_values( client_page_t& page ) {
			auto& [ ui, config, rows, settings, screen, game, amount, sway, shadow, bound_row, kind ] = page;
			const GameOptionsModel& model                                                             = screen.model( );
			settings::RowMenu&      row_menu = settings.menu( );

			// a right press on the number: the focus goes there and its menu
			// opens; a value bind opens Settings' value bar, Escape closes it.
			settings.press_row( amount, 1 );
			const bool pressed = screen.focus( ) == model.client_option( static_cast< std::int32_t >( amount ) ) &&
			                     row_menu.owner( ) == static_cast< std::int32_t >( amount );
			row_menu.pick( menu_item( row_menu, settings::bind_kind_label( settings::bind_kind_t::values ) ) );
			const bool values = bound_row == amount && settings.values( ).showing( );
			screen.key( ui_key::escape, false, false );
			const bool closed = !settings.values( ).showing( ) && screen.showing( );

			if( !( pressed && values && closed ) )
				std::printf( "\n  pressed=%d values=%d closed=%d\n", pressed, values, closed );

			return pressed && values && closed;
		}

		// the search finds them under Video's Portal gun and opens the row highlighted.
		bool search_finds_client_row( client_page_t& page ) {
			auto& [ ui, config, rows, settings, screen, game, amount, sway, shadow, bound_row, kind ] = page;
			const GameOptionsModel& model                                                             = screen.model( );
			const std::int32_t      section = model.find_section( page_t::video, "Portal gun" );

			settings.set_query( "weapon sway" );
			const settings::search_result_t* match = settings.search( ).first_match( );
			const bool found = match && match->m_page == 0 && std::strcmp( match->m_label, "No weapon sway" ) == 0 &&
			                   match->m_section_index == section &&
			                   settings.open_result( static_cast< std::size_t >( match->m_index ) ) &&
			                   screen.highlight( ) == model.client_option( static_cast< std::int32_t >( sway ) ) &&
			                   settings.highlight( ) == static_cast< std::int32_t >( sway );

			return found;
		}

		// the portal gun's rows are on Video as Settings' own rows. an older file's value, condition
		// and bind still load, and the rows work as on a client page: order, search, menu and binds.
		bool test_client_rows( ) {
			TempFolder    folder{ "client_rows" };
			client_page_t page;

			if( !load_client_rows( page, folder ) || !open_client_page( page ) )
				return false;

			refresh_pages( page.m_screen );

			// each subject in turn, on the one page.
			const bool shown  = client_rows_on_video( page );
			const bool keys   = keys_change_client_rows( page );
			const bool menu   = client_row_menu_works( page );
			const bool values = right_press_binds_values( page );
			const bool found  = search_finds_client_row( page );

			// remove everything.
			page.m_screen.remove( );
			page.m_rows.remove( );

			return shown && keys && menu && values && found;
		}

		constexpr test_t tests[]{
		    { "game options keyboard", test_keyboard },
		    { "game options row right click", test_row_right_click },
		    { "game options client rows on video", test_client_rows },
		    { "game options in settings search", test_settings_search },
		};
	}

	test_table_t game_options_settings_tests( ) noexcept {
		return make_table( tests );
	}
}
