#include "demos/demos.h"
#include "demos_screen/demos_screen.h"
#include "events.h"
#include "files.h"
#include "game_state.h"
#include "screen_input.h"
#include "store.h"
#include "test_support.h"
#include "tests.h"
#include "text.h"
#include "ui.h"

#include <cstdio>
#include <cstring>
#include <filesystem>
#include <string>
#include <system_error>

namespace p2sr::tests {
	namespace {
		namespace fs = std::filesystem;

		constexpr std::int64_t now = 1795960800;  // 2026-11-29 14:00 UTC

		bool text_is( const char* text, const char* expected ) {
			if( std::strcmp( text, expected ) == 0 )
				return true;

			std::printf( "  got \"%s\", expected \"%s\"\n", text, expected );
			return false;
		}

		demo_t make_demo( const char* map, std::int32_t ticks, std::int64_t recorded_at, bool pb ) {
			demo_t demo{ };
			copy_text( demo.m_file, demos::file_name( map, recorded_at, ticks ) );
			copy_text( demo.m_map, map );
			demo.m_ticks       = ticks < 0 ? 0 : ticks;
			demo.m_recorded_at = recorded_at;
			demo.m_pb          = pb;
			return demo;
		}

		// sizes, dates, names and categories as the rows show them.
		bool test_formats( ) {
			char size[ 16 ]{ };
			char date[ 24 ]{ };
			demos::format_size( 0, size, sizeof( size ) );
			bool ok = text_is( size, "0 KB" );
			demos::format_size( 1500, size, sizeof( size ) );
			ok = ok && text_is( size, "2 KB" );
			demos::format_size( 2516582, size, sizeof( size ) );
			ok = ok && text_is( size, "2.4 MB" );
			demos::format_size( 1181116006LL, size, sizeof( size ) );
			ok = ok && text_is( size, "1.1 GB" );
			demos::format_size( demos::missing_file, size, sizeof( size ) );
			ok = ok && text_is( size, "Missing" );
			demos::format_date( now + 59 * 60 + 59, date, sizeof( date ) );
			ok = ok && text_is( date, "2026-11-29 14:59" );
			demos::format_date( 0, date, sizeof( date ) );
			ok = ok && text_is( date, "1970-01-01 00:00" );

			return ok && text_is( demos::map_display_name( "sp_a1_intro2" ), "Portal Carousel" ) && text_is( demos::map_display_name( "sp_a2_bts6" ), "Tube Ride" ) &&
			       text_is( demos::map_display_name( "my_workshop_map" ), "my_workshop_map" ) && text_is( demos::demo_category( "sp_a1_intro2" ), "Challenge mode" ) &&
			       text_is( demos::demo_category( "mp_coop_doors" ), "Coop" ) && text_is( demos::demo_category( "sp_a2_bts6" ), "Other" ) &&
			       demos::reset_demo( "sp_a1_intro2_20261129-140000_reset.dem" ) && !demos::reset_demo( "sp_a1_intro2_20261129-140000_9.42.dem" ) && !demos::reset_demo( "" ) &&
			       !demos::reset_demo( nullptr );
		}

		// the rows keep the index's order and pass the map and PB filters; a
		// missing file is a row like any other, marked missing.
		bool test_rows( ) {
			const demo_t       index[]{ make_demo( "sp_a1_intro2", 565, now, true ), make_demo( "sp_a1_intro3", -1, now - 60, false ), make_demo( "sp_a1_intro2", 601, now - 120, false ) };
			const std::int64_t sizes[]{ 2048, demos::missing_file, 1024 * 1024 * 3 };
			demos::demo_row_t  rows[ 4 ]{ };

			const std::size_t all = demos::build_rows( index, sizes, 3, nullptr, false, rows, 4 );
			bool              ok  = all == 3 && rows[ 0 ].m_index == 0 && rows[ 1 ].m_index == 1 && rows[ 2 ].m_index == 2 && rows[ 0 ].m_pb && !rows[ 0 ].m_missing && rows[ 1 ].m_missing &&
			          text_is( rows[ 0 ].m_map, "Portal Carousel" ) && text_is( rows[ 0 ].m_time, "9.42" ) && text_is( rows[ 1 ].m_time, "Reset" ) &&
			          text_is( rows[ 1 ].m_size, "Missing" ) && text_is( rows[ 2 ].m_size, "3.0 MB" ) && text_is( rows[ 0 ].m_date, "2026-11-29 14:00" );

			const std::size_t map = demos::build_rows( index, sizes, 3, "sp_a1_intro2", false, rows, 4 );
			ok                    = ok && map == 2 && rows[ 0 ].m_index == 0 && rows[ 1 ].m_index == 2;
			const std::size_t pbs = demos::build_rows( index, sizes, 3, "", true, rows, 4 );
			ok                    = ok && pbs == 1 && rows[ 0 ].m_index == 0;

			return ok && demos::build_rows( index, sizes, 3, nullptr, false, rows, 2 ) == 2;
		}

		// what the screen's actions did, in order.
		struct actions_log_t {
			std::string   m_log;
			demos::Demos* m_demos;  // may be null: deleting just logs
		};

		bool log_play( void* context, const char* path, const char* ) {
			static_cast< actions_log_t* >( context )->m_log += "play:" + fs::u8path( path ).filename( ).u8string( ) + ";";
			return true;
		}

		bool log_delete( void* context, const char* file ) {
			auto& log = *static_cast< actions_log_t* >( context );
			log.m_log += std::string( "delete:" ) + file + ";";
			return !log.m_demos || log.m_demos->delete_demo( file );
		}

		// a store with four demos (newest first: intro2 PB, intro4, intro3
		// whose file is gone, intro2), files for three of them.
		struct rig_t {
			TempFolder    m_folder{ "demos_screen" };
			std::string   m_demos_folder{ m_folder.file( "demos" ) };
			Store         m_store;
			Events        m_events;
			Ui            m_ui;
			game_state_t  m_state{ };
			actions_log_t m_log{ };
			demo_t        m_demos[ 4 ]{ make_demo( "sp_a1_intro2", 601, now - 3000, false ), make_demo( "sp_a1_intro3", 446, now - 2000, true ),
			                            make_demo( "sp_a1_intro4", -1, now - 1000, false ), make_demo( "sp_a1_intro2", 565, now, true ) };

			demos::DemosScreen m_screen;

			bool start( ) {
				std::error_code error;
				fs::create_directories( fs::u8path( m_demos_folder ), error );
				if( !m_store.open( m_folder.path( ) ) )
					return false;
				for( const demo_t& demo : m_demos ) {
					m_store.record_demo( demo );
					if( std::strcmp( demo.m_map, "sp_a1_intro3" ) != 0 )
						write_file( m_demos_folder + "/" + demo.m_file, std::string( 4096, 'd' ) );
				}
				// the writes land, and the cache is read back from disk.
				m_store.close( );
				if( !m_store.open( m_folder.path( ) ) )
					return false;

				demos::DemosScreen::sources_t sources{ };
				sources.m_ui      = &m_ui;
				sources.m_store   = &m_store;
				sources.m_events  = &m_events;
				sources.m_folder  = m_demos_folder.c_str( );
				sources.m_actions = { &log_play, &log_delete, nullptr, &m_log };
				return m_screen.install( sources );
			}

			void frame( ) {
				m_events.dispatch( frame_event_t{ 0, 0.0f, &m_state } );
			}

			std::size_t listeners( ) const {
				return m_events.listener_count( event_t::frame );
			}
		};

		// the list matches the index newest first, the filters work, and a
		// missing file shows as missing; no frame reaches it while closed.
		bool test_screen_list( ) {
			rig_t rig;
			if( !rig.start( ) || rig.listeners( ) != 0 )
				return false;

			demos::DemosScreen& screen = rig.m_screen;
			const bool          opened = screen.open( ) && rig.m_ui.showing( demos::DemosScreen::screen_id ) && rig.listeners( ) == 1 && screen.row_count( ) == 4 && screen.selected( ) == 0;
			const bool          newest = opened && text_is( screen.demo( screen.rows( )[ 0 ].m_index ).m_file, rig.m_demos[ 3 ].m_file ) &&
			                    text_is( screen.demo( screen.rows( )[ 3 ].m_index ).m_file, rig.m_demos[ 0 ].m_file ) && screen.rows( )[ 0 ].m_pb && text_is( screen.rows( )[ 1 ].m_time, "Reset" ) &&
			                    screen.rows( )[ 2 ].m_missing && text_is( screen.rows( )[ 2 ].m_size, "Missing" ) && !screen.rows( )[ 0 ].m_missing &&
			                    text_is( screen.rows( )[ 0 ].m_size, "4 KB" );

			// the maps in game order; Right steps through them, Left back to all.
			const bool maps = screen.maps( ).size( ) == 3 && screen.maps( )[ 0 ] == "sp_a1_intro2" && screen.maps( )[ 2 ] == "sp_a1_intro4";
			screen.key( ui_key::right );
			const bool intro2 = screen.row_count( ) == 2 && screen.selected( ) == 0;
			screen.key( ui_key::right );
			const bool intro3 = screen.row_count( ) == 1 && screen.rows( )[ 0 ].m_missing;
			screen.key( ui_key::left );
			screen.key( ui_key::left );
			const bool every = screen.row_count( ) == 4;

			// PBs only; Down moves within the rows; a missing file doesn't play.
			screen.key( ui_key::p );
			const bool pbs = screen.row_count( ) == 2 && screen.rows( )[ 0 ].m_pb && screen.rows( )[ 1 ].m_pb;
			screen.key( ui_key::down );
			const bool missing = screen.rows( )[ 1 ].m_index == screen.selected( ) && !screen.play( ) && rig.m_log.m_log.empty( );
			screen.set_pbs_only( false );

			// Escape closes it, and with it the frame listener.
			screen.key( ui_key::escape );
			const bool closed = !screen.showing( ) && !rig.m_ui.showing( demos::DemosScreen::screen_id ) && rig.listeners( ) == 0;

			// a map that runs closes it, like the other screens.
			screen.open( );
			copy_text( rig.m_state.m_map, "sp_a1_intro1" );
			rig.frame( );
			const bool map_closed = !screen.showing( ) && rig.listeners( ) == 0;

			screen.remove( );
			return opened && newest && maps && intro2 && intro3 && every && pbs && missing && closed && map_closed;
		}

		// Play plays the demo by its path and steps out of the way; once the
		// demo played and the game is back at its menu, the screen is back.
		bool test_screen_play( ) {
			rig_t rig;
			if( !rig.start( ) )
				return false;

			demos::DemosScreen& screen = rig.m_screen;
			screen.open( );
			const std::string newest = rig.m_demos[ 3 ].m_file;
			const bool        played = screen.play( ) && rig.m_log.m_log == "play:" + newest + ";" && !screen.showing( ) && screen.waiting( ) && rig.listeners( ) == 1;

			// it loads, plays, and the game goes back to its menu.
			rig.m_state.m_loading = true;
			rig.frame( );
			rig.m_state.m_loading = false;
			copy_text( rig.m_state.m_map, "sp_a1_intro2" );
			rig.m_state.m_demo_playback = true;
			for( int frame = 0; frame < demos::DemosScreen::start_frames * 2; ++frame )
				rig.frame( );
			const bool during           = !screen.showing( ) && screen.waiting( );
			rig.m_state.m_demo_playback = false;
			rig.m_state.m_map[ 0 ]      = '\0';
			rig.frame( );
			const bool back = screen.showing( ) && !screen.waiting( ) && rig.listeners( ) == 1 && screen.selected( ) == 0;

			// a demo that never starts: back after start_frames at the menu.
			screen.play( );
			for( int frame = 0; frame < demos::DemosScreen::start_frames; ++frame )
				rig.frame( );
			const bool still = !screen.showing( ) && screen.waiting( );
			rig.frame( );
			const bool given_up = screen.showing( ) && !screen.waiting( );

			// the console's play picks the demo by file, open or not.
			screen.close( );
			const bool console = screen.play_file( rig.m_demos[ 0 ].m_file ) && rig.m_log.m_log.find( std::string( "play:" ) + rig.m_demos[ 0 ].m_file ) != std::string::npos &&
			                     !screen.play_file( "nope.dem" );

			screen.remove( );
			const bool removed = rig.listeners( ) == 0;
			return played && during && back && still && given_up && console && removed;
		}

		// Delete asks first, and a PB asks twice; it removes the file and the
		// index row (through Demos), and the next demo is selected.
		bool test_screen_delete( ) {
			rig_t rig;
			if( !rig.start( ) )
				return false;

			demos::Demos           demos;
			demos::demos_sources_t demo_sources{ };
			demo_sources.m_events = &rig.m_events;
			demo_sources.m_store  = &rig.m_store;
			demo_sources.m_folder = rig.m_demos_folder;
			if( !demos.install( demo_sources ) )
				return false;
			rig.m_log.m_demos = &demos;

			demos::DemosScreen& screen = rig.m_screen;
			screen.open( );

			// the newest is a PB: Delete, Delete again, then Escape cancels.
			screen.key( ui_key::del );
			const bool asked = screen.confirm( ) == demos::DemosScreen::confirm_t::ask && rig.m_log.m_log.empty( );
			screen.key( ui_key::del );
			const bool asked_pb = screen.confirm( ) == demos::DemosScreen::confirm_t::ask_pb && rig.m_log.m_log.empty( );
			screen.key( ui_key::escape );
			const bool cancelled = screen.confirm( ) == demos::DemosScreen::confirm_t::none && screen.showing( ) && screen.row_count( ) == 4;

			// a PB takes three presses.
			const std::string pb_file = rig.m_demos[ 3 ].m_file;
			screen.request_delete( );
			screen.request_delete( );
			screen.request_delete( );
			const bool pb_gone = rig.m_log.m_log == "delete:" + pb_file + ";" && screen.row_count( ) == 3 && screen.selected( ) == 0 &&
			                     text_is( screen.demo( screen.selected( ) ).m_file, rig.m_demos[ 2 ].m_file );

			// a demo that isn't a PB takes two; selecting another one cancels.
			screen.request_delete( );
			screen.select( 1 );
			const bool reselected = screen.confirm( ) == demos::DemosScreen::confirm_t::none;
			screen.select( 0 );
			screen.request_delete( );
			screen.request_delete( );
			const bool gone = screen.row_count( ) == 2 && rig.m_log.m_log.find( std::string( "delete:" ) + rig.m_demos[ 2 ].m_file ) != std::string::npos;

			// the files are gone and the store forgot both rows.
			demos.flush( );
			rig.m_store.close( );
			rig.m_store.open( rig.m_folder.path( ) );
			demo_t            left[ 8 ]{ };
			const std::size_t count = rig.m_store.demos( nullptr, left, 8 );
			std::error_code   error;
			const bool        files = !fs::exists( fs::u8path( rig.m_demos_folder + "/" + pb_file ), error ) && !fs::exists( fs::u8path( rig.m_demos_folder + "/" + rig.m_demos[ 2 ].m_file ), error ) &&
			                   fs::exists( fs::u8path( rig.m_demos_folder + "/" + rig.m_demos[ 0 ].m_file ), error );
			const bool rows = count == 2 && text_is( left[ 0 ].m_file, rig.m_demos[ 1 ].m_file ) && text_is( left[ 1 ].m_file, rig.m_demos[ 0 ].m_file );

			// Demos refuses anything that isn't a plain name in its folder.
			const bool refused = !demos.delete_demo( "../config.ini" ) && !demos.delete_demo( "a\\b.dem" ) && !demos.delete_demo( ".." ) && !demos.delete_demo( "" ) &&
			                     !demos.delete_demo( nullptr ) && !demos.delete_demo( "C:x.dem" );

			screen.remove( );
			demos.remove( );
			return asked && asked_pb && cancelled && pb_gone && reselected && gone && files && rows && refused;
		}

		constexpr test_t tests[]{
		    { "demos screen formats", test_formats },
		    { "demos screen rows", test_rows },
		    { "demos screen list", test_screen_list },
		    { "demos screen play", test_screen_play },
		    { "demos screen delete", test_screen_delete },
		};
	}

	test_table_t demos_screen_tests( ) noexcept {
		return make_table( tests );
	}
}
