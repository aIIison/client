#include "boards/playback.h"
#include "client.h"
#include "demo_recording_test_support.h"
#include "demos/demos.h"
#include "demos/demos_screen.h"
#include "display_format.h"
#include "events.h"
#include "fake_game/fake_display.h"
#include "files.h"
#include "game_state.h"
#include "menus/menu_screen.h"
#include "private_member.h"
#include "screen_input.h"
#include "shown.h"
#include "store.h"
#include "test_support.h"
#include "tests.h"
#include "text.h"
#include "ui.h"
#include "ui_backend.h"

#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <memory>
#include <string>
#include <system_error>
#include <utility>
#include <vector>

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

		// one of a full game run's demos: they share the run's folder and its time.
		demo_t make_run_demo( std::uint32_t number, const char* map, std::int32_t ticks, std::int64_t started_at,
		                      bool pb ) {
			demo_t            demo   = make_demo( map, ticks, started_at + number, pb );
			const std::string folder = demos::run_folder( "fullgame:sp", started_at, ticks );
			copy_text( demo.m_file, folder + "/" + demos::run_demo_name( number, map ) );

			return demo;
		}

		// names and categories as the rows show them (sizes and dates:
		// test_ui's display formats).
		bool test_formats( ) {
			// a chamber's demo and a run's of the same map.
			const demo_t chamber = make_demo( "sp_a1_intro2", 565, now, false );
			const demo_t coop    = make_demo( "mp_coop_doors", 565, now, false );
			const demo_t other   = make_demo( "sp_a2_bts6", 565, now, false );
			const demo_t run     = make_run_demo( 2, "sp_a1_intro2", 78300, now, false );

			// each name and category as the screen says it.
			return text_is( demos::map_display_name( "sp_a1_intro2" ), "Portal Carousel" ) &&
			       text_is( demos::map_display_name( "sp_a2_bts6" ), "Tube Ride" ) &&
			       text_is( demos::map_display_name( "workshop/1234567890/my_map" ), "my_map" ) &&
			       text_is( demos::map_display_name( "my_map" ), "my_map" ) &&
			       text_is( demos::map_display_name( nullptr ), "" ) &&
			       text_is( demos::demo_category( chamber ), "Challenge mode" ) &&
			       text_is( demos::demo_category( coop ), "Coop" ) &&
			       text_is( demos::demo_category( other ), "Other" ) &&
			       text_is( demos::demo_category( make_demo( "workshop/1234567890/my_map", 565, now, false ) ),
			                "Workshop" ) &&
			       text_is( demos::demo_category( run ), "Full game" );
		}

		// an attempt's last part says so in its row, and keeps saying so when it is renamed. a reset has nothing to say.
		bool test_last_part( ) {
			const char* map   = "workshop/1234567890/my_map";
			const auto  named = [ map ]( std::int32_t ticks ) { return demos::last_part_name( map, now, ticks ); };

			demo_t part  = make_demo( map, 565, now, true );
			demo_t reset = make_demo( map, -1, now, false );
			copy_text( part.m_file, named( 565 ) );
			copy_text( reset.m_file, named( -1 ) );
			const demo_t whole = make_demo( map, 565, now, false );

			// only the first shows it.
			const demo_t       index[]{ part, reset, whole };
			const std::int64_t sizes[]{ 1, 1, 1 };
			demos::demo_row_t  rows[ 3 ]{ };

			checks_t check;
			check( demos::build_rows( index, sizes, 3, { nullptr, false, nullptr }, rows, 3 ) == 3 );
			check( rows[ 0 ].m_last_part && !rows[ 1 ].m_last_part && !rows[ 2 ].m_last_part );

			// its name still has a stamp, and a long map leaves room for both.
			demos::name_stamp_t stamp{ };
			check( text_is( part.m_file, "my_map_last-part_20261129-140000_9-41.dem" ) );
			check( demos::read_stamp( "my_map_last-part_20261129-140000_9-41", stamp ) && stamp.m_ticks == 565 );
			const std::string longest = demos::last_part_name( std::string( 120, 'a' ).c_str( ), now, 565 );
			check( longest.size( ) <= demos::max_demo_name + 4 && demos::last_part( longest.c_str( ) ) );

			// a new name.
			char target[ max_store_path ];
			check( demos::rename_target( part.m_file, "best", target, sizeof( target ) ) &&
			       text_is( target, "best_last-part.dem" ) );
			check( demos::rename_target( "best_last-part.dem", "x_last-part", target, sizeof( target ) ) &&
			       text_is( target, "x_last-part.dem" ) );
			check( !demos::rename_target( part.m_file, std::string( 95, 'a' ).c_str( ), target, sizeof( target ) ) );

			return check.m_passed;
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

			if( !( all == 3 && rows[ 0 ].m_index == 0 && rows[ 1 ].m_index == 1 && rows[ 2 ].m_index == 2 &&
			       rows[ 0 ].m_pb && !rows[ 0 ].m_missing && rows[ 1 ].m_missing &&
			       text_is( rows[ 0 ].m_map, "Portal Carousel" ) && text_is( rows[ 0 ].m_time, "9.41" ) &&
			       text_is( rows[ 1 ].m_time, "Reset" ) && text_is( rows[ 1 ].m_size, "Missing" ) &&
			       text_is( rows[ 2 ].m_size, "3.0 MB" ) && text_is( rows[ 0 ].m_date, "2026-11-29 14:00" ) ) )
				return false;

			// the map and the PB filters.
			const std::size_t map = demos::build_rows( index, sizes, 3, { "sp_a1_intro2", false, nullptr }, rows, 4 );
			if( !( map == 2 && rows[ 0 ].m_index == 0 && rows[ 1 ].m_index == 2 ) )
				return false;

			const std::size_t pbs = demos::build_rows( index, sizes, 3, { "", true, "" }, rows, 4 );
			if( !( pbs == 1 && rows[ 0 ].m_index == 0 ) )
				return false;

			// a search matches the map's name, its file name, the
			// category and the file, ignoring case, and works with the filters.
			const std::size_t named = demos::build_rows( index, sizes, 3, { nullptr, false, "carOUSel" }, rows, 4 );
			if( !( named == 2 && rows[ 0 ].m_index == 0 && rows[ 1 ].m_index == 2 ) )
				return false;

			const std::size_t file = demos::build_rows( index, sizes, 3, { nullptr, false, "intro3" }, rows, 4 );
			if( !( file == 1 && rows[ 0 ].m_index == 1 ) )
				return false;

			const std::size_t kind = demos::build_rows( index, sizes, 3, { nullptr, false, "challenge" }, rows, 4 );
			const std::size_t time = demos::build_rows( index, sizes, 3, { nullptr, false, "9-41" }, rows, 4 );
			if( !( kind == 3 && time == 1 && rows[ 0 ].m_index == 0 ) )
				return false;

			const std::size_t both = demos::build_rows( index, sizes, 3, { "sp_a1_intro2", true, "portal" }, rows, 4 );
			const std::size_t none = demos::build_rows( index, sizes, 3, { nullptr, false, "doors" }, rows, 4 );
			if( !( both == 1 && rows[ 0 ].m_index == 0 && none == 0 ) )
				return false;

			// no more rows than there is room for.
			return demos::build_rows( index, sizes, 3, { nullptr, false, nullptr }, rows, 2 ) == 2;
		}

		// a workshop map shows by the name Steam gave it, and is found and sorted by it; its number finds it too.
		bool test_workshop_names( ) {
			const demo_t       index[]{ make_demo( "workshop/12/other", 565, now, false ),
			                            make_demo( "workshop/11/relay", 601, now - 60, false ) };
			const std::int64_t sizes[]{ 2048, 2048 };
			demos::demo_row_t  rows[ 2 ]{ };

			demos::row_filter_t filter{ };
			filter.m_names.m_find = relay_name;

			if( !( demos::build_rows( index, sizes, 2, filter, rows, 2 ) == 2 && text_is( rows[ 0 ].m_map, "other" ) &&
			       text_is( rows[ 1 ].m_map, "Laser Relay" ) ) )
				return false;

			demos::sort_rows( rows, 2, index, sizes, demos::sort_t::map, false );
			if( rows[ 0 ].m_index != 1 )
				return false;

			for( const char* search : { "laser", "workshop/11", "relay" } ) {
				filter.m_search = search;
				if( !( demos::build_rows( index, sizes, 2, filter, rows, 2 ) == 1 && rows[ 0 ].m_index == 1 ) )
					return false;
			}

			return true;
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

		// workshop maps come after the game's by the name they show, not by the numbers of their folders, and two that
		// show the same one don't mix.
		bool test_sort_workshop( ) {
			const demo_t index[]{ make_demo( "workshop/1/zebra", 690, now, false ),
			                      make_demo( "workshop/3/apple", 565, now - 60, false ),
			                      make_demo( "workshop/2/apple", 565, now - 120, false ),
			                      make_demo( "workshop/3/apple", 700, now - 180, false ),
			                      make_demo( "sp_a2_bts6", 9000, now - 240, false ) };

			const std::int64_t sizes[]{ 1000, 1000, 1000, 1000, 1000 };

			return sorted_order( index, sizes, demos::sort_t::map, false ) == "42130";
		}

		// a run's demos are the full game's, whatever map each is of, and an attempt without a time was reset, whatever
		// its file is called.
		bool test_run_rows( ) {
			// a finished run's, a reset run's, a reset one under another name, and two finished ones, one of them named
			// like a reset.
			demo_t index[]{ make_run_demo( 1, "sp_a1_intro2", 78300, now, true ),
			                make_run_demo( 1, "mp_coop_doors", -1, now - 60, false ),
			                make_demo( "sp_a1_intro3", -1, now - 120, false ),
			                make_demo( "sp_a1_intro2", 565, now - 180, false ),
			                make_demo( "sp_a1_intro4", 690, now - 240, false ) };
			copy_text( index[ 2 ].m_file, "my try.dem" );
			copy_text( index[ 4 ].m_file, "almost_reset.dem" );

			const std::int64_t sizes[]{ 1000, 1000, 1000, 1000, 1000 };
			demos::demo_row_t  rows[ 5 ]{ };

			// what each row says.
			const char* categories[]{ "Full game", "Full game", "Challenge mode", "Challenge mode", "Challenge mode" };
			const char* times[]{ "21:45.00", "Reset", "Reset", "9.41", "11.50" };

			bool texts = demos::build_rows( index, sizes, 5, { nullptr, false, nullptr }, rows, 5 ) == 5;

			for( std::size_t row = 0; row < 5; ++row )
				texts = texts && text_is( rows[ row ].m_category, categories[ row ] ) &&
				        text_is( rows[ row ].m_time, times[ row ] );

			// a search for the chambers' category doesn't find a run's demos, one for their own does.
			const std::size_t found    = demos::build_rows( index, sizes, 5, { nullptr, false, "challenge" }, rows, 5 );
			const bool        chambers = found == 3 && rows[ 0 ].m_index == 2;
			const std::size_t of_runs  = demos::build_rows( index, sizes, 5, { nullptr, false, "full game" }, rows, 5 );
			const bool        runs     = of_runs == 2 && rows[ 0 ].m_index == 0 && rows[ 1 ].m_index == 1;

			// every reset goes last by time, either way.
			const bool sorted = sorted_order( index, sizes, demos::sort_t::time, false ) == "34012" &&
			                    sorted_order( index, sizes, demos::sort_t::time, true ) == "04312";

			return texts && chambers && runs && sorted;
		}

		// the card's name and what a rename makes of one; the verification
		// lines a read left empty show the em dash.
		bool test_names( ) {
			// a file's name without its folder and ending.
			char name[ 128 ]{ };
			demos::demo_name( "sp_a1_intro2_20261129-140000_9-41.dem", name, sizeof( name ) );
			if( !text_is( name, "sp_a1_intro2_20261129-140000_9-41" ) )
				return false;

			demos::demo_name( "run_20261129/sp_a1_intro2.DEM", name, sizeof( name ) );
			if( !text_is( name, "sp_a1_intro2" ) )
				return false;

			demos::demo_name( nullptr, name, sizeof( name ) );
			if( !text_is( name, "" ) )
				return false;

			// what a typed name is renamed to.
			char target[ 128 ]{ };
			if( !( demos::rename_target( "a.dem", "  My best run  ", target, sizeof( target ) ) &&
			       text_is( target, "My best run.dem" ) &&
			       demos::rename_target( "run_1/a.dem", "split two.dem", target, sizeof( target ) ) &&
			       text_is( target, "run_1/split two.dem" ) &&
			       demos::rename_target( "a.dem", "x .dem", target, sizeof( target ) ) && text_is( target, "x.dem" ) ) )
				return false;

			// names no file may have, and two the game can't play a demo by.
			const char* refused[]{ "", "   ", ".dem", ".hidden", "a/b", "a\b",
			                       "C:x", "what?", "a*", "\"q\"", "<a>", "a|b",
			                       "tab	here", "ends.", "ends. .dem", "a;b", "R\xC3\xA9sum\xC3\xA9" };

			for( const char* bad : refused )
				if( demos::rename_target( "a.dem", bad, target, sizeof( target ) ) )
					return false;

			// the longest name, and a target too small for one.
			const std::string longest( demos::max_demo_name, 'n' );
			const std::string longer( demos::max_demo_name + 1, 'n' );
			if( !( demos::rename_target( "a.dem", longest.c_str( ), target, sizeof( target ) ) &&
			       !demos::rename_target( "a.dem", longer.c_str( ), target, sizeof( target ) ) &&
			       !demos::rename_target( "a.dem", "fits", target, 8 ) &&
			       demos::rename_target( "a.dem", "fit", target, 8 ) ) )
				return false;

			// lines a read left empty get the dash, filled ones stay.
			demos::stamp_summary_t summary{ };
			copy_text( summary.m_plugins, "Not a demo the client can read" );
			demos::fill_missing_lines( summary );

			return text_is( summary.m_plugins, "Not a demo the client can read" ) &&
			       text_is( summary.m_client, display::missing_text ) &&
			       text_is( summary.m_settings, display::missing_text ) &&
			       text_is( summary.m_files, display::missing_text ) &&
			       text_is( summary.m_timer, display::missing_text );
		}

		// -- what the screen and the controls over a demo keep to themselves --

		std::vector< demos::demo_row_t > demos::DemosScreen::* g_rows{ };
		std::size_t demos::DemosScreen::* g_row_count{ };
		std::int32_t demos::DemosScreen::* g_selected{ };
		std::vector< std::string > demos::DemosScreen::* g_maps{ };
		boards::DemoWatch demos::DemosScreen::* g_watch{ };
		char ( boards::PlaybackControls::*g_title )[ 256 ]{ };
	}

	template struct private_member_t< g_rows, &demos::DemosScreen::m_rows >;
	template struct private_member_t< g_row_count, &demos::DemosScreen::m_row_count >;
	template struct private_member_t< g_selected, &demos::DemosScreen::m_selected >;
	template struct private_member_t< g_maps, &demos::DemosScreen::m_maps >;
	template struct private_member_t< g_watch, &demos::DemosScreen::m_watch >;
	template struct private_member_t< g_title, &boards::PlaybackControls::m_next_title >;

	namespace {
		// the screen over a store with four demos (newest first: intro2 PB, intro4, intro3 whose file is gone, intro2) and
		// files for three of them.
		struct rig_t : recording_rig_t {
			const std::string m_demos_folder{ ( m_root / "demos" ).u8string( ) };
			const demo_t      m_stored[ 4 ]{
                make_demo( "sp_a1_intro2", 601, now - 3000, false ), make_demo( "sp_a1_intro3", 446, now - 2000, true ),
                make_demo( "sp_a1_intro4", -1, now - 1000, false ), make_demo( "sp_a1_intro2", 565, now, true ) };

			FakeDisplay         m_display{ m_client.client( ) };
			FakeGame&           m_game{ m_client.game( ) };
			game_state_t&       m_state{ m_game.m_state };
			Ui&                 m_ui{ m_client.ui( ) };
			demos::DemosScreen& m_screen{ m_client.get< demos::DemosScreen >( ) };
			std::size_t         m_others{ };  // what else hears of frames

			rig_t( ) : recording_rig_t{ "demos_screen" } {
			}

			bool start( ) {
				if( !m_store.open( m_user.c_str( ) ) )
					return false;

				// a file for every demo but the intro3 one.
				for( const demo_t& demo : m_stored )
					add( demo, std::strcmp( demo.m_map, "sp_a1_intro3" ) != 0 );

				reopen_store( );

				const bool started = set_keep( 0 ) && m_client.start< demos::EngineDemoRecorder, demos::Demos,
				                                                      menu::MenuScreen, demos::DemosScreen >( );
				m_others           = m_events.listener_count( event_t::frame );

				return started;
			}

			// a demo in the index, and its file.
			void add( const demo_t& demo, bool with_file ) {
				m_store.record_demo( demo );

				if( !with_file )
					return;

				const fs::path  path = file( demo );
				std::error_code error;
				fs::create_directories( path.parent_path( ), error );
				write_file( path.u8string( ), std::string( 4096, 'd' ) );
			}

			fs::path file( const demo_t& demo ) const {
				return fs::u8path( m_demos_folder + "/" + demo.m_file );
			}

			bool file_exists( const demo_t& demo ) const {
				std::error_code error;
				return fs::exists( file( demo ), error );
			}

			void frame( ) {
				m_events.dispatch( frame_event_t{ 0, 0.0f, &m_state } );
			}

			// -- what came of it --

			// the demo the game was asked to play, of those since the last look; "" for none.
			std::string played( ) {
				std::string names;

				for( const std::string& path : std::exchange( m_game.m_played, { } ) )
					names += fs::u8path( path ).filename( ).u8string( );

				return names;
			}

			// what the playback controls call it.
			const char* title( ) const {
				return m_client.get< boards::PlaybackControls >( ).*g_title;
			}

			// the screen's own.
			std::size_t listeners( ) const {
				return m_events.listener_count( event_t::frame ) - m_others;
			}

			const std::vector< demos::demo_row_t >& rows( ) const {
				return m_screen.*g_rows;
			}

			std::size_t row_count( ) const {
				return m_screen.*g_row_count;
			}

			std::int32_t selected( ) const {
				return m_screen.*g_selected;
			}

			const std::vector< std::string >& maps( ) const {
				return m_screen.*g_maps;
			}

			// a demo it played hasn't ended yet.
			bool waiting( ) const {
				return ( m_screen.*g_watch ).waiting( );
			}

			bool descending( ) const {
				return shown( demos::DemosScreen::screen_id, "descending" ) == "1";
			}

			std::string subtitle( ) const {
				return shown( demos::DemosScreen::screen_id, "subtitle" );
			}
		};

		// another program has these files open until it goes, and nobody can delete them: Windows keeps an open file, and
		// Linux one in a folder that nobody may change.
		class HeldFiles {
		public:
			~HeldFiles( ) {
				set_folders( fs::perm_options::add );
			}

			explicit HeldFiles( std::vector< fs::path > files ) : m_files{ std::move( files ) } {
				for( const fs::path& file : m_files )
					m_open.emplace_back( file, std::ios::binary );

				set_folders( fs::perm_options::remove );
			}

			HeldFiles( const HeldFiles& )            = delete;
			HeldFiles& operator=( const HeldFiles& ) = delete;

		private:
			void set_folders( fs::perm_options change ) const {
				std::error_code error;

				for( const fs::path& file : m_files )
					fs::permissions( file.parent_path( ), fs::perms::owner_write, change, error );
			}

			std::vector< fs::path >      m_files;
			std::vector< std::ifstream > m_open;
		};

		// adds demos older than the rig's, without their files.
		void add_older( rig_t& rig, std::size_t count ) {
			for( std::size_t age = 1; age <= count; ++age ) {
				const auto recorded_at = now - 5000 - static_cast< std::int64_t >( age );
				rig.add( make_demo( "sp_a1_intro4", 690, recorded_at, false ), false );
			}
		}

		// the list matches the index newest first, the filters work, and a
		// missing file shows as missing; no frame reaches it while closed.
		bool test_screen_list( ) {
			rig_t rig;

			if( !rig.start( ) || rig.listeners( ) != 0 )
				return false;

			// opened, it lists all four and listens to frames.
			demos::DemosScreen& screen = rig.m_screen;
			const bool          opened = screen.open( ) && rig.m_ui.showing( demos::DemosScreen::screen_id ) &&
			                    rig.listeners( ) == 1 && rig.row_count( ) == 4 && rig.selected( ) == 0;

			// newest first, each row as it shows.
			const bool newest = opened &&
			                    text_is( screen.demo( rig.rows( )[ 0 ].m_index ).m_file, rig.m_stored[ 3 ].m_file ) &&
			                    text_is( screen.demo( rig.rows( )[ 3 ].m_index ).m_file, rig.m_stored[ 0 ].m_file ) &&
			                    rig.rows( )[ 0 ].m_pb && text_is( rig.rows( )[ 1 ].m_time, "Reset" ) &&
			                    rig.rows( )[ 2 ].m_missing && text_is( rig.rows( )[ 2 ].m_size, "Missing" ) &&
			                    !rig.rows( )[ 0 ].m_missing && text_is( rig.rows( )[ 0 ].m_size, "4 KB" );

			// the maps in game order; Right steps through them, Left back to all.
			const bool maps = rig.maps( ).size( ) == 3 && rig.maps( )[ 0 ] == "sp_a1_intro2" &&
			                  rig.maps( )[ 2 ] == "sp_a1_intro4";
			screen.key( ui_key::right );
			const bool intro2 = rig.row_count( ) == 2 && rig.selected( ) == 0;
			screen.key( ui_key::right );
			const bool intro3 = rig.row_count( ) == 1 && rig.rows( )[ 0 ].m_missing;
			screen.key( ui_key::left );
			screen.key( ui_key::left );
			const bool every = rig.row_count( ) == 4;

			// PBs only; Down moves within the rows; a missing file doesn't play.
			screen.key( ui_key::p );
			const bool pbs = rig.row_count( ) == 2 && rig.rows( )[ 0 ].m_pb && rig.rows( )[ 1 ].m_pb;
			screen.key( ui_key::down );
			const bool missing = rig.rows( )[ 1 ].m_index == rig.selected( ) && !screen.play( ) &&
			                     rig.played( ).empty( );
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

			return opened && newest && maps && intro2 && intro3 && every && pbs && missing && closed && map_closed;
		}

		// a workshop map's demos are rows like any other, under its file's name, and the filter lists its maps by it.
		bool test_screen_workshop( ) {
			rig_t        rig;
			const demo_t zebra = make_demo( "workshop/1/zebra", 690, now - 5000, false );
			const demo_t apple = make_demo( "workshop/2/apple", 565, now - 6000, true );

			if( !rig.start( ) )
				return false;

			rig.add( zebra, true );
			rig.add( apple, true );
			rig.reopen_store( );

			demos::DemosScreen& screen = rig.m_screen;
			screen.open( );
			const std::vector< std::string >& maps = rig.maps( );

			const bool listed = maps.size( ) == 5 && maps[ 3 ] == apple.m_map && maps[ 4 ] == zebra.m_map;

			// the last map's only row, and Play on it.
			screen.select_map( 4 );
			const bool row = rig.row_count( ) == 1 && text_is( rig.rows( )[ 0 ].m_map, "zebra" ) &&
			                 !rig.rows( )[ 0 ].m_missing;
			const bool played = screen.play( ) && rig.played( ) == zebra.m_file &&
			                    text_is( rig.title( ), "zebra \xC2\xB7 11.50" );

			if( !( listed && row && played ) )
				std::printf( "  listed=%d row=%d played=%d %s\n", listed, row, played, rig.title( ) );

			return listed && row && played;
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
			const std::string newest = rig.m_stored[ 3 ].m_file;

			const bool played = screen.play( ) && rig.played( ) == newest && !screen.showing( ) &&
			                    rig.waiting( ) && rig.listeners( ) == 1;

			// it loads, plays, and the game goes back to its menu.
			rig.m_state.m_loading = true;
			rig.frame( );
			rig.m_state.m_loading = false;
			copy_text( rig.m_state.m_map, "sp_a1_intro2" );
			rig.m_state.m_demo_playback = true;

			for( int frame = 0; frame < demos::DemosScreen::start_frames * 2; ++frame )
				rig.frame( );

			// hidden while the demo plays.
			const bool during           = !screen.showing( ) && rig.waiting( );
			rig.m_state.m_demo_playback = false;
			rig.m_state.m_map[ 0 ]      = '\0';
			rig.frame( );

			// a frame after the main menu reopened.
			const bool after_menu = !screen.showing( ) && rig.waiting( );
			rig.frame( );
			const bool back = after_menu && screen.showing( ) && !rig.waiting( ) && rig.listeners( ) == 1 &&
			                  rig.selected( ) == 0;

			// a demo that never starts: back after start_frames at the menu.
			screen.play( );

			for( int frame = 0; frame < demos::DemosScreen::start_frames; ++frame )
				rig.frame( );

			const bool still = !screen.showing( ) && rig.waiting( );
			rig.frame( );
			const bool given_up = screen.showing( ) && !rig.waiting( );

			// the console's play picks the demo by file, open or not. what was played before is told already.
			screen.close( );
			rig.played( );
			const bool console = screen.play_file( rig.m_stored[ 0 ].m_file ) &&
			                     rig.played( ) == rig.m_stored[ 0 ].m_file && !screen.play_file( "nope.dem" );

			rig.m_client.stop( );
			const bool removed = rig.m_events.listener_count( event_t::frame ) == 0;

			return played && during && back && still && given_up && console && removed;
		}

		// the title a demo of the index plays under.
		std::string played_title( rig_t& rig, const demo_t& demo ) {
			return rig.m_screen.play_file( demo.m_file ) ? rig.title( ) : "";
		}

		// what the playback controls call a demo: a run's says that its time is the whole run's, and a long name isn't
		// cut.
		bool test_screen_titles( ) {
			rig_t rig;

			if( !rig.start( ) )
				return false;

			// demos of three runs, one of them on a workshop map.
			const std::string name     = std::string( 60, 'm' );
			const std::string workshop = "workshop/1234567890/" + name;
			const demo_t      run      = make_run_demo( 1, "sp_a1_intro2", 27492, now - 7000, false );
			const demo_t      pb_run   = make_run_demo( 1, workshop.c_str( ), 27492, now - 8000, true );
			const demo_t      reset    = make_run_demo( 1, "sp_a1_intro2", -1, now - 9000, false );

			for( const demo_t& demo : { run, pb_run, reset } )
				rig.add( demo, true );

			rig.reopen_store( );

			// a chamber's: a PB, another time and a reset.
			const bool chamber =
			    played_title( rig, rig.m_stored[ 3 ] ) == "Portal Carousel \xC2\xB7 9.41 \xC2\xB7 personal best" &&
			    played_title( rig, rig.m_stored[ 0 ] ) == "Portal Carousel \xC2\xB7 10.01" &&
			    played_title( rig, rig.m_stored[ 2 ] ) == "Smooth Jazz \xC2\xB7 Reset";

			// the runs'.
			const std::string of_run = " \xC2\xB7 in a full game run of 7:38.20";
			const bool        runs   = played_title( rig, run ) == "Portal Carousel" + of_run &&
			                  played_title( rig, pb_run ) == name + of_run + " \xC2\xB7 personal best" &&
			                  played_title( rig, reset ) == "Portal Carousel \xC2\xB7 in a full game run that was reset";

			if( !( chamber && runs ) )
				std::printf( "  chamber=%d runs=%d last=%s\n", chamber, runs, rig.title( ) );

			return chamber && runs;
		}

		// the console's play takes any demo of the index, also one past the list or behind a search.
		bool test_screen_play_file( ) {
			rig_t rig;

			if( !rig.start( ) )
				return false;

			// a full list, and two demos older than it, one without its file.
			add_older( rig, demos::max_listed - 4 );
			const demo_t oldest = make_demo( "sp_a1_intro4", 600, now - 9000, false );
			const demo_t lost   = make_demo( "sp_a1_intro4", 590, now - 9100, false );
			rig.add( oldest, true );
			rig.add( lost, false );
			rig.reopen_store( );

			// one that isn't listed leaves the list as it is.
			demos::DemosScreen& screen = rig.m_screen;
			screen.open( );
			screen.set_pbs_only( true );
			const bool unlisted = screen.play_file( oldest.m_file ) &&
			                      rig.played( ) == oldest.m_file &&
			                      rig.row_count( ) == 2 && !screen.showing( );

			// a listed one is selected, though a search was hiding it.
			screen.search( "nothing here" );
			const bool hidden = screen.play_file( rig.m_stored[ 0 ].m_file ) &&
			                    rig.played( ) == rig.m_stored[ 0 ].m_file &&
			                    text_is( screen.demo( rig.selected( ) ).m_file, rig.m_stored[ 0 ].m_file ) &&
			                    rig.row_count( ) == demos::max_listed;

			// without its file there is nothing to play.
			const bool missing = !screen.play_file( lost.m_file ) && rig.played( ).empty( );

			// nor for a file the index doesn't have, and an open list shows what the index has by now.
			screen.open( );
			rig.m_store.forget_demo( rig.m_stored[ 3 ].m_file );
			rig.reopen_store( );
			const bool unknown = !screen.play_file( rig.m_stored[ 3 ].m_file ) && rig.played( ).empty( ) &&
			                     text_is( rig.rows( )[ 0 ].m_time, "Reset" );

			if( !( unlisted && hidden && missing && unknown ) )
				std::printf( "  unlisted=%d hidden=%d missing=%d unknown=%d\n", unlisted, hidden, missing, unknown );

			return unlisted && hidden && missing && unknown;
		}

		// Watch PB demo doesn't take a PB whose file the player deleted.
		bool test_pb_without_file( ) {
			const TempFolder temp{ "demos_pb_file" };

			// nothing goes online.
			write_file( temp.file( "settings.ini" ),
			            "version = 3\ntriggers_base_updates = 0\nviewsnaps_base_updates = 0\n" );

			Client client;

			if( !client.startup( { temp.path( ), false } ) )
				return false;

			// the PB and its demo are in the store, which answers once they are written.
			const demo_t pb = make_demo( "sp_a1_intro2", 565, now, true );
			attempt_t    attempt{ };
			copy_text( attempt.m_map, pb.m_map );
			copy_text( attempt.m_category, "cm" );
			attempt.m_result = attempt_result_t::finished;
			attempt.m_ticks  = pb.m_ticks;
			client.store( ).record_attempt( attempt, nullptr, 0 );
			client.store( ).record_demo( pb );
			flush( client.store( ) );

			// without its file, and with it.
			const demos::Demos& demos = client.get< demos::Demos >( );

			demo_t     found{ };
			const bool gone = !demos.local_pb( pb.m_map, found );
			write_file( demos.folder( ) + "/" + pb.m_file, "demo" );
			const bool there = demos.local_pb( pb.m_map, found ) && text_is( found.m_file, pb.m_file );
			client.shutdown( );

			if( !( gone && there ) )
				std::printf( "  gone=%d there=%d\n", gone, there );

			return gone && there;
		}

		// are the two newest demos' files gone and their rows forgotten, the older ones still there?
		bool deleted_pb_and_next( rig_t& rig ) {
			// the store as read back from disk.
			rig.reopen_store( );
			demo_t            left[ 8 ]{ };
			const std::size_t count = rig.m_store.demos( nullptr, left, 8 );

			// the files on disk.
			const std::string folder = rig.m_demos_folder + "/";
			std::error_code   error;
			const bool        files = !fs::exists( fs::u8path( folder + rig.m_stored[ 3 ].m_file ), error ) &&
			                   !fs::exists( fs::u8path( folder + rig.m_stored[ 2 ].m_file ), error ) &&
			                   fs::exists( fs::u8path( folder + rig.m_stored[ 0 ].m_file ), error );

			return files && count == 2 && text_is( left[ 0 ].m_file, rig.m_stored[ 1 ].m_file ) &&
			       text_is( left[ 1 ].m_file, rig.m_stored[ 0 ].m_file );
		}

		// Delete asks first, and a PB asks twice; it removes the file and the
		// index row (through Demos), and the next demo is selected.
		bool test_screen_delete( ) {
			rig_t rig;

			if( !rig.start( ) )
				return false;

			demos::DemosScreen& screen = rig.m_screen;
			screen.open( );

			// the newest is a PB: Delete, Delete again, then Escape cancels.
			const demo_t& newest = rig.m_stored[ 3 ];
			screen.key( ui_key::del );
			const bool asked = screen.confirm( ) == demos::DemosScreen::confirm_t::ask && rig.file_exists( newest );
			screen.key( ui_key::del );
			const bool asked_pb = screen.confirm( ) == demos::DemosScreen::confirm_t::ask_pb && rig.file_exists( newest );
			screen.key( ui_key::escape );
			const bool cancelled = screen.confirm( ) == demos::DemosScreen::confirm_t::none && screen.showing( ) &&
			                       rig.row_count( ) == 4;

			// a PB takes three presses.
			screen.request_delete( );
			screen.request_delete( );
			screen.request_delete( );
			const bool pb_gone = !rig.file_exists( newest ) && rig.row_count( ) == 3 &&
			                     rig.selected( ) == 0 &&
			                     text_is( screen.demo( rig.selected( ) ).m_file, rig.m_stored[ 2 ].m_file );

			// a demo that isn't a PB takes two; selecting another one cancels.
			screen.request_delete( );
			screen.select( 1 );
			const bool reselected = screen.confirm( ) == demos::DemosScreen::confirm_t::none;
			screen.select( 0 );
			screen.request_delete( );
			screen.request_delete( );
			const bool gone = rig.row_count( ) == 2 && !rig.file_exists( rig.m_stored[ 2 ] ) &&
			                  rig.subtitle( ) == "2 demos, 1 personal best";

			// the files are gone and the store forgot both rows.
			const bool forgotten = deleted_pb_and_next( rig );

			return asked && asked_pb && cancelled && pb_gone && reselected && gone && forgotten;
		}

		// what moves the selection while Delete asks closes the question: the next Delete asks about the other demo.
		bool test_screen_question( ) {
			rig_t rig;

			if( !rig.start( ) )
				return false;

			// the console plays another demo. its file is missing, so the screen stays.
			using confirm_t            = demos::DemosScreen::confirm_t;
			demos::DemosScreen& screen = rig.m_screen;
			screen.open( );
			screen.select( 1 );
			screen.request_delete( );
			const bool asked = screen.confirm( ) == confirm_t::ask;
			screen.play_file( rig.m_stored[ 1 ].m_file );
			const bool played = rig.selected( ) == 2 && screen.confirm( ) == confirm_t::none;

			// another demo was recorded meanwhile, so the list that is read again has a different one in that place.
			screen.open( );
			screen.select( 1 );
			screen.request_delete( );
			rig.add( make_demo( "sp_a1_intro4", 600, now + 10, false ), true );
			rig.reopen_store( );
			const bool unknown = !screen.play_file( "nope.dem" ) && screen.confirm( ) == confirm_t::none;

			// a new name hides the demo from the search, and the one below it is selected.
			screen.open( );
			screen.search( "sp_a1_intro2" );
			screen.request_delete( );
			const bool renamed = screen.rename( "mine" ) && rig.row_count( ) == 1 &&
			                     text_is( screen.demo( rig.selected( ) ).m_file, rig.m_stored[ 0 ].m_file ) &&
			                     screen.confirm( ) == confirm_t::none;
			screen.request_delete( );

			if( !( asked && played && unknown && renamed ) )
				std::printf( "  asked=%d played=%d unknown=%d renamed=%d\n", asked, played, unknown, renamed );

			// nothing was deleted or played by any of it.
			return asked && played && unknown && renamed && rig.file_exists( rig.m_stored[ 0 ] ) &&
			       rig.file_exists( rig.m_stored[ 2 ] ) && rig.played( ).empty( );
		}

		// adds a full game run over three maps to the rig, between its two newest demos.
		std::vector< demo_t > add_run( rig_t& rig, bool pb ) {
			std::vector< demo_t > run{ make_run_demo( 1, "sp_a1_intro1", 78300, now - 600, pb ),
			                           make_run_demo( 2, "sp_a1_intro2", 78300, now - 600, pb ),
			                           make_run_demo( 3, "sp_a1_intro1", 78300, now - 600, pb ) };

			for( const demo_t& demo : run )
				rig.add( demo, true );

			rig.reopen_store( );

			return run;
		}

		// is nothing of the run left, on disk and in the store, and everything else?
		bool deleted_run( rig_t& rig, const std::vector< demo_t >& run ) {
			// the run's folder, and another demo's file.
			const std::string folder = rig.m_demos_folder + "/";
			std::error_code   error;
			const bool        files = !fs::exists( fs::u8path( folder + folder_of( run[ 0 ].m_file ) ), error ) &&
			                   fs::exists( fs::u8path( folder + rig.m_stored[ 3 ].m_file ), error );

			// the rows, as read back from disk.
			rig.reopen_store( );
			const std::vector< demo_t > left = demos::stored_demos( rig.m_store );
			bool                        rows = left.size( ) == 4;

			for( const demo_t& demo : left )
				rows = rows && !demos::run_demo( demo.m_file );

			return files && rows;
		}

		// one confirmed Delete on a run's demo takes the whole run, and a PB run asks twice; the demo below it is
		// selected next.
		bool test_screen_delete_run( ) {
			rig_t rig;

			if( !rig.start( ) )
				return false;

			const std::vector< demo_t > run    = add_run( rig, true );
			demos::DemosScreen&         screen = rig.m_screen;
			screen.open( );
			const bool listed = rig.row_count( ) == 7 && rig.maps( ).size( ) == 4;

			// the run's second demo, in the middle of its three rows.
			screen.select( 2 );
			screen.request_delete( );
			const bool asked = screen.confirm( ) == demos::DemosScreen::confirm_t::ask;
			screen.request_delete( );
			const bool asked_pb = screen.confirm( ) == demos::DemosScreen::confirm_t::ask_pb && rig.file_exists( run[ 1 ] );
			screen.request_delete( );

			// all three rows are gone, and a map only the run had.
			const bool gone = rig.row_count( ) == 4 && rig.maps( ).size( ) == 3 &&
			                  text_is( screen.demo( rig.selected( ) ).m_file, rig.m_stored[ 2 ].m_file );

			return listed && asked && asked_pb && gone && deleted_run( rig, run );
		}

		// what a filter hides of the run goes too, and a map's filter with its last demo.
		bool test_screen_delete_filtered( ) {
			rig_t rig;

			if( !rig.start( ) )
				return false;

			const std::vector< demo_t > run    = add_run( rig, false );
			demos::DemosScreen&         screen = rig.m_screen;
			screen.open( );
			screen.select_map( 0 );
			const bool filtered = rig.row_count( ) == 2 && rig.maps( )[ 0 ] == "sp_a1_intro1";

			screen.request_delete( );
			screen.request_delete( );
			const bool every = rig.row_count( ) == 4 && rig.selected( ) == rig.rows( )[ 0 ].m_index;

			return filtered && every && deleted_run( rig, run );
		}

		// the list keeps what a failed delete left, to try again.
		bool test_screen_delete_fails( ) {
			rig_t rig;

			if( !rig.start( ) )
				return false;

			const std::vector< demo_t > run    = add_run( rig, false );
			demos::DemosScreen&         screen = rig.m_screen;
			screen.open( );

			// of the run, the newest one's file is gone already, so that one goes all the same.
			fs::remove( rig.file( run[ 2 ] ) );
			auto held = std::make_unique< HeldFiles >(
			    std::vector< fs::path >{ rig.file( rig.m_stored[ 2 ] ), rig.file( run[ 0 ] ), rig.file( run[ 1 ] ) } );

			// a chamber's demo stays, and stays selected.
			screen.select( 4 );
			screen.request_delete( );
			screen.request_delete( );
			const bool stays = rig.row_count( ) == 7 && rig.selected( ) == 4 &&
			                   screen.confirm( ) == demos::DemosScreen::confirm_t::none;

			// of the run, two of three stay.
			screen.select( 1 );
			screen.request_delete( );
			screen.request_delete( );
			const bool part = rig.row_count( ) == 6 &&
			                  text_is( screen.demo( rig.selected( ) ).m_file, run[ 1 ].m_file );

			// the next try takes them.
			held.reset( );
			screen.request_delete( );
			screen.request_delete( );

			return stays && part && rig.row_count( ) == 4 && deleted_run( rig, run );
		}

		// the subtitle counts a run as one personal best, and says when the index has more demos than it lists.
		bool test_screen_subtitle( ) {
			rig_t rig;

			if( !rig.start( ) )
				return false;

			demos::DemosScreen& screen = rig.m_screen;
			add_run( rig, true );
			screen.open( );
			const bool runs = rig.subtitle( ) == "7 demos, 3 personal bests";

			// as many as it lists.
			add_older( rig, demos::max_listed - 7 );
			rig.reopen_store( );
			screen.close( );
			screen.open( );
			const bool full = rig.row_count( ) == demos::max_listed &&
			                  rig.subtitle( ) == "512 demos, 3 personal bests";

			// and one that is older than all of them.
			rig.add( make_demo( "sp_a1_intro4", 600, now - 9000, true ), false );
			rig.reopen_store( );
			screen.close( );
			screen.open( );
			const bool more = rig.row_count( ) == demos::max_listed &&
			                  rig.subtitle( ) == "The newest 512 demos, 3 personal bests";

			return runs && full && more;
		}

		// older demos move up into the places a deleted run leaves in a full list, and the selection still goes to the
		// demo below, wherever they come in.
		bool test_screen_delete_full( ) {
			rig_t rig;

			if( !rig.start( ) )
				return false;

			demos::DemosScreen& screen = rig.m_screen;
			add_run( rig, true );

			// two more than it lists.
			add_older( rig, demos::max_listed + 2 - 7 );
			rig.reopen_store( );
			screen.open( );
			const bool full = rig.row_count( ) == demos::max_listed &&
			                  rig.subtitle( ) == "The newest 512 demos, 3 personal bests";

			// by time, the run's three come last before the reset. without them it lists all that are left.
			screen.sort_by( demos::sort_t::time );
			screen.select( 1 );
			screen.request_delete( );
			screen.request_delete( );
			screen.request_delete( );
			const bool all = rig.row_count( ) == demos::max_listed - 1 &&
			                 rig.subtitle( ) == "511 demos, 2 personal bests";

			return full && all && text_is( screen.demo( rig.selected( ) ).m_file, rig.m_stored[ 2 ].m_file );
		}

		// the start of each shown row's file name, in order.
		std::string shown_files( const rig_t& rig ) {
			std::string text;

			for( std::size_t row = 0; row < rig.row_count( ); ++row )
				text += std::string( rig.m_screen.demo( rig.rows( )[ row ].m_index ).m_file ).substr( 0, 12 ) + ",";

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
			const bool oldest_first = !rig.descending( );

			screen.select( rig.rows( )[ 0 ].m_index );
			screen.request_delete( );
			screen.request_delete( );
			const bool below = rig.row_count( ) == 3 && rig.selected( ) >= 0 &&
			                   text_is( screen.demo( rig.selected( ) ).m_file, rig.m_stored[ 1 ].m_file );

			// the newest is a PB, which takes a third press.
			screen.select( rig.rows( )[ 2 ].m_index );
			screen.request_delete( );
			screen.request_delete( );
			screen.request_delete( );
			const bool above = rig.row_count( ) == 2 && rig.selected( ) >= 0 &&
			                   text_is( screen.demo( rig.selected( ) ).m_file, rig.m_stored[ 2 ].m_file );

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
			const bool newest = screen.sort( ) == demos::sort_t::date && rig.descending( ) &&
			                    text_is( screen.demo( rig.rows( )[ 0 ].m_index ).m_file, rig.m_stored[ 3 ].m_file );

			// the next column (size) sorts largest first; Shift+S turns it around.
			screen.key( ui_key::s );
			const bool size = screen.sort( ) == demos::sort_t::size && rig.descending( ) &&
			                  rig.rows( )[ 3 ].m_missing;
			screen.key( ui_key::s, true );
			const bool smallest = screen.sort( ) == demos::sort_t::size && !rig.descending( ) &&
			                      rig.rows( )[ 0 ].m_missing;

			// on past the last column to the first: game order.
			screen.key( ui_key::s );
			const bool by_map = screen.sort( ) == demos::sort_t::map && !rig.descending( ) &&
			                    shown_files( rig ) == "sp_a1_intro2,sp_a1_intro2,sp_a1_intro3,sp_a1_intro4,";
			screen.sort_by( demos::sort_t::time );
			const bool by_time = !rig.descending( ) && text_is( rig.rows( )[ 0 ].m_time, "7.43" ) &&
			                     text_is( rig.rows( )[ 3 ].m_time, "Reset" );
			screen.sort_by( demos::sort_t::time );
			const bool slowest = rig.descending( ) && text_is( rig.rows( )[ 0 ].m_time, "10.01" ) &&
			                     text_is( rig.rows( )[ 3 ].m_time, "Reset" );

			// the selection stays on its row through a sort; Home and End go to the first and the last row.
			screen.key( ui_key::end );
			screen.sort_by( demos::sort_t::date );
			const bool kept = rig.selected( ) == rig.rows( )[ 3 ].m_index;
			screen.key( ui_key::home );
			const bool home = rig.selected( ) == rig.rows( )[ 0 ].m_index;

			// a search keeps the matches; one that matches none empties the list.
			screen.search( "CAROUSEL" );
			const bool found = rig.row_count( ) == 2 && rig.selected( ) == rig.rows( )[ 0 ].m_index;
			screen.search( "nothing here" );
			const bool empty = rig.row_count( ) == 0 && rig.selected( ) == -1;
			screen.search( "" );
			const bool all = rig.row_count( ) == 4;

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
			const std::string old_file = rig.m_stored[ 3 ].m_file;
			const std::string folder   = rig.m_demos_folder + "/";
			std::error_code   error;

			const bool renamed = screen.rename( "  my pb .dem" ) &&
			                     text_is( screen.demo( rig.selected( ) ).m_file, "my pb.dem" ) &&
			                     fs::exists( fs::u8path( folder + "my pb.dem" ), error ) &&
			                     !fs::exists( fs::u8path( folder + old_file ), error ) && rig.rows( )[ 0 ].m_pb &&
			                     rig.row_count( ) == 4;

			// the same name, an empty one (Escape) and a bad one change nothing.
			const bool same = !screen.rename( "my pb" ) && !screen.rename( "" ) && !screen.rename( "a/b" ) &&
			                  !screen.rename( ".x" ) && fs::exists( fs::u8path( folder + "my pb.dem" ), error );

			// another demo's name is taken, in the folder or only in the list.
			screen.key( ui_key::down );
			const std::string other = screen.demo( rig.selected( ) ).m_file;
			const bool        taken = !screen.rename( "MY PB" ) &&
			                   text_is( screen.demo( rig.selected( ) ).m_file, other.c_str( ) );
			const std::string gone =
			    std::string( rig.m_stored[ 1 ].m_file ).substr( 0, std::strlen( rig.m_stored[ 1 ].m_file ) - 4 );
			const bool listed = !screen.rename( gone.c_str( ) ) && fs::exists( fs::u8path( folder + other ), error );

			// a demo whose file is gone can't be renamed.
			screen.select( 2 );
			const bool missing = rig.selected( ) == 2 && !screen.rename( "back" );

			// the store holds the new name once its writes landed.
			rig.reopen_store( );
			demo_t            stored[ 8 ]{ };
			const std::size_t count = rig.m_store.demos( nullptr, stored, 8 );
			const bool        index = count == 4 && text_is( stored[ 0 ].m_file, "my pb.dem" ) && stored[ 0 ].m_pb &&
			                   stored[ 0 ].m_ticks == rig.m_stored[ 3 ].m_ticks;

			return renamed && same && taken && listed && missing && index;
		}

		// a name is also taken by a demo that the list has no room for and whose file is missing.
		bool test_screen_rename_unlisted( ) {
			rig_t rig;

			if( !rig.start( ) )
				return false;

			demo_t unlisted = make_demo( "sp_a1_intro4", 600, now - 9000, false );
			copy_text( unlisted.m_file, "taken.dem" );
			add_older( rig, demos::max_listed - 4 );
			rig.add( unlisted, false );
			rig.reopen_store( );

			demos::DemosScreen& screen = rig.m_screen;

			return screen.open( ) && !screen.rename( "Taken" ) &&
			       text_is( screen.demo( rig.selected( ) ).m_file, rig.m_stored[ 3 ].m_file );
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

			return pb_asked && asked && rig.row_count( ) == 4;
		}

		constexpr test_t tests[]{
		    { "demos screen formats", test_formats },
		    { "demos screen last part", test_last_part },
		    { "demos screen rows", test_rows },
		    { "demos screen workshop names", test_workshop_names },
		    { "demos screen sort", test_sort },
		    { "demos screen sort workshop maps", test_sort_workshop },
		    { "demos screen run rows", test_run_rows },
		    { "demos screen names", test_names },
		    { "demos screen sort and search", test_screen_sort_search },
		    { "demos screen rename", test_screen_rename },
		    { "demos screen rename while it is read", test_screen_rename_while_read },
		    { "demos screen rename to an unlisted demo's name", test_screen_rename_unlisted },
		    { "demos screen list", test_screen_list },
		    { "demos screen workshop maps", test_screen_workshop },
		    { "demos screen play", test_screen_play },
		    { "demos screen titles", test_screen_titles },
		    { "demos screen play by file name", test_screen_play_file },
		    { "demos PB without its file", test_pb_without_file },
		    { "demos screen delete", test_screen_delete },
		    { "demos screen delete with a held key", test_screen_delete_held },
		    { "demos screen question about another demo", test_screen_question },
		    { "demos screen delete in another order", test_screen_delete_sorted },
		    { "demos screen delete a run", test_screen_delete_run },
		    { "demos screen delete a filtered run", test_screen_delete_filtered },
		    { "demos screen delete that fails", test_screen_delete_fails },
		    { "demos screen subtitle", test_screen_subtitle },
		    { "demos screen delete from a full list", test_screen_delete_full },
		};
	}

	const add_tests_t add{ tests };
}
