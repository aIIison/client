// the Mods screen and its page in Settings.

#include "components.h"
#include "config.h"
#include "fake_game/test_client.h"
#include "mod_loader.h"
#include "modpacks/modpacks.h"
#include "modpacks/modpacks_page.h"
#include "mods_screen.h"
#include "private_member.h"
#include "screen_input.h"
#include "settings/open_settings.h"
#include "settings/settings_model.h"
#include "settings/settings_screen.h"
#include "settings_shown.h"
#include "test_support.h"
#include "tests.h"
#include "ui.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

namespace p2sr::tests {
	using mods::ModsScreen;

	namespace {
		using rows_t = std::array< mods::mod_row_t, ModsScreen::max_mods >;

		// the mods the loader couldn't load, which a test fills in, and what the page shows of them.
		std::vector< mods::mod_status_t > mods::ModLoader::* g_listed_mods{ };
		rows_t ModsScreen::* g_rows{ };
		std::size_t ModsScreen::* g_count{ };
		char ( ModsScreen::*g_status )[ 64 ]{ };

		// where the keys are, whether it asks to quit, and the mod whose settings show.
		std::int32_t ModsScreen::* g_focus{ };
		bool ModsScreen::* g_confirm{ };
		std::int32_t ModsScreen::* g_viewing{ };
	}

	template struct private_member_t< g_listed_mods, &mods::ModLoader::m_failed >;
	template struct private_member_t< g_rows, &ModsScreen::m_rows >;
	template struct private_member_t< g_count, &ModsScreen::m_count >;
	template struct private_member_t< g_status, &ModsScreen::m_status >;
	template struct private_member_t< g_focus, &ModsScreen::m_focus >;
	template struct private_member_t< g_confirm, &ModsScreen::m_confirm >;
	template struct private_member_t< g_viewing, &ModsScreen::m_viewing >;

	namespace {
		// three mods as the loader would report them: loaded, practice only and broken.
		std::vector< mods::mod_status_t > sample_status( Config& config ) {
			std::vector< mods::mod_status_t > mods( 3 );
			mods[ 0 ].m_id = mods[ 0 ].m_name = "jumps";
			mods[ 0 ].m_version               = "1.2.0";
			mods[ 0 ].m_loaded = mods[ 0 ].m_active = mods[ 0 ].m_native = true;
			mods[ 1 ].m_id = mods[ 1 ].m_name = "noclip_helper";
			mods[ 1 ].m_loaded = mods[ 1 ].m_practice_only = true;
			mods[ 2 ].m_id                                 = "torn";
			mods[ 2 ].m_error                              = "mod.json isn't valid JSON";

			for( std::size_t index = 0; index < 2; ++index ) {
				mods[ index ].m_switch           = mods::add_switch( config, mods[ index ].m_id, mods[ index ].m_name );
				mods[ index ].m_enabled_at_start = true;
			}

			return mods;
		}

		// Settings with the Mods & modpacks page in it, over the sample mods and no modpack.
		struct mods_page_t {
			TempFolder                m_folder{ "mods_page" };
			TestClient                m_client;
			Ui&                       m_ui{ m_client.ui( ) };
			Config&                   m_config{ m_client.config( ) };
			settings::SettingsScreen& m_settings{ m_client.get< settings::OpenSettings >( ).screen( ) };
			modpacks::ModpacksPage&   m_modpacks{ m_client.get< modpacks::ModpacksPage >( ) };
			ModsScreen&               m_screen{ m_client.get< ModsScreen >( ) };

			bool start( ) {
				m_client.set_user_data( m_folder.path( ) );
				m_client.get< mods::ModLoader >( ).*g_listed_mods = sample_status( m_config );

				return m_client.start_settings( ) && m_client.start< modpacks::Modpacks >( ) && start_page( );
			}

			bool start_page( ) {
				return m_client.start< modpacks::ModpacksPage, ModsScreen >( );
			}

			const mods::mod_row_t* rows( ) const {
				return ( m_screen.*g_rows ).data( );
			}

			std::int32_t focused( ) const {
				return m_screen.*g_focus;
			}

			bool confirming( ) const {
				return m_screen.*g_confirm;
			}

			// the mod whose settings show; -1 for the list.
			std::int32_t viewing( ) const {
				return m_screen.*g_viewing;
			}

			// how often the game was asked to quit.
			std::size_t quits( ) {
				const std::vector< std::string >& commands = m_client.game( ).m_commands;
				return static_cast< std::size_t >( std::count( commands.begin( ), commands.end( ), "quit" ) );
			}
		};

		// the Mods page: a row per mod with its state, a switch that saves and
		// says it waits for the next start, and its place in Settings.
		bool test_mods_screen( ) {
			mods_page_t page;
			if( !page.start( ) )
				return false;

			// a row per mod with its state, and the page in Settings.
			Config&                config = page.m_config;
			ModsScreen&            screen = page.m_screen;
			const mods::mod_row_t* rows   = page.rows( );
			const bool             shown  = screen.*g_count == 3 &&
			                   rows[ 0 ].m_state == static_cast< std::int32_t >( mods::mod_state_t::loaded ) &&
			                   rows[ 0 ].m_native &&
			                   rows[ 1 ].m_state == static_cast< std::int32_t >( mods::mod_state_t::off_in_run ) &&
			                   std::strstr( rows[ 1 ].m_detail, "Practice" ) &&
			                   rows[ 2 ].m_state == static_cast< std::int32_t >( mods::mod_state_t::failed ) &&
			                   std::strcmp( rows[ 2 ].m_detail, "mod.json isn't valid JSON" ) == 0 &&
			                   !rows[ 2 ].m_switchable &&
			                   std::strcmp( screen.*g_status, "2 loaded, 1 failed" ) == 0;

			const settings::SettingsScreen& settings = page.m_settings;
			const bool                      listed   = settings.page_count( ) == 1 &&
			                    std::strcmp( settings.pages( )[ 0 ].m_id, "mods" ) == 0;

			// switching the loaded mod off waits for the next start; the broken one has no switch.
			const bool toggled = screen.toggle( 0 ) && !config.toggle( config.find( "mods.jumps" ) ) &&
			                     rows[ 0 ].m_pending && std::strstr( rows[ 0 ].m_note, "next start" ) &&
			                     !screen.toggle( 2 ) && !screen.toggle( 9 );

			// installing again (a client restart) keeps one page.
			page.m_client.client( ).components( ).remove( stage_t::mods, stage_t::mods );
			const bool again = page.start_page( ) && settings.page_count( ) == 1;

			return shown && listed && toggled && again;
		}

		bool keys_move_the_focus( mods_page_t& page ) {
			ModsScreen& screen = page.m_screen;

			// every state is in words.
			const mods::mod_row_t* rows  = page.rows( );
			const bool             words = std::strcmp( rows[ 0 ].m_state_name, "Loaded" ) == 0 &&
			                   std::strcmp( rows[ 1 ].m_state_name, "Off in Run mode" ) == 0 &&
			                   std::strcmp( rows[ 2 ].m_state_name, "Error" ) == 0;

			// the first press shows the focus, the next ones move it.
			screen.key( ui_key::down );
			const bool shown = page.focused( ) == 0 && rows[ 0 ].m_focused;
			screen.key( ui_key::down );
			const bool moved = page.focused( ) == 1 && rows[ 1 ].m_focused && !rows[ 0 ].m_focused;
			screen.key( ui_key::down );
			const bool last = page.focused( ) == 2;

			// Down goes on from the last mod to the modpacks, and Up comes back.
			screen.key( ui_key::down );
			const bool below = page.m_modpacks.active( );
			screen.key( ui_key::up );
			const bool stays = !page.m_modpacks.active( ) && page.focused( ) == 2;

			// End goes to the page's end, which is the modpacks' too.
			screen.key( ui_key::end );
			const bool end = page.m_modpacks.active( );
			screen.key( ui_key::home );
			const bool home = !page.m_modpacks.active( ) && page.focused( ) == 0;

			return words && shown && moved && last && below && stays && end && home;
		}

		bool keys_work_the_switch( mods_page_t& page ) {
			Config&     config = page.m_config;
			ModsScreen& screen = page.m_screen;

			// Right on a mod that is on changes nothing; Left switches it off, Enter back on.
			const setting_id_t jumps = config.find( "mods.jumps" );
			screen.key( ui_key::right );
			const bool kept = config.toggle( jumps ) && !page.rows( )[ 0 ].m_pending;
			screen.key( ui_key::left );
			const bool off = !config.toggle( jumps ) && page.rows( )[ 0 ].m_pending;

			return kept && off;
		}

		bool quit_asks_first( mods_page_t& page ) {
			const setting_id_t     jumps  = page.m_config.find( "mods.jumps" );
			Ui&                    ui     = page.m_ui;
			Config&                config = page.m_config;
			ModsScreen&            screen = page.m_screen;
			const mods::mod_row_t* rows   = page.rows( );

			// a changed switch offers to quit: the first press asks, Escape takes it back, Enter quits.
			const bool asked = !screen.quit( ) && page.confirming( ) && page.quits( ) == 0;
			screen.key( ui_key::escape );
			const bool backed = !page.confirming( ) && ui.showing( ModsScreen::screen_id ) && page.quits( ) == 0;
			screen.quit( );
			screen.key( ui_key::enter );
			const bool quit = page.quits( ) == 1 && !page.confirming( ) && !rows[ 0 ].m_enabled;
			screen.key( ui_key::enter );
			const bool on = config.toggle( jumps ) && !page.rows( )[ 0 ].m_pending && !screen.quit( ) &&
			                !page.confirming( );

			return asked && backed && quit && on;
		}

		bool search_opens_the_mod( mods_page_t& page ) {
			Ui&                       ui       = page.m_ui;
			settings::SettingsScreen& settings = page.m_settings;

			// the search lists a mod under the page; opening it focuses that mod.
			settings.set_query( "noclip" );
			const settings::search_result_t* match = settings.search( ).first_match( );
			const bool                       found = match && std::strcmp( match->m_label, "noclip_helper" ) == 0 &&
			                   settings.open_result( static_cast< std::size_t >( match->m_index ) ) &&
			                   page.focused( ) == 1 && ui.showing( ModsScreen::screen_id );

			return found;
		}

		// Settings' own list shows, on the page with that label.
		bool list_shows( mods_page_t& page, const char* label ) {
			const settings::SettingsModel& list = page.m_settings.model( );

			return page.m_ui.showing( settings::SettingsScreen::screen_id ) &&
			       !page.m_ui.showing( ModsScreen::screen_id ) &&
			       std::strcmp( list.pages( )[ list.page( ) ].m_label, label ) == 0;
		}

		bool page_keys_turn_pages( mods_page_t& page ) {
			Ui&                       ui       = page.m_ui;
			settings::SettingsScreen& settings = page.m_settings;
			ModsScreen&               screen   = page.m_screen;

			// Page Up turns to Favourites; Page Down back to Mods, on to the modpacks, and on to General.
			screen.key( ui_key::page_up );
			const bool before = list_shows( page, "Favourites" );
			settings.key( ui_key::page_down );
			const bool back = ui.showing( ModsScreen::screen_id );
			screen.key( ui_key::page_down );
			const bool modpacks = page.m_modpacks.active( );
			screen.key( ui_key::page_down );

			return before && back && modpacks && list_shows( page, "General" );
		}

		// every mod in one list, its state in words; the keyboard works it as Settings' list does,
		// the search finds a mod by its name, and "Quit to apply" asks before it quits.
		bool test_mods_page_keys( ) {
			mods_page_t page;
			if( !page.start( ) || !page.m_screen.open( ) )
				return false;

			// each part goes on from where the one before left the page.
			const bool focus    = keys_move_the_focus( page );
			const bool switched = keys_work_the_switch( page );
			const bool quit     = quit_asks_first( page );
			const bool found    = search_opens_the_mod( page );
			const bool turned   = page_keys_turn_pages( page );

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
			ModsScreen&               screen   = page.m_screen;

			// only the mod with settings offers them.
			const mods::mod_row_t* rows    = page.rows( );
			const bool             buttons = rows[ 0 ].m_settings && !rows[ 1 ].m_settings && !rows[ 2 ].m_settings &&
			                     !screen.open_settings( 1 ) && !screen.open_settings( 2 ) &&
			                     !screen.open_settings( 9 ) && page.viewing( ) == -1;

			// its settings button opens them: that mod's rows only, under its sections.
			const bool opened = screen.open_settings( 0 ) && page.viewing( ) == 0 &&
			                    mod_settings_row( settings, "Show the jumps" ) &&
			                    mod_settings_row( settings, "Reset the count" ) &&
			                    mod_settings_row( settings, "Display" ) &&
			                    !mod_settings_row( settings, "Show the timer" ) && settings.*g_highlighted_row == -1;

			// Back returns to the list at that mod.
			screen.back( );
			const bool back = page.viewing( ) == -1 && page.focused( ) == 0 &&
			                  ui.showing( ModsScreen::screen_id );

			// so does Esc, the ring on the mod.
			screen.open_settings( 0 );
			screen.key( ui_key::escape );
			const bool escaped = page.viewing( ) == -1 && page.focused( ) == 0 && rows[ 0 ].m_focused &&
			                     ui.showing( ModsScreen::screen_id );

			return buttons && opened && back && escaped;
		}

		bool keys_work_mod_settings( mods_page_t& page, const jumps_settings_t& ids ) {
			Ui&                       ui       = page.m_ui;
			Config&                   config   = page.m_config;
			settings::SettingsScreen& settings = page.m_settings;
			ModsScreen&               screen   = page.m_screen;
			const setting_id_t        shown    = ids.m_shown;
			const setting_id_t        size     = ids.m_size;

			// Shift+Enter on the focused mod opens its settings with the keys on
			// the first row; Left switches it off, Down moves on, Right steps.
			screen.key( ui_key::up );
			screen.key( ui_key::enter, true );
			const bool keyed = page.viewing( ) == 0 && settings.page_model( ).focused( ) == shown;
			screen.key( ui_key::left );
			screen.key( ui_key::down );
			screen.key( ui_key::right );
			const bool worked = !config.toggle( shown ) && settings.page_model( ).focused( ) == size &&
			                    config.decimal( size ) > 1.0f && ui.showing( ModsScreen::screen_id );

			// Restore defaults, then Esc: the bar with Undo shows over the list too, so Ctrl+Z works there.
			const bool restored = settings.restore_page_rows( ) && config.toggle( shown );
			screen.key( ui_key::escape );
			const bool left = page.viewing( ) == -1 && ui.showing( ModsScreen::screen_id );
			screen.key( ui_key::z, false, true );
			const bool undone = !config.toggle( shown ) && config.decimal( size ) > 1.0f;

			return keyed && worked && restored && left && undone;
		}

		bool search_opens_mod_settings( mods_page_t& page, const jumps_settings_t& ids ) {
			Ui&                       ui       = page.m_ui;
			settings::SettingsScreen& settings = page.m_settings;
			ModsScreen&               screen   = page.m_screen;
			const setting_id_t        shown    = ids.m_shown;
			const setting_id_t        size     = ids.m_size;

			// the search finds a mod's setting under its name and opens its
			// settings there, the row highlighted; from the list's page too.
			settings.set_query( "counter size" );
			const settings::search_result_t* match = settings.search( ).first_match( );
			const bool                       found = match && std::strcmp( match->m_label, "Counter size" ) == 0 &&
			                   settings.open_result( static_cast< std::size_t >( match->m_index ) ) &&
			                   page.viewing( ) == 0 && settings.*g_highlighted_row == static_cast< std::int32_t >( size ) &&
			                   ui.showing( ModsScreen::screen_id );

			// the arrows go on from it.
			screen.key( ui_key::down );
			const bool onward = settings.page_model( ).focused( ) == page.m_config.find( "jumps_reset" );

			screen.back( );
			const bool cleared = settings.*g_highlighted_row == -1;
			settings.show( -1 );
			settings.set_query( "show the jumps" );
			match                = settings.search( ).first_match( );
			const bool from_list = match && settings.open_result( static_cast< std::size_t >( match->m_index ) ) &&
			                       page.viewing( ) == 0 &&
			                       settings.*g_highlighted_row == static_cast< std::int32_t >( shown ) &&
			                       ui.showing( ModsScreen::screen_id ) &&
			                       !ui.showing( settings::SettingsScreen::screen_id );

			return found && onward && cleared && from_list;
		}

		// a mod's settings show on the Mods page: its settings button opens them, Back
		// and Esc return to the list, the keys work the rows, and the search opens them at the row.
		bool test_mods_page_settings( ) {
			mods_page_t page;

			const jumps_settings_t ids = add_jumps_settings( page.m_config );
			if( !page.start( ) || !page.m_screen.open( ) )
				return false;

			// each part goes on from where the one before left the page.
			const bool gone     = mod_settings_page_is_gone( page );
			const bool opened   = button_opens_mod_settings( page );
			const bool keyed    = keys_work_mod_settings( page, ids );
			const bool searched = search_opens_mod_settings( page, ids );

			// closing the page leaves a mod's settings.
			page.m_screen.close( );
			const bool closed = page.viewing( ) == -1 && !page.m_ui.showing( ModsScreen::screen_id );

			return gone && opened && keyed && searched && closed;
		}

		constexpr test_t tests[]{
		    { "mods screen", test_mods_screen },
		    { "mods page keys, search and quit", test_mods_page_keys },
		    { "mods page settings", test_mods_page_settings },
		};
	}

	// mods tests go here, in this file only.
	const add_tests_t add{ tests };
}
