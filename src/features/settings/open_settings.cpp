#include "open_settings.h"

#include "callback.h"
#include "challenge_mode/cm_screen.h"
#include "client.h"
#include "fullgame/fullgame_screen.h"
#include "game_display.h"
#include "game_options/game_options_screen.h"
#include "menus/menu_screen.h"
#include "mods_screen.h"
#include "practice/practice_screen.h"
#include "settings_keys.h"
#include "ui.h"
#include "ui_backend.h"

#include <cstddef>
#include <string>
#include <string_view>

namespace p2sr::settings {
	OpenSettings::OpenSettings( ) : Feature{ "settings_screen", "open the settings screen from the main menu" } {
		goes_in( stage_t::settings );
	}

	// it lists every setting the features added; each edit saves config.ini.
	void OpenSettings::install( ) {
		connect_rows( );

		std::string problem = get< GameDisplay >( ).ui_problem( SettingsScreen::document );

		if( problem.empty( ) && !screen( ).install( ) )
			problem = "the UI refused its document or data";

		if( !problem.empty( ) ) {
			fail( problem );
			return;
		}

		// the first visit to a page would otherwise wait for its document, up to 450 ms in the game.
		const bool listens =
		    events( ).add_listener< frame_event_t >( member_callback< &OpenSettings::preload_pages >, this );

		client( ).require( listens, "Settings' pages load when first opened: no room for their frame listener" );
	}

	SettingsScreen& OpenSettings::screen( ) {
		if( !m_screen )
			m_screen = std::make_unique< SettingsScreen >( config( ), ui( ) );

		return *m_screen;
	}

	void OpenSettings::preload_pages( const frame_event_t& ) {
		// wait for the main menu: the UI loads them while it sits still.
		const auto& menu = get< menu::MenuScreen >( );

		if( menu.works( ) && !menu.showing( ) )
			return;

		events( ).remove_listener< frame_event_t >( member_callback< &OpenSettings::preload_pages >, this );

		// the game's options are read before the pages load, from the game's values, which are there by now.
		get< game_options::GameOptionsScreen >( ).fill( );

		// the list with the rows of its biggest page.
		SettingsScreen& settings = screen( );
		settings.model( ).list_every_page( );

		// the screen, then each page.
		UiBackend& backend = UiBackend::instance( );
		backend.preload( SettingsScreen::screen_id );

		for( std::size_t index = 0; index < settings.page_count( ); ++index )
			backend.preload( settings.pages( )[ index ].m_screen );

		// and the other screens the main menu opens.
		for( const char* screen : { "challenge_mode", "fullgame_menu", "practice", "workshop", "demos" } )
			backend.preload( screen );
	}

	// off, Settings and the pages in its navigation close, whichever is open.
	void OpenSettings::follow( ) {
		if( on( ) )
			return;

		mods::ModsScreen&                mods_screen = get< mods::ModsScreen >( );
		game_options::GameOptionsScreen& options     = get< game_options::GameOptionsScreen >( );

		if( ui( ).showing( SettingsScreen::screen_id ) )
			screen( ).close( );

		if( ui( ).showing( mods::ModsScreen::screen_id ) )
			mods_screen.close( );

		if( options.showing( ) )
			options.close( );
	}

	bool OpenSettings::open( ) {
		return on( ) && screen( ).open( );
	}

	// Settings at the row with that label, as the search finds it.
	bool OpenSettings::open_row( const char* label ) {
		if( !open( ) )
			return false;

		// search for the row's label.
		SettingsScreen& settings = screen( );
		settings.set_query( label );

		// go to the first row found.
		const search_result_t* first = settings.search( ).first_match( );

		if( first && settings.open_result( static_cast< std::size_t >( first->m_index ) ) )
			return true;

		// no such row: Settings stays open without the search.
		settings.end_search( );
		return true;
	}

	bool OpenSettings::in_map( ) const {
		return client( ).game_state( ).m_map[ 0 ] != '\0';
	}

	bool OpenSettings::open_elsewhere( const char* section ) {
		// in a map it would leave it.
		if( in_map( ) )
			return false;

		const std::string_view wanted = section;
		const char*            opened{ };

		if( wanted == run_section )
			opened = cm::CmScreen::screen_id;
		else if( wanted == fullgame_run_section )
			opened = fullgame::FullgameScreen::screen_id;
		else if( wanted == savestates_section || wanted == recorded_partner_section )
			opened = practice::PracticeScreen::screen_id;

		return opened && get< menu::MenuScreen >( ).open_screen( opened );
	}
}
