#include "demos/demos.h"
#include "demos/demos_screen.h"
#include "display_format.h"
#include "events.h"
#include "files.h"
#include "game_state.h"
#include "screen_input.h"
#include "store.h"
#include "test_support.h"
#include "tests.h"
#include "text.h"
#include "ui.h"
#include "ui_backend.h"

#include <cstdio>
#include <cstring>
#include <filesystem>
#include <string>
#include <system_error>

namespace p2sr::tests {
	namespace {
		namespace fs = std::filesystem;

		constexpr std::int64_t now = 1795960800;  // 2026-11-29 14:00 UTC

		demo_t make_demo( const char* map, std::int32_t ticks, std::int64_t recorded_at, bool pb ) {
			demo_t demo{ };
			copy_text( demo.m_file, demos::file_name( map, recorded_at, ticks ) );
			copy_text( demo.m_map, map );
			demo.m_ticks       = ticks < 0 ? 0 : ticks;
			demo.m_recorded_at = recorded_at;
			demo.m_pb          = pb;

			return demo;
		}

		// names and categories as the rows show them (sizes and dates:
		// test_ui's display formats).
		bool test_formats( ) {
			// each name, category and reset file as the screen says it.
			return text_is( demos::map_display_name( "sp_a1_intro2" ), "Portal Carousel" ) &&
			       text_is( demos::map_display_name( "sp_a2_bts6" ), "Tube Ride" ) &&
			       text_is( demos::map_display_name( "my_workshop_map" ), "my_workshop_map" ) &&
			       text_is( demos::demo_category( "sp_a1_intro2" ), "Challenge mode" ) &&
			       text_is( demos::demo_category( "mp_coop_doors" ), "Coop" ) &&
			       text_is( demos::demo_category( "sp_a2_bts6" ), "Other" ) &&
			       demos::reset_demo( "sp_a1_intro2_20261129-140000_reset.dem" ) &&
			       !demos::reset_demo( "sp_a1_intro2_20261129-140000_9.42.dem" ) && !demos::reset_demo( "" ) &&
			       !demos::reset_demo( nullptr );
		}

		// the rows keep the index's order and pass the map and PB filters; a
		// missing file is a row like any other, marked missing.
		bool test_rows( ) {
			// three demos, the second's file missing.
			const demo_t       index[]{ make_demo( "sp_a1_intro2", 565, now, true ),
			                            make_demo( "sp_a1_intro3", -1, now - 60, false ),
			                            make_demo( "sp_a1_intro2", 601, now - 120, false ) };
			const std::int64_t sizes[]{ 2048, demos::missing_file, 1024 * 1024 * 3 };
			demos::demo_row_t  rows[ 4 ]{ };

			// all of them, as the rows write them.
			const std::size_t all = demos::build_rows( index, sizes, 3, { nullptr, false, nullptr }, rows, 4 );

			bool ok = all == 3 && rows[ 0 ].m_index == 0 && rows[ 1 ].m_index == 1 && rows[ 2 ].m_index == 2 &&
			          rows[ 0 ].m_pb && !rows[ 0 ].m_missing && rows[ 1 ].m_missing &&
			          text_is( rows[ 0 ].m_map, "Portal Carousel" ) && text_is( rows[ 0 ].m_time, "9.41" ) &&
			          text_is( rows[ 1 ].m_time, "Reset" ) && text_is( rows[ 1 ].m_size, "Missing" ) &&
			          text_is( rows[ 2 ].m_size, "3.0 MB" ) && text_is( rows[ 0 ].m_date, "2026-11-29 14:00" );

			// the map and the PB filters.
			const std::size_t map = demos::build_rows( index, sizes, 3, { "sp_a1_intro2", false, nullptr }, rows, 4 );
			ok                    = ok && map == 2 && rows[ 0 ].m_index == 0 && rows[ 1 ].m_index == 2;
			const std::size_t pbs = demos::build_rows( index, sizes, 3, { "", true, "" }, rows, 4 );
			ok                    = ok && pbs == 1 && rows[ 0 ].m_index == 0;

			// a search matches the map's name, its file name, the
			// category and the file, ignoring case, and works with the filters.
			const std::size_t named = demos::build_rows( index, sizes, 3, { nullptr, false, "carOUSel" }, rows, 4 );
			ok                      = ok && named == 2 && rows[ 0 ].m_index == 0 && rows[ 1 ].m_index == 2;
			const std::size_t file  = demos::build_rows( index, sizes, 3, { nullptr, false, "intro3" }, rows, 4 );
			ok                      = ok && file == 1 && rows[ 0 ].m_index == 1;
			const std::size_t kind  = demos::build_rows( index, sizes, 3, { nullptr, false, "challenge" }, rows, 4 );
			const std::size_t time  = demos::build_rows( index, sizes, 3, { nullptr, false, "9-41" }, rows, 4 );
			ok                      = ok && kind == 3 && time == 1 && rows[ 0 ].m_index == 0;
			const std::size_t both  = demos::build_rows( index, sizes, 3, { "sp_a1_intro2", true, "portal" }, rows, 4 );
			const std::size_t none  = demos::build_rows( index, sizes, 3, { nullptr, false, "doors" }, rows, 4 );
			ok                      = ok && both == 1 && rows[ 0 ].m_index == 0 && none == 0;

			// no more rows than there is room for.
			return ok && demos::build_rows( index, sizes, 3, { nullptr, false, nullptr }, rows, 2 ) == 2;
		}

		// the five rows' index entries in the order a sort shows them, as digits.
		std::string sorted_order( const demo_t* index, const std::int64_t* sizes, demos::sort_t sort,
		                          bool descending ) {
			demos::demo_row_t rows[ 5 ]{ };
			const std::size_t count = demos::build_rows( index, sizes, 5, { nullptr, false, nullptr }, rows, 5 );
			demos::sort_rows( rows, count, index, sizes, sort, descending );
			std::string text;

			for( std::size_t row = 0; row < count; ++row )
				text += std::to_string( rows[ row ].m_index );

			return text;
		}

		// each column sorts both ways; resets go last by time either way, a
		// missing file is the smallest, and ties keep the index's order.
		bool test_sort( ) {
			// five demos that differ in every column.
			const demo_t index[]{
			    make_demo( "sp_a1_intro4", 690, now, false ), make_demo( "mp_coop_doors", 1930, now - 60, true ),
			    make_demo( "sp_a1_intro2", -1, now - 120, false ), make_demo( "sp_a1_intro2", 565, now - 180, true ),
			    make_demo( "sp_a2_bts6", 9000, now - 240, false ) };
			const std::int64_t sizes[]{ 3000, 5000, demos::missing_file, 1000, 2000 };
			const auto         order = [ & ]( demos::sort_t sort, bool descending ) {
                return sorted_order( index, sizes, sort, descending );
			};

			// game order: Portal Carousel (intro2), Smooth Jazz (intro4), Tube Ride
			// (bts6, no chamber) in its place, coop after single player.
			const bool map = order( demos::sort_t::map, false ) == "23041" &&
			                 order( demos::sort_t::map, true ) == "14023";
			const bool kind = order( demos::sort_t::category, false ) == "02314" &&
			                  order( demos::sort_t::category, true ) == "41023";
			const bool time = order( demos::sort_t::time, false ) == "30142" &&
			                  order( demos::sort_t::time, true ) == "41032";
			const bool date = order( demos::sort_t::date, true ) == "01234" &&
			                  order( demos::sort_t::date, false ) == "43210";
			const bool size = order( demos::sort_t::size, true ) == "10432" &&
			                  order( demos::sort_t::size, false ) == "23401";

			// which way a column sorts when first picked.
			const bool first = demos::sorts_descending( demos::sort_t::date ) &&
			                   demos::sorts_descending( demos::sort_t::size ) &&
			                   !demos::sorts_descending( demos::sort_t::map ) &&
			                   !demos::sorts_descending( demos::sort_t::time ) &&
			                   !demos::sorts_descending( demos::sort_t::category );

			return map && kind && time && date && size && first;
		}

		// the card's name and what a rename makes of one; the verification
		// lines a read left empty show the em dash.
		bool test_names( ) {
			// a file's name without its folder and ending.
			char name[ 128 ]{ };
			demos::demo_name( "sp_a1_intro2_20261129-140000_9-41.dem", name, sizeof( name ) );
			bool ok = text_is( name, "sp_a1_intro2_20261129-140000_9-41" );
			demos::demo_name( "run_20261129/sp_a1_intro2.DEM", name, sizeof( name ) );
			ok = ok && text_is( name, "sp_a1_intro2" );
			demos::demo_name( nullptr, name, sizeof( name ) );
			ok = ok && text_is( name, "" );

			// what a typed name is renamed to.
			char target[ 128 ]{ };
			ok = ok && demos::rename_target( "a.dem", "  My best run  ", target, sizeof( target ) ) &&
			     text_is( target, "My best run.dem" ) &&
			     demos::rename_target( "run_1/a.dem", "split two.dem", target, sizeof( target ) ) &&
			     text_is( target, "run_1/split two.dem" ) &&
			     demos::rename_target( "a.dem", "RÃ©sumÃ©", target, sizeof( target ) ) &&
			     text_is( target, "RÃ©sumÃ©.dem" ) &&
			     demos::rename_target( "a.dem", "x .dem", target, sizeof( target ) ) && text_is( target, "x.dem" );

			// names no file may have.
			const char* refused[]{ "", "   ", ".dem", ".hidden", "a/b", "a\b", "C:x", "what?",
			                       "a*", "\"q\"", "<a>", "a|b", "tab	here", "ends.", "ends. .dem" };

			for( const char* bad : refused )
				ok = ok && !demos::rename_target( "a.dem", bad, target, sizeof( target ) );

			// the longest name, and a target too small for one.
			const std::string longest( demos::max_demo_name, 'n' );
			const std::string longer( demos::max_demo_name + 1, 'n' );
			ok = ok && demos::rename_target( "a.dem", longest.c_str( ), target, sizeof( target ) ) &&
			     !demos::rename_target( "a.dem", longer.c_str( ), target, sizeof( target ) ) &&
			     !demos::rename_target( "a.dem", "fits", target, 8 ) &&
			     demos::rename_target( "a.dem", "fit", target, 8 );

			// lines a read left empty get the dash, filled ones stay.
			demos::stamp_summary_t summary{ };
			copy_text( summary.m_plugins, "Not a demo the client can read" );
			demos::fill_missing_lines( summary );

			return ok && text_is( summary.m_plugins, "Not a demo the client can read" ) &&
			       text_is( summary.m_client, display::missing_text ) &&
			       text_is( summary.m_settings, display::missing_text ) &&
			       text_is( summary.m_files, display::missing_text ) &&
			       text_is( summary.m_timer, display::missing_text );
		}

		// what the screen's actions did, in order.
		struct actions_log_t {
			std::string   m_log;
			demos::Demos* m_demos;  // may be null: deleting just logs
		};

		bool log_play( void* context, const char* path, const char* ) {
			static_cast< actions_log_t* >( context )->m_log += "play:" + fs::u8path( path ).filename( ).u8string( ) +
			                                                   ";";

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
			demo_t        m_demos[ 4 ]{
                make_demo( "sp_a1_intro2", 601, now - 3000, false ), make_demo( "sp_a1_intro3", 446, now - 2000, true ),
                make_demo( "sp_a1_intro4", -1, now - 1000, false ), make_demo( "sp_a1_intro2", 565, now, true ) };

			demos::DemosScreen m_screen;

			bool start( ) {
				// a file for every demo but the intro3 one.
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

				// the screen over that store, its actions logged.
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

			// opened, it lists all four and listens to frames.
			demos::DemosScreen& screen = rig.m_screen;
			const bool          opened = screen.open( ) && rig.m_ui.showing( demos::DemosScreen::screen_id ) &&
			                    rig.listeners( ) == 1 && screen.row_count( ) == 4 && screen.selected( ) == 0;

			// newest first, each row as it shows.
			const bool newest = opened &&
			                    text_is( screen.demo( screen.rows( )[ 0 ].m_index ).m_file, rig.m_demos[ 3 ].m_file ) &&
			                    text_is( screen.demo( screen.rows( )[ 3 ].m_index ).m_file, rig.m_demos[ 0 ].m_file ) &&
			                    screen.rows( )[ 0 ].m_pb && text_is( screen.rows( )[ 1 ].m_time, "Reset" ) &&
			                    screen.rows( )[ 2 ].m_missing && text_is( screen.rows( )[ 2 ].m_size, "Missing" ) &&
			                    !screen.rows( )[ 0 ].m_missing && text_is( screen.rows( )[ 0 ].m_size, "4 KB" );

			// the maps in game order; Right steps through them, Left back to all.
			const bool maps = screen.maps( ).size( ) == 3 && screen.maps( )[ 0 ] == "sp_a1_intro2" &&
			                  screen.maps( )[ 2 ] == "sp_a1_intro4";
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
			const bool missing = screen.rows( )[ 1 ].m_index == screen.selected( ) && !screen.play( ) &&
			                     rig.m_log.m_log.empty( );
			screen.set_pbs_only( false );

			// Escape closes it, and with it the frame listener.
			screen.key( ui_key::escape );
			const bool closed = !screen.showing( ) && !rig.m_ui.showing( demos::DemosScreen::screen_id ) &&
			                    rig.listeners( ) == 0;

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

			// play the newest.
			const std::string newest = rig.m_demos[ 3 ].m_file;

			const bool played = screen.play( ) && rig.m_log.m_log == "play:" + newest + ";" && !screen.showing( ) &&
			                    screen.waiting( ) && rig.listeners( ) == 1;

			// it loads, plays, and the game goes back to its menu.
			rig.m_state.m_loading = true;
			rig.frame( );
			rig.m_state.m_loading = false;
			copy_text( rig.m_state.m_map, "sp_a1_intro2" );
			rig.m_state.m_demo_playback = true;

			for( int frame = 0; frame < demos::DemosScreen::start_frames * 2; ++frame )
				rig.frame( );

			// hidden while the demo plays.
			const bool during           = !screen.showing( ) && screen.waiting( );
			rig.m_state.m_demo_playback = false;
			rig.m_state.m_map[ 0 ]      = '\0';
			rig.frame( );

			// a frame after the main menu reopened.
			const bool after_menu = !screen.showing( ) && screen.waiting( );
			rig.frame( );
			const bool back = after_menu && screen.showing( ) && !screen.waiting( ) && rig.listeners( ) == 1 &&
			                  screen.selected( ) == 0;

			// a demo that never starts: back after start_frames at the menu.
			screen.play( );

			for( int frame = 0; frame < demos::DemosScreen::start_frames; ++frame )
				rig.frame( );

			const bool still = !screen.showing( ) && screen.waiting( );
			rig.frame( );
			const bool given_up = screen.showing( ) && !screen.waiting( );

			// the console's play picks the demo by file, open or not.
			screen.close( );
			const bool console = screen.play_file( rig.m_demos[ 0 ].m_file ) &&
			                     rig.m_log.m_log.find( std::string( "play:" ) + rig.m_demos[ 0 ].m_file ) !=
			                         std::string::npos &&
			                     !screen.play_file( "nope.dem" );

			screen.remove( );
			const bool removed = rig.listeners( ) == 0;

			return played && during && back && still && given_up && console && removed;
		}

		// are the two newest demos' files gone and their rows forgotten, the older ones still there?
		bool deleted_pb_and_next( rig_t& rig ) {
			// the store as read back from disk.
			rig.m_store.close( );
			rig.m_store.open( rig.m_folder.path( ) );
			demo_t            left[ 8 ]{ };
			const std::size_t count = rig.m_store.demos( nullptr, left, 8 );

			// the files on disk.
			const std::string folder = rig.m_demos_folder + "/";
			std::error_code   error;
			const bool        files = !fs::exists( fs::u8path( folder + rig.m_demos[ 3 ].m_file ), error ) &&
			                   !fs::exists( fs::u8path( folder + rig.m_demos[ 2 ].m_file ), error ) &&
			                   fs::exists( fs::u8path( folder + rig.m_demos[ 0 ].m_file ), error );

			return files && count == 2 && text_is( left[ 0 ].m_file, rig.m_demos[ 1 ].m_file ) &&
			       text_is( left[ 1 ].m_file, rig.m_demos[ 0 ].m_file );
		}

		// Delete asks first, and a PB asks twice; it removes the file and the
		// index row (through Demos), and the next demo is selected.
		bool test_screen_delete( ) {
			rig_t rig;

			if( !rig.start( ) )
				return false;

			// Demos over the same store does the deleting.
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
			const bool asked_pb = screen.confirm( ) == demos::DemosScreen::confirm_t::ask_pb &&
			                      rig.m_log.m_log.empty( );
			screen.key( ui_key::escape );
			const bool cancelled = screen.confirm( ) == demos::DemosScreen::confirm_t::none && screen.showing( ) &&
			                       screen.row_count( ) == 4;

			// a PB takes three presses.
			const std::string pb_file = rig.m_demos[ 3 ].m_file;
			screen.request_delete( );
			screen.request_delete( );
			screen.request_delete( );
			const bool pb_gone = rig.m_log.m_log == "delete:" + pb_file + ";" && screen.row_count( ) == 3 &&
			                     screen.selected( ) == 0 &&
			                     text_is( screen.demo( screen.selected( ) ).m_file, rig.m_demos[ 2 ].m_file );

			// a demo that isn't a PB takes two; selecting another one cancels.
			screen.request_delete( );
			screen.select( 1 );
			const bool reselected = screen.confirm( ) == demos::DemosScreen::confirm_t::none;
			screen.select( 0 );
			screen.request_delete( );
			screen.request_delete( );
			const bool gone = screen.row_count( ) == 2 &&
			                  rig.m_log.m_log.find( std::string( "delete:" ) + rig.m_demos[ 2 ].m_file ) !=
			                      std::string::npos;

			// the files are gone and the store forgot both rows.
			demos.flush( );
			const bool forgotten = deleted_pb_and_next( rig );

			// Demos refuses anything that isn't a plain name in its folder.
			const bool refused = !demos.delete_demo( "../config.ini" ) && !demos.delete_demo( "a\\b.dem" ) &&
			                     !demos.delete_demo( ".." ) && !demos.delete_demo( "" ) &&
			                     !demos.delete_demo( nullptr ) && !demos.delete_demo( "C:x.dem" );

			screen.remove( );
			demos.remove( );

			return asked && asked_pb && cancelled && pb_gone && reselected && gone && forgotten && refused;
		}

		// the start of each shown row's file name, in order.
		std::string shown_files( demos::DemosScreen& screen ) {
			std::string text;

			for( std::size_t row = 0; row < screen.row_count( ); ++row )
				text += std::string( screen.demo( screen.rows( )[ row ].m_index ).m_file ).substr( 0, 12 ) + ",";

			return text;
		}

		// oldest first: the demo below the deleted one is selected, and after
		// the last one the demo above.
		bool test_screen_delete_sorted( ) {
			rig_t rig;

			if( !rig.start( ) )
				return false;

			demos::DemosScreen& screen = rig.m_screen;
			screen.open( );
			screen.sort_by( demos::sort_t::date );
			const bool oldest_first = !screen.descending( );

			screen.select( screen.rows( )[ 0 ].m_index );
			screen.request_delete( );
			screen.request_delete( );
			const bool below = screen.row_count( ) == 3 && screen.selected( ) >= 0 &&
			                   text_is( screen.demo( screen.selected( ) ).m_file, rig.m_demos[ 1 ].m_file );

			// the newest is a PB, which takes a third press.
			screen.select( screen.rows( )[ 2 ].m_index );
			screen.request_delete( );
			screen.request_delete( );
			screen.request_delete( );
			const bool above = screen.row_count( ) == 2 && screen.selected( ) >= 0 &&
			                   text_is( screen.demo( screen.selected( ) ).m_file, rig.m_demos[ 2 ].m_file );

			return oldest_first && below && above;
		}

		// S sorts by the next column and Shift+S turns it around; a click on a
		// head does the same; the search cuts the list down and its field
		// keeps the screen's letters to itself.
		bool test_screen_sort_search( ) {
			rig_t rig;

			if( !rig.start( ) )
				return false;

			demos::DemosScreen& screen = rig.m_screen;
			screen.open( );
			const bool newest = screen.sort( ) == demos::sort_t::date && screen.descending( ) &&
			                    text_is( screen.demo( screen.rows( )[ 0 ].m_index ).m_file, rig.m_demos[ 3 ].m_file );

			// the next column (size) sorts largest first; Shift+S turns it around.
			screen.key( ui_key::s );
			const bool size = screen.sort( ) == demos::sort_t::size && screen.descending( ) &&
			                  screen.rows( )[ 3 ].m_missing;
			screen.key( ui_key::s, true );
			const bool smallest = screen.sort( ) == demos::sort_t::size && !screen.descending( ) &&
			                      screen.rows( )[ 0 ].m_missing;

			// on past the last column to the first: game order.
			screen.key( ui_key::s );
			const bool by_map = screen.sort( ) == demos::sort_t::map && !screen.descending( ) &&
			                    shown_files( screen ) == "sp_a1_intro2,sp_a1_intro2,sp_a1_intro3,sp_a1_intro4,";
			screen.sort_by( demos::sort_t::time );
			const bool by_time = !screen.descending( ) && text_is( screen.rows( )[ 0 ].m_time, "7.43" ) &&
			                     text_is( screen.rows( )[ 3 ].m_time, "Reset" );
			screen.sort_by( demos::sort_t::time );
			const bool slowest = screen.descending( ) && text_is( screen.rows( )[ 0 ].m_time, "10.01" ) &&
			                     text_is( screen.rows( )[ 3 ].m_time, "Reset" );

			// the selection stays on its row through a sort; Home and End go to the first and the last row.
			screen.key( ui_key::end );
			screen.sort_by( demos::sort_t::date );
			const bool kept = screen.selected( ) == screen.rows( )[ 3 ].m_index;
			screen.key( ui_key::home );
			const bool home = screen.selected( ) == screen.rows( )[ 0 ].m_index;

			// a search keeps the matches; one that matches none empties the list.
			screen.search( "CAROUSEL" );
			const bool found = screen.row_count( ) == 2 && screen.selected( ) == screen.rows( )[ 0 ].m_index;
			screen.search( "nothing here" );
			const bool empty = screen.row_count( ) == 0 && screen.selected( ) == -1;
			screen.search( "" );
			const bool all = screen.row_count( ) == 4;

			screen.remove( );
			return newest && size && smallest && by_map && by_time && slowest && kept && home && found && empty && all;
		}

		// the screen reads the selected demo for its card right after each rename, and that never refuses the next one.
		bool test_screen_rename_while_read( ) {
			rig_t rig;

			if( !rig.start( ) || !rig.m_screen.open( ) )
				return false;

			int refused = 0;

			for( int round = 0; round < 10; ++round )
				refused += rig.m_screen.rename( ( "take " + std::to_string( round ) ).c_str( ) ) ? 0 : 1;

			if( refused )
				std::printf( "  %d of 10 renames refused\n", refused );

			rig.m_screen.remove( );
			return refused == 0;
		}

		// the card's name field renames the selected demo's file and its row
		// in the store; a name that's taken, can't be a file's or is the same
		// changes nothing. Only the test's own temporary folder is touched.
		bool test_screen_rename( ) {
			rig_t rig;

			if( !rig.start( ) )
				return false;

			demos::DemosScreen& screen = rig.m_screen;
			screen.open( );

			// rename the newest, with spaces and its ending typed.
			const std::string old_file = rig.m_demos[ 3 ].m_file;
			const std::string folder   = rig.m_demos_folder + "/";
			std::error_code   error;

			const bool renamed = screen.rename( "  my pb .dem" ) &&
			                     text_is( screen.demo( screen.selected( ) ).m_file, "my pb.dem" ) &&
			                     fs::exists( fs::u8path( folder + "my pb.dem" ), error ) &&
			                     !fs::exists( fs::u8path( folder + old_file ), error ) && screen.rows( )[ 0 ].m_pb &&
			                     screen.row_count( ) == 4;

			// the same name, an empty one (Escape) and a bad one change nothing.
			const bool same = !screen.rename( "my pb" ) && !screen.rename( "" ) && !screen.rename( "a/b" ) &&
			                  !screen.rename( ".x" ) && fs::exists( fs::u8path( folder + "my pb.dem" ), error );

			// another demo's name is taken, in the folder or only in the list.
			screen.key( ui_key::down );
			const std::string other = screen.demo( screen.selected( ) ).m_file;
			const bool        taken = !screen.rename( "MY PB" ) &&
			                   text_is( screen.demo( screen.selected( ) ).m_file, other.c_str( ) );
			const std::string gone =
			    std::string( rig.m_demos[ 1 ].m_file ).substr( 0, std::strlen( rig.m_demos[ 1 ].m_file ) - 4 );
			const bool listed = !screen.rename( gone.c_str( ) ) && fs::exists( fs::u8path( folder + other ), error );

			// a demo whose file is gone can't be renamed.
			screen.select( 2 );
			const bool missing = screen.selected( ) == 2 && !screen.rename( "back" );

			// the store holds the new name once its writes landed.
			rig.m_store.close( );
			rig.m_store.open( rig.m_folder.path( ) );
			demo_t            stored[ 8 ]{ };
			const std::size_t count = rig.m_store.demos( nullptr, stored, 8 );
			const bool        index = count == 4 && text_is( stored[ 0 ].m_file, "my pb.dem" ) && stored[ 0 ].m_pb &&
			                   stored[ 0 ].m_ticks == rig.m_demos[ 3 ].m_ticks;

			screen.remove( );
			return renamed && same && taken && listed && missing && index;
		}

		// Del held on a demo: its presses as the window's input hands them on.
		void hold_delete( demos::DemosScreen& screen ) {
			StaleKeys         keys;
			os::input_event_t press{ };
			press.m_kind = os::input_kind_t::key_down;
			press.m_key  = os::key_t::delete_key;

			for( int count = 0; count < 10; ++count ) {
				const queued_input_t input{ press, keys.repeats( press ) };

				if( !keys.drop( press ) && reaches_screens( input, nullptr ) )
					screen.key( rml_key( press.m_key ) );
			}
		}

		// a held Del asks once and deletes nothing, on a PB and on any other demo.
		bool test_screen_delete_held( ) {
			rig_t rig;

			if( !rig.start( ) )
				return false;

			demos::DemosScreen& screen = rig.m_screen;
			screen.open( );

			// the newest is a PB, the one under it isn't.
			hold_delete( screen );
			const bool pb_asked = screen.confirm( ) == demos::DemosScreen::confirm_t::ask;
			screen.select( 1 );
			hold_delete( screen );
			const bool asked = screen.confirm( ) == demos::DemosScreen::confirm_t::ask;

			return pb_asked && asked && screen.row_count( ) == 4;
		}

		constexpr test_t tests[]{
		    { "demos screen formats", test_formats },
		    { "demos screen rows", test_rows },
		    { "demos screen sort", test_sort },
		    { "demos screen names", test_names },
		    { "demos screen sort and search", test_screen_sort_search },
		    { "demos screen rename", test_screen_rename },
		    { "demos screen rename while it is read", test_screen_rename_while_read },
		    { "demos screen list", test_screen_list },
		    { "demos screen play", test_screen_play },
		    { "demos screen delete", test_screen_delete },
		    { "demos screen delete with a held key", test_screen_delete_held },
		    { "demos screen delete in another order", test_screen_delete_sorted },
		};
	}

	test_table_t demos_screen_tests( ) noexcept {
		return make_table( tests );
	}
}
