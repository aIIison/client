#include "open_settings.h"

#include "challenge_mode/cm_screen.h"
#include "client.h"
#include "client/game_part.h"
#include "client/menus_part.h"
#include "client/mods_part.h"
#include "client/settings_part.h"
#include "fullgame/fullgame_screen.h"
#include "practice/practice_screen.h"
#include "settings_keys.h"
#include "settings_screen.h"
#include "ui.h"

#include <cstddef>
#include <string>
#include <string_view>

namespace p2sr::settings {
	OpenSettings::OpenSettings( ) : Feature{ "settings_screen", "open the settings screen from the main menu" } {
		goes_in( stage_t::settings );
	}

	// it lists every setting the features added; each edit saves config.ini.
	void OpenSettings::install( ) {
		std::string problem = client( ).game( ).ui_problem( SettingsScreen::document );

		if( problem.empty( ) && !client( ).settings( ).m_settings.install( ) )
			problem = "the UI refused its document or data";

		if( !problem.empty( ) )
			fail( problem );
	}

	// off, Settings and the pages in its navigation close, whichever is open.
	void OpenSettings::follow( ) {
		if( on( ) )
			return;

		SettingsPart&     settings    = client( ).settings( );
		mods::ModsScreen& mods_screen = client( ).mods( ).m_mods_screen;

		if( ui( ).showing( SettingsScreen::screen_id ) )
			settings.m_settings.close( );

		if( ui( ).showing( mods::ModsScreen::screen_id ) )
			mods_screen.close( );

		if( settings.m_game_options.showing( ) )
			settings.m_game_options.close( );
	}

	bool OpenSettings::open( ) {
		return on( ) && client( ).settings( ).m_settings.open( );
	}

	// Settings at the row with that label, as the search finds it.
	bool OpenSettings::open_row( const char* label ) {
		if( !open( ) )
			return false;

		// search for the row's label.
		SettingsScreen& settings = client( ).settings( ).m_settings;
		settings.set_query( label );

		// go to the first row found.
		const search_result_t* first = settings.search( ).first_match( );

		if( first && settings.open_result( static_cast< std::size_t >( first->m_index ) ) )
			return true;

		// no such row: Settings stays open without the search.
		settings.end_search( );
		return true;
	}

	bool OpenSettings::open_elsewhere( const char* section ) {
		// in a map it would leave it.
		if( client( ).game_state( ).m_map[ 0 ] )
			return false;

		const std::string_view wanted = section;
		const char*            screen{ };

		if( wanted == run_section )
			screen = cm::CmScreen::screen_id;
		else if( wanted == fullgame_run_section )
			screen = fullgame::FullgameScreen::screen_id;
		else if( wanted == savestates_section || wanted == recorded_partner_section )
			screen = practice::PracticeScreen::screen_id;

		return screen && client( ).menus( ).open_screen( screen );
	}
}
