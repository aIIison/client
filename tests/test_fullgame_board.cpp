#include "fullgame/fullgame_board.h"
#include "fullgame/speedrun_board.h"
#include "test_demo_files.h"
#include "test_support.h"
#include "text.h"
#include "tests.h"

#include <algorithm>
#include <cstring>
#include <filesystem>
#include <string>
#include <utility>
#include <vector>

// the Full game screen's Board tab rows, from the recorded
// speedrun.com answers tests/test_speedrun.cpp reads.
namespace p2sr::tests {
	namespace {
		using fullgame::board_page_margin;
		using fullgame::board_pages_t;
		using fullgame::board_row;
		using fullgame::board_row_t;
		using fullgame::board_window_rows;
		using fullgame::category_t;
		using fullgame::demo_links;
		using fullgame::demo_links_t;
		using fullgame::fill_board_window;
		using fullgame::find_category;
		using fullgame::format_board_head;
		using fullgame::long_fall_ticks;
		using fullgame::next_page;
		using fullgame::retry_page;
		using fullgame::take_page;
		using fullgame::watch_bounds;
		using fullgame::watch_bounds_t;
		using fullgame::watch_paths;

		std::vector< speedrun::run_t > board( const char* name ) {
			const std::string body =
			    read_text( fixture_path( ( std::string{ "fixtures/speedrun/" } + name ).c_str( ) ) );
			std::vector< speedrun::run_t > runs;
			speedrun::parse_board( body.data( ), body.size( ), runs );

			return runs;
		}

		// a slot that holds no run yet.
		board_row_t unbound( ) {
			board_row_t row{ };
			row.m_run = -1;

			return row;
		}

		bool same( const char* text, const char* expected ) {
			return std::strcmp( text, expected ) == 0;
		}

		// a coop board: both runners apart and together, the time in the
		// timer's format, the date, and the demos linked on Drive.
		bool test_coop_rows( ) {
			const std::vector< speedrun::run_t > runs = board( "board_coop_amc.json" );
			std::vector< board_row_t >           rows( board_window_rows, unbound( ) );

			if( runs.size( ) != 5 || fill_board_window( runs, 0, "", rows.data( ), rows.size( ) ) != 5 )
				return false;

			// the record: rank, both runners, time, date and demos.
			const board_row_t& first = rows[ 0 ];
			if( first.m_run != 0 || !same( first.m_rank, "#1" ) || !first.m_coop ||
			    !same( first.m_runners[ 0 ], "Led_Astray" ) || !same( first.m_runners[ 1 ], "Rattlery" ) )
				return false;

			if( !same( first.m_name, "Led_Astray & Rattlery" ) || !same( first.m_time, "25:00.15" ) ||
			    !same( first.m_date, "2026-12-17" ) || !first.m_has_video )
				return false;

			if( first.m_demos != static_cast< std::int32_t >( demo_links_t::downloadable ) || first.m_demos_note[ 0 ] )
				return false;

			// a Drive folder counts too; a run linking none says so, without a date.
			const board_row_t& folder = rows[ 1 ];
			const board_row_t& none   = rows[ 4 ];

			return folder.m_demos == static_cast< std::int32_t >( demo_links_t::downloadable ) &&
			       same( rows[ 3 ].m_rank, "#52" ) && same( none.m_rank, "#303" ) &&
			       none.m_demos == static_cast< std::int32_t >( demo_links_t::none ) &&
			       same( none.m_demos_note, "No demos linked" ) && none.m_date[ 0 ] == '\0' &&
			       same( none.m_time, "38:15.00" );
		}

		// a single player board: one runner, an hour's time.
		bool test_sp_rows( ) {
			const std::vector< speedrun::run_t > runs = board( "board_sp.json" );
			std::vector< board_row_t >           rows( board_window_rows, unbound( ) );

			if( fill_board_window( runs, 0, "", rows.data( ), rows.size( ) ) != 3 )
				return false;

			// one runner, so the name is theirs.
			const board_row_t& first = rows[ 0 ];
			return !first.m_coop && first.m_runners[ 1 ][ 0 ] == '\0' && same( first.m_name, first.m_runners[ 0 ] ) &&
			       same( first.m_time, "54:53.23" ) &&
			       rows[ 2 ].m_demos == static_cast< std::int32_t >( demo_links_t::downloadable );
		}

		// demos on a host the client doesn't fetch from, a video alone, an
		// hour and more, and a capacity smaller than the board.
		bool test_links_and_limits( ) {
			// a run with demos on a site of its own.
			speedrun::run_t run;
			run.m_place   = 7;
			run.m_time_ms = 3723450;
			run.m_runners.push_back( { "solo", "", "", true } );
			run.m_comment = "demos at https://example.com/run.zip and https://youtu.be/abc";
			char note[ 96 ];

			if( demo_links( run, note, sizeof( note ) ) != demo_links_t::link_only ||
			    !same( note, "Demos on a site the client can't fetch" ) )
				return false;

			// a video alone is no demo link.
			run.m_comment = "https://www.youtube.com/watch?v=abc";
			if( demo_links( run, note, sizeof( note ) ) != demo_links_t::none )
				return false;

			// over an hour, in the slot asked for.
			const board_row_t row = board_row( run, 3 );
			if( row.m_run != 3 || !same( row.m_time, "1:02:03.45" ) || !same( row.m_name, "solo" ) || row.m_has_video )
				return false;

			// the head line with runs and without.
			char head[ 64 ];
			format_board_head( 100, head, sizeof( head ) );
			const bool hundred = same( head, "100 runs from speedrun.com" );
			format_board_head( 0, head, sizeof( head ) );

			return hundred && same( head, "No runs on this board yet" );
		}

		// the player's own runs are marked, in any case of letters; a name changed while the board is held moves
		// the mark, and a guest's name or an empty one marks nothing.
		bool test_own_runs( ) {
			const std::vector< speedrun::run_t > runs = board( "board_coop_amc.json" );
			std::vector< board_row_t >           rows( board_window_rows, unbound( ) );

			fill_board_window( runs, 0, "rattlery", rows.data( ), rows.size( ) );
			if( !rows[ 0 ].m_you || rows[ 1 ].m_you )
				return false;

			fill_board_window( runs, 0, "", rows.data( ), rows.size( ) );
			if( rows[ 0 ].m_you )
				return false;

			speedrun::run_t guest{ };
			guest.m_runners.push_back( { "someone", "", "", true } );

			return !fullgame::player_ran( guest, "someone" );
		}

		// a window smaller than the board binds each run in its slot; a
		// slot whose run stays isn't formatted again as the window slides,
		// and a window past the end is kept within the board.
		bool test_board_window( ) {
			const std::vector< speedrun::run_t > runs = board( "board_coop_amc.json" );
			board_row_t                          two[ 2 ]{ unbound( ), unbound( ) };

			// two slots from the top.
			if( fill_board_window( runs, 0, "", two, 2 ) != 2 || two[ 0 ].m_run != 0 || !same( two[ 1 ].m_rank, "#2" ) )
				return false;

			// slide by one: the slot whose run stays keeps its text.
			copy_text( two[ 1 ].m_name, "kept" );

			if( fill_board_window( runs, 1, "", two, 2 ) != 2 || two[ 0 ].m_run != 2 || two[ 1 ].m_run != 1 ||
			    !same( two[ 1 ].m_name, "kept" ) )
				return false;

			// past the end, and an empty board.
			return fill_board_window( runs, 9, "", two, 2 ) == 2 && two[ 1 ].m_run == 3 && two[ 0 ].m_run == 4 &&
			       fill_board_window( { }, 0, "", two, 2 ) == 0;
		}

		// runs at these places, as speedrun.com lists a board's top.
		std::vector< speedrun::run_t > placed( std::int32_t from, std::int32_t to ) {
			std::vector< speedrun::run_t > runs;

			for( std::int32_t place = from; place <= to; ++place ) {
				runs.emplace_back( );
				runs.back( ).m_id    = "run" + std::to_string( place );
				runs.back( ).m_place = place;
			}

			return runs;
		}

		// a page that fails is asked again only on Retry, and then appends its runs.
		bool failed_page_is_retried( board_pages_t& pages, std::vector< speedrun::run_t >& held ) {
			std::vector< speedrun::run_t > answer;

			// it fails: no page until Retry, which asks the same one.
			if( take_page( pages, nullptr, held ) != 0 || !pages.m_failed || held.size( ) != 101 ||
			    next_page( pages, held.size( ), 101 ) != 0 )
				return false;

			if( retry_page( pages ) != 200 || pages.m_failed || retry_page( pages ) != 0 )
				return false;

			pages.m_asking = true;

			// the board to 200 appends the runs past the tie, in place.
			answer = placed( 1, 100 );
			answer.push_back( answer.back( ) );
			const std::vector< speedrun::run_t > deeper = placed( 102, 200 );
			answer.insert( answer.end( ), deeper.begin( ), deeper.end( ) );

			if( take_page( pages, &answer, held ) != 99 || held.size( ) != 200 || held[ 100 ].m_id != "tied" ||
			    held[ 101 ].m_place != 102 || pages.m_ended )
				return false;

			return true;
		}

		// a short page ends the board, and so does a full one that adds nothing.
		bool board_end_stops_asking( board_pages_t& pages, std::vector< speedrun::run_t >& held ) {
			std::vector< speedrun::run_t > answer;

			// a page shorter than its top ends the board: nothing more is asked.
			pages.m_asking = true;
			answer         = placed( 1, 250 );
			if( take_page( pages, &answer, held ) != 50 || !pages.m_ended ||
			    next_page( pages, held.size( ), 250 ) != 0 )
				return false;

			// a full page that adds nothing ends it too.
			board_pages_t                  same_pages{ 100, true, false, false };
			std::vector< speedrun::run_t > same_held = placed( 1, 100 );

			answer = placed( 1, 200 );
			for( speedrun::run_t& run : answer )
				run.m_place = std::min( run.m_place, 100 );

			return take_page( same_pages, &answer, same_held ) == 0 && same_pages.m_ended;
		}

		// the page cursor: the first page, the next only near the end and
		// only once, a page that fails and its retry, then the end.
		bool test_board_pages( ) {
			board_pages_t                  pages{ };
			std::vector< speedrun::run_t > held;

			if( next_page( pages, 0, 0 ) != speedrun::board_top )
				return false;

			pages.m_asking = true;

			if( next_page( pages, 0, 0 ) != 0 || retry_page( pages ) != 0 )
				return false;

			// the first page, with a tie at its last place.
			std::vector< speedrun::run_t > answer = placed( 1, 100 );
			answer.push_back( answer.back( ) );
			answer.back( ).m_id = "tied";

			if( take_page( pages, &answer, held ) != 101 || pages.m_top != 100 || pages.m_ended || pages.m_asking )
				return false;

			// far from the end: nothing; near it: the next page, asked once.
			if( next_page( pages, held.size( ), 20 ) != 0 ||
			    next_page( pages, held.size( ), 101 - board_page_margin ) != 200 )
				return false;

			pages.m_asking = true;

			if( next_page( pages, held.size( ), 101 ) != 0 )
				return false;

			if( !failed_page_is_retried( pages, held ) )
				return false;

			return board_end_stops_asking( pages, held );
		}

		run_demos::demo_t demo_of( const char* path, const char* map, robot_t robot ) {
			run_demos::demo_t made;
			made.m_path  = path;
			made.m_map   = map;
			made.m_robot = robot;

			return made;
		}

		// a coop run with both runners' demos plays one robot's view; the
		// other's demo fills a level the first robot has none of.
		bool test_watch_paths( ) {
			// both robots on two maps, one robot alone on the third.
			const std::vector< run_demos::demo_t > both{
			    demo_of( "a", "mp_coop_start", robot_t::blue ),
			    demo_of( "b", "mp_coop_start", robot_t::orange ),
			    demo_of( "c", "mp_coop_doors", robot_t::blue ),
			    demo_of( "d", "mp_coop_doors", robot_t::orange ),
			    demo_of( "e", "mp_coop_race_2", robot_t::orange ),
			};

			// blue's view, with orange's demo filling the gap.
			const std::vector< std::string > blue = watch_paths( both );
			if( blue != std::vector< std::string >{ "a", "c", "e" } )
				return false;

			// demos of unknown robots are all kept.
			const std::vector< run_demos::demo_t > unknown{ demo_of( "x", "mp_coop_start", robot_t::none ),
			                                                demo_of( "y", "mp_coop_doors", robot_t::none ) };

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

		// a demo of map, 600 ticks long, that runs command at tick at; its path, empty when not written.
		std::string bounds_demo( const TempFolder& root, const char* name, const char* map, const char* command,
		                         std::int32_t at ) {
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
		}

		// a watched run ends where the live timer's end rule fires, judged from its demos: coop's outro movie as the
		// demo's command shows it, a chapter's map end at its map's demo's end; the start time is a new game's, or the
		// category's fixed one.
		bool test_watch_bounds( ) {
			// a map whose outro movie ends the run.
			const TempFolder root{ "watch_bounds" };
			const bool       mapped =
			    write_map( root.path( ), "mp_coop_paint_longjump_intro",
			               "{ \"classname\" \"worldspawn\" }\n{ \"classname\" \"logic_playmovie\" \"targetname\" "
			               "\"vault-movie_outro\" \"MovieFilename\" \"coop_outro\" }\n" );

			// three coop demos; only the last one's command ends the vault's outro movie.
			const std::vector< std::string > coop{
			    bounds_demo( root, "a.dem", "mp_coop_start", nullptr, 0 ),
			    bounds_demo( root, "b.dem", "mp_coop_paint_longjump_intro",
			                 "playvideo_exitcommand_nointerrupt coop_outro end_movie other_movie", 200 ),
			    bounds_demo( root, "c.dem", "mp_coop_paint_longjump_intro",
			                 "playvideo_exitcommand_nointerrupt coop_outro end_movie vault-movie_outro", 450 ) };

			// coop's end, with the map file and without.
			const watch_bounds_t outro  = watch_bounds( *find_category( "coop_amc", false ), coop, root.path( ) );
			const watch_bounds_t no_map = watch_bounds( *find_category( "coop_amc", false ), coop, "" );

			// chapter 6 from Long Fall's time, to the end of its last map's demo.
			const std::vector< std::string > fall{ bounds_demo( root, "d.dem", "sp_a3_01", nullptr, 0 ),
			                                       bounds_demo( root, "e.dem", "sp_a3_transition01", nullptr, 0 ) };
			const watch_bounds_t             chapter = watch_bounds( *find_category( "sp_ch6", false ), fall, root.path( ) );

			// the start times and where each run ends.
			const bool ok = mapped && outro.m_start_ticks == 0 && outro.m_end_demo == 2 && outro.m_end_tick == 450 &&
			                no_map.m_end_demo == -1 && chapter.m_start_ticks == long_fall_ticks &&
			                chapter.m_end_demo == 1 && chapter.m_end_tick == 600;
			if( !ok )
				std::printf( "  outro %d/%d (no map %d), chapter from %d to %d/%d\n",
				             static_cast< int >( outro.m_end_demo ), static_cast< int >( outro.m_end_tick ),
				             static_cast< int >( no_map.m_end_demo ), static_cast< int >( chapter.m_start_ticks ),
				             static_cast< int >( chapter.m_end_demo ), static_cast< int >( chapter.m_end_tick ) );

			return ok;
		}

		// SAR's custom data (0x0a) holding the timer's counts for two maps, at tick.
		void add_timer_count( std::vector< std::uint8_t >& bytes, std::int32_t tick ) {
			std::vector< std::uint8_t > body( 8, 0 );
			body.push_back( 0x0a );
			add_int( body, 2 );

			for( const auto& [ split, ticks ] :
			     { std::pair{ "sp_a1_intro1", 20041 }, std::pair{ "sp_a1_intro2", 2268 } } ) {
				for( int copy = 0; copy < 2; ++copy ) {
					body.insert( body.end( ), split, split + std::strlen( split ) + 1 );
					add_int( body, copy == 0 ? 1 : ticks );
				}
			}

			add_int( body, 1 );
			add_int( body, 0 );
			add_frame( bytes, 8, tick );
			add_int( bytes, 0 );
			add_int( bytes, static_cast< std::int32_t >( body.size( ) ) );
			bytes.insert( bytes.end( ), body.begin( ), body.end( ) );
		}

		// a demo whose packets run to tick last, with the timer's count if counted.
		std::string count_demo( const TempFolder& root, const char* name, const char* map, std::int32_t header_ticks,
		                        std::int32_t last, bool counted ) {
			std::vector< std::uint8_t > bytes = demo_bytes( map, header_ticks );
			add_packet( bytes, 1, last == 1404 ? 19390 : 0, { }, 4 );
			const std::int32_t signon = static_cast< std::int32_t >( bytes.size( ) - demos::header_size );
			std::memcpy( bytes.data( ) + 1068, &signon, sizeof( signon ) );

			for( std::int32_t tick = 0; tick < last; tick += 100 )
				add_packet( bytes, 2, tick, { }, 4 );

			add_packet( bytes, 2, last, { }, 4 );

			if( counted )
				add_timer_count( bytes, last );

			add_frame( bytes, 7, header_ticks );
			const std::string path = root.file( name );

			return write_file( path, std::string( bytes.begin( ), bytes.end( ) ) ) ? path : std::string{ };
		}

		// the watched total: the last demo's time before it and its end.
		std::int32_t watched_total( const watch_bounds_t& bounds ) {
			return bounds.m_times.empty( ) ? no_time : bounds.m_times.back( ).m_before + bounds.m_end_tick;
		}

		// a run whose last demo has its timer's count (SAR's 0x0a) is timed by it, demo by demo, and ends on the
		// board's time. a Vault save start, as the SP WR (z0g5dney): the first demo plays 1404 ticks, its sign-on on
		// the save's clock (19390), and counts 20041: the save's 18980 from its start input on.
		bool test_watch_timer_count( ) {
			const TempFolder root{ "watch_count" };
			// the save's demo, then one carrying the count.
			const std::vector< std::string > run{ count_demo( root, "a.dem", "sp_a1_intro1", -19458, 1404, false ),
			                                      count_demo( root, "b.dem", "sp_a1_intro2", 2268, 2268, true ) };

			// time it against the board's time, without one, and without a count.
			const category_t&    sp      = *find_category( "sp", false );
			const watch_bounds_t board   = watch_bounds( sp, run, "", 22308 );
			const watch_bounds_t counted = watch_bounds( sp, run, "" );
			const watch_bounds_t none    = watch_bounds( sp, { run[ 0 ] }, "" );

			// the count places each demo on the run's clock.
			const bool ok = board.m_times.size( ) == 2 && board.m_times[ 0 ].m_before == 0 &&
			                board.m_times[ 0 ].m_skip == 1404 - 20041 && board.m_times[ 0 ].m_ticks == 20041 &&
			                board.m_times[ 1 ].m_before == 20041 && board.m_times[ 1 ].m_skip == 0 &&
			                board.m_start_ticks == 0 && board.m_end_demo == 1 && watched_total( board ) == 22308 &&
			                watched_total( counted ) == 22309 && none.m_times.size( ) == 1 &&
			                none.m_times[ 0 ].m_ticks == 1404 && none.m_start_ticks == 0;
			if( !ok )
				std::printf( "  %zu times, skip %d, totals %d / %d, %zu without a count\n", board.m_times.size( ),
				             board.m_times.empty( ) ? 0 : static_cast< int >( board.m_times[ 0 ].m_skip ),
				             static_cast< int >( watched_total( board ) ),
				             static_cast< int >( watched_total( counted ) ), none.m_times.size( ) );

			return ok;
		}

		const test_t tests[]{
		    { "fullgame board coop rows", test_coop_rows },
		    { "fullgame board sp rows", test_sp_rows },
		    { "fullgame board links and limits", test_links_and_limits },
		    { "fullgame board own runs", test_own_runs },
		    { "fullgame board window", test_board_window },
		    { "fullgame board pages", test_board_pages },
		    { "fullgame board watch paths", test_watch_paths },
		    { "fullgame board watch bounds", test_watch_bounds },
		    { "fullgame board watch timer count", test_watch_timer_count },
		};
	}

	test_table_t fullgame_board_tests( ) noexcept {
		return make_table( tests );
	}
}
