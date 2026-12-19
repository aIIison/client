#include "fullgame_screen/fullgame_board.h"
#include "speedrun/speedrun_board.h"
#include "test_support.h"
#include "tests.h"

#include <cstring>
#include <string>
#include <vector>

// the Full game screen's Board tab rows (#1426), from the recorded
// speedrun.com answers tests/test_speedrun.cpp reads.
namespace p2sr::tests {
	namespace {
		using namespace fullgame;

		std::vector< speedrun::run_t > board( const char* name ) {
			const std::string              body = read_text( fixture_path( ( std::string{ "fixtures/speedrun/" } + name ).c_str( ) ) );
			std::vector< speedrun::run_t > runs;
			speedrun::parse_board( body.data( ), body.size( ), runs );
			return runs;
		}

		bool same( const char* text, const char* expected ) {
			return std::strcmp( text, expected ) == 0;
		}

		// a coop board: both runners apart and together, the time in the
		// timer's format, the date, and the demos linked on Drive.
		bool test_coop_rows( ) {
			const std::vector< speedrun::run_t > runs = board( "board_coop_amc.json" );
			std::vector< board_row_t >           rows( max_board_rows );
			if( runs.size( ) != 5 || build_board_rows( runs, rows.data( ), rows.size( ) ) != 5 )
				return false;

			const board_row_t& first = rows[ 0 ];
			if( first.m_run != 0 || !same( first.m_rank, "#1" ) || !first.m_coop || !same( first.m_runners[ 0 ], "Led_Astray" ) || !same( first.m_runners[ 1 ], "Rattlery" ) )
				return false;
			if( !same( first.m_name, "Led_Astray & Rattlery" ) || !same( first.m_time, "25:00.15" ) || !same( first.m_date, "2026-12-17" ) || !first.m_has_video )
				return false;
			if( first.m_demos != static_cast< std::int32_t >( demo_links_t::downloadable ) || first.m_demos_note[ 0 ] )
				return false;

			// a Drive folder counts too; a run linking none says so, without a date.
			const board_row_t& folder = rows[ 1 ];
			const board_row_t& none   = rows[ 4 ];
			return folder.m_demos == static_cast< std::int32_t >( demo_links_t::downloadable ) && same( rows[ 3 ].m_rank, "#52" ) && same( none.m_rank, "#303" ) &&
			       none.m_demos == static_cast< std::int32_t >( demo_links_t::none ) && same( none.m_demos_note, "No demos linked" ) && none.m_date[ 0 ] == '\0' &&
			       same( none.m_time, "38:15.00" );
		}

		// a single player board: one runner, an hour's time.
		bool test_sp_rows( ) {
			const std::vector< speedrun::run_t > runs = board( "board_sp.json" );
			std::vector< board_row_t >           rows( max_board_rows );
			if( build_board_rows( runs, rows.data( ), rows.size( ) ) != 3 )
				return false;

			const board_row_t& first = rows[ 0 ];
			return !first.m_coop && first.m_runners[ 1 ][ 0 ] == '\0' && same( first.m_name, first.m_runners[ 0 ] ) && same( first.m_time, "54:53.23" ) &&
			       rows[ 2 ].m_demos == static_cast< std::int32_t >( demo_links_t::downloadable );
		}

		// demos on a host the client doesn't fetch from, a video alone, an
		// hour and more, and a capacity smaller than the board.
		bool test_links_and_limits( ) {
			speedrun::run_t run;
			run.m_place   = 7;
			run.m_time_ms = 3723450;
			run.m_runners.push_back( { "solo", "", "", true } );
			run.m_comment = "demos at https://example.com/run.zip and https://youtu.be/abc";
			char note[ 96 ];
			if( demo_links( run, note, sizeof( note ) ) != demo_links_t::link_only || !same( note, "Demos on a site the client can't fetch" ) )
				return false;

			run.m_comment = "https://www.youtube.com/watch?v=abc";
			if( demo_links( run, note, sizeof( note ) ) != demo_links_t::none )
				return false;

			const board_row_t row = board_row( run, 3 );
			if( row.m_run != 3 || !same( row.m_time, "1:02:03.45" ) || !same( row.m_name, "solo" ) || row.m_has_video )
				return false;

			const std::vector< speedrun::run_t > runs = board( "board_coop_amc.json" );
			board_row_t                          two[ 2 ];
			char                                 head[ 64 ];
			format_board_head( 100, head, sizeof( head ) );
			const bool hundred = same( head, "100 runs from speedrun.com" );
			format_board_head( 0, head, sizeof( head ) );
			return build_board_rows( runs, two, 2 ) == 2 && same( two[ 1 ].m_rank, "#2" ) && hundred && same( head, "No runs on this board yet" );
		}

		// a coop run with both runners' demos plays one robot's view; the
		// other's demo fills a level the first robot has none of.
		bool test_watch_paths( ) {
			const auto demo = []( const char* path, const char* map, robot_t robot ) {
				run_demos::demo_t made;
				made.m_path  = path;
				made.m_map   = map;
				made.m_robot = robot;
				return made;
			};
			const std::vector< run_demos::demo_t > both{
			    demo( "a", "mp_coop_start", robot_t::blue ),
			    demo( "b", "mp_coop_start", robot_t::orange ),
			    demo( "c", "mp_coop_doors", robot_t::blue ),
			    demo( "d", "mp_coop_doors", robot_t::orange ),
			    demo( "e", "mp_coop_race_2", robot_t::orange ),
			};
			const std::vector< std::string > blue = watch_paths( both );
			if( blue != std::vector< std::string >{ "a", "c", "e" } )
				return false;

			const std::vector< run_demos::demo_t > unknown{ demo( "x", "mp_coop_start", robot_t::none ), demo( "y", "mp_coop_doors", robot_t::none ) };
			return watch_paths( unknown ).size( ) == 2 && watch_paths( { } ).empty( );
		}

		const test_t tests[]{
		    { "fullgame board coop rows", test_coop_rows },
		    { "fullgame board sp rows", test_sp_rows },
		    { "fullgame board links and limits", test_links_and_limits },
		    { "fullgame board watch paths", test_watch_paths },
		};
	}

	test_table_t fullgame_board_tests( ) noexcept {
		return make_table( tests );
	}
}
