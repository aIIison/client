#include "config.h"
#include "events.h"
#include "fullgame/fullgame.h"
#include "fullgame_screen/fullgame_screen.h"
#include "livesplit_import/livesplit_file.h"
#include "livesplit_import/livesplit_import.h"
#include "livesplit_import/livesplit_match.h"
#include "settings/settings_layout.h"
#include "store.h"
#include "test_support.h"
#include "tests.h"
#include "text.h"

#include <cstdio>
#include <cstring>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

// the LiveSplit import (#1244) over made-up splits files (tests/fixtures/livesplit).
namespace p2sr::tests {
	namespace {
		using namespace livesplit_import;

		bool read_fixture( const char* name, lss_run_t& run ) {
			std::string problem;
			const bool  read = read_lss( fixture_path( ( std::string{ "fixtures/livesplit/" } + name ).c_str( ) ), run, problem );
			if( !read )
				std::printf( "    %s: %s\n", name, problem.c_str( ) );
			return read;
		}

		bool split_is( const split_t& split, const char* name, std::int32_t ticks ) {
			return std::strcmp( split.m_name, name ) == 0 && split.m_ticks == ticks;
		}

		// the plan the review starts with: the guessed category and its route.
		struct guessed_t {
			const fullgame::category_t* m_category{ };
			bool                        m_chapters{ };
			route_t                     m_route;
			std::vector< std::int32_t > m_match;
			import_plan_t               m_plan;
		};

		bool guess( const lss_run_t& run, guessed_t& out ) {
			out.m_category = guess_category( run, out.m_chapters );
			if( !out.m_category )
				return false;

			char key[ max_store_category ];
			fullgame::store_category( *out.m_category, key, sizeof( key ) );
			category_route( *out.m_category, out.m_chapters, out.m_route );
			match_segments( run, out.m_route, out.m_match );
			build_import( run, *out.m_category, key, out.m_route, out.m_match, out.m_plan );
			return true;
		}

		void store_plan( Store& store, const import_plan_t& plan ) {
			store.import_splits( plan.m_import, plan.m_pb_splits.data( ), plan.m_pb_splits.size( ), plan.m_golds.data( ), plan.m_golds.size( ), plan.m_history.data( ),
			                     plan.m_history.size( ) );
		}

		// the store's writes land on its worker; reopening waits for them.
		bool flush( Store& store, const char* folder ) {
			store.close( );
			return store.open( folder );
		}

		bool test_times( ) {
			std::int32_t ticks{ };
			std::int64_t when{ };
			const bool   times = parse_time( "00:02:30.0000000", ticks ) && ticks == 9000 && parse_time( "1:00:00.0166667", ticks ) && ticks == 216001 &&
			                   parse_time( "-00:00:01.5000000", ticks ) && ticks == -90 && parse_time( "1.00:00:00", ticks ) && ticks == 5184000 && parse_time( "42.5", ticks ) &&
			                   ticks == 2550 && parse_time( "00:05:16.3333333", ticks ) && ticks == 18980 && !parse_time( "", ticks ) && !parse_time( "1:xx:00", ticks ) &&
			                   !parse_time( "1:2:3:4", ticks );
			const bool dates = parse_date( "01/03/2025 10:00:00", when ) && when == 1735898400 && !parse_date( "2025-01-03 10:00:00", when ) && !parse_date( "13/45/2025 10:00:00", when );
			return times && dates;
		}

		bool test_files( ) {
			lss_run_t   run;
			std::string problem;
			const bool  refused = !parse_lss( "<Run><GameName>x</GameName></Run>", run, problem ) && !parse_lss( "not xml", run, problem ) &&
			                     !parse_lss( "<Run><Segments></Segments>", run, problem );

			lss_run_t chapter;
			lss_run_t real;
			lss_run_t unknown;
			if( !read_fixture( "chapter1_maps.lss", chapter ) || !read_fixture( "single_player_chapters_real_time.lss", real ) ||
			    !read_fixture( "unknown_category.lss", unknown ) )
				return false;

			// Game Time when the file has it, Real Time when it doesn't.
			const bool game_time = chapter.m_game_time && chapter.m_category == "Chapter 1" && chapter.m_game == "Portal 2" && chapter.m_attempt_count == 7 &&
			                       chapter.m_segments.size( ) == 9 && chapter.m_segments[ 0 ].m_pb_ticks == 1000 && chapter.m_segments[ 8 ].m_pb_ticks == 9000 &&
			                       chapter.m_segments[ 2 ].m_gold_ticks == no_time && chapter.m_segments[ 3 ].m_gold_ticks == 900 && chapter.m_attempts.size( ) == 4 &&
			                       chapter.m_attempts[ 1 ].m_ticks == no_time && chapter.m_attempts[ 2 ].m_ticks == 9000 && chapter.m_attempts[ 2 ].m_ended_at == 1735898400 &&
			                       chapter.m_segments[ 8 ].m_name == "{Chapter 1}Incinerator";
			const bool real_time = !real.m_game_time && real.m_segments.size( ) == 9 && real.m_segments[ 8 ].m_pb_ticks == 90030 && real.m_segments[ 0 ].m_gold_ticks == 9005 &&
			                       real.m_offset_ticks == 18980;
			const bool entities = unknown.m_category == "Glitched Extension & More" && unknown.m_offset_ticks == -90;
			return refused && game_time && real_time && entities;
		}

		bool test_routes( ) {
			route_t route;
			category_route( *fullgame::find_category( "sp", false ), false, route );
			const bool sp = route.m_count == 62 && std::strcmp( route.m_splits[ 0 ].m_name, "Container Ride" ) == 0 && std::strcmp( route.m_splits[ 34 ].m_name, "Tube Ride" ) == 0 &&
			                std::strcmp( route.m_splits[ 36 ].m_name, "Long Fall" ) == 0 && std::strcmp( route.m_splits[ 61 ].m_name, "Finale 4" ) == 0;
			category_route( *fullgame::find_category( "sp", false ), true, route );
			const bool chapters = route.m_count == 9 && std::strcmp( route.m_splits[ 0 ].m_name, "The Courtesy Call" ) == 0 &&
			                      std::strcmp( route.m_splits[ 8 ].m_name, "The Part Where He Kills You" ) == 0;
			category_route( *fullgame::find_category( "coop_amc", false ), false, route );
			const bool coop = route.m_count == 1 + 5 + 6 + 8 + 8 + 9 + 8 && std::strcmp( route.m_splits[ 1 ].m_name, "Hub" ) == 0 &&
			                  std::strcmp( route.m_splits[ 8 ].m_name, "Hub (2)" ) == 0 && std::strcmp( route.m_splits[ route.m_count - 1 ].m_name, "Vault Entrance" ) == 0;
			category_route( *fullgame::find_category( "coop_amc", false ), true, route );
			const bool coop_chapters = route.m_count == 6 && std::strcmp( route.m_splits[ 0 ].m_name, "Calibration Course" ) == 0 &&
			                           std::strcmp( route.m_splits[ 5 ].m_name, "Mobility Gels" ) == 0;
			category_route( *fullgame::find_category( "sp_ch6", false ), false, route );
			const bool chapter = route.m_count == 6 && std::strcmp( route.m_splits[ 0 ].m_name, "Underground" ) == 0 && std::strcmp( route.m_splits[ 5 ].m_name, "PotatOS" ) == 0;

			route_split_t split{ "The Cold Boot", "sp_a2_laser_intro", 2 };
			route_split_t map{ "Laser vs Turret", "sp_a2_laser_vs_turret", 3 };
			route_split_t hub{ "Hub (3)", "mp_coop_lobby_3", 0 };
			const bool    names = name_matches( "Chapter 2", split ) && name_matches( "Ch. 2 - The Cold Boot", split ) && name_matches( "the cold boot", split ) &&
			                   !name_matches( "Chapter 3", split ) && !name_matches( "Chapter 21", split ) && name_matches( "-Laser vs. Turret", map ) &&
			                   name_matches( "laser_vs_turret", map ) && name_matches( "Hub", hub ) && name_matches( "Lobby", hub ) && !name_matches( "Hub 3 Electric", hub );
			// subsplit marks: shown and matched without them, the section over its first segment.
			lss_run_t marked;
			for( const char* name : { "-Portal Carousel", "-Portal Gun", "{Chapter 1}Incinerator", "-Laser Intro", "-Laser Stairs", "{The Cold Boot}Dual Lasers", "Coffee break" } )
				marked.m_segments.push_back( { name, no_time, no_time } );
			std::string_view section;
			const bool       marks = segment_name( "-Portal Gun" ) == "Portal Gun" && segment_name( "{Chapter 1}Incinerator", &section ) == "Incinerator" &&
			                   section == "Chapter 1" && segment_name( "{}x" ) == "x" && segment_name( "{Open" ) == "{Open" && segment_name( "--" ).empty( ) &&
			                   section_opened( marked, 0 ) == "Chapter 1" && section_opened( marked, 1 ).empty( ) && section_opened( marked, 2 ).empty( ) &&
			                   section_opened( marked, 3 ) == "The Cold Boot" && section_opened( marked, 4 ).empty( ) && section_opened( marked, 6 ).empty( ) &&
			                   name_matches( "{Chapter 1}Incinerator", route_split_t{ "Incinerator", "sp_a2_intro", 1 } );
			return sp && chapters && coop && coop_chapters && chapter && names && marks;
		}

		// the matches, ticks, golds, PB, history and attempt counts of each fixture.
		bool test_matching( ) {
			lss_run_t chapter, real, course, unknown;
			if( !read_fixture( "chapter1_maps.lss", chapter ) || !read_fixture( "single_player_chapters_real_time.lss", real ) || !read_fixture( "course2_unnamed.lss", course ) ||
			    !read_fixture( "unknown_category.lss", unknown ) )
				return false;

			// per map, by name, abbreviations and subsplit marks included.
			guessed_t  maps;
			const bool by_name = guess( chapter, maps ) && maps.m_category == fullgame::find_category( "sp_ch1", false ) && !maps.m_chapters &&
			                     maps.m_match == std::vector< std::int32_t >{ 0, 1, 2, 3, 4, 5, 6, 7, 8 };
			const import_plan_t& plan    = maps.m_plan;
			const bool           planned = std::strcmp( plan.m_import.m_category, "fullgame:sp_ch1" ) == 0 && std::strcmp( plan.m_import.m_map, "sp_a1_intro1" ) == 0 &&
			                     std::strcmp( plan.m_import.m_source, "livesplit" ) == 0 && plan.m_import.m_pb_ticks == 9000 && plan.m_import.m_attempts == 7 &&
			                     plan.m_import.m_finished == 3 && plan.m_pb_splits.size( ) == 9 && split_is( plan.m_pb_splits[ 0 ], "Container Ride", 1000 ) &&
			                     split_is( plan.m_pb_splits[ 8 ], "Incinerator", 9000 ) && plan.m_golds.size( ) == 8 && split_is( plan.m_golds[ 2 ], "Smooth Jazz", 900 ) &&
			                     plan.m_history.size( ) == 2 && plan.m_history[ 0 ].m_ticks == 9000 && plan.m_history[ 0 ].m_previous_ticks == 9500 &&
			                     plan.m_history[ 0 ].m_set_at == 1735898400 && plan.m_history[ 1 ].m_ticks == 9500 && plan.m_history[ 1 ].m_previous_ticks == no_time;

			// per chapter, in Real Time; a Vault save start differs from a new game's.
			guessed_t  chapters;
			const bool by_chapter = guess( real, chapters ) && chapters.m_category == fullgame::find_category( "sp", false ) && chapters.m_chapters &&
			                        chapters.m_match.size( ) == 9 && chapters.m_match[ 8 ] == 8 && chapters.m_plan.m_import.m_pb_ticks == 90030 &&
			                        split_is( chapters.m_plan.m_pb_splits[ 1 ], "The Cold Boot", 20030 ) && chapters.m_plan.m_golds.size( ) == 9 &&
			                        chapters.m_plan.m_golds[ 0 ].m_ticks == 9005 && chapters.m_plan.m_history.size( ) == 1 &&
			                        chapters.m_plan.m_history[ 0 ].m_ticks == 90030 && chapters.m_plan.m_import.m_attempts == 3 && chapters.m_plan.m_import.m_finished == 0 &&
			                        offset_differs( real, 0 ) && !offset_differs( real, 18980 );

			// names that say nothing, as many as the route: by position.
			guessed_t  courses;
			const bool by_order = guess( course, courses ) && courses.m_category == fullgame::find_category( "coop_c2", false ) &&
			                      courses.m_match == std::vector< std::int32_t >{ 0, 1, 2, 3, 4, 5, 6, 7 } && split_is( courses.m_plan.m_pb_splits[ 7 ], "Industrial Fan", 16000 );

			// an unknown category guesses nothing; a skipped segment drops
			// the next one's gold but not its PB split.
			bool       chapters_flag{ };
			const bool unknown_none = !guess_category( unknown, chapters_flag );
			maps.m_match[ 3 ]       = skipped;
			import_plan_t gap;
			build_import( chapter, *maps.m_category, "fullgame:sp_ch1", maps.m_route, maps.m_match, gap );
			const bool skips = gap.m_pb_splits.size( ) == 8 && split_is( gap.m_pb_splits[ 3 ], "Cube Momentum", 5000 ) && gap.m_golds.size( ) == 6;
			return by_name && planned && by_chapter && by_order && unknown_none && skips;
		}

		// a segment no split stands for ("Coffee break") folds into the next
		// matched split: its PB split is the file's (it includes the break),
		// and its gold is dropped, as the file has none for both together.
		bool test_skipped_folds( ) {
			lss_run_t run;
			run.m_attempt_count = 1;
			for( const lss_segment_t& segment : { lss_segment_t{ "Container Ride", 1000, 900 }, lss_segment_t{ "Coffee break", 1600, 550 },
			                                      lss_segment_t{ "Portal Carousel", 2500, 800 }, lss_segment_t{ "Portal Gun", 3400, 850 } } )
				run.m_segments.push_back( segment );
			const fullgame::category_t& category = *fullgame::find_category( "sp_ch1", false );
			route_t                     route;
			category_route( category, false, route );
			std::vector< std::int32_t > match;
			match_segments( run, route, match );
			import_plan_t plan;
			build_import( run, category, "fullgame:sp_ch1", route, match, plan );

			const bool matched = match == std::vector< std::int32_t >{ 0, skipped, 1, 2 };
			const bool folded  = plan.m_pb_splits.size( ) == 3 && split_is( plan.m_pb_splits[ 0 ], "Container Ride", 1000 ) &&
			                    split_is( plan.m_pb_splits[ 1 ], "Portal Carousel", 2500 ) && split_is( plan.m_pb_splits[ 2 ], "Portal Gun", 3400 ) &&
			                    plan.m_pb_splits[ 1 ].m_ticks - plan.m_pb_splits[ 0 ].m_ticks == 600 + 900;
			const bool golds = plan.m_golds.size( ) == 2 && split_is( plan.m_golds[ 0 ], "Container Ride", 900 ) && split_is( plan.m_golds[ 1 ], "Portal Gun", 850 );
			return matched && folded && golds;
		}

		// a slower imported PB or gold doesn't replace the player's own,
		// importing again replaces the import, and Undo removes exactly it.
		bool test_merge( ) {
			lss_run_t chapter;
			guessed_t maps;
			if( !read_fixture( "chapter1_maps.lss", chapter ) || !guess( chapter, maps ) )
				return false;

			TempFolder folder{ "livesplit_import" };
			Store      store;
			if( !store.open( folder.path( ) ) )
				return false;

			const char* const map      = "sp_a1_intro1";
			const char* const category = "fullgame:sp_ch1";
			// the player's own run: faster overall, a slower first segment.
			attempt_t attempt{ };
			copy_text( attempt.m_map, map );
			copy_text( attempt.m_category, category );
			attempt.m_result     = attempt_result_t::finished;
			attempt.m_ticks      = 8500;
			attempt.m_started_at = 1700000000;
			const split_t own[]{ { "Container Ride", 950 }, { "Portal Carousel", 1500 } };
			store.record_attempt( attempt, own, 2 );
			if( !flush( store, folder.path( ) ) )
				return false;

			store_plan( store, maps.m_plan );
			store_plan( store, maps.m_plan );
			if( !flush( store, folder.path( ) ) )
				return false;

			chamber_stats_t stats{ };
			split_t         golds[ max_store_splits ]{ };
			split_t         pb[ max_store_splits ]{ };
			pb_t            history[ max_store_history ]{ };
			store.chamber( map, category, stats );
			const std::size_t gold_count    = store.gold_splits( map, category, golds, max_store_splits );
			const std::size_t pb_count      = store.pb_splits( map, category, pb, max_store_splits );
			const std::size_t history_count = store.pb_history( map, category, history, max_store_history );
			// own PB 8500 stays; own gold 550 stays, the import's 900 for the first.
			const bool merged = stats.m_pb_ticks == 8500 && stats.m_local_pb_ticks == 8500 && stats.m_attempts == 1 + 7 && stats.m_finished == 1 + 3 && pb_count == 2 &&
			                    split_is( pb[ 1 ], "Portal Carousel", 1500 ) && gold_count == 8 && split_is( golds[ 0 ], "Container Ride", 900 ) &&
			                    split_is( golds[ 1 ], "Portal Carousel", 550 ) && history_count == 3 && !history[ 0 ].m_board;

			// undo: the player's own rows as they were.
			store.remove_splits_import( store_source, nullptr );
			if( !flush( store, folder.path( ) ) )
				return false;
			store.chamber( map, category, stats );
			const bool undone = stats.m_pb_ticks == 8500 && stats.m_attempts == 1 && stats.m_finished == 1 && store.gold_splits( map, category, golds, max_store_splits ) == 2 &&
			                    split_is( golds[ 0 ], "Container Ride", 950 ) && store.pb_history( map, category, history, max_store_history ) == 1;

			// without a faster run of the player's own the import's PB and its splits are the PB.
			store_plan( store, maps.m_plan );
			const char* const other = "fullgame:sp_ch1_bets";
			import_plan_t     moved = maps.m_plan;
			copy_text( moved.m_import.m_category, other );
			store_plan( store, moved );
			store.remove_splits_import( store_source, category );
			if( !flush( store, folder.path( ) ) )
				return false;
			store.chamber( map, other, stats );
			const bool own_category = stats.m_pb_ticks == 9000 && stats.m_attempts == 7 && store.pb_splits( map, other, pb, max_store_splits ) == 9 &&
			                          split_is( pb[ 0 ], "Container Ride", 1000 );
			store.chamber( map, category, stats );
			const bool one_removed = stats.m_attempts == 1;
			return merged && undone && own_category && one_removed;
		}

		// the fullgame timer and screen read the imported PB and golds.
		bool test_fullgame_reads( ) {
			lss_run_t chapter;
			guessed_t maps;
			if( !read_fixture( "chapter1_maps.lss", chapter ) || !guess( chapter, maps ) )
				return false;

			TempFolder folder{ "livesplit_import_fullgame" };
			Events     events;
			Store      store;
			if( !store.open( folder.path( ) ) )
				return false;
			store_plan( store, maps.m_plan );
			if( !flush( store, folder.path( ) ) )
				return false;

			// the screen's card: PB and attempts; no sum of best, as Portal Gun has no gold (#647).
			fullgame::menu_view_t view{ };
			fullgame::build_menu_view( store, *fullgame::find_category( "sp_ch1", false ), false, fullgame::start_choices[ 0 ], { }, { }, view, false, false );
			const bool screen = view.m_has_pb && std::strcmp( view.m_pb, "2:30.00" ) == 0 && view.m_attempts == 7 && !view.m_has_sum_of_best;

			// a run compares its first split with the imported PB split and gold.
			game_state_t                 state{ };
			fullgame::Timer              timer;
			fullgame::fullgame_sources_t sources{ &events, &store, nullptr, nullptr };
			state.m_interval_per_tick = 1.0f / 60.0f;
			if( !timer.install( sources ) || !timer.set_category( "sp_ch1", false ) )
				return false;
			timer.on_map_loaded( "sp_a1_intro1" );
			timer.on_level_start( 100 );
			timer.start( 200 );
			timer.on_level_end( 300 );
			timer.on_map_loaded( "sp_a1_intro2" );
			const bool timed = timer.pb_ticks( ) == 9000 && timer.split_count( ) == 1 && timer.splits( )[ 0 ].m_pb_delta == timer::delta( 100, 1000 ) &&
			                   timer.splits( )[ 0 ].m_gold == 900 && timer.splits( )[ 0 ].m_new_gold;
			timer.remove( );
			if( !timed )
				std::printf( "    pb %d, splits %u\n", static_cast< int >( timer.pb_ticks( ) ), static_cast< unsigned >( timer.split_count( ) ) );
			return screen && timed;
		}

		// the review screen without a UI: the guess, a fixed segment, the category changed, Import.
		bool test_review( ) {
			lss_run_t chapter;
			if( !read_fixture( "chapter1_maps.lss", chapter ) )
				return false;

			TempFolder      folder{ "livesplit_import_review" };
			Events          events;
			Store           store;
			Config          config;
			LivesplitImport import;
			if( !store.open( folder.path( ) ) || !import.install( { nullptr, &events, &store, &config, nullptr } ) || config.find( row_setting ) == invalid_setting )
				return false;
			// the row shows in Settings > General > Import with the SAR setup's (#1246).
			const setting_info_t* row = config.info( config.find( row_setting ) );
			if( !row || std::strcmp( settings::shown_section( *row ), "Import" ) != 0 || settings::shown_page( *row ) != settings::general_page || import.imported( ) ||
			    import.imported_note( )[ 0 ] != '\0' )
				return false;

			const bool reviewed = import.review( chapter, "chapter1_maps.lss" ) && import.category( ) == fullgame::find_category( "sp_ch1", false ) && import.warning( )[ 0 ] == '\0';
			const bool fixed    = import.set_split( 0, 1 ) && import.match( )[ 0 ] == 1 && import.match( )[ 1 ] == skipped && !import.set_split( 0, 99 );
			import.set_chapters( true );
			const bool chapter_route = import.route( ).m_count == 1 && import.chapters( );
			import.set_chapters( false );
			const bool applied = import.apply( ) && import.imported( ) && std::strncmp( import.imported_note( ), "Imported 20", 11 ) == 0 &&
			                     config.text( config.find( imported_setting ) )[ 0 ] != '\0';
			if( !flush( store, folder.path( ) ) )
				return false;
			chamber_stats_t stats{ };
			store.chamber( "sp_a1_intro1", "fullgame:sp_ch1", stats );

			// a start the client doesn't give: said plainly.
			lss_run_t real;
			if( !read_fixture( "single_player_chapters_real_time.lss", real ) || !import.review( real, "real.lss" ) )
				return false;
			const bool warned = text_is( import.warning( ), "LiveSplit starts this run 5:16.33 in; the client starts it at 0.00 (New game). Times are imported unchanged." );
			import.close( );
			// Undo forgets the date, and the next start knows there is none (#1246).
			import.undo( );
			const bool undone = !import.imported( ) && import.imported_note( )[ 0 ] == '\0' && config.text( config.find( imported_setting ) )[ 0 ] == '\0';

			// a pick that comes back cancelled reads nothing.
			static std::shared_ptr< os::file_pick_t > cancelled;
			cancelled = std::make_shared< os::file_pick_t >( );
			cancelled->m_status.store( os::pick_status_t::cancelled );
			LivesplitImport picking;
			const bool      installed = picking.install( { nullptr, &events, &store, &config, []( const char*, const char*, const char* ) {
                                                         return std::shared_ptr< const os::file_pick_t >{ cancelled };
                                                     } } );
			const bool      picked    = installed && picking.choose_file( ) && !picking.showing( ) && picking.choose_file( );
			return reviewed && fixed && chapter_route && applied && stats.m_pb_ticks == 9000 && stats.m_attempts == 7 && warned && undone && picked;
		}

		constexpr test_t tests[]{
		    { "livesplit import times", test_times },
		    { "livesplit import files", test_files },
		    { "livesplit import routes", test_routes },
		    { "livesplit import matching", test_matching },
		    { "livesplit import skipped folds", test_skipped_folds },
		    { "livesplit import merge", test_merge },
		    { "livesplit import fullgame", test_fullgame_reads },
		    { "livesplit import review", test_review },
		};
	}

	// livesplit import tests go here, in this file only.
	test_table_t livesplit_import_tests( ) noexcept {
		return make_table( tests );
	}
}
