#include "boards/board_import.h"
#include "boards/boards.h"
#include "config.h"
#include "files.h"
#include "leaderboard.h"
#include "store.h"
#include "store_schema.h"
#include "test_support.h"
#include "ticks.h"
#include "tests.h"
#include "text.h"
#include "screen_input.h"
#include "triggers/triggers.h"
#include "ui.h"
#include "boards_test_support.h"

#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <ctime>
#include <filesystem>
#include <string>
#include <system_error>
#include <utility>
#include <vector>

namespace p2sr::tests {
	namespace {
		// --- the first start's import ---

		// a made-up player; the recorded answers below are public board data.
		constexpr const char*   import_profile = "76561198000000042";
		constexpr std::uint64_t import_steam_id{ 76561198000000042ULL };

		// the player's scores in the boards' format: Turret Intro and the
		// coop Laser Crusher as their recorded changelogs end, and Ricochet,
		// whose newest run's segments are the recorded segments_264232.json.
		constexpr const char* import_scores =
		    R"([{"map_id":"47756","score":1475,"timestamp":"2026-10-24T14:48:15","changelog_id":366394,"is_multiplayer":false,"rank":1},)"
		    R"({"map_id":"47751","score":1631,"timestamp":"2026-09-01T18:00:00","changelog_id":264232,"is_multiplayer":false,"rank":40},)"
		    R"({"map_id":"52740","score":3753,"timestamp":"2025-01-05T10:00:00","changelog_id":131881,"is_multiplayer":true,"rank":3}])";

		// Ricochet's changelog in the boards' format: the run with segments,
		// and an older one the boards read none for.
		constexpr const char* import_ricochet_changes =
		    R"([{"id":264232,"timestamp":"2026-09-01T18:00:00","profile_number":"76561198000000042","score":1631,"map_id":"47751","demo_id":90001,"banned":false,"verified":true},)"
		    R"({"id":264001,"timestamp":"2026-08-20T12:00:00","profile_number":"76561198000000042","score":1702,"map_id":"47751","demo_id":90000,"banned":false,"verified":true}])";

		struct import_network_t {
			std::string m_urls;  // every URL asked for, one per line
			int         m_requests{ };
			bool        m_online{ true };
			bool        m_coop_fails{ };  // the coop changelog answers 500
		};

		os::http_response_t import_transport( void* context, const os::http_request_t& request ) {
			auto* network = static_cast< import_network_t* >( context );
			++network->m_requests;
			network->m_urls += std::string{ request.m_url } + "\n";

			os::http_response_t response{ };

			if( !network->m_online )
				return response;

			const std::string url{ request.m_url };
			std::string       body;

			if( url.find( "/profile/scores/" + std::string{ import_profile } ) != std::string::npos )
				body = import_scores;
			else if( url.find( "/changelog?" ) != std::string::npos &&
			         url.find( "chamber=47756" ) != std::string::npos )
				body = fixture( "changelog_sp_47756.json" );
			else if( url.find( "/changelog?" ) != std::string::npos &&
			         url.find( "chamber=47751" ) != std::string::npos )
				body = import_ricochet_changes;
			else if( url.find( "/changelog?" ) != std::string::npos &&
			         url.find( "chamber=52740" ) != std::string::npos && !network->m_coop_fails )
				body = fixture( "changelog_coop_52740.json" );
			else if( url.find( "/changelog/264232/segments" ) != std::string::npos )
				body = fixture( "segments_264232.json" );
			else if( url.find( "/segments" ) != std::string::npos )
				body = "null";

			if( body.empty( ) ) {
				response.m_status = os::http_status_t::http_error;
				response.m_code   = 500;

				return response;
			}

			request.m_sink( request.m_sink_context, body.data( ), body.size( ) );
			response.m_status   = os::http_status_t::ok;
			response.m_code     = 200;
			response.m_received = body.size( );

			return response;
		}

		// every toast the import shows and how far it said it is, kept for the test to read.
		void keep_toast( void* context, const char* text, toast_t kind );
		void keep_progress( void* context, const char* text, float share );

		struct import_rig_t {
			TempFolder                                       m_folder{ "board_import" };
			Store                                            m_store;
			Config                                           m_config;
			import_network_t                                 m_network;
			Leaderboard                                      m_leaderboard;
			boards::Boards                                   m_boards;
			std::vector< std::pair< std::string, toast_t > > m_toasts;
			std::vector< std::pair< std::string, float > >   m_progress;

			~import_rig_t( ) {
				m_boards.remove( );
				m_leaderboard.remove( );
				m_store.close( );
			}

			// Ricochet's set is the player's own file, so its segments match.
			bool start( ) {
				g_board_now = static_cast< std::int64_t >( std::time( nullptr ) );
				triggers::trigger_set_t set;
				const std::string       path = triggers::user_path( m_folder.path( ), "sp_a2_ricochet" );
				std::error_code         error;
				std::filesystem::create_directories( std::filesystem::u8path( path ).parent_path( ), error );

				if( !ricochet_set( set ) || !write_file( path, triggers::write_set( set ) ) ||
				    !m_store.open( m_folder.path( ) ) )
					return false;

				m_leaderboard.set_transport( import_transport, &m_network );
				m_leaderboard.set_clock( board_clock, nullptr );

				return m_leaderboard.install( m_config, m_store, m_folder.path( ) ) && start_boards( 1 );
			}

			// interval_ms is the pause between two of the import's requests.
			bool start_boards( std::int64_t interval_ms ) {
				boards::boards_sources_t sources{ };
				sources.m_leaderboard = &m_leaderboard;
				sources.m_config      = &m_config;
				sources.m_clock       = &board_clock_plain;
				sources.m_store       = &m_store;
				sources.m_user_data   = m_folder.path( );
				sources.m_toast       = keep_toast;
				sources.m_progress    = keep_progress;

				sources.m_toast_context      = this;
				sources.m_import_interval_ms = interval_ms;
				sources.m_first_import       = true;

				if( !m_boards.install( sources ) )
					return false;

				m_boards.switch_to( true );
				return true;
			}

			// the game quits, and starts again some seconds later.
			bool restart( std::int64_t seconds, std::int64_t interval_ms ) {
				m_boards.remove( );
				g_board_now += seconds;

				return start_boards( interval_ms );
			}

			// how many of the URLs asked for have this in them.
			std::size_t asked( const char* part ) const {
				std::size_t count{ };
				for( std::size_t at = 0; ( at = m_network.m_urls.find( part, at ) ) != std::string::npos; ++at )
					++count;

				return count;
			}

			bool import_over( ) const {
				return !m_boards.board_import( ).running( );
			}

			bool wait_import( ) {
				return wait_until( m_boards, [ this ] { return import_over( ); } );
			}

			bool import_over_a_second_later( ) const {
				++g_board_now;
				return import_over( );
			}

			// offline: the boards and then the import ask for the same scores, and the second request waits
			// (Leaderboard::ask_again_after). so a second passes with each look.
			bool wait_failed_import( ) {
				return wait_until( m_boards, [ this ] { return import_over_a_second_later( ); } );
			}

			std::int64_t count( const char* sql ) const {
				return query_number( m_folder.file( store_file_name ), sql );
			}
		};

		void keep_toast( void* context, const char* text, toast_t kind ) {
			static_cast< import_rig_t* >( context )->m_toasts.emplace_back( text, kind );
		}

		void keep_progress( void* context, const char* text, float share ) {
			static_cast< import_rig_t* >( context )->m_progress.emplace_back( text, share );
		}

		// it only ever goes on, chamber by chamber, says nothing twice, and ends with an empty text.
		bool progress_goes_on( const import_rig_t& rig ) {
			const auto& told  = rig.m_progress;
			bool        grows = told.size( ) > 4;

			for( std::size_t index = 1; grows && index + 1 < told.size( ); ++index )
				grows = told[ index ].second > told[ index - 1 ].second && told[ index ].second <= 1.0f;

			return grows && told[ 0 ].first == "Importing your times" && told[ 0 ].second == 0.0f &&
			       told[ 1 ].first == "Importing your times · 0 / 3 chambers" && told.back( ).first.empty( );
		}

		// the changelog runs the boards count, as the import reads them.
		std::size_t recorded_runs( const char* name ) {
			const std::string                    body = fixture( name );
			std::vector< leaderboard::change_t > changes;
			leaderboard::parse_changelog( body.data( ), body.size( ), changes );

			return changes.size( );
		}

		// the imported PBs are the board's, each the chamber's PB with no local run.
		bool imported_pbs( import_rig_t& rig ) {
			chamber_stats_t stats{ };

			return rig.m_store.chamber( "sp_a2_turret_intro", "cm", stats ) &&
			       stats.m_board_pb_ticks == ticks_from_centiseconds( 1475, default_interval_per_tick ) &&
			       stats.m_pb_ticks == stats.m_board_pb_ticks && stats.m_local_pb_ticks == no_time &&
			       rig.m_store.chamber( "mp_coop_paint_longjump_intro", "cm", stats ) &&
			       stats.m_board_pb_ticks == ticks_from_centiseconds( 3753, default_interval_per_tick ) &&
			       rig.m_store.chamber( "sp_a2_ricochet", "cm", stats ) &&
			       stats.m_board_pb_ticks == ticks_from_centiseconds( 1631, default_interval_per_tick );
		}

		// the history: every counted run, newest first, each with the one it replaced.
		bool imported_histories( import_rig_t& rig, std::size_t turret_runs ) {
			pb_t              history[ max_store_history ]{ };
			const std::size_t turret = rig.m_store.pb_history( "sp_a2_turret_intro", "cm", history, max_store_history );

			return turret_runs > 1 && turret == turret_runs && history[ 0 ].m_board &&
			       history[ 0 ].m_ticks == ticks_from_centiseconds( 1475, default_interval_per_tick ) &&
			       history[ 0 ].m_previous_ticks == history[ 1 ].m_ticks &&
			       history[ turret - 1 ].m_previous_ticks == no_time &&
			       rig.m_store.pb_history( "sp_a2_ricochet", "cm", history, max_store_history ) == 2 &&
			       history[ 1 ].m_ticks == ticks_from_centiseconds( 1702, default_interval_per_tick );
		}

		// the golds: Ricochet's four splits from its run's segments, and the segment to the finish; they add up to
		// its time.
		bool imported_golds( import_rig_t& rig ) {
			split_t            golds[ max_store_splits ]{ };
			const char* const  names[]{ "Door Trigger", "Cube Area", "Catapult Trigger", "Ending Area", "Flags" };
			const std::int32_t segments[]{ 372, 188, 186, 162, 71 };

			bool gold = rig.m_store.gold_splits( "sp_a2_ricochet", "cm", golds, max_store_splits ) == 5;

			for( std::size_t index = 0; gold && index < 5; ++index )
				gold = text_is( golds[ index ].m_name, names[ index ] ) && golds[ index ].m_ticks == segments[ index ];

			return gold;
		}

		// the import only reads: the scores, three changelogs and Ricochet's two runs' segments (Turret Intro and the
		// coop chamber have no split rules). lines gets how many URLs were asked.
		bool import_only_reads( const import_network_t& network, std::size_t& lines ) {
			bool reads = network.m_urls.find( "/changelog/264232/segments" ) != std::string::npos &&
			             network.m_urls.find( "/changelog/264001/segments" ) != std::string::npos;

			lines = 0;

			for( std::size_t start = 0, end = 0; ( end = network.m_urls.find( '\n', start ) ) != std::string::npos;
			     start = end + 1, ++lines ) {
				const std::string url = network.m_urls.substr( start, end - start );
				reads                 = reads && ( url.find( "/profile/scores/" ) != std::string::npos ||
                                   url.find( "/changelog" ) != std::string::npos );
			}

			return reads && lines == 6;
		}

		// Settings imports again without doubling anything, and the next start imports nothing.
		bool import_repeats_without_doubles( import_rig_t& rig, std::int64_t history_rows ) {
			const bool again = rig.m_boards.import_again( ) && rig.wait_import( ) &&
			                   rig.m_boards.board_import( ).state( ) == boards::import_state_t::done;
			flush( rig.m_store );
			const bool once = again && rig.count( "select count( * ) from board_pbs" ) == 3 &&
			                  rig.count( "select count( * ) from pb_history" ) == history_rows &&
			                  rig.count( "select count( * ) from golds" ) == 5;

			// the same Steam ID again (the next start) imports nothing.
			const int requests = rig.m_network.m_requests;
			rig.m_boards.set_steam_id( import_steam_id );
			rig.m_boards.poll( );
			const bool not_again = !rig.m_boards.board_import( ).running( ) && rig.m_network.m_requests == requests;

			return once && not_again;
		}

		// once the game tells the Steam ID, the board PBs, history and golds are imported into the store and
		// toasted, only ever reading. a second import keeps one copy of each, and a restart doesn't import.
		bool test_boards_import( ) {
			import_rig_t rig;

			if( !rig.start( ) )
				return false;

			// nothing is asked until the game tells the Steam ID; then the import runs to its end.
			const bool quiet = rig.m_network.m_requests == 0 && !rig.m_boards.board_import( ).running( );
			rig.m_boards.set_steam_id( import_steam_id );

			if( !rig.m_boards.board_import( ).running( ) || !rig.wait_import( ) ||
			    rig.m_boards.board_import( ).state( ) != boards::import_state_t::done )
				return false;

			flush( rig.m_store );

			const bool pbs = imported_pbs( rig );

			const std::size_t turret_runs = recorded_runs( "changelog_sp_47756.json" );
			const std::size_t coop_runs   = recorded_runs( "changelog_coop_52740.json" );
			const bool        histories   = imported_histories( rig, turret_runs );
			const bool        gold        = imported_golds( rig );

			// marked as from the boards.
			const auto history_rows = static_cast< std::int64_t >( turret_runs + coop_runs + 2 );
			const bool sources      = rig.count( "select count( * ) from board_pbs" ) == 3 &&
			                     rig.count( "select count( * ) from pb_history where source = 1" ) == history_rows &&
			                     rig.count( "select count( * ) from pb_history where source = 0" ) == 0 &&
			                     rig.count( "select count( * ) from golds where source = 1" ) == 5;

			std::size_t lines{ };
			const bool  reads = import_only_reads( rig.m_network, lines );

			// one toast, the summary of what came in, and the import is remembered.
			char summary[ 128 ]{ };
			boards::format_import_summary( 3, 5, static_cast< std::size_t >( history_rows ), summary,
			                               sizeof( summary ) );
			const bool toasts = rig.m_toasts.size( ) == 1 && rig.m_toasts[ 0 ].first == summary &&
			                    rig.m_toasts[ 0 ].second == toast_t::success;
			const bool progress = progress_goes_on( rig );
			const bool marked   = text_is( rig.m_config.text( rig.m_config.find( boards::Boards::imported_setting ) ),
			                               import_profile );

			const bool repeats = import_repeats_without_doubles( rig, history_rows );

			const bool passed = quiet && pbs && histories && gold && sources && reads && toasts && progress && marked && repeats;
			if( !passed ) {
				std::printf(
				    "    import: quiet %d pbs %d histories %d gold %d sources %d reads %d (%u) toasts %d progress %d "
				    "marked %d repeats %d\n",
				    quiet, pbs, histories, gold, sources, reads, static_cast< unsigned >( lines ), toasts, progress,
				    marked, repeats );
			}

			return passed;
		}

		// a local run that beats an imported time wins: the timer's PB is
		// the local one and the gold it beat is the player's own.
		bool test_boards_import_local_wins( ) {
			import_rig_t rig;

			if( !rig.start( ) )
				return false;

			// import, then finish a faster run of Ricochet locally.
			rig.m_boards.set_steam_id( import_steam_id );

			if( !rig.wait_import( ) || rig.m_boards.board_import( ).state( ) != boards::import_state_t::done )
				return false;

			attempt_t attempt{ };
			copy_text( attempt.m_map, "sp_a2_ricochet" );
			copy_text( attempt.m_category, "cm" );
			attempt.m_result     = attempt_result_t::finished;
			attempt.m_ticks      = 900;
			attempt.m_started_at = g_board_now;
			const split_t splits[]{
			    { "Door Trigger", 360 }, { "Cube Area", 560 }, { "Catapult Trigger", 750 }, { "Ending Area", 900 } };
			rig.m_store.record_attempt( attempt, splits, 4 );
			flush( rig.m_store );

			// the local run is the PB, and its splits the golds.
			chamber_stats_t stats{ };
			split_t         golds[ max_store_splits ]{ };

			return rig.m_store.chamber( "sp_a2_ricochet", "cm", stats ) && stats.m_pb_ticks == 900 &&
			       stats.m_local_pb_ticks == 900 &&
			       stats.m_board_pb_ticks == ticks_from_centiseconds( 1631, default_interval_per_tick ) &&
			       rig.m_store.gold_splits( "sp_a2_ricochet", "cm", golds, max_store_splits ) == 5 &&
			       golds[ 0 ].m_ticks == 360 && golds[ 1 ].m_ticks == 188 &&
			       rig.count( "select source from golds where name = 'Door Trigger'" ) == 0 &&
			       rig.count( "select source from golds where name = 'Cube Area'" ) == 1;
		}

		// the local run is as it was recorded, and nothing of the board's is stored.
		bool local_run_untouched( import_rig_t& rig ) {
			flush( rig.m_store );
			chamber_stats_t stats{ };
			pb_t            history[ 4 ]{ };

			return rig.m_store.chamber( "sp_a2_turret_intro", "cm", stats ) && stats.m_pb_ticks == 1000 &&
			       stats.m_board_pb_ticks == no_time &&
			       rig.m_store.pb_history( "sp_a2_turret_intro", "cm", history, 4 ) == 1 && !history[ 0 ].m_board &&
			       !rig.m_store.chamber( "sp_a2_ricochet", "cm", stats ) &&
			       rig.count( "select count( * ) from board_pbs" ) == 0 &&
			       rig.count( "select count( * ) from pb_history where source = 1" ) == 0 &&
			       rig.count( "select count( * ) from golds" ) == 0;
		}

		// a failed request (offline, or one changelog midway) stops the import with nothing written and a toast,
		// and the next start tries again. the Leaderboards row off cancels it the same way.
		bool test_boards_import_failed( ) {
			import_rig_t rig;

			if( !rig.start( ) )
				return false;

			// a local run, so "as it was" isn't just empty.
			attempt_t attempt{ };
			copy_text( attempt.m_map, "sp_a2_turret_intro" );
			copy_text( attempt.m_category, "cm" );
			attempt.m_result     = attempt_result_t::finished;
			attempt.m_ticks      = 1000;
			attempt.m_started_at = g_board_now;
			rig.m_store.record_attempt( attempt, nullptr, 0 );
			flush( rig.m_store );

			const auto untouched = [ & ] { return local_run_untouched( rig ); };

			const auto unmarked = [ & ] {
				return text_is( rig.m_config.text( rig.m_config.find( boards::Boards::imported_setting ) ), "" );
			};

			rig.m_network.m_online = false;
			rig.m_boards.set_steam_id( import_steam_id );
			const bool offline = rig.wait_failed_import( ) &&
			                     rig.m_boards.board_import( ).state( ) == boards::import_state_t::failed &&
			                     untouched( ) && unmarked( ) && !rig.m_toasts.empty( ) &&
			                     rig.m_toasts.back( ).second == toast_t::warning;

			// back online, but the coop chamber's changelog fails after the scores and two changelogs came in. the button
			// asks at once: the clock stands still.
			rig.m_network.m_online     = true;
			rig.m_network.m_coop_fails = true;
			const std::size_t toasts   = rig.m_toasts.size( );
			const bool        midway   = rig.m_boards.import_again( ) && rig.wait_import( ) &&
			                    rig.m_boards.board_import( ).state( ) == boards::import_state_t::failed &&
			                    rig.m_network.m_urls.find( "chamber=52740" ) != std::string::npos && untouched( ) &&
			                    unmarked( ) && rig.m_toasts.size( ) == toasts + 1 &&
			                    rig.m_toasts.back( ).second == toast_t::warning && rig.m_progress.back( ).first.empty( );

			// switched off while it runs: cancelled, nothing written.
			rig.m_network.m_coop_fails = false;
			const bool started         = rig.m_boards.import_again( ) && rig.m_boards.board_import( ).running( );
			rig.m_boards.switch_to( false );
			const bool cancelled = started && !rig.m_boards.board_import( ).running( ) &&
			                       rig.m_boards.board_import( ).state( ) != boards::import_state_t::done &&
			                       rig.m_progress.back( ).first.empty( ) && untouched( ) &&
			                       !rig.m_boards.import_again( ) && unmarked( );

			if( !( offline && midway && cancelled ) )
				std::printf( "    import failed: offline %d midway %d cancelled %d\n", offline, midway, cancelled );

			return offline && midway && cancelled;
		}

		// a game that quits in the middle of an import goes on with it at the next start, hours later: the segments aren't
		// asked for again, and it ends with all of the player's data.
		bool test_boards_import_goes_on( ) {
			import_rig_t rig;
			if( !rig.start( ) )
				return false;

			const auto ricochet_done = [ & ] { return rig.m_boards.board_import( ).chambers_done( ) == 2; };
			const auto begun         = [ & ] {
                return std::string{ rig.m_config.text( rig.m_config.find( boards::Boards::begun_setting ) ) };
			};

			// two of the three chambers are in when it quits.
			rig.m_boards.set_steam_id( import_steam_id );
			const bool quit = wait_until( rig.m_boards, ricochet_done ) && rig.m_boards.board_import( ).running( );
			const bool kept = rig.restart( 3 * 60 * 60, 1 ) && !begun( ).empty( );

			// the next start.
			rig.m_boards.set_steam_id( import_steam_id );
			const bool goes_on = rig.m_boards.board_import( ).running( ) && rig.wait_import( ) &&
			                     rig.m_boards.board_import( ).state( ) == boards::import_state_t::done;
			flush( rig.m_store );
			const bool whole = imported_golds( rig ) && imported_pbs( rig ) && begun( ).empty( ) &&
			                   rig.asked( "/segments" ) == 2 && rig.asked( "/profile/scores/" ) == 2;

			// one the player starts goes on too, and what came in just before needs none of the pauses, a minute each.
			const bool asked = rig.m_boards.import_again( ) && rig.wait_import( );
			const bool again = asked && rig.m_boards.import_again( ) && rig.restart( 1, 60 * 1000 );
			rig.m_boards.set_steam_id( import_steam_id );
			const bool at_once = again && rig.m_boards.board_import( ).running( ) && rig.wait_import( );

			// a finished one doesn't start again.
			const bool over = rig.restart( 1, 1 );
			rig.m_boards.set_steam_id( import_steam_id );
			const bool finished = over && !rig.m_boards.board_import( ).running( );

			const bool passed = quit && kept && goes_on && whole && at_once && finished;
			if( !passed ) {
				std::printf( "    import goes on: quit %d kept %d goes on %d whole %d at once %d finished %d\n", quit, kept,
				             goes_on, whole, at_once, finished );
			}

			return passed;
		}

		// the summary toast counts each kind, in the singular for one.
		bool test_import_summary( ) {
			char text[ 128 ]{ };
			boards::format_import_summary( 54, 120, 310, text, sizeof( text ) );
			const bool many = text_is( text, "Imported from the boards: 54 PBs, 120 golds and 310 PB history entries" );
			boards::format_import_summary( 1, 1, 1, text, sizeof( text ) );

			return many && text_is( text, "Imported from the boards: 1 PB, 1 gold and 1 PB history entry" );
		}

		constexpr test_t tests[]{
		    { "boards import on the first start", test_boards_import },
		    { "boards import goes on after a quit", test_boards_import_goes_on },
		    { "boards import: a local better time wins", test_boards_import_local_wins },
		    { "boards import fails closed", test_boards_import_failed },
		    { "boards import summary", test_import_summary },
		};
	}

	const add_tests_t add{ tests };
}
