#include "fullgame_screen/fullgame_board.h"
#include "speedrun/speedrun_board.h"
#include "test_demo_files.h"
#include "test_support.h"
#include "tests.h"

#include <cstring>
#include <filesystem>
#include <string>
#include <utility>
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

		// a map file with only an entity lump (and no brush models), as
		// demos::read_map_io reads one, at <root>/portal2/maps/<map>.bsp.
		bool write_map( const std::string& root, const char* map, const std::string& entities ) {
			std::vector< std::uint32_t > header( 2 + 64 * 4, 0 );
			header[ 0 ] = 0x50534256u;  // "VBSP"
			header[ 1 ] = 21;
			header[ 2 ] = static_cast< std::uint32_t >( header.size( ) * 4 );
			header[ 3 ] = static_cast< std::uint32_t >( entities.size( ) );
			std::string                 bytes( reinterpret_cast< const char* >( header.data( ) ), header.size( ) * 4 );
			const std::filesystem::path folder = std::filesystem::u8path( root ) / "portal2" / "maps";
			std::error_code             error;
			std::filesystem::create_directories( folder, error );
			return write_file( ( folder / ( std::string{ map } + ".bsp" ) ).u8string( ), bytes + entities );
		}

		// #1478: a watched run ends where the live timer's end rule fires,
		// judged from its demos: coop's outro movie as the demo's command
		// shows it, a chapter's map end at its map's demo's end; the start
		// time is a new game's, or the category's fixed one.
		bool test_watch_bounds( ) {
			const TempFolder root{ "watch_bounds" };
			const bool       mapped =
			    write_map( root.path( ), "mp_coop_paint_longjump_intro",
			               "{ \"classname\" \"worldspawn\" }\n{ \"classname\" \"logic_playmovie\" \"targetname\" \"vault-movie_outro\" \"MovieFilename\" \"coop_outro\" }\n" );

			const auto demo = [ & ]( const char* name, const char* map, const char* command, std::int32_t at ) {
				std::vector< std::uint8_t > bytes = demo_bytes( map, 600 );
				for( std::int32_t tick = 0; tick <= 600; tick += 100 )
					add_packet( bytes, 2, tick, { static_cast< float >( tick ), 0.0f, 0.0f }, 4 );
				if( command ) {
					add_frame( bytes, 4, at );
					add_int( bytes, static_cast< std::int32_t >( std::strlen( command ) + 1 ) );
					bytes.insert( bytes.end( ), command, command + std::strlen( command ) + 1 );
				}
				add_frame( bytes, 7, 600 );
				const std::string path = root.file( name );
				return write_file( path, std::string( bytes.begin( ), bytes.end( ) ) ) ? path : std::string{ };
			};
			const std::vector< std::string > coop{ demo( "a.dem", "mp_coop_start", nullptr, 0 ),
			                                       demo( "b.dem", "mp_coop_paint_longjump_intro", "playvideo_exitcommand_nointerrupt coop_outro end_movie other_movie", 200 ),
			                                       demo( "c.dem", "mp_coop_paint_longjump_intro", "playvideo_exitcommand_nointerrupt coop_outro end_movie vault-movie_outro", 450 ) };
			const watch_bounds_t             outro  = watch_bounds( *find_category( "coop_amc", false ), coop, root.path( ) );
			const watch_bounds_t             no_map = watch_bounds( *find_category( "coop_amc", false ), coop, "" );

			// chapter 6 from Long Fall's time, to the end of its last map's demo.
			const std::vector< std::string > fall{ demo( "d.dem", "sp_a3_01", nullptr, 0 ), demo( "e.dem", "sp_a3_transition01", nullptr, 0 ) };
			const watch_bounds_t             chapter = watch_bounds( *find_category( "sp_ch6", false ), fall, root.path( ) );

			const bool ok = mapped && outro.m_start_ticks == 0 && outro.m_end_demo == 2 && outro.m_end_tick == 450 && no_map.m_end_demo == -1 &&
			                chapter.m_start_ticks == long_fall_ticks && chapter.m_end_demo == 1 && chapter.m_end_tick == 600;
			if( !ok )
				std::printf( "  outro %d/%d (no map %d), chapter from %d to %d/%d\n", static_cast< int >( outro.m_end_demo ), static_cast< int >( outro.m_end_tick ),
				             static_cast< int >( no_map.m_end_demo ), static_cast< int >( chapter.m_start_ticks ), static_cast< int >( chapter.m_end_demo ),
				             static_cast< int >( chapter.m_end_tick ) );
			return ok;
		}

		// #1478: a run whose last demo has its timer's count (SAR's 0x0a)
		// is timed by it, demo by demo, and ends on the board's time. a
		// Vault save start, as the SP WR (z0g5dney): the first demo plays
		// 1404 ticks, its sign-on on the save's clock (19390), and counts
		// 20041: the save's 18980 from its start input on.
		bool test_watch_timer_count( ) {
			const TempFolder root{ "watch_count" };
			const auto       demo = [ & ]( const char* name, const char* map, std::int32_t header_ticks, std::int32_t last, bool counted ) {
                std::vector< std::uint8_t > bytes = demo_bytes( map, header_ticks );
                add_packet( bytes, 1, last == 1404 ? 19390 : 0, { }, 4 );
                const std::int32_t signon = static_cast< std::int32_t >( bytes.size( ) - demos::header_size );
                std::memcpy( bytes.data( ) + 1068, &signon, sizeof( signon ) );
                for( std::int32_t tick = 0; tick < last; tick += 100 )
                    add_packet( bytes, 2, tick, { }, 4 );
                add_packet( bytes, 2, last, { }, 4 );
                if( counted ) {
                    std::vector< std::uint8_t > body( 8, 0 );
                    body.push_back( 0x0a );
                    add_int( body, 2 );
                    for( const auto& [ split, ticks ] : { std::pair{ "sp_a1_intro1", 20041 }, std::pair{ "sp_a1_intro2", 2268 } } ) {
                        for( int copy = 0; copy < 2; ++copy ) {
                            body.insert( body.end( ), split, split + std::strlen( split ) + 1 );
                            add_int( body, copy == 0 ? 1 : ticks );
                        }
                    }
                    add_int( body, 1 );
                    add_int( body, 0 );
                    add_frame( bytes, 8, last );
                    add_int( bytes, 0 );
                    add_int( bytes, static_cast< std::int32_t >( body.size( ) ) );
                    bytes.insert( bytes.end( ), body.begin( ), body.end( ) );
                }
                add_frame( bytes, 7, header_ticks );
                const std::string path = root.file( name );
                return write_file( path, std::string( bytes.begin( ), bytes.end( ) ) ) ? path : std::string{ };
			};
			const std::vector< std::string > run{ demo( "a.dem", "sp_a1_intro1", -19458, 1404, false ), demo( "b.dem", "sp_a1_intro2", 2268, 2268, true ) };
			const category_t&                sp      = *find_category( "sp", false );
			const watch_bounds_t             board   = watch_bounds( sp, run, "", 22308 );
			const watch_bounds_t             counted = watch_bounds( sp, run, "" );
			const watch_bounds_t             none    = watch_bounds( sp, { run[ 0 ] }, "" );

			// the watched total: the last demo's time before it and its end.
			const auto total = []( const watch_bounds_t& bounds ) {
				return bounds.m_times.empty( ) ? no_time : bounds.m_times.back( ).m_before + bounds.m_end_tick;
			};
			const bool ok = board.m_times.size( ) == 2 && board.m_times[ 0 ].m_before == 0 && board.m_times[ 0 ].m_skip == 1404 - 20041 &&
			                board.m_times[ 0 ].m_ticks == 20041 && board.m_times[ 1 ].m_before == 20041 && board.m_times[ 1 ].m_skip == 0 && board.m_start_ticks == 0 &&
			                board.m_end_demo == 1 && total( board ) == 22308 && total( counted ) == 22309 && none.m_times.size( ) == 1 && none.m_times[ 0 ].m_ticks == 1404 && none.m_start_ticks == 0;
			if( !ok )
				std::printf( "  %zu times, skip %d, totals %d / %d, %zu without a count\n", board.m_times.size( ), board.m_times.empty( ) ? 0 : static_cast< int >( board.m_times[ 0 ].m_skip ),
				             static_cast< int >( total( board ) ), static_cast< int >( total( counted ) ), none.m_times.size( ) );
			return ok;
		}

		const test_t tests[]{
		    { "fullgame board coop rows", test_coop_rows },
		    { "fullgame board sp rows", test_sp_rows },
		    { "fullgame board links and limits", test_links_and_limits },
		    { "fullgame board watch paths", test_watch_paths },
		    { "fullgame board watch bounds", test_watch_bounds },
		    { "fullgame board watch timer count", test_watch_timer_count },
		};
	}

	test_table_t fullgame_board_tests( ) noexcept {
		return make_table( tests );
	}
}
