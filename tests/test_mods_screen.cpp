// the Mods screen and its page in Settings.

#include "config.h"
#include "events.h"
#include "mod_loader.h"
#include "mods_screen.h"
#include "screen_input.h"
#include "settings/settings_model.h"
#include "settings/settings_screen.h"
#include "tests.h"
#include "ui.h"

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

namespace p2sr::tests {
	namespace {
		// three mods as the loader would report them: loaded, practice only and broken.
		std::vector< mods::mod_status_t > sample_status( Config& config ) {
			std::vector< mods::mod_status_t > mods( 3 );
			mods[ 0 ].m_id = mods[ 0 ].m_name = "jumps";
			mods[ 0 ].m_version               = "1.2.0";
			mods[ 0 ].m_loaded = mods[ 0 ].m_active = mods[ 0 ].m_native = true;
			mods[ 1 ].m_id = mods[ 1 ].m_name = "noclip_helper";
			mods[ 1 ].m_loaded = mods[ 1 ].m_practice_only = true;
			mods[ 2 ].m_id                                 = "broken";
			mods[ 2 ].m_error                              = "mod.json isn't valid JSON";

			for( std::size_t index = 0; index < 2; ++index ) {
				mods[ index ].m_switch           = mods::add_switch( config, mods[ index ].m_id, mods[ index ].m_name );
				mods[ index ].m_enabled_at_start = true;
				mods[ index ].m_enabled          = config.toggle( mods[ index ].m_switch );
			}

			return mods;
		}

		std::vector< mods::mod_status_t > sample_page_status( void* context ) {
			return sample_status( *static_cast< Config* >( context ) );
		}

		// the Mods page's sources over the sample mods.
		mods::mods_sources_t page_sources( Ui& ui, Config& config, settings::SettingsScreen& settings ) {
			mods::mods_sources_t sources{ };
			sources.m_ui       = &ui;
			sources.m_config   = &config;
			sources.m_settings = &settings;
			sources.m_folder   = "C:/user data/mods";
			sources.m_context  = &config;
			sources.m_status   = &sample_page_status;

			return sources;
		}

		// the Mods page: a row per mod with its state, a switch that saves and
		// says it waits for the next start, and its place in Settings.
		bool test_mods_screen( ) {
			// a Mods page over three mods: loaded, practice only and broken.
			Ui                       ui;
			Config                   config;
			Events                   events;
			settings::SettingsScreen settings( config, ui );
			mods::ModsScreen         screen;

			if( !settings.install( ) )
				return false;

			// its sources, with the sample mods as the loader's status.
			mods::mods_sources_t sources = page_sources( ui, config, settings );
			sources.m_events             = &events;

			if( !screen.install( sources ) )
				return false;

			// a row per mod with its state, and the page in Settings.
			const mods::mod_row_t* rows  = screen.rows( );
			const bool             shown = screen.row_count( ) == 3 &&
			                   rows[ 0 ].m_state == static_cast< std::int32_t >( mods::mod_state_t::loaded ) &&
			                   rows[ 0 ].m_native &&
			                   rows[ 1 ].m_state == static_cast< std::int32_t >( mods::mod_state_t::off_in_run ) &&
			                   std::strstr( rows[ 1 ].m_detail, "Practice" ) &&
			                   rows[ 2 ].m_state == static_cast< std::int32_t >( mods::mod_state_t::failed ) &&
			                   std::strcmp( rows[ 2 ].m_detail, "mod.json isn't valid JSON" ) == 0 &&
			                   !rows[ 2 ].m_switchable &&
			                   std::strcmp( screen.status_text( ), "2 loaded, 1 failed" ) == 0;
			const bool page = settings.page_count( ) == 1 && std::strcmp( settings.pages( )[ 0 ].m_id, "mods" ) == 0;

			// switching the loaded mod off waits for the next start; the broken one has no switch.
			const bool toggled = screen.toggle( 0 ) && !config.toggle( config.find( "mods.jumps" ) ) &&
			                     screen.rows( )[ 0 ].m_pending &&
			                     std::strstr( screen.rows( )[ 0 ].m_note, "next start" ) && !screen.toggle( 2 ) &&
			                     !screen.toggle( 9 );

			// installing again (a client restart) keeps one page.
			screen.remove( );
			const bool again = screen.install( sources ) && settings.page_count( ) == 1;
			screen.remove( );

			return shown && page && toggled && again;
		}

		// a Settings screen with the Mods page in it.
		struct mods_page_t {
			Ui                       m_ui;
			Config                   m_config;
			settings::SettingsScreen m_settings{ m_config, m_ui };
			mods::ModsScreen         m_screen;
		};

		bool count_quit( void* context ) {
			++*static_cast< std::size_t* >( context );
			return true;
		}

		bool keys_move_the_focus( mods_page_t& page ) {
			mods::ModsScreen& screen = page.m_screen;

			// every state is in words.
			const mods::mod_row_t* rows  = screen.rows( );
			const bool             words = std::strcmp( rows[ 0 ].m_state_name, "Loaded" ) == 0 &&
			                   std::strcmp( rows[ 1 ].m_state_name, "Off in Run mode" ) == 0 &&
			                   std::strcmp( rows[ 2 ].m_state_name, "Error" ) == 0;

			// the first press shows the focus, the next ones move it; End and Home go to the ends.
			screen.key( ui_key::down );
			const bool shown = screen.focused( ) == 0 && rows[ 0 ].m_focused;
			screen.key( ui_key::down );
			const bool moved = screen.focused( ) == 1 && rows[ 1 ].m_focused && !rows[ 0 ].m_focused;
			screen.key( ui_key::end );
			const bool end = screen.focused( ) == 2;
			screen.key( ui_key::down );
			const bool stays = screen.focused( ) == 2;
			screen.key( ui_key::home );
			const bool home = screen.focused( ) == 0;

			return words && shown && moved && end && stays && home;
		}

		bool keys_work_the_switch( mods_page_t& page ) {
			Config&           config = page.m_config;
			mods::ModsScreen& screen = page.m_screen;

			// Right on a mod that is on changes nothing; Left switches it off, Enter back on.
			const setting_id_t jumps = config.find( "mods.jumps" );
			screen.key( ui_key::right );
			const bool kept = config.toggle( jumps ) && !screen.rows( )[ 0 ].m_pending;
			screen.key( ui_key::left );
			const bool off = !config.toggle( jumps ) && screen.rows( )[ 0 ].m_pending;

			return kept && off;
		}

		bool quit_asks_first( mods_page_t& page, const std::size_t& quits ) {
			const setting_id_t     jumps  = page.m_config.find( "mods.jumps" );
			Ui&                    ui     = page.m_ui;
			Config&                config = page.m_config;
			mods::ModsScreen&      screen = page.m_screen;
			const mods::mod_row_t* rows   = screen.rows( );

			// a changed switch offers to quit: the first press asks, Escape takes it back, Enter quits.
			const bool asked = !screen.quit( ) && screen.confirming( ) && quits == 0;
			screen.key( ui_key::escape );
			const bool backed = !screen.confirming( ) && ui.showing( mods::ModsScreen::screen_id ) && quits == 0;
			screen.quit( );
			screen.key( ui_key::enter );
			const bool quit = quits == 1 && !screen.confirming( ) && !rows[ 0 ].m_enabled;
			screen.key( ui_key::enter );
			const bool on = config.toggle( jumps ) && !screen.rows( )[ 0 ].m_pending && !screen.quit( ) &&
			                !screen.confirming( );

			return asked && backed && quit && on;
		}

		bool search_opens_the_mod( mods_page_t& page ) {
			Ui&                       ui       = page.m_ui;
			settings::SettingsScreen& settings = page.m_settings;
			mods::ModsScreen&         screen   = page.m_screen;

			// the search lists a mod under the page; opening it focuses that mod.
			settings.set_query( "noclip" );
			const settings::search_result_t* match = settings.search( ).first_match( );
			const bool                       found = match && std::strcmp( match->m_label, "noclip_helper" ) == 0 &&
			                   settings.open_result( static_cast< std::size_t >( match->m_index ) ) &&
			                   screen.focused( ) == 1 && ui.showing( mods::ModsScreen::screen_id );

			return found;
		}

		// Settings' own list shows, on the page with that label.
		bool list_shows( mods_page_t& page, const char* label ) {
			const settings::SettingsModel& list = page.m_settings.model( );

			return page.m_ui.showing( settings::SettingsScreen::screen_id ) &&
			       !page.m_ui.showing( mods::ModsScreen::screen_id ) &&
			       std::strcmp( list.pages( )[ list.page( ) ].m_label, label ) == 0;
		}

		bool page_keys_turn_pages( mods_page_t& page ) {
			Ui&                       ui       = page.m_ui;
			settings::SettingsScreen& settings = page.m_settings;
			mods::ModsScreen&         screen   = page.m_screen;

			// Page Up turns to Favourites; Page Down back to Mods, and on to General.
			screen.key( ui_key::page_up );
			const bool before = list_shows( page, "Favourites" );
			settings.key( ui_key::page_down );
			const bool back = ui.showing( mods::ModsScreen::screen_id );
			screen.key( ui_key::page_down );

			return before && back && list_shows( page, "General" );
		}

		// every mod in one list, its state in words; the keyboard works it as Settings' list does,
		// the search finds a mod by its name, and "Quit to apply" asks before it quits.
		bool test_mods_page_keys( ) {
			// the same page with a quit callback that counts.
			mods_page_t page;
			std::size_t quits{ };

			if( !page.m_settings.install( ) )
				return false;

			mods::mods_sources_t sources = page_sources( page.m_ui, page.m_config, page.m_settings );
			sources.m_quit               = &count_quit;
			sources.m_quit_context       = &quits;

			if( !page.m_screen.install( sources ) || !page.m_screen.open( ) )
				return false;

			// each part goes on from where the one before left the page.
			const bool focus    = keys_move_the_focus( page );
			const bool switched = keys_work_the_switch( page );
			const bool quit     = quit_asks_first( page, quits );
			const bool found    = search_opens_the_mod( page );
			const bool turned   = page_keys_turn_pages( page );
			page.m_screen.remove( );

			return focus && switched && quit && found && turned;
		}

		// a page row of the shown mod's settings, by its label; null for none.
		const settings::row_t* mod_settings_row( const settings::SettingsScreen& settings, const char* label ) {
			const settings::SettingsModel& rows = settings.page_model( );
			for( std::size_t index = 0; index < *rows.row_count( ); ++index ) {
				if( std::strcmp( rows.rows( )[ index ].m_label, label ) == 0 )
					return &rows.rows( )[ index ];
			}

			return nullptr;
		}

		// the two settings the keys change.
		struct jumps_settings_t {
			setting_id_t m_shown{ };
			setting_id_t m_size{ };
		};

		jumps_settings_t add_jumps_settings( Config& config ) {
			jumps_settings_t ids;

			// what the loader adds for a mod's own settings: "jumps" has two, the others none.
			ids.m_shown = config.add( { "jumps_shown", "jumps", "Display", "Show the jumps", "Counts the jumps.",
			                            setting_type_t::toggle, 1.0, 0.0, 0.0, nullptr } );
			ids.m_size  = config.add( { "jumps_size", "jumps", "Display", "Counter size", "How big the count is.",
			                            setting_type_t::decimal, 1.0, 0.5, 2.0, nullptr } );
			config.add( { "jumps_reset", "jumps", "Binds", "Reset the count", "Starts at zero.", setting_type_t::key,
			              0.0, 0.0, 0.0, nullptr } );

			return ids;
		}

		bool mod_settings_page_is_gone( mods_page_t& page ) {
			settings::SettingsScreen& settings = page.m_settings;

			// no Mod settings page anywhere in Settings: the list has none, the navigation lists Mods.
			bool listed = false;

			for( std::size_t index = 0; index < settings.model( ).page_count( ); ++index )
				listed = listed || std::strcmp( settings.model( ).pages( )[ index ].m_id, "mod_settings" ) == 0 ||
				         std::strcmp( settings.model( ).pages( )[ index ].m_id, "mods" ) == 0;

			return !listed && settings.page_count( ) == 1 && std::strcmp( settings.pages( )[ 0 ].m_id, "mods" ) == 0;
		}

		bool button_opens_mod_settings( mods_page_t& page ) {
			Ui&                       ui       = page.m_ui;
			settings::SettingsScreen& settings = page.m_settings;
			mods::ModsScreen&         screen   = page.m_screen;

			// only the mod with settings offers them.
			const mods::mod_row_t* rows    = screen.rows( );
			const bool             buttons = rows[ 0 ].m_settings && !rows[ 1 ].m_settings && !rows[ 2 ].m_settings &&
			                     !screen.open_settings( 1 ) && !screen.open_settings( 2 ) &&
			                     !screen.open_settings( 9 ) && screen.viewing( ) == -1;

			// its settings button opens them: that mod's rows only, under its sections.
			const bool opened = screen.open_settings( 0 ) && screen.viewing( ) == 0 &&
			                    mod_settings_row( settings, "Show the jumps" ) &&
			                    mod_settings_row( settings, "Reset the count" ) &&
			                    mod_settings_row( settings, "Display" ) &&
			                    !mod_settings_row( settings, "Show the timer" ) && settings.highlight( ) == -1;

			// Back returns to the list at that mod.
			screen.back( );
			const bool back = screen.viewing( ) == -1 && screen.focused( ) == 0 &&
			                  ui.showing( mods::ModsScreen::screen_id );

			// so does Esc, the ring on the mod.
			screen.open_settings( 0 );
			screen.key( ui_key::escape );
			const bool escaped = screen.viewing( ) == -1 && screen.focused( ) == 0 && rows[ 0 ].m_focused &&
			                     ui.showing( mods::ModsScreen::screen_id );

			return buttons && opened && back && escaped;
		}

		bool keys_work_mod_settings( mods_page_t& page, const jumps_settings_t& ids ) {
			Ui&                       ui       = page.m_ui;
			Config&                   config   = page.m_config;
			settings::SettingsScreen& settings = page.m_settings;
			mods::ModsScreen&         screen   = page.m_screen;
			const setting_id_t        shown    = ids.m_shown;
			const setting_id_t        size     = ids.m_size;

			// Shift+Enter on the focused mod opens its settings with the keys on
			// the first row; Left switches it off, Down moves on, Right steps.
			screen.key( ui_key::up );
			screen.key( ui_key::enter, true );
			const bool keyed = screen.viewing( ) == 0 && settings.page_model( ).focused( ) == shown;
			screen.key( ui_key::left );
			screen.key( ui_key::down );
			screen.key( ui_key::right );
			const bool worked = !config.toggle( shown ) && settings.page_model( ).focused( ) == size &&
			                    config.decimal( size ) > 1.0f && ui.showing( mods::ModsScreen::screen_id );

			// Restore defaults, then Esc: the bar with Undo shows over the list too, so Ctrl+Z works there.
			const bool restored = settings.restore_page_rows( ) && config.toggle( shown );
			screen.key( ui_key::escape );
			const bool left = screen.viewing( ) == -1 && ui.showing( mods::ModsScreen::screen_id );
			screen.key( ui_key::z, false, true );
			const bool undone = !config.toggle( shown ) && config.decimal( size ) > 1.0f;

			return keyed && worked && restored && left && undone;
		}

		bool search_opens_mod_settings( mods_page_t& page, const jumps_settings_t& ids ) {
			Ui&                       ui       = page.m_ui;
			settings::SettingsScreen& settings = page.m_settings;
			mods::ModsScreen&         screen   = page.m_screen;
			const setting_id_t        shown    = ids.m_shown;
			const setting_id_t        size     = ids.m_size;

			// the search finds a mod's setting under its name and opens its
			// settings there, the row highlighted; from the list's page too.
			settings.set_query( "counter size" );
			const settings::search_result_t* match = settings.search( ).first_match( );
			const bool                       found = match && std::strcmp( match->m_label, "Counter size" ) == 0 &&
			                   settings.open_result( static_cast< std::size_t >( match->m_index ) ) &&
			                   screen.viewing( ) == 0 && settings.highlight( ) == static_cast< std::int32_t >( size ) &&
			                   ui.showing( mods::ModsScreen::screen_id );

			// the arrows go on from it.
			screen.key( ui_key::down );
			const bool onward = settings.page_model( ).focused( ) == page.m_config.find( "jumps_reset" );

			screen.back( );
			const bool cleared = settings.highlight( ) == -1;
			settings.show( -1 );
			settings.set_query( "show the jumps" );
			match                = settings.search( ).first_match( );
			const bool from_list = match && settings.open_result( static_cast< std::size_t >( match->m_index ) ) &&
			                       screen.viewing( ) == 0 &&
			                       settings.highlight( ) == static_cast< std::int32_t >( shown ) &&
			                       ui.showing( mods::ModsScreen::screen_id ) &&
			                       !ui.showing( settings::SettingsScreen::screen_id );

			return found && onward && cleared && from_list;
		}

		// a mod's settings show on the Mods page: its settings button opens them, Back
		// and Esc return to the list, the keys work the rows, and the search opens them at the row.
		bool test_mods_page_settings( ) {
			mods_page_t page;

			if( !page.m_settings.install( ) )
				return false;

			const jumps_settings_t ids = add_jumps_settings( page.m_config );

			if( !page.m_screen.install( page_sources( page.m_ui, page.m_config, page.m_settings ) ) ||
			    !page.m_screen.open( ) )
				return false;

			// each part goes on from where the one before left the page.
			const bool gone     = mod_settings_page_is_gone( page );
			const bool opened   = button_opens_mod_settings( page );
			const bool keyed    = keys_work_mod_settings( page, ids );
			const bool searched = search_opens_mod_settings( page, ids );

			// closing the page leaves a mod's settings.
			page.m_screen.close( );
			const bool closed = page.m_screen.viewing( ) == -1 && !page.m_ui.showing( mods::ModsScreen::screen_id );
			page.m_screen.remove( );

			return gone && opened && keyed && searched && closed;
		}

		constexpr test_t tests[]{
		    { "mods screen", test_mods_screen },
		    { "mods page keys, search and quit", test_mods_page_keys },
		    { "mods page settings", test_mods_page_settings },
		};
	}

	// mods tests go here, in this file only.
	test_table_t mods_screen_tests( ) noexcept {
		return make_table( tests );
	}
}
