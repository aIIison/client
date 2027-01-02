#include "config.h"
#include "display_format.h"
#include "fake_game/fake_display.h"
#include "fake_game/test_client.h"
#include "menus/menu_model.h"
#include "menus/menu_screen.h"
#include "settings/open_settings.h"
#include "store.h"
#include "test_support.h"
#include "tests.h"
#include "text.h"
#include "ui.h"

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>

namespace p2sr::tests {
	namespace {
		void record( Store& store, const char* map, attempt_result_t result, std::int32_t ticks, std::int64_t at ) {
			attempt_t attempt{ };
			copy_text( attempt.m_map, map );
			copy_text( attempt.m_category, "cm" );
			attempt.m_result     = result;
			attempt.m_ticks      = ticks;
			attempt.m_started_at = at;
			store.record_attempt( attempt, nullptr, 0 );
		}

		// a few attempts, read back after the worker wrote them.
		bool fill( Store& store, const char* folder ) {
			if( !store.open( folder ) )
				return false;

			record( store, "sp_a1_intro4", attempt_result_t::finished, 640, 1000 );
			record( store, "sp_a1_intro4", attempt_result_t::finished, 637, 1100 );
			record( store, "sp_a1_intro2", attempt_result_t::reset, 300, 1200 );
			record( store, "sp_a1_intro2", attempt_result_t::finished, 572, 1300 );
			record( store, "sp_a1_intro2", attempt_result_t::finished, 565, 1400 );
			store.close( );

			return store.open( folder );
		}

		// the menu of a client at the game's menu. of what it opens only Settings is there.
		struct menu_rig_t {
			TempFolder        m_folder{ "menu" };
			TestClient        m_client;
			FakeDisplay       m_display{ m_client.client( ) };
			FakeGame&         m_game{ m_client.game( ) };
			menu::MenuScreen& m_screen{ m_client.get< menu::MenuScreen >( ) };

			bool start( ) {
				return m_client.start_settings( ) && m_client.start< menu::MenuScreen >( );
			}

			// how often the game took that line.
			std::ptrdiff_t ran( const char* line ) const {
				return std::count( m_game.m_commands.begin( ), m_game.m_commands.end( ), line );
			}
		};

		// no chamber to continue, or one without a WR: dashes.
		bool menu_view_without_times( Store& store ) {
			menu::menu_view_t view{ };

			// nothing to continue.
			menu::build_view( store, "", { no_time, 0 }, view );
			const bool empty = !view.m_has_continue && std::strcmp( view.m_gap, "\xE2\x80\x94" ) == 0;

			// a chamber, but no WR yet.
			menu::build_view( store, "sp_a1_intro2", { no_time, 0 }, view );
			const bool unknown = std::strcmp( view.m_world_record, "\xE2\x80\x94" ) == 0 &&
			                     std::strcmp( view.m_gap, "\xE2\x80\x94" ) == 0;

			return empty && unknown;
		}

		bool menu_view_with_board_times( Store& store ) {
			menu::menu_view_t view{ };

			// the player's board PBs: Portal Carousel's 9.00 (540
			// ticks) beats the local 9.41 and is the PB and gap shown;
			// Portal Gun has only a board time.
			const board_pb_t pbs[]{ { "sp_a1_intro2", 540, 1700000000 }, { "sp_a1_intro3", 400, 1700000000 } };
			store.set_board_pbs( "cm", pbs, 2 );
			menu::build_view( store, "sp_a1_intro2", { 530, 81 }, view );
			const bool board = std::strcmp( view.m_pb, "9.00" ) == 0 && std::strcmp( view.m_gap, "+0.17" ) == 0;

			// a chamber with only a board time.
			menu::build_view( store, "sp_a1_intro3", { no_time, 0 }, view );
			const bool board_only = view.m_has_continue && std::strcmp( view.m_pb, "6.66" ) == 0;

			// a board time slower than the local PB: the local PB shows.
			const board_pb_t slower[]{ { "sp_a1_intro2", 566, 1700000000 } };
			store.set_board_pbs( "cm", slower, 1 );
			menu::build_view( store, "sp_a1_intro2", { 530, 81 }, view );
			const bool local = std::strcmp( view.m_pb, "9.41" ) == 0;

			return board && board_only && local;
		}

		bool test_menu_view( ) {
			const TempFolder folder{ "menu_view" };
			Store            store;

			if( !fill( store, folder.path( ) ) )
				return false;

			// Portal Carousel: PB 9.41 against a WR of 8.83 (530 ticks), 81st on its board.
			menu::menu_view_t view{ };
			menu::build_view( store, "sp_a1_intro2", { 530, 81 }, view );
			const bool chamber = view.m_has_continue && std::strcmp( view.m_continue_name, "Portal Carousel" ) == 0 &&
			                     std::strcmp( view.m_pb, "9.41" ) == 0 && std::strcmp( view.m_world_record, "8.83" ) == 0 &&
			                     std::strcmp( view.m_gap, "+0.58" ) == 0 && std::strcmp( view.m_rank, "#81" ) == 0;

			return chamber && menu_view_without_times( store ) && menu_view_with_board_times( store );
		}

		// the menu comes and goes with the game's own, and its pictures with it.
		bool menu_shows_at_game_menu( menu_rig_t& rig ) {
			const menu::MenuScreen& screen = rig.m_screen;
			const Ui&               ui     = rig.m_client.ui( );

			// a CM map loads, then the game returns to its menu: the menu shows
			// and offers that chamber; a map that isn't CM isn't remembered.
			rig.m_client.events( ).dispatch( map_loaded_event_t{ "sp_a1_intro2" } );
			rig.m_client.events( ).dispatch( map_loaded_event_t{ "sp_a2_bts6" } );

			// back at the game's menu.
			rig.m_client.frame( );
			const bool shown = screen.showing( ) && ui.showing( menu::MenuScreen::screen_id ) &&
			                   screen.view( ).m_has_continue &&
			                   std::strcmp( screen.view( ).m_continue_name, "Portal Carousel" ) == 0;

			// the pictures behind it drift.
			const ChamberBackdrop& backdrop = screen.backdrop( );
			const bool             drifting = backdrop.cycling( ) && backdrop.motion( backdrop.front( ) ) != 0;

			// in a map the menu and its pictures stop.
			rig.m_game.enter( "sp_a1_intro2" );
			rig.m_client.frame( );
			const bool hidden = !screen.showing( ) && !ui.showing( menu::MenuScreen::screen_id ) &&
			                    !backdrop.cycling( ) && backdrop.motion( 0 ) == 0 && backdrop.motion( 1 ) == 0;

			rig.m_game.leave( );
			rig.m_client.frame( );
			const bool back = screen.showing( ) && backdrop.cycling( );

			return shown && drifting && hidden && back;
		}

		// the keys walk the entries and the Continue card, and run them.
		bool menu_keys_navigate( menu_rig_t& rig ) {
			menu::MenuScreen& screen = rig.m_screen;

			// Up stops at the top, Down walks to Quit and stops, Right and Left
			// reach the Continue card and come back.
			screen.key( 91 );
			const bool top = screen.focus( ) == menu::entry_t::challenge_mode;

			for( int press = 0; press < 8; ++press )
				screen.key( 93 );

			const bool bottom = screen.focus( ) == menu::entry_t::quit;

			screen.key( 92 );
			const bool card = screen.focus( ) == menu::entry_t::resume;
			screen.key( 93 );
			const bool stays = screen.focus( ) == menu::entry_t::resume;
			screen.key( 72 );  // Enter on the card resumes
			const bool resumes = rig.ran( "disconnect; map sp_a1_intro2" ) == 1;

			// Left goes back to the entries.
			screen.key( 90 );
			const bool back = screen.focus( ) == menu::entry_t::challenge_mode;

			// a screen that isn't there says so, and F1 opens the settings.
			screen.key( 72 );
			const bool missing = rig.m_client.toasts( ).find( "isn't available yet" ) != std::string::npos;
			screen.key( 107 );
			const bool opens = rig.m_client.ui( ).showing( settings::SettingsScreen::screen_id );
			rig.m_client.get< settings::OpenSettings >( ).screen( ).close( );

			// Tab switches the mode there and back.
			screen.key( 70 );
			const bool practice = screen.mode( ) == run_mode_t::practice &&
			                      rig.m_client.client( ).mode( ) == run_mode_t::practice;
			screen.key( 70 );
			const bool run = screen.mode( ) == run_mode_t::run && rig.m_client.client( ).mode( ) == run_mode_t::run;

			return top && bottom && card && stays && resumes && back && missing && opens && practice && run;
		}

		bool menu_quit_asks_first( menu_rig_t& rig ) {
			menu::MenuScreen& screen = rig.m_screen;

			// Quit asks first: Escape or another entry drops the
			// question, a second press quits.
			screen.activate( menu::entry_t::quit );
			const bool asked = screen.confirming_quit( ) && rig.ran( "quit" ) == 0;
			screen.key( 81 );
			const bool dropped = !screen.confirming_quit( );
			screen.activate( menu::entry_t::quit );
			screen.key( 91 );
			const bool moved = !screen.confirming_quit( ) && rig.ran( "quit" ) == 0;
			// a second press quits.
			screen.activate( menu::entry_t::quit );
			screen.activate( menu::entry_t::quit );

			return asked && dropped && moved && rig.ran( "quit" ) == 1;
		}

		// keyboard navigation, actions, the mode switch, remembering the last
		// chamber and showing at the game's menu, without a device.
		bool test_menu_screen( ) {
			menu_rig_t rig;
			if( !fill( rig.m_client.store( ), rig.m_folder.path( ) ) || !rig.start( ) )
				return false;

			menu::MenuScreen& screen = rig.m_screen;
			if( rig.m_client.config( ).find( menu::MenuScreen::last_chamber_setting ) == invalid_setting ||
			    screen.view( ).m_has_continue )
				return false;

			// the steps, in the order a player would take them.
			const bool shown  = menu_shows_at_game_menu( rig );
			const bool walked = menu_keys_navigate( rig );
			const bool asked  = menu_quit_asks_first( rig );

			// after the startup film its parts take a second to come.
			screen.hold( );
			const float arriving = screen.arrive( );

			if( !shown || !walked || !asked )
				std::printf( "  menu: shown %d walked %d asked %d\n", shown, walked, asked );

			return shown && walked && asked && arriving > 1.0f;
		}

		// a PB whose run is deleted while the menu is open goes from the chamber to resume.
		bool test_menu_deleted_run( ) {
			menu_rig_t rig;
			Store&     store = rig.m_client.store( );
			if( !store.open( rig.m_folder.path( ) ) )
				return false;

			record( store, "sp_a1_intro2", attempt_result_t::finished, 600, 1000 );
			flush( store );

			// a menu that isn't open has no parts to bring after the startup film.
			menu::MenuScreen& screen = rig.m_screen;
			screen.hold( );
			const bool closed = screen.arrive( ) == 0.0f;

			// up at the game's menu, with the PB.
			Config& config = rig.m_client.config( );
			if( !rig.start( ) || !config.set_text( config.find( menu::MenuScreen::last_chamber_setting ), "sp_a1_intro2" ) )
				return false;

			rig.m_client.frame( );
			const bool listed = screen.showing( ) && std::strcmp( screen.view( ).m_pb, "10.00" ) == 0;

			// its run goes.
			run_t run{ };
			store.runs( "sp_a1_intro2", "cm", &run, 1 );
			store.forget_run( run.m_id );
			flush( store );
			rig.m_client.frame( );
			const bool gone = std::strcmp( screen.view( ).m_pb, display::missing_text ) == 0;

			return closed && listed && gone;
		}

		constexpr test_t tests[]{
		    { "menu view", test_menu_view },
		    { "menu screen", test_menu_screen },
		    { "menu deleted run", test_menu_deleted_run },
		};
	}

	const add_tests_t add{ tests };
}
