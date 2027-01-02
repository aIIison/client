#include "config.h"
#include "game_options/game_options_model.h"
#include "game_options_test_support.h"
#include "settings/row_menu.h"
#include "settings/settings_model.h"
#include "settings/settings_screen.h"
#include "settings_shown.h"
#include "settings_test_support.h"
#include "tests.h"
#include "ui.h"

#include <cstring>
#include <string>

// Settings' Favourites page: the rows a player put there from their menu, without headings.
namespace p2sr::tests {
	namespace {
		setting_id_t add_toggle( Config& config, const char* name, const char* owner, const char* section ) {
			return config.add( { name, owner, section, name, "", setting_type_t::toggle, 0.0, 0.0, 0.0, nullptr } );
		}

		// the page's rows as "name name ", a heading as "[heading] ".
		std::string page_text( const SettingsModel& model ) {
			std::string text;
			for( std::size_t index = 0; index < *model.row_count( ); ++index ) {
				const row_t& row = model.rows( )[ index ];
				if( row.is( row_kind_t::setting ) )
					text += model.row_name( static_cast< setting_id_t >( row.m_id ) ) + " ";
				else
					text += std::string{ "[" } + row.m_label + "] ";
			}

			return text;
		}

		bool page_is( const SettingsModel& model, const char* id ) {
			const std::int32_t page = model.page( );
			return page >= 0 && std::strcmp( model.pages( )[ page ].m_id, id ) == 0;
		}

		// rows of the client on two pages (one under Advanced), a mod's and one of the game's.
		struct favourites_t {
			TestClient        m_client;
			Config&           m_config{ m_client.config( ) };
			GameOptionsModel& m_options{ m_client.get< GameOptionsScreen >( ).model( ) };
			SettingsModel     m_model{ m_config };

			setting_id_t m_kept{ };
			setting_id_t m_filter{ };
			setting_id_t m_scale{ };
			setting_id_t m_mod{ };
			setting_id_t m_vsync{ };

			favourites_t( ) {
				setting_info_t names{ };
				names.m_name         = SettingsScreen::favourites_setting;
				names.m_owner        = "client";
				names.m_section      = "Interface";
				names.m_label        = "Favourites";
				names.m_description  = "";
				names.m_type         = setting_type_t::text;
				names.m_default_text = "";
				names.m_store        = setting_store_t::state;
				m_kept               = m_config.add( names );

				m_filter = add_toggle( m_config, "console_filter", "client", "Console" );
				m_scale  = add_toggle( m_config, "hud_scale", "client", "HUD" );
				m_mod    = add_toggle( m_config, "alpha_speed", "alpha", "Speed" );

				m_client.game( ).m_variables[ "mat_vsync" ] = "1";
				m_options.refresh( );

				std::size_t option{ };
				if( m_options.find_row( "mat_vsync", option ) )
					m_vsync = game_row_base + static_cast< setting_id_t >( option );

				m_model.set_game_rows( &m_options );
				m_model.set_favourites( m_kept );
				m_model.rebuild( );
			}
		};

		// without any, the page is there and empty, and Settings opens on the next one.
		bool test_no_favourites( ) {
			favourites_t   test;
			SettingsModel& model = test.m_model;

			const bool opens_past = model.lists_favourites( 0 ) && !page_is( model, "favourites" );
			const bool empty      = model.select_page( 0 ) && page_is( model, "favourites" ) &&
			                   *model.row_count( ) == 0 && *model.section_count( ) == 0;

			SettingsModel without( test.m_config );
			without.rebuild( );

			return opens_past && empty && !without.lists_favourites( 0 ) &&
			       without.offers( test.m_scale ) == 0;
		}

		// a row of every kind goes on the page, in the order they were added and without headings, and off it again.
		bool test_favourites_page( ) {
			favourites_t   test;
			SettingsModel& model = test.m_model;

			const bool offered = model.offers( test.m_scale ) == row_offer::add_favourite;
			for( const setting_id_t row : { test.m_mod, test.m_filter, test.m_scale, test.m_vsync } )
				model.turn_favourite( row );

			const bool kept = std::strcmp( test.m_config.text( test.m_kept ),
			                               "alpha_speed,console_filter,hud_scale,mat_vsync," ) == 0 &&
			                  model.offers( test.m_scale ) == row_offer::remove_favourite;

			model.select_page( 0 );
			const std::string all = page_text( model );

			model.turn_favourite( test.m_filter );
			model.turn_favourite( test.m_mod );
			const std::string fewer = page_text( model );
			const bool        ok    = offered && kept &&
			                all == "alpha_speed console_filter hud_scale mat_vsync " &&
			                fewer == "hud_scale mat_vsync ";

			if( !ok )
				std::printf( "\n  offered=%d kept=%d\n  %s\n  %s\n", offered, kept, all.c_str( ), fewer.c_str( ) );

			return ok;
		}

		// a favourite's own page keeps it: the search and a link lead there.
		bool test_favourite_stays_home( ) {
			favourites_t   test;
			SettingsModel& model = test.m_model;
			model.turn_favourite( test.m_scale );
			model.select_page( 0 );

			int        found = 0;
			const auto count = []( void* context, const search_entry_t& entry ) {
				if( std::strcmp( entry.m_keywords, "hud_scale" ) == 0 )
					++*static_cast< int* >( context );
			};
			for( std::size_t page = 0; page < model.page_count( ); ++page )
				model.search_entries( page, count, &found );

			return found == 1 && model.reveal( test.m_scale ) && page_is( model, "hud" );
		}

		// the menu's first entry puts the row on the page and closes.
		bool test_favourite_menu( ) {
			favourites_t      test;
			RowMenu           menu;
			RowMenu::source_t source{ };

			source.m_context = &test.m_model;
			source.m_offers  = []( void* context, setting_id_t row ) {
                return static_cast< SettingsModel* >( context )->offers( row );
			};
			source.m_favourite = []( void* context, setting_id_t row ) {
				static_cast< SettingsModel* >( context )->turn_favourite( row );
			};
			menu.set_source( source );

			const bool adds = menu.open( test.m_scale ) && menu.*g_menu_count == 1 && menu.*g_menu_at == 0 &&
			                  std::strcmp( ( menu.*g_menu_items )[ 0 ].m_label, "Add to favourites" ) == 0;
			menu.pick( 0 );
			const bool added = !menu.showing( ) && test.m_model.favourite( test.m_scale );

			const bool removes = menu.open( test.m_scale ) &&
			                     std::strcmp( ( menu.*g_menu_items )[ 0 ].m_label, "Remove from favourites" ) == 0;
			menu.pick( 0 );

			return adds && added && removes && !test.m_model.favourite( test.m_scale ) &&
			       !test.m_config.text( test.m_kept )[ 0 ];
		}

		// the screen keeps them in the client's state, and a section's link passes the page by.
		bool test_favourites_screen( ) {
			Ui             ui;
			Config         config;
			SettingsScreen screen( config, ui );

			const setting_id_t scale  = add_toggle( config, "hud_scale", "client", "HUD" );
			const setting_id_t filter = add_toggle( config, "console_filter", "client", "Console" );
			if( !screen.install( ) || !screen.open( ) )
				return false;

			screen.turn_favourite( scale );
			screen.turn_favourite( filter );
			const setting_id_t kept  = config.find( SettingsScreen::favourites_setting );
			const bool         state = kept != invalid_setting && config.info( kept )->m_store == setting_store_t::state &&
			                   std::strcmp( config.text( kept ), "hud_scale,console_filter," ) == 0;

			const bool page = screen.show_list_page( 0 ) && page_is( screen.model( ), "favourites" ) &&
			                  page_text( screen.model( ) ) == "hud_scale console_filter ";
			const bool link = screen.select_section( "HUD" ) && page_is( screen.model( ), "hud" );

			// one that goes off the page while it shows.
			screen.show_list_page( 0 );
			screen.turn_favourite( scale );

			return state && page && link && page_is( screen.model( ), "favourites" ) &&
			       page_text( screen.model( ) ) == "console_filter ";
		}

		constexpr test_t tests[]{
		    { "settings without favourites", test_no_favourites },
		    { "settings favourites page", test_favourites_page },
		    { "settings favourite stays on its page", test_favourite_stays_home },
		    { "settings favourite in the menu", test_favourite_menu },
		    { "settings favourites on the screen", test_favourites_screen },
		};
	}

	const add_tests_t add{ tests };
}
