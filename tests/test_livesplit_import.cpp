#include "run/attempt_stats.h"
#include "run/attempts.h"
#include "config.h"
#include "display_format.h"
#include "events.h"
#include "fake_game/test_client.h"
#include "fullgame/fullgame.h"
#include "fullgame/fullgame_screen.h"
#include "import/livesplit_file.h"
#include "import/livesplit_import.h"
#include "import/livesplit_match.h"
#include "private_member.h"
#include "screen_input.h"
#include "settings/settings_layout.h"
#include "store.h"
#include "store_schema.h"
#include "test_support.h"
#include "tests.h"
#include "text.h"
#include "ui.h"

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <memory>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

// the LiveSplit import over made-up splits files
// (tests/fixtures/livesplit, and ones written here).
namespace p2sr::tests {
	namespace {
		using livesplit_import::build_attempts;
		using livesplit_import::build_import;
		using livesplit_import::category_route;
		using livesplit_import::folder_setting;
		using livesplit_import::group_sessions;
		using livesplit_import::guess_category;
		using livesplit_import::history_summary_t;
		using livesplit_import::import_plan_t;
		using livesplit_import::imported_setting;
		using livesplit_import::LivesplitImport;
		using livesplit_import::lss_run_t;
		using livesplit_import::lss_segment_t;
		using livesplit_import::match_segments;
		using livesplit_import::name_matches;
		using livesplit_import::offset_differs;
		using livesplit_import::page_t;
		using livesplit_import::parse_date;
		using livesplit_import::parse_lss;
		using livesplit_import::parse_recent_splits;
		using livesplit_import::parse_time;
		using livesplit_import::read_lss;
		using livesplit_import::recent_splits_t;
		using livesplit_import::route_split_t;
		using livesplit_import::route_t;
		using livesplit_import::row_setting;
		using livesplit_import::section_opened;
		using livesplit_import::segment_name;
		using livesplit_import::skipped;
		using livesplit_import::store_source;
		using livesplit_import::summarize_history;

		// the review's files and which is shown, what it says of that one, and the file dialog.
		std::vector< std::shared_ptr< page_t > > LivesplitImport::* g_pages{ };
		std::size_t LivesplitImport::* g_page{ };
		char ( LivesplitImport::*g_warning )[ 256 ]{ };
		char ( LivesplitImport::*g_history )[ 192 ]{ };
		bool LivesplitImport::*    g_applying{ };
		LivesplitImport::pick_fn_t LivesplitImport::* g_pick_files{ };
	}

	template struct private_member_t< g_pages, &LivesplitImport::m_pages >;
	template struct private_member_t< g_page, &LivesplitImport::m_page >;
	template struct private_member_t< g_warning, &LivesplitImport::m_warning >;
	template struct private_member_t< g_history, &LivesplitImport::m_history >;
	template struct private_member_t< g_applying, &LivesplitImport::m_applying_shown >;
	template struct private_member_t< g_pick_files, &LivesplitImport::m_pick_files >;

	namespace {
		// reads a LiveSplit file of the test fixtures.
		bool read_fixture( const char* name, lss_run_t& run ) {
			std::string problem;

			const bool read = read_lss( fixture_path( ( std::string{ "fixtures/livesplit/" } + name ).c_str( ) ), run,
			                            problem );
			if( !read )
				std::printf( "    %s: %s\n", name, problem.c_str( ) );

			return read;
		}

		// the split has that name and time.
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

		// the categories and chambers the importer guesses for the run.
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

		// writes the plan's history and golds to the store.
		void store_plan( Store& store, const import_plan_t& plan ) {
			store.import_splits( plan.m_import, { plan.m_pb_splits.data( ), plan.m_pb_splits.size( ) },
			                     { plan.m_golds.data( ), plan.m_golds.size( ) },
			                     { plan.m_history.data( ), plan.m_history.size( ) } );
		}

		// the plan's splits and the file's attempts, as Import gives them.
		void store_all( Store& store, const lss_run_t& run, const guessed_t& guessed ) {
			store_plan( store, guessed.m_plan );
			std::vector< imported_attempt_t > attempts;
			std::vector< split_t >            splits;
			build_attempts( { run, *guessed.m_category, guessed.m_plan.m_import.m_category, guessed.m_route,
			                  guessed.m_match },
			                attempts, splits );
			group_sessions( attempts );
			store.import_attempts( store_source, attempts.data( ), attempts.size( ), splits.data( ), splits.size( ) );
		}

		// the store's writes land on its worker; reopening waits for them.
		bool flush( Store& store, const char* folder ) {
			store.close( );
			return store.open( folder );
		}

		// LiveSplit's time texts, to ticks.
		bool test_times( ) {
			std::int32_t ticks{ };
			std::int64_t when{ };

			// times as LiveSplit writes them, and dates.
			const bool times = parse_time( "00:02:30.0000000", ticks ) && ticks == 9000 &&
			                   parse_time( "1:00:00.0166667", ticks ) && ticks == 216001 &&
			                   parse_time( "-00:00:01.5000000", ticks ) && ticks == -90 &&
			                   parse_time( "1.00:00:00", ticks ) && ticks == 5184000 && parse_time( "42.5", ticks ) &&
			                   ticks == 2550 && parse_time( "00:05:16.3333333", ticks ) && ticks == 18980 &&
			                   !parse_time( "", ticks ) && !parse_time( "1:xx:00", ticks ) &&
			                   !parse_time( "1:2:3:4", ticks );
			const bool dates = parse_date( "01/03/2025 10:00:00", when ) && when == 1735898400 &&
			                   !parse_date( "2025-01-03 10:00:00", when ) && !parse_date( "13/45/2025 10:00:00", when );

			return times && dates;
		}

		// which .lss files are read, and which refused.
		bool test_files( ) {
			// text that is no splits file is refused.
			lss_run_t   run;
			std::string problem;
			const bool  refused = !parse_lss( "<Run><GameName>x</GameName></Run>", run, problem ) &&
			                     !parse_lss( "not xml", run, problem ) &&
			                     !parse_lss( "<Run><Segments></Segments>", run, problem );

			// three recorded files.
			lss_run_t chapter;
			lss_run_t real;
			lss_run_t unknown;

			if( !read_fixture( "chapter1_maps.lss", chapter ) ||
			    !read_fixture( "single_player_chapters_real_time.lss", real ) ||
			    !read_fixture( "unknown_category.lss", unknown ) )
				return false;

			// Game Time when the file has it, Real Time when it doesn't.
			const bool game_time =
			    chapter.m_game_time && chapter.m_category == "Chapter 1" && chapter.m_game == "Portal 2" &&
			    chapter.m_attempt_count == 7 && chapter.m_segments.size( ) == 9 &&
			    chapter.m_segments[ 0 ].m_pb_ticks == 1000 && chapter.m_segments[ 8 ].m_pb_ticks == 9000 &&
			    chapter.m_segments[ 2 ].m_gold_ticks == no_time && chapter.m_segments[ 3 ].m_gold_ticks == 900 &&
			    chapter.m_attempts.size( ) == 4 && chapter.m_attempts[ 1 ].m_ticks == no_time &&
			    chapter.m_attempts[ 2 ].m_ticks == 9000 && chapter.m_attempts[ 2 ].m_ended_at == 1735898400 &&
			    chapter.m_segments[ 8 ].m_name == "{Chapter 1}Incinerator";
			const bool real_time = !real.m_game_time && real.m_segments.size( ) == 9 &&
			                       real.m_segments[ 8 ].m_pb_ticks == 90030 &&
			                       real.m_segments[ 0 ].m_gold_ticks == 9005 && real.m_offset_ticks == 18980;
			const bool entities = unknown.m_category == "Glitched Extension & More" && unknown.m_offset_ticks == -90;

			return refused && game_time && real_time && entities;
		}

		// chapter numbers, chapter and map names, and hubs match their splits.
		bool split_names_match( ) {
			route_split_t split{ "The Cold Boot", "sp_a2_laser_intro", 2 };
			route_split_t map{ "Laser vs Turret", "sp_a2_laser_vs_turret", 3 };
			route_split_t hub{ "Hub (3)", "mp_coop_lobby_3", 0 };

			const bool names = name_matches( "Chapter 2", split ) && name_matches( "Ch. 2 - The Cold Boot", split ) &&
			                   name_matches( "the cold boot", split ) && !name_matches( "Chapter 3", split ) &&
			                   !name_matches( "Chapter 21", split ) && name_matches( "-Laser vs. Turret", map ) &&
			                   name_matches( "laser_vs_turret", map ) && name_matches( "Hub", hub ) &&
			                   name_matches( "Lobby", hub ) && !name_matches( "Hub 3 Electric", hub );

			return names;
		}

		// subsplit marks: shown and matched without them, the section over its first segment.
		bool subsplit_marks_read( ) {
			// subsplit marks: shown and matched without them, the section over its first segment.
			lss_run_t marked;

			for( const char* name : { "-Portal Carousel", "-Portal Gun", "{Chapter 1}Incinerator", "-Laser Intro",
			                          "-Laser Stairs", "{The Cold Boot}Dual Lasers", "Coffee break" } )
				marked.m_segments.push_back( { name, no_time, no_time, {} } );

			std::string_view section;
			const bool       marks =
			    segment_name( "-Portal Gun" ) == "Portal Gun" &&
			    segment_name( "{Chapter 1}Incinerator", &section ) == "Incinerator" && section == "Chapter 1" &&
			    segment_name( "{}x" ) == "x" && segment_name( "{Open" ) == "{Open" && segment_name( "--" ).empty( ) &&
			    section_opened( marked, 0 ) == "Chapter 1" && section_opened( marked, 1 ).empty( ) &&
			    section_opened( marked, 2 ).empty( ) && section_opened( marked, 3 ) == "The Cold Boot" &&
			    section_opened( marked, 4 ).empty( ) && section_opened( marked, 6 ).empty( ) &&
			    name_matches( "{Chapter 1}Incinerator", route_split_t{ "Incinerator", "sp_a2_intro", 1 } );

			return marks;
		}

		// the routes a category's segments are matched against.
		bool test_routes( ) {
			// each category's route, per map and per chapter.
			route_t route;
			category_route( *fullgame::find_category( "sp", false ), false, route );
			const bool sp = route.m_count == 62 && std::strcmp( route.m_splits[ 0 ].m_name, "Container Ride" ) == 0 &&
			                std::strcmp( route.m_splits[ 34 ].m_name, "Tube Ride" ) == 0 &&
			                std::strcmp( route.m_splits[ 36 ].m_name, "Long Fall" ) == 0 &&
			                std::strcmp( route.m_splits[ 61 ].m_name, "Finale 4" ) == 0;
			category_route( *fullgame::find_category( "sp", false ), true, route );
			const bool chapters = route.m_count == 9 &&
			                      std::strcmp( route.m_splits[ 0 ].m_name, "The Courtesy Call" ) == 0 &&
			                      std::strcmp( route.m_splits[ 8 ].m_name, "The Part Where He Kills You" ) == 0;
			category_route( *fullgame::find_category( "coop_amc", false ), false, route );
			const bool coop = route.m_count == 1 + 5 + 6 + 8 + 8 + 9 + 8 &&
			                  std::strcmp( route.m_splits[ 1 ].m_name, "Hub" ) == 0 &&
			                  std::strcmp( route.m_splits[ 8 ].m_name, "Hub (2)" ) == 0 &&
			                  std::strcmp( route.m_splits[ route.m_count - 1 ].m_name, "Vault Entrance" ) == 0;
			category_route( *fullgame::find_category( "coop_amc", false ), true, route );
			const bool coop_chapters = route.m_count == 6 &&
			                           std::strcmp( route.m_splits[ 0 ].m_name, "Calibration Course" ) == 0 &&
			                           std::strcmp( route.m_splits[ 5 ].m_name, "Mobility Gels" ) == 0;
			category_route( *fullgame::find_category( "sp_ch6", false ), false, route );
			const bool chapter = route.m_count == 6 && std::strcmp( route.m_splits[ 0 ].m_name, "Underground" ) == 0 &&
			                     std::strcmp( route.m_splits[ 5 ].m_name, "PotatOS" ) == 0;

			const bool names = split_names_match( );

			const bool marks = subsplit_marks_read( );

			return sp && chapters && coop && coop_chapters && chapter && names && marks;
		}

		// the matches, ticks, golds, PB, history and attempt counts of each fixture.
		bool test_matching( ) {
			// four files that match their routes in different ways.
			lss_run_t chapter, real, course, unknown;

			if( !read_fixture( "chapter1_maps.lss", chapter ) ||
			    !read_fixture( "single_player_chapters_real_time.lss", real ) ||
			    !read_fixture( "course2_unnamed.lss", course ) || !read_fixture( "unknown_category.lss", unknown ) )
				return false;

			// per map, by name, abbreviations and subsplit marks included.
			guessed_t  maps;
			const bool by_name = guess( chapter, maps ) &&
			                     maps.m_category == fullgame::find_category( "sp_ch1", false ) && !maps.m_chapters &&
			                     maps.m_match == std::vector< std::int32_t >{ 0, 1, 2, 3, 4, 5, 6, 7, 8 };
			const import_plan_t& plan    = maps.m_plan;
			const bool           planned = std::strcmp( plan.m_import.m_category, "fullgame:sp_ch1" ) == 0 &&
			                     std::strcmp( plan.m_import.m_map, "sp_a1_intro1" ) == 0 &&
			                     std::strcmp( plan.m_import.m_source, "livesplit" ) == 0 &&
			                     plan.m_import.m_pb_ticks == 9000 && plan.m_import.m_attempts == 3 &&
			                     plan.m_import.m_finished == 0 && plan.m_pb_splits.size( ) == 9 &&
			                     split_is( plan.m_pb_splits[ 0 ], "Container Ride", 1000 ) &&
			                     split_is( plan.m_pb_splits[ 8 ], "Incinerator", 9000 ) && plan.m_golds.size( ) == 8 &&
			                     split_is( plan.m_golds[ 2 ], "Smooth Jazz", 900 ) && plan.m_history.size( ) == 2 &&
			                     plan.m_history[ 0 ].m_ticks == 9000 && plan.m_history[ 0 ].m_previous_ticks == 9500 &&
			                     plan.m_history[ 0 ].m_set_at == 1735898400 && plan.m_history[ 1 ].m_ticks == 9500 &&
			                     plan.m_history[ 1 ].m_previous_ticks == no_time;

			// per chapter, in Real Time; a Vault save start differs from a new game's.
			guessed_t  chapters;
			const bool by_chapter =
			    guess( real, chapters ) && chapters.m_category == fullgame::find_category( "sp", false ) &&
			    chapters.m_chapters && chapters.m_match.size( ) == 9 && chapters.m_match[ 8 ] == 8 &&
			    chapters.m_plan.m_import.m_pb_ticks == 90030 &&
			    split_is( chapters.m_plan.m_pb_splits[ 1 ], "The Cold Boot", 20030 ) &&
			    chapters.m_plan.m_golds.size( ) == 9 && chapters.m_plan.m_golds[ 0 ].m_ticks == 9005 &&
			    chapters.m_plan.m_history.size( ) == 1 && chapters.m_plan.m_history[ 0 ].m_ticks == 90030 &&
			    chapters.m_plan.m_import.m_attempts == 3 && chapters.m_plan.m_import.m_finished == 0 &&
			    offset_differs( real, 0 ) && !offset_differs( real, 18980 );

			// names that say nothing, as many as the route: by position.
			guessed_t  courses;
			const bool by_order = guess( course, courses ) &&
			                      courses.m_category == fullgame::find_category( "coop_c2", false ) &&
			                      courses.m_match == std::vector< std::int32_t >{ 0, 1, 2, 3, 4, 5, 6, 7 } &&
			                      split_is( courses.m_plan.m_pb_splits[ 7 ], "Industrial Fan", 16000 );

			// an unknown category guesses nothing; a skipped segment drops
			// the next one's gold but not its PB split.
			bool       chapters_flag{ };
			const bool unknown_none = !guess_category( unknown, chapters_flag );
			maps.m_match[ 3 ]       = skipped;
			import_plan_t gap;
			build_import( chapter, *maps.m_category, "fullgame:sp_ch1", maps.m_route, maps.m_match, gap );
			const bool skips = gap.m_pb_splits.size( ) == 8 &&
			                   split_is( gap.m_pb_splits[ 3 ], "Cube Momentum", 5000 ) && gap.m_golds.size( ) == 6;

			return by_name && planned && by_chapter && by_order && unknown_none && skips;
		}

		// a segment no split stands for ("Coffee break") folds into the next
		// matched split: its PB split is the file's (it includes the break),
		// and its gold is dropped, as the file has none for both together.
		bool test_skipped_folds( ) {
			// a file with a segment the route doesn't have.
			lss_run_t run;
			run.m_attempt_count = 1;

			for( const lss_segment_t& segment :
			     { lss_segment_t{ "Container Ride", 1000, 900, {} }, lss_segment_t{ "Coffee break", 1600, 550, {} },
			       lss_segment_t{ "Portal Carousel", 2500, 800, {} }, lss_segment_t{ "Portal Gun", 3400, 850, {} } } )
				run.m_segments.push_back( segment );

			const fullgame::category_t& category = *fullgame::find_category( "sp_ch1", false );
			route_t                     route;
			category_route( category, false, route );
			std::vector< std::int32_t > match;
			match_segments( run, route, match );
			import_plan_t plan;
			build_import( run, category, "fullgame:sp_ch1", route, match, plan );

			// the break's time goes into the next split.
			const bool matched = match == std::vector< std::int32_t >{ 0, skipped, 1, 2 };
			const bool folded  = plan.m_pb_splits.size( ) == 3 &&
			                    split_is( plan.m_pb_splits[ 0 ], "Container Ride", 1000 ) &&
			                    split_is( plan.m_pb_splits[ 1 ], "Portal Carousel", 2500 ) &&
			                    split_is( plan.m_pb_splits[ 2 ], "Portal Gun", 3400 ) &&
			                    plan.m_pb_splits[ 1 ].m_ticks - plan.m_pb_splits[ 0 ].m_ticks == 600 + 900;
			const bool golds = plan.m_golds.size( ) == 2 && split_is( plan.m_golds[ 0 ], "Container Ride", 900 ) &&
			                   split_is( plan.m_golds[ 1 ], "Portal Gun", 850 );

			return matched && folded && golds;
		}

		// without a faster run of the player's own the import's PB and its splits are the PB.
		bool import_is_pb_alone( Store& store, const char* folder, const guessed_t& maps ) {
			const char* const map      = "sp_a1_intro1";
			const char* const category = "fullgame:sp_ch1";
			chamber_stats_t   stats{ };
			split_t           pb[ max_store_splits ]{ };

			// without a faster run of the player's own the import's PB and its splits are the PB.
			store_plan( store, maps.m_plan );
			const char* const other = "fullgame:sp_ch1_bets";
			import_plan_t     moved = maps.m_plan;
			copy_text( moved.m_import.m_category, other );
			store_plan( store, moved );
			store.remove_splits_import( store_source, category );

			if( !flush( store, folder ) )
				return false;

			store.chamber( map, other, stats );
			const bool own_category = stats.m_pb_ticks == 9000 && stats.m_attempts == 3 &&
			                          store.pb_splits( map, other, pb, max_store_splits ) == 9 &&
			                          split_is( pb[ 0 ], "Container Ride", 1000 );
			store.chamber( map, category, stats );
			const bool one_removed = stats.m_attempts == 1;

			return own_category && one_removed;
		}

		// the player's own run: faster overall, a slower first segment.
		void record_own_run( Store& store ) {
			const char* const map      = "sp_a1_intro1";
			const char* const category = "fullgame:sp_ch1";

			attempt_t attempt{ };
			copy_text( attempt.m_map, map );
			copy_text( attempt.m_category, category );
			attempt.m_result     = attempt_result_t::finished;
			attempt.m_ticks      = 8500;
			attempt.m_started_at = 1700000000;
			const split_t own[]{ { "Container Ride", 950 }, { "Portal Carousel", 1500 } };
			store.record_attempt( attempt, own, 2 );
		}

		// the better of each stays after the import; Undo leaves the player's own rows.
		bool merges_then_undoes( Store& store, const char* folder ) {
			const char* const map      = "sp_a1_intro1";
			const char* const category = "fullgame:sp_ch1";

			chamber_stats_t stats{ };
			split_t         golds[ max_store_splits ]{ };
			split_t         pb[ max_store_splits ]{ };
			pb_t            history[ max_store_history ]{ };
			store.chamber( map, category, stats );
			const std::size_t gold_count    = store.gold_splits( map, category, golds, max_store_splits );
			const std::size_t pb_count      = store.pb_splits( map, category, pb, max_store_splits );
			const std::size_t history_count = store.pb_history( map, category, history, max_store_history );

			// own PB 8500 stays; own gold 550 stays, the import's 900 for the first.
			const bool merged = stats.m_pb_ticks == 8500 && stats.m_local_pb_ticks == 8500 &&
			                    stats.m_attempts == 1 + 7 && stats.m_finished == 1 + 3 && pb_count == 2 &&
			                    split_is( pb[ 1 ], "Portal Carousel", 1500 ) && gold_count == 8 &&
			                    split_is( golds[ 0 ], "Container Ride", 900 ) &&
			                    split_is( golds[ 1 ], "Portal Carousel", 550 ) && history_count == 3 &&
			                    !history[ 0 ].m_board;

			// undo: the player's own rows as they were.
			store.remove_splits_import( store_source, nullptr );

			if( !flush( store, folder ) )
				return false;

			store.chamber( map, category, stats );
			const bool undone = stats.m_pb_ticks == 8500 && stats.m_attempts == 1 && stats.m_finished == 1 &&
			                    store.gold_splits( map, category, golds, max_store_splits ) == 2 &&
			                    split_is( golds[ 0 ], "Container Ride", 950 ) &&
			                    store.pb_history( map, category, history, max_store_history ) == 1;

			return merged && undone;
		}

		// a slower imported PB or gold doesn't replace the player's own,
		// importing again replaces the import, and Undo removes exactly it.
		bool test_merge( ) {
			// a plan to import into an empty store.
			lss_run_t chapter;
			guessed_t maps;

			if( !read_fixture( "chapter1_maps.lss", chapter ) || !guess( chapter, maps ) )
				return false;

			TempFolder folder{ "livesplit_import" };
			Store      store;

			if( !store.open( folder.path( ) ) )
				return false;

			record_own_run( store );

			if( !flush( store, folder.path( ) ) )
				return false;

			// import twice over the player's run.
			store_all( store, chapter, maps );
			store_all( store, chapter, maps );

			if( !flush( store, folder.path( ) ) )
				return false;

			const bool kept = merges_then_undoes( store, folder.path( ) );

			const bool alone = import_is_pb_alone( store, folder.path( ), maps );

			return kept && alone;
		}

		// the fullgame timer and screen read the imported PB and golds.
		bool test_fullgame_reads( ) {
			// the chapter file, imported into a store.
			lss_run_t chapter;
			guessed_t maps;

			if( !read_fixture( "chapter1_maps.lss", chapter ) || !guess( chapter, maps ) )
				return false;

			TempFolder folder{ "livesplit_import_fullgame" };
			Events     events;
			Store      store;

			if( !store.open( folder.path( ) ) )
				return false;

			store_all( store, chapter, maps );

			if( !flush( store, folder.path( ) ) )
				return false;

			// the screen's card: PB and attempts; no sum of best, as Portal Gun has no gold.
			fullgame::menu_view_t view{ };
			fullgame::build_menu_view( store,
			                           { fullgame::find_category( "sp_ch1", false ),
			                             false,
			                             &fullgame::start_choices[ 0 ],
			                             { },
			                             { },
			                             false,
			                             false },
			                           view );
			const bool screen = view.m_has_pb && std::strcmp( view.m_pb, "2:30.00" ) == 0 &&
			                    !view.m_has_sum_of_best;

			// a run compares its first split with the imported PB split and gold.
			game_state_t                 state{ };
			fullgame::Timer              timer;
			fullgame::fullgame_sources_t sources{ &events, &store, nullptr, nullptr };
			state.m_interval_per_tick = default_interval_per_tick;

			if( !timer.install( sources ) || !timer.set_category( "sp_ch1", false ) )
				return false;

			timer.on_map_loaded( "sp_a1_intro1" );
			timer.on_level_start( 100 );
			timer.start( 200 );
			timer.on_level_end( 300 );
			timer.on_map_loaded( "sp_a1_intro2" );
			const bool timed = timer.pb_ticks( ) == 9000 && timer.split_count( ) == 1 &&
			                   timer.splits( )[ 0 ].m_pb_delta == timer::delta( 100, 1000 ) &&
			                   timer.splits( )[ 0 ].m_gold == 900 && timer.splits( )[ 0 ].m_new_gold;
			timer.remove( );

			if( !timed )
				std::printf( "    pb %d, splits %u\n", static_cast< int >( timer.pb_ticks( ) ),
				             static_cast< unsigned >( timer.split_count( ) ) );

			return screen && timed;
		}

		// the review's shown file.
		const page_t& shown_page( const LivesplitImport& import ) {
			return *( import.*g_pages )[ import.*g_page ];
		}

		// the pick the file dialog hands back, and how often it opened.
		std::shared_ptr< os::file_pick_t > g_cancelled_pick;
		int                                g_picks{ };

		// a file pick the player has already cancelled.
		std::shared_ptr< const os::file_pick_t > pick_cancelled( const char*, const char*, const char* ) {
			++g_picks;
			return g_cancelled_pick;
		}

		// a pick that comes back cancelled reads nothing. Enter picks too while there is no file.
		bool cancelled_pick_reads_nothing( ) {
			g_cancelled_pick = std::make_shared< os::file_pick_t >( );
			g_cancelled_pick->m_status.store( os::pick_status_t::cancelled );
			TestClient       client;
			LivesplitImport& picking = client.get< LivesplitImport >( );
			picking.*g_pick_files    = &pick_cancelled;

			const bool installed = client.start< fullgame::Timer, LivesplitImport >( );
			const bool picked    = installed && picking.choose_file( ) && !picking.showing( ) && picking.choose_file( );

			g_picks = 0;
			picking.key( ui_key::enter );
			const bool entered = g_picks == 1 && ( picking.*g_pages ).empty( );

			return picked && entered;
		}

		// the row shows on Settings' Import page, with no import yet.
		bool row_is_listed( const Config& config, const LivesplitImport& import ) {
			const setting_info_t* row = config.info( config.find( row_setting ) );
			if( !row || settings::shown_page( *row ) != settings::import_page || import.imported( ) ||
			    import.imported_note( )[ 0 ] != '\0' )
				return false;

			return true;
		}

		// review the file, fix a segment, switch to chapters and back, import.
		bool reviews_and_applies( LivesplitImport& import, Config& config, const lss_run_t& chapter ) {
			// review the file, fix a segment, switch to chapters and back, import.
			const bool reviewed = import.review( chapter, "chapter1_maps.lss" ) &&
			                      shown_page( import ).m_category == fullgame::find_category( "sp_ch1", false ) &&
			                      ( import.*g_warning )[ 0 ] == '\0';
			const bool fixed = import.set_split( 0, 1 ) && shown_page( import ).m_match[ 0 ] == 1 &&
			                   shown_page( import ).m_match[ 1 ] == skipped && !import.set_split( 0, 99 );
			import.set_chapters( true );
			const bool chapter_route = shown_page( import ).m_route.m_count == 1 && shown_page( import ).m_chapters;
			import.set_chapters( false );
			const bool started = import.apply( ) && import.*g_applying;
			import.finish_apply( );
			const bool applied = started && !( import.*g_applying ) && import.imported( ) &&
			                     std::strncmp( import.imported_note( ), "Imported 20", 11 ) == 0 &&
			                     config.text( config.find( imported_setting ) )[ 0 ] != '\0';

			return reviewed && fixed && chapter_route && applied;
		}

		// Undo forgets the date, and the next start knows there is none.
		bool undo_forgets_date( LivesplitImport& import, Config& config ) {
			// Undo forgets the date, and the next start knows there is none.
			import.undo( );
			const bool undone = !import.imported( ) && import.imported_note( )[ 0 ] == '\0' &&
			                    config.text( config.find( imported_setting ) )[ 0 ] == '\0';

			return undone;
		}

		// the review screen without a UI: the guess, a fixed segment, the category changed, Import.
		bool test_review( ) {
			// the import with a store and a config.
			lss_run_t chapter;

			if( !read_fixture( "chapter1_maps.lss", chapter ) )
				return false;

			TempFolder       folder{ "livesplit_import_review" };
			TestClient       client;
			Store&           store  = client.store( );
			Config&          config = client.config( );
			LivesplitImport& import = client.get< LivesplitImport >( );

			if( !store.open( folder.path( ) ) || !client.start< fullgame::Timer, LivesplitImport >( ) ||
			    config.find( row_setting ) == invalid_setting )
				return false;

			if( !row_is_listed( config, import ) )
				return false;

			const bool applied = reviews_and_applies( import, config, chapter );

			if( !flush( store, folder.path( ) ) )
				return false;

			chamber_stats_t stats{ };
			store.chamber( "sp_a1_intro1", "fullgame:sp_ch1", stats );

			// a start the client doesn't give: said plainly.
			lss_run_t real;

			if( !read_fixture( "single_player_chapters_real_time.lss", real ) || !import.review( real, "real.lss" ) )
				return false;

			const bool warned = text_is( ( import.*g_warning ), "LiveSplit starts this run 5:16.33 in; the client starts "
			                                                    "it at 0.00 (New game). Times are imported unchanged." );
			import.close( );

			const bool undone = undo_forgets_date( import, config );

			const bool picked = cancelled_pick_reads_nothing( );

			return applied && stats.m_pb_ticks == 9000 && stats.m_attempts == 7 && warned && undone && picked;
		}

		// ---- every attempt ----------------------------------------------

		// a unix time as LiveSplit writes it, "MM/dd/yyyy HH:mm:ss" UTC, from
		// the shared formatter's "yyyy-MM-dd HH:mm" (the tests use whole minutes).
		std::string lss_date( std::int64_t at ) {
			char iso[ 32 ]{ };
			display::format_date( at, iso, sizeof( iso ) );
			char text[ 32 ];
			std::snprintf( text, sizeof( text ), "%.2s/%.2s/%.4s %.5s:%02d", iso + 5, iso + 8, iso, iso + 11,
			               static_cast< int >( at % 60 ) );

			return text;
		}

		// ticks as a LiveSplit time.
		std::string lss_time( std::int32_t ticks ) {
			const long long units = ( static_cast< long long >( ticks ) * 10000000LL + 30 ) / 60;
			char            text[ 32 ];
			std::snprintf( text, sizeof( text ), "%02lld:%02lld:%02lld.%07lld", units / 36000000000LL,
			               units / 600000000LL % 60, units / 10000000LL % 60, units % 10000000LL );

			return text;
		}

		// one attempt of a written file: when it started, and the segments it
		// finished (all of them: a finished run).
		struct made_attempt_t {
			std::int64_t m_started;
			std::size_t  m_reached;
		};

		// a made-up splits file: a segment per split of the category's route
		// (named as the client names them), each segment segment_ticks long
		// in every attempt, the attempts given and a variable.
		std::string make_lss( const char* category_name, const char* variable, const route_t& route,
		                      const std::vector< made_attempt_t >& attempts, std::int32_t segment_ticks ) {
			std::string text =
			    "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n<!-- made up for the tests: no real runner's file "
			    "-->\n<Run version=\"1.7.0\"><GameName>Portal 2</GameName>"
			    "<CategoryName>" +
			    std::string{ category_name } +
			    "</CategoryName><Metadata><Run id=\"\" /><Platform usesEmulator=\"False\">PC</Platform><Variables>" +
			    ( variable ? std::string{ variable } : std::string{ } ) +
			    "</Variables></Metadata><Offset>00:00:00</Offset><AttemptCount>" + std::to_string( attempts.size( ) ) +
			    "</AttemptCount><AttemptHistory>";

			for( std::size_t index = 0; index < attempts.size( ); ++index ) {
				const made_attempt_t& attempt  = attempts[ index ];
				const bool            finished = attempt.m_reached >= route.m_count;
				const auto            ran      = static_cast< std::int64_t >( attempt.m_reached + 1 ) * segment_ticks / 60;
				text += "<Attempt id=\"" + std::to_string( index + 1 ) + "\" started=\"" +
				        lss_date( attempt.m_started ) + "\" isStartedSynced=\"True\" ended=\"" +
				        lss_date( attempt.m_started + ran ) + "\" isEndedSynced=\"True\">" +
				        ( finished ? "<GameTime>" +
				                         lss_time( segment_ticks * static_cast< std::int32_t >( route.m_count ) ) +
				                         "</GameTime>"
				                   : std::string{ } ) +
				        "</Attempt>";
			}

			text += "</AttemptHistory><Segments>";

			for( std::size_t segment = 0; segment < route.m_count; ++segment ) {
				text += "<Segment><Name>" + std::string{ route.m_splits[ segment ].m_name } +
				        "</Name><SplitTimes><SplitTime name=\"Personal Best\"><GameTime>" +
				        lss_time( segment_ticks * static_cast< std::int32_t >( segment + 1 ) ) +
				        "</GameTime></SplitTime></SplitTimes><BestSegmentTime><GameTime>" +
				        lss_time( segment_ticks - 10 ) + "</GameTime></BestSegmentTime><SegmentHistory>";

				for( std::size_t index = 0; index < attempts.size( ); ++index ) {
					if( segment < attempts[ index ].m_reached )
						text += "<Time id=\"" + std::to_string( index + 1 ) + "\"><GameTime>" +
						        lss_time( segment_ticks ) + "</GameTime></Time>";
				}

				text += "</SegmentHistory></Segment>";
			}

			return text + "</Segments><AutoSplitterSettings /></Run>";
		}

		// a file read from text, or a failed test.
		bool parse_made( const std::string& text, lss_run_t& run ) {
			std::string problem;

			if( parse_lss( text, run, problem ) )
				return true;

			std::printf( "    made file: %s\n", problem.c_str( ) );
			return false;
		}

		// the history fixture: every attempt with its resets, a skipped split,
		// the PB's carried-over times (id -1), comparisons and metadata.
		bool test_history_file( ) {
			lss_run_t run;

			if( !read_fixture( "chapter1_history.lss", run ) )
				return false;

			// every attempt, with its dates, history and metadata.
			const bool parsed =
			    run.m_attempts.size( ) == 7 && run.m_attempts[ 1 ].m_started_at == 1735808400 &&
			    run.m_attempts[ 1 ].m_ended_at == 1735808420 && run.m_attempts[ 0 ].m_started_at == 0 &&
			    run.m_segments[ 0 ].m_history.size( ) == 6 && run.m_segments[ 0 ].m_history[ 0 ].m_attempt == -1 &&
			    run.m_segments[ 3 ].m_history.size( ) == 3 && run.m_segments[ 3 ].m_history[ 1 ].m_ticks == no_time &&
			    run.m_comparisons == std::vector< std::string >{ "Best Split Times" } && run.m_platform == "PC" &&
			    run.m_variables.size( ) == 1 && run.m_variables[ 0 ].m_value == "Inbounds";

			// six dated attempts in two sessions a day apart; the undated
			// ones only count.
			const history_summary_t summary = summarize_history( run );

			const bool summed = summary.m_attempts == 6 && summary.m_finished == 2 && summary.m_resets == 4 &&
			                    summary.m_sessions == 2 && summary.m_first_at == 1735808400 &&
			                    summary.m_last_at == 1735898700;
			guessed_t guessed;

			if( !guess( run, guessed ) )
				return false;

			const bool counted = guessed.m_plan.m_import.m_attempts == 3 && guessed.m_plan.m_import.m_finished == 1;

			// the attempts as the store gets them.
			std::vector< imported_attempt_t > attempts;
			std::vector< split_t >            splits;
			build_attempts( { run, *guessed.m_category, "fullgame:sp_ch1", guessed.m_route, guessed.m_match }, attempts,
			                splits );
			const std::uint32_t sessions = group_sessions( attempts );

			// oldest first: the reset after one split, one at the start, the
			// run with Smooth Jazz skipped (no time at its split, the next
			// one's from both segments), a reset after three, ...
			const bool built = attempts.size( ) == 6 && sessions == 2 && attempts[ 0 ].m_split_count == 1 &&
			                   attempts[ 0 ].m_attempt.m_result == attempt_result_t::reset &&
			                   attempts[ 0 ].m_attempt.m_ticks == 20 * 60 && attempts[ 1 ].m_split_count == 0 &&
			                   attempts[ 2 ].m_split_count == 9 &&
			                   attempts[ 2 ].m_attempt.m_result == attempt_result_t::finished &&
			                   attempts[ 2 ].m_attempt.m_ticks == 9000 &&
			                   splits[ attempts[ 2 ].m_first_split + 3 ].m_ticks == no_time &&
			                   split_is( splits[ attempts[ 2 ].m_first_split + 4 ], "Cube Momentum", 5000 ) &&
			                   attempts[ 3 ].m_split_count == 3 && attempts[ 3 ].m_session == 0 &&
			                   attempts[ 4 ].m_session == 1 && attempts[ 5 ].m_attempt.m_ticks == 9900 &&
			                   std::strcmp( attempts[ 5 ].m_attempt.m_map, "sp_a1_intro1" ) == 0;
			if( !( parsed && summed && counted && built ) )
				std::printf( "    parsed %d summed %d counted %d built %d\n", parsed, summed, counted, built );

			return parsed && summed && counted && built;
		}

		// Undo: exactly the import goes, the player's own two stay.
		bool undo_leaves_own( Store& store, const TempFolder& folder ) {
			const std::string path     = folder.file( store_file_name );
			const char* const map      = "sp_a1_intro1";
			const char* const category = "fullgame:sp_ch1";
			chamber_stats_t   stats{ };
			std::uint32_t     resets[ 8 ]{ };
			std::int32_t      history[ 8 ]{ };

			// Undo: exactly the import goes, the player's own two stay.
			store.remove_splits_import( store_source, nullptr );

			if( !flush( store, folder.path( ) ) )
				return false;

			store.chamber( map, category, stats );
			const bool undone = stats.m_attempts == 2 && stats.m_finished == 0 &&
			                    store.reset_segments( map, category, resets, 8 ) == 4 && resets[ 1 ] == 1 &&
			                    resets[ 3 ] == 1 && store.history( map, category, history, 8 ) == 0 &&
			                    query_number( path, "select count( * ) from attempts" ) == 2 &&
			                    query_number( path, "select count( * ) from sessions where source = 'livesplit'" ) ==
			                        0 &&
			                    query_number( path, "select count( * ) from attempt_splits" ) == 4;
			attempts::stats_view_t left{ };
			attempts::read_stats( &store, map, category, left );

			const bool unbested = !left.m_has_best && text_is( left.m_best, display::missing_text );

			return undone && unbested;
		}

		// the player's own run, the same one LiveSplit timed as attempt 4, and an older one of their own.
		void record_own_runs( Store& store ) {
			const char* const map      = "sp_a1_intro1";
			const char* const category = "fullgame:sp_ch1";

			attempt_t own{ };
			copy_text( own.m_map, map );
			copy_text( own.m_category, category );
			own.m_result     = attempt_result_t::reset;
			own.m_ticks      = 3000;
			own.m_started_at = 1735808400 + 600 + 3;
			const split_t own_splits[]{
			    { "Container Ride", 1000 }, { "Portal Carousel", 2000 }, { "Portal Gun", 3000 } };
			store.record_attempt( own, own_splits, 3 );
			own.m_started_at = 1700000000;
			store.record_attempt( own, own_splits, 1 );
		}

		// what the store holds now, and what the stats card and the attempt graph read from it.
		bool views_read_import( Store& store, const std::string& path ) {
			const char* const map      = "sp_a1_intro1";
			const char* const category = "fullgame:sp_ch1";

			// 2 own + 3 only counted + 5 imported (attempt 4 is the player's own).
			chamber_stats_t stats{ };
			store.chamber( map, category, stats );
			std::uint32_t     resets[ 8 ]{ };
			const std::size_t reset_count = store.reset_segments( map, category, resets, 8 );
			std::int32_t      history[ 8 ]{ };
			const std::size_t history_count = store.history( map, category, history, 8 );
			const bool        stored =
			    stats.m_attempts == 10 && stats.m_finished == 3 && reset_count == 4 && resets[ 0 ] == 1 &&
			    resets[ 1 ] == 3 && resets[ 2 ] == 0 && resets[ 3 ] == 1 && history_count == 2 &&
			    history[ 0 ] == 9000 && history[ 1 ] == 9900 &&
			    query_number( path, "select count( * ) from attempts where source = 'livesplit'" ) == 5 &&
			    query_number( path, "select count( * ) from sessions where source = 'livesplit'" ) == 2 &&
			    query_number( path, "select count( * ) from attempt_splits s join attempts a on a.id = s.attempt_id "
			                        "where a.source = 'livesplit'" ) == 1 + 9 + 1 + 9;

			// the stats card and the attempt graph read them.
			attempts::stats_view_t view{ };
			attempts::read_stats( &store, map, category, view );
			attempts::history_graph_t graph{ };

			const bool graphed = attempts::chamber_graph( store, map, category, graph ) && graph.m_count == 2 &&
			                     graph.m_bars[ 0 ].m_ticks == 9000;
			const bool viewed = view.m_has_attempts && text_is( view.m_attempts, "10" ) && view.m_resets == 5 &&
			                    view.m_has_median && view.m_reset_row_count == 3 &&
			                    text_is( view.m_reset_rows[ 1 ].m_count, "3" ) && view.m_reset_rows[ 1 ].m_most;

			// Best time counts the imported runs like the PB does: none of
			// the player's own finished, yet it shows the faster of the
			// imported PB and the fastest imported finish.
			char best[ 16 ]{ };
			display::format_time( std::min< std::int32_t >( stats.m_pb_ticks, 9000 ), best, sizeof( best ) );
			const bool bested = stats.m_local_pb_ticks == no_time && text_is( view.m_best, best );

			const bool passed = stored && graphed && viewed && bested;
			if( !passed ) {
				std::printf( "    stored %d graphed %d viewed %d bested %d (attempts %u, resets %u)\n", stored, graphed,
				             viewed, bested, static_cast< unsigned >( stats.m_attempts ),
				             static_cast< unsigned >( reset_count ) );
			}

			return passed;
		}

		// the attempts in the store: counts, where resets ended (as the file
		// has them), the history, sessions, re-import, a run recorded here,
		// Undo; and the stats views' models from them.
		bool test_attempts_store( ) {
			// the history file and a store.
			lss_run_t run;
			guessed_t guessed;

			if( !read_fixture( "chapter1_history.lss", run ) || !guess( run, guessed ) )
				return false;

			TempFolder        folder{ "livesplit_import_attempts" };
			Store             store;
			const std::string path = folder.file( store_file_name );

			if( !store.open( folder.path( ) ) )
				return false;

			record_own_runs( store );

			store_all( store, run, guessed );
			store_all( store, run, guessed );

			if( !flush( store, folder.path( ) ) )
				return false;

			const bool shown = views_read_import( store, path );

			const bool undone_and_unbested = undo_leaves_own( store, folder );

			if( !undone_and_unbested )
				std::printf( "    undo left more, or less, than the player's own runs\n" );

			return shown && undone_and_unbested;
		}

		// noon UTC, so the day is the same in every time zone the tests run in.
		constexpr std::int64_t evening = 1767182400;

		// two made-up files: an evening of both, then a morning of the course only.
		bool read_two_files( const route_t& chapter_route, const route_t& course_route, lss_run_t& chapter,
		                     lss_run_t& course ) {
			// an evening of both, then a morning of the course only.
			std::vector< made_attempt_t > chapter_attempts, course_attempts;

			for( std::size_t index = 0; index < 6; ++index )
				chapter_attempts.push_back( { evening + static_cast< std::int64_t >( index ) * 120,
				                              index == 5 ? chapter_route.m_count : index % 3 } );

			for( std::size_t index = 0; index < 4; ++index )
				course_attempts.push_back( { evening + 900 + static_cast< std::int64_t >( index ) * 200,
				                             index == 3 ? course_route.m_count : 2 } );

			course_attempts.push_back( { evening + 15 * 3600, 1 } );

			if( !parse_made( make_lss( "Chapter 3", "<Variable name=\"Betsrighter\">Yes</Variable>", chapter_route,
			                           chapter_attempts, 1200 ),
			                 chapter ) ||
			    !parse_made( make_lss( "Course 4", nullptr, course_route, course_attempts, 1500 ), course ) )
				return false;

			return true;
		}

		// both categories are stored, and their sessions are shared.
		bool both_files_stored( Store& store, const std::string& path, const route_t& chapter_route ) {
			const fullgame::category_t& chapter3 = *fullgame::find_category( "sp_ch3", false );
			const fullgame::category_t& course4  = *fullgame::find_category( "coop_c4", false );

			// both categories stored, their sessions shared.
			chamber_stats_t chapter_stats{ }, course_stats{ };
			store.chamber( chapter3.m_first_map, "fullgame:sp_ch3_bets", chapter_stats );
			store.chamber( course4.m_first_map, "fullgame:coop_c4", course_stats );
			std::uint32_t     resets[ 8 ]{ };
			const std::size_t course_resets = store.reset_segments( course4.m_first_map, "fullgame:coop_c4", resets,
			                                                        8 );
			const bool        imported =
			    chapter_stats.m_attempts == 6 && chapter_stats.m_finished == 1 && course_stats.m_attempts == 5 &&
			    course_stats.m_finished == 1 && course_resets == 3 && resets[ 1 ] == 1 && resets[ 2 ] == 3 &&
			    chapter_stats.m_pb_ticks == 1200 * static_cast< std::int32_t >( chapter_route.m_count ) &&
			    query_number( path, "select count( * ) from sessions where source = 'livesplit'" ) == 2 &&
			    query_number(
			        path,
			        ( "select count( distinct session_id ) from attempts where source = 'livesplit' and started_at < " +
			          std::to_string( evening + 7200 ) )
			            .c_str( ) ) == 1 &&
			    query_number( path, "select count( * ) from attempts where coop = 1 and source = 'livesplit'" ) == 5;

			if( !imported )
				std::printf(
				    "    chapter %u, course %u, resets %u\n", static_cast< unsigned >( chapter_stats.m_attempts ),
				    static_cast< unsigned >( course_stats.m_attempts ), static_cast< unsigned >( course_resets ) );

			return imported;
		}

		// a chapter file and a course file, imported in one go through the
		// review: one page each, their categories (the chapter's setup from
		// its variables), and sessions over both files' attempts.
		bool test_several_files( ) {
			const fullgame::category_t& chapter3 = *fullgame::find_category( "sp_ch3", false );
			const fullgame::category_t& course4  = *fullgame::find_category( "coop_c4", false );
			route_t                     chapter_route, course_route;
			category_route( chapter3, false, chapter_route );
			category_route( course4, false, course_route );

			lss_run_t chapter, course;

			if( !read_two_files( chapter_route, course_route, chapter, course ) )
				return false;

			TempFolder       folder{ "livesplit_import_files" };
			TestClient       client;
			Store&           store  = client.store( );
			LivesplitImport& import = client.get< LivesplitImport >( );

			if( !store.open( folder.path( ) ) || !client.start< fullgame::Timer, LivesplitImport >( ) )
				return false;

			// a page per file, in one review.
			const bool paged =
			    import.review( chapter, "Chapter 3.lss", "a/Chapter 3.lss" ) &&
			    import.review( course, "Course 4.lss", "a/Course 4.lss" ) && ( import.*g_pages ).size( ) == 2 &&
			    import.*g_page == 1 && shown_page( import ).m_category == &course4 && import.set_page( 0 ) &&
			    shown_page( import ).m_category == &chapter3 &&
			    std::strcmp( shown_page( import ).m_plan.m_import.m_category, "fullgame:sp_ch3_bets" ) == 0 &&
			    text_is( import.*g_history,
			             "6 attempts: 5 resets and 1 finished run in 1 session, 2025-12-31 to 2025-12-31" ) == true;

			// the same file again takes its own page's place.
			const bool replaced = import.review( chapter, "Chapter 3.lss", "a/Chapter 3.lss" ) &&
			                      ( import.*g_pages ).size( ) == 2 && import.*g_page == 0;

			if( !import.apply( ) )
				return false;

			import.finish_apply( );

			if( !flush( store, folder.path( ) ) )
				return false;

			const bool imported = both_files_stored( store, folder.file( store_file_name ), chapter_route );

			if( !( paged && replaced ) )
				std::printf( "    paged %d replaced %d\n", paged, replaced );

			return paged && replaced && imported;
		}

		// LiveSplit's recent splits: the Portal 2 files, newest first.
		bool test_recent_splits( ) {
			// a settings file's recent splits, read and refused.
			std::vector< recent_splits_t > recent;
			const char* const              text =
			    "<?xml version=\"1.0\" encoding=\"UTF-8\"?><Settings><RecentSplits>"
			    "<SplitsFile gameName=\"Portal 2\" categoryName=\"Single Player\">C:\\Splits\\sp.lss</SplitsFile>"
			    "<SplitsFile gameName=\"Celeste\" categoryName=\"Any%\">C:\\Splits\\celeste.lss</SplitsFile>"
			    "<SplitsFile gameName=\"Portal 2\" categoryName=\"Chapter 3\">C:\\Splits\\ch3.lss</SplitsFile>"
			    "</RecentSplits><RecentLayouts /></Settings>";
			const bool parsed = parse_recent_splits( text, recent ) && recent.size( ) == 3 &&
			                    recent[ 0 ].m_path == "C:\\Splits\\ch3.lss" && recent[ 0 ].m_category == "Chapter 3" &&
			                    recent[ 1 ].m_game == "Celeste";
			const bool refused = !parse_recent_splits( "<Settings />", recent ) &&
			                     !parse_recent_splits( "nope", recent );

			// a folder whose settings.cfg lists a Portal 2 file that is there,
			// one that isn't and another game's: the first becomes a page, and
			// the folder is remembered.
			TempFolder        folder{ "livesplit_import_recent" };
			const std::string splits = folder.file( "Chapter 1.lss" );

			const std::string listed =
			    "<Settings><RecentSplits><SplitsFile gameName=\"Portal 2\" categoryName=\"Chapter 1\">" + splits +
			    "</SplitsFile><SplitsFile gameName=\"Portal 2\" categoryName=\"x\">" + folder.file( "gone.lss" ) +
			    "</SplitsFile><SplitsFile gameName=\"Celeste\" categoryName=\"Any%\">" + splits +
			    "</SplitsFile></RecentSplits></Settings>";
			if( !write_file( folder.file( "settings.cfg" ), listed ) ||
			    !write_file( splits, read_text( fixture_path( "fixtures/livesplit/chapter1_history.lss" ) ) ) )
				return false;

			TestClient       client;
			Store&           store  = client.store( );
			LivesplitImport& import = client.get< LivesplitImport >( );

			if( !store.open( folder.path( ) ) || !client.start< fullgame::Timer, LivesplitImport >( ) ||
			    !import.read_recent( folder.path( ) ) )
				return false;

			const auto deadline = std::chrono::steady_clock::now( ) + std::chrono::seconds{ 10 };
			while( ( import.*g_pages ).size( ) == 0 && std::chrono::steady_clock::now( ) < deadline ) {
				client.frame( );
				std::this_thread::sleep_for( std::chrono::milliseconds{ 5 } );
			}

			const bool found = ( import.*g_pages ).size( ) == 1 &&
			                   shown_page( import ).m_category == fullgame::find_category( "sp_ch1", false ) &&
			                   std::strcmp( client.config( ).text( client.config( ).find( folder_setting ) ), folder.path( ) ) == 0;

			return parsed && refused && found;
		}

		long long milliseconds( std::chrono::steady_clock::duration duration ) {
			return static_cast< long long >(
			    std::chrono::duration_cast< std::chrono::milliseconds >( duration ).count( ) );
		}

		// a long history: 5,000 attempts read, built and written on the
		// worker threads, with the game thread's part short.
		bool test_big_file( ) {
			// a splits file of 5000 attempts, on disk.
			const fullgame::category_t& category = *fullgame::find_category( "sp", false );
			route_t                     route;
			category_route( category, false, route );
			std::vector< made_attempt_t > made;

			constexpr std::size_t count = 5000;
			for( std::size_t index = 0; index < count; ++index )
				made.push_back( { 1600000000 + static_cast< std::int64_t >( index ) * 600,
				                  index % 50 == 49 ? route.m_count : ( index * 7 ) % 20 } );

			const std::string text = make_lss( "Single Player", nullptr, route, made, 2000 );

			TempFolder       folder{ "livesplit_import_big" };
			TestClient       client;
			Store&           store  = client.store( );
			LivesplitImport& import = client.get< LivesplitImport >( );

			const std::string file = folder.file( "big.lss" );
			if( !write_file( file, text ) || !store.open( folder.path( ) ) ||
			    !client.start< fullgame::Timer, LivesplitImport >( ) )
				return false;

			const auto  start = std::chrono::steady_clock::now( );
			lss_run_t   run;
			std::string problem;

			if( !read_lss( file, run, problem ) )
				return false;

			const auto read = std::chrono::steady_clock::now( );

			// the game thread: the review and starting the import.
			const bool reviewed = import.review( std::move( run ), "big.lss", file.c_str( ) ) && import.apply( );
			const auto handed   = std::chrono::steady_clock::now( );
			import.finish_apply( );

			if( !flush( store, folder.path( ) ) )
				return false;

			const auto done = std::chrono::steady_clock::now( );

			chamber_stats_t stats{ };
			store.chamber( category.m_first_map, "fullgame:sp", stats );
			std::printf( "    5000 attempts: read %lld ms, game thread %lld ms, built and written %lld ms\n",
			             milliseconds( read - start ), milliseconds( handed - read ), milliseconds( done - handed ) );

			return reviewed && stats.m_attempts == count && stats.m_finished == count / 50 &&
			       milliseconds( handed - read ) < 500 && milliseconds( done - start ) < 20000;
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
		    { "livesplit import history file", test_history_file },
		    { "livesplit import attempts in the store", test_attempts_store },
		    { "livesplit import several files", test_several_files },
		    { "livesplit import recent splits", test_recent_splits },
		    { "livesplit import big file", test_big_file },
		};
	}

	// livesplit import tests go here, in this file only.
	const add_tests_t add{ tests };
}
