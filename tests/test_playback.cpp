#include "boards/board_runs.h"
#include "boards/boards.h"
#include "boards/demo_watch.h"
#include "boards/playback.h"
#include "demos/demos.h"
#include "menus/menu_screen.h"
#include "events.h"
#include "files.h"
#include "leaderboard.h"
#include "store.h"
#include "test_support.h"
#include "ticks.h"
#include "tests.h"
#include "text.h"
#include "screen_input.h"
#include "triggers/triggers.h"
#include "ui.h"
#include "boards_test_support.h"

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <string>
#include <thread>
#include <vector>

namespace p2sr::tests {
	namespace {
		// polls until no demo downloads.
		void wait_download( boards::Boards& boards ) {
			for( int attempt = 0; attempt < 500 && boards.downloading( ); ++attempt ) {
				boards.poll( );
				std::this_thread::sleep_for( std::chrono::milliseconds{ 10 } );
			}
		}

		// Watch on the coop run's runner plays that file under that title.
		bool watch_plays( boards_rig_t& rig, std::int32_t runner, const char* file, const char* title ) {
			if( !rig.m_boards.watch( "mp_coop_doors", 0, runner ) )
				return false;

			wait_download( rig.m_boards );

			return rig.m_log.m_played.find( file ) != std::string::npos &&
			       rig.m_log.m_title.find( title ) != std::string::npos;
		}

		// switching sides changes to that file.
		bool side_changes_to( boards_rig_t& rig, const char* file ) {
			rig.m_log.m_switched.clear( );

			if( !rig.m_boards.switch_side( rig.m_log.m_played.c_str( ) ) )
				return false;

			const bool changed = wait_until( rig.m_boards, [ & ] { return !rig.m_log.m_switched.empty( ); } );

			return changed && rig.m_log.m_switched.find( file ) != std::string::npos;
		}

		// the ghost raced for that robot comes from that file.
		bool ghost_is( boards_rig_t& rig, robot_t robot, const char* file ) {
			char       path[ 512 ]{ };
			const bool ready = wait_until( rig.m_boards, [ & ] {
				return rig.m_boards.run_demo( "mp_coop_doors", timer::comparison_t::world_record, robot, path,
				                              sizeof( path ) ) == boards::run_status_t::ready;
			} );

			return ready && std::strstr( path, file ) != nullptr;
		}

		// a solo run: Watch downloads it and plays it, Video opens its page.
		bool watch_solo_run( boards_rig_t& rig ) {
			cm::board_entry_t   entry{ no_time, 0 };
			const std::uint32_t revision = rig.m_boards.revision( );
			rig.m_boards.lookup( "sp_a1_intro3", entry );

			if( !wait_revision( rig.m_boards, revision ) )
				return false;

			// one download at a time.
			const bool started = rig.m_boards.watch( "sp_a1_intro3", 0, 0 ) && rig.m_boards.downloading( ) &&
			                     !rig.m_boards.watch( "sp_a1_intro3", 1, 0 );

			// the demo lands in the cache and plays, titled by chamber and runner.
			wait_download( rig.m_boards );

			const bool played = !rig.m_boards.downloading( ) &&
			                    rig.m_log.m_played.find( "demo_cache" ) != std::string::npos &&
			                    rig.m_log.m_played.find( "board_166711.dem" ) != std::string::npos &&
			                    rig.m_log.m_title.find( "Portal Gun" ) != std::string::npos &&
			                    rig.m_log.m_title.find( "i spider" ) != std::string::npos;

			// Video opens the run's page; no row or runner, nothing.
			const bool video = rig.m_boards.watch_video( "sp_a1_intro3", 0, 0 ) &&
			                   rig.m_log.m_url == "https://www.youtube.com/watch?v=F_VBWvTGH2M&t=23s" &&
			                   !rig.m_boards.watch_video( "sp_a1_intro3", 99, 0 ) &&
			                   !rig.m_boards.watch_video( "sp_a1_intro3", 0, 1 ) &&
			                   !rig.m_boards.watch( "sp_a1_intro3", -1, 0 );

			// a run without a demo can't be watched.
			auto board                          = long_board( 20 );
			board[ 1 ].m_runners[ 0 ].m_demo_id = 0;
			rig.m_boards.set_board( "sp_a1_intro4", board, board_status_t::ok, leaderboard::source_t::new_boards,
			                        g_board_now );
			const bool no_demo = !rig.m_boards.watch( "sp_a1_intro4", 1, 0 );

			return started && played && video && no_demo;
		}

		bool says_side_missing( boards_rig_t& rig ) {
			char label[ 64 ];
			char note[ 96 ];
			rig.m_boards.other_side( rig.m_log.m_played.c_str( ), label, sizeof( label ), note, sizeof( note ) );

			return text_is( note, "The board didn't send the other side's demo" );
		}

		// a coop run: each button plays its runner's demo, and switching sides plays the partner's.
		bool watch_coop_run( boards_rig_t& rig ) {
			// the run's segments come with its demo, for its watched splits.
			// follows into the cache. the run's segments come with it, for its
			// watched splits.
			const std::string                         coop = fixture( "map_coop_47825.json" );
			std::vector< leaderboard::board_entry_t > runs;

			const bool parsed = leaderboard::parse_coop_board( coop.data( ), coop.size( ), runs );
			rig.m_boards.set_board( "mp_coop_doors", runs, board_status_t::ok, leaderboard::source_t::new_boards,
			                        g_board_now );
			rig.m_network.m_segments    = fixture( "segments_370127.json" );
			rig.m_network.m_segments_id = parsed ? std::to_string( runs[ 0 ].m_runners[ 0 ].m_changelog_id ) : "";

			const bool sides = parsed && watch_plays( rig, 0, "board_111781.dem", "Blue: Rex" ) &&
			                   watch_plays( rig, 1, "board_111780.dem", "Orange: hero" ) &&
			                   !rig.m_boards.watch( "mp_coop_doors", 4, 0 ) &&
			                   !rig.m_boards.watch( "mp_coop_doors", 0, 2 );

			std::vector< leaderboard::segment_t > segments;

			// the other side of the run that plays, and the watched run's splits.
			char       label[ 96 ];
			char       note[ 64 ];
			const bool other =
			    rig.m_boards.other_side( rig.m_log.m_played.c_str( ), label, sizeof( label ), note, sizeof( note ) ) &&
			    text_is( label, "Blue: Rex" ) &&
			    !rig.m_boards.other_side( "another.dem", label, sizeof( label ), note, sizeof( note ) ) &&
			    text_is( label, "" ) && !rig.m_boards.switch_side( "another.dem" ) &&
			    rig.m_boards.watched_run( rig.m_log.m_played.c_str( ), segments ) > 0 && segments.size( ) == 9 &&
			    rig.m_boards.watched_run( "another.dem", segments ) == no_time && segments.empty( );
			// switch to the partner, then back.
			const bool first = side_changes_to( rig, "board_111781.dem" ) &&
			                   rig.m_log.m_title.find( "Blue: Rex" ) != std::string::npos;
			rig.m_log.m_played = rig.m_log.m_switched;

			const bool back = side_changes_to( rig, "board_111780.dem" );
			if( !other || !first || !back )
				return false;

			// the other side's demo never comes: the playing one stays, and the note says why.
			runs[ 0 ].m_runners[ 0 ].m_demo_id = 555;
			runs[ 0 ].m_runners[ 1 ].m_demo_id = 556;
			rig.m_network.m_missing            = "556";
			rig.m_boards.set_board( "mp_coop_doors", runs, board_status_t::ok, leaderboard::source_t::new_boards,
			                        g_board_now );
			rig.m_log.m_switched.clear( );
			const bool missing = watch_plays( rig, 0, "board_555.dem", "Blue: Rex" ) &&
			                     rig.m_boards.switch_side( rig.m_log.m_played.c_str( ) ) &&
			                     wait_until( rig.m_boards, [ & ] { return says_side_missing( rig ); } ) &&
			                     rig.m_log.m_switched.empty( );

			// pressed again it is asked for at once, and plays.
			rig.m_network.m_missing.clear( );

			return sides && missing && side_changes_to( rig, "board_556.dem" );
		}

		// the ghost raced against the run is the demo of the same robot.
		bool coop_ghosts_match( boards_rig_t& rig ) {
			const std::string                         coop = fixture( "map_coop_47825.json" );
			std::vector< leaderboard::board_entry_t > runs;
			leaderboard::parse_coop_board( coop.data( ), coop.size( ), runs );
			rig.m_boards.set_board( "mp_coop_doors", runs, board_status_t::ok, leaderboard::source_t::new_boards,
			                        g_board_now );
			return ghost_is( rig, robot_t::blue, "board_111781.dem" ) &&
			       ghost_is( rig, robot_t::orange, "board_111780.dem" );
		}

		// Watch downloads into the demo cache and plays what arrived; a row without a demo does nothing.
		bool test_boards_watch( ) {
			boards_rig_t rig;

			return rig.start( ) && watch_solo_run( rig ) && watch_coop_run( rig ) && coop_ghosts_match( rig );
		}

		// A friend at place 19 is outside the panel. Resolve the demo by id
		// on the selected map, even if the board has changed in the meantime.
		bool test_boards_watch_friend( ) {
			boards_rig_t rig;

			if( !rig.start( ) )
				return false;

			// a board of twenty places.
			const char* map = "sp_a1_intro4";
			rig.m_boards.set_board( map, long_board( 20 ), board_status_t::ok, leaderboard::source_t::new_boards,
			                        g_board_now );

			const auto* entries = rig.m_boards.entries( map );
			if( !entries || entries->size( ) != 20 )
				return false;

			// place 19's demo plays, on that map only.
			const auto demo       = ( *entries )[ 18 ].m_runners[ 0 ].m_demo_id;
			const auto downloaded = [ & ] { return !rig.m_boards.downloading( ); };

			if( rig.m_boards.watch_demo( "sp_a1_intro3", demo ) || !rig.m_boards.watch_demo( map, demo ) ||
			    !wait_until( rig.m_boards, downloaded ) ||
			    rig.m_log.m_played.find( "board_518.dem" ) == std::string::npos )
				return false;

			// the board changes and the run is gone from it: nothing to play.
			rig.m_boards.set_board( map, long_board( 10 ), board_status_t::ok, leaderboard::source_t::new_boards,
			                        g_board_now );

			return !rig.m_boards.watch_demo( map, demo );
		}

		// Watch PB demo: the player's board run, unless the local PB is
		// as fast; the local one stands in when its demo can't be downloaded.
		bool test_boards_watch_own( ) {
			boards_rig_t rig;

			if( !rig.start( ) )
				return false;

			// the player is third on the board.
			const auto board = long_board( 20 );
			rig.m_boards.set_steam_id( 10003 );
			rig.m_boards.set_board( "sp_a1_intro4", board, board_status_t::ok, leaderboard::source_t::new_boards,
			                        g_board_now );

			// a local PB as fast or faster, or no board time, plays nothing from the boards.
			const std::int32_t ticks      = ticks_from_centiseconds( board[ 2 ].m_score, default_interval_per_tick );
			const auto         downloaded = [ & ] { return !rig.m_boards.downloading( ); };
			const bool         local      = !rig.m_boards.watch_own( "sp_a1_intro4", ticks ) &&
			                   !rig.m_boards.watch_own( "sp_a1_intro4", ticks - 1 ) &&
			                   !rig.m_boards.watch_own( "sp_a1_intro3", no_time );

			// a slower local PB: the board run downloads and plays.
			const bool faster = rig.m_boards.watch_own( "sp_a1_intro4", ticks + 1 ) &&
			                    wait_until( rig.m_boards, downloaded ) &&
			                    rig.m_log.m_played.find( "board_502.dem" ) != std::string::npos &&
			                    rig.m_log.m_title.find( "your PB on the boards" ) != std::string::npos &&
			                    rig.m_log.m_local.empty( );

			// only on the boards, but its demo is gone; then offline.
			rig.m_network.m_missing            = "777";
			auto gone                          = board;
			gone[ 2 ].m_runners[ 0 ].m_demo_id = 777;
			rig.m_boards.set_board( "sp_a1_intro4", gone, board_status_t::ok, leaderboard::source_t::new_boards,
			                        g_board_now );
			const bool missing = rig.m_boards.watch_own( "sp_a1_intro4", no_time ) &&
			                     wait_until( rig.m_boards, downloaded ) && rig.m_log.m_local == "sp_a1_intro4";

			rig.m_log.m_local.clear( );
			rig.m_network.m_online = false;
			const bool offline     = rig.m_boards.watch_own( "sp_a1_intro4", no_time ) &&
			                     wait_until( rig.m_boards, downloaded ) && rig.m_log.m_local == "sp_a1_intro4";

			// no demo on the board: the local one plays at once.
			gone[ 2 ].m_runners[ 0 ].m_demo_id = 0;
			rig.m_boards.set_board( "sp_a1_intro4", gone, board_status_t::ok, leaderboard::source_t::new_boards,
			                        g_board_now );

			return local && faster && missing && offline && !rig.m_boards.watch_own( "sp_a1_intro4", no_time );
		}

		// --- the watch flow, the controls and the browser's board tab ---

		struct watch_log_t {
			std::string m_log;
			bool        m_play_result{ true };
		};

		bool log_watch_play( void* context, const char* path, const char* title ) {
			auto* out = static_cast< watch_log_t* >( context );
			out->m_log += std::string( "play:" ) + path + ":" + ( title ? title : "" ) + ";";

			return out->m_play_result;
		}

		void log_watch_back( void* context ) {
			static_cast< watch_log_t* >( context )->m_log += "back;";
		}

		// what the watched demos of a list log, and how many stop frames were read.
		struct list_log_t {
			std::string   m_log;
			std::uint32_t m_ends{ };
		};

		bool log_list_play( void* context, const char* path, const char* ) {
			static_cast< list_log_t* >( context )->m_log += std::filesystem::u8path( path ).filename( ).u8string( ) +
			                                                ";";

			return true;
		}

		bool play_any( void*, const char*, const char* ) {
			return true;
		}

		void log_list_back( void* context ) {
			static_cast< list_log_t* >( context )->m_log += "back;";
		}

		std::uint32_t list_ends( void* context ) {
			return static_cast< list_log_t* >( context )->m_ends;
		}

		// a list's demo plays one frame and stops at the menu, having read its stop frame or not.
		void play_one( Events& events, game_state_t& state, list_log_t& log, bool to_end ) {
			copy_text( state.m_map, "mp_coop_start" );
			state.m_demo_playback = true;
			events.dispatch( frame_event_t{ 0, 0.0f, &state } );
			log.m_ends += to_end ? 2 : 0;  // one per split-screen slot
			state.m_demo_playback = false;
			state.m_map[ 0 ]      = '\0';
			events.dispatch( frame_event_t{ 0, 0.0f, &state } );
			events.dispatch( frame_event_t{ 0, 0.0f, &state } );
		}

		// one frame of the game, in a demo, loading or at the menu.
		void watch_frame( Events& events, game_state_t& state, bool playing, bool loading ) {
			copy_text( state.m_map, playing || loading ? "sp_a1_intro1" : "" );
			state.m_demo_playback = playing;
			state.m_loading       = loading;
			events.dispatch( frame_event_t{ 0, 0.0f, &state } );
		}

		bool test_demo_watch( ) {
			Events            events;
			watch_log_t       log;
			boards::DemoWatch watch;
			watch.install( { &events, log_watch_play, log_watch_back, &log } );

			// each frame reads the game state.
			game_state_t state{ };
			const auto   frame = [ & ] { events.dispatch( frame_event_t{ 0, 0.0f, &state } ); };

			// plays, waits through playback and a load, and comes back at the menu.
			const bool played = watch.play( "/x/a.dem", "A" ) && watch.waiting( ) &&
			                    events.listener_count( event_t::frame ) == 1 && log.m_log == "play:/x/a.dem:A;";
			copy_text( state.m_map, "sp_a1_intro3" );
			state.m_demo_playback = true;

			for( int index = 0; index < boards::DemoWatch::start_frames * 2; ++index )
				frame( );

			state.m_demo_playback = false;
			state.m_loading       = true;
			frame( );
			state.m_loading  = false;
			state.m_map[ 0 ] = '\0';
			frame( );
			const bool during = watch.waiting( ) && log.m_log == "play:/x/a.dem:A;";
			frame( );
			const bool back = !watch.waiting( ) && log.m_log == "play:/x/a.dem:A;back;" &&
			                  events.listener_count( event_t::frame ) == 0;

			// a demo that never starts: back after start_frames at the menu.
			watch.play( "/x/b.dem", nullptr );

			for( int index = 0; index < boards::DemoWatch::start_frames; ++index )
				frame( );

			const bool still = watch.waiting( );
			frame( );
			const bool given_up = !watch.waiting( ) && log.m_log.size( ) > 5 &&
			                      log.m_log.compare( log.m_log.size( ) - 5, 5, "back;" ) == 0;

			// one that doesn't play doesn't wait.
			log.m_play_result  = false;
			const bool refused = !watch.play( "/x/c.dem", nullptr ) && !watch.waiting( ) &&
			                     events.listener_count( event_t::frame ) == 0;

			return played && during && back && still && given_up && refused;
		}

		// a list goes on when the demo player read the demo's stop frame, whatever its tick (coop ends paused).
		// any other stop (Stop, pause menu exit, disconnect, a map) ends the list and brings the screen back.
		bool test_demo_watch_list( ) {
			list_log_t        log;
			Events            events;
			boards::DemoWatch watch;
			watch.install( { &events, log_list_play, log_list_back, &log, list_ends } );

			game_state_t state{ };
			const auto   play = [ & ]( bool to_end ) { play_one( events, state, log, to_end ); };

			const std::vector< std::string > paths{ "/x/a.dem", "/x/b.dem", "/x/c.dem" };

			// three demos played as one list.
			if( !watch.play_list( paths, "Run" ) )
				return false;

			play( true );  // played to its stop frame: on to b
			const bool next = watch.waiting( ) && watch.list_index( ) == 1 && log.m_log == "a.dem;b.dem;";
			play( false );  // the player left: the list ends, back to the screen
			const bool left = !watch.waiting( ) && log.m_log == "a.dem;b.dem;back;";

			// without a way to tell, a list's demo that stops ends the list.
			log.m_log.clear( );
			watch.install( { &events, play_any, log_list_back, &log } );

			const bool untold = watch.play_list( paths, "Run" ) && ( play( true ), !watch.waiting( ) ) &&
			                    log.m_log == "back;";
			if( !next || !left || !untold )
				std::printf( "  watch list: %s\n", log.m_log.c_str( ) );

			return next && left && untold;
		}

		// a jump to another demo of the list: the replaced one stops without ending or moving the list,
		// list_index turns once it is gone, and the picked demo goes on to the next as any other.
		bool test_demo_watch_jump( ) {
			list_log_t        log;
			Events            events;
			boards::DemoWatch watch;
			watch.install( { &events, log_list_play, log_list_back, &log, list_ends } );

			game_state_t state{ };
			const auto   frame = [ & ]( bool playing, bool loading ) { watch_frame( events, state, playing, loading ); };

			const std::vector< std::string > paths{ "/x/a.dem", "/x/b.dem", "/x/c.dem", "/x/d.dem" };

			// four demos played as one list.
			if( !watch.play_list( paths, "Run" ) )
				return false;

			frame( true, false );

			// forward to c: a still plays a frame, then stops at the menu, then c loads.
			const bool picked = watch.jump( 2 ) && log.m_log == "a.dem;c.dem;";
			frame( true, false );
			const bool before = watch.list_index( ) == 0;
			frame( false, false );
			frame( false, false );
			frame( false, true );
			frame( true, false );
			const bool forward = watch.waiting( ) && watch.list_index( ) == 2 && log.m_log == "a.dem;c.dem;";

			// back to b, straight into its load: then b plays to its end, on to c.
			const bool back_picked = watch.jump( 1 );
			frame( false, true );
			frame( true, false );
			const bool back = back_picked && watch.list_index( ) == 1;
			log.m_ends += 2;
			frame( false, false );
			frame( false, false );
			const bool chained = watch.waiting( ) && watch.list_index( ) == 2 &&
			                     log.m_log == "a.dem;c.dem;b.dem;c.dem;";

			// past the list, or without one, nothing plays.
			const bool refused = !watch.jump( 4 ) && ( watch.cancel( ), !watch.jump( 0 ) );
			if( !picked || !before || !forward || !back || !chained || !refused )
				std::printf( "  watch jump: %d %d %d %d %d %d %s\n", picked, before, forward, back, chained, refused,
				             log.m_log.c_str( ) );

			return picked && before && forward && back && chained && refused;
		}

		bool row_is( const boards::list_row_t& row, std::int32_t demo, bool map, bool current, const char* name,
		             const char* time ) {
			return row.m_demo == demo && row.m_map == map && row.m_current == current &&
			       std::strcmp( row.m_name, name ) == 0 && std::strcmp( row.m_time, time ) == 0;
		}

		// the map selector's rows: a map a row, with the split that
		// ends in it; a map with several demos lists each under it, in order.
		bool test_playback_list_rows( ) {
			// two demos of Portal Carousel; the second demo of it plays.
			const boards::list_demo_t demos[]{
			    { "Container Ride", 600, 600 },
			    { "Portal Carousel", 300, no_time },
			    { "Portal Carousel", 200, 1100 },
			    { "Portal Gun", 1000, no_time },
			};

			boards::list_row_t rows[ 8 ]{ };
			const std::size_t  count = boards::list_rows( demos, 4, 2, rows, 8 );
			// is the row at that place as expected?
			const auto is = [ & ]( std::size_t row, std::int32_t demo, bool map, bool current, const char* name,
			                       const char* time ) { return row_is( rows[ row ], demo, map, current, name, time ); };

			const bool listed = count == 5 && is( 0, 0, true, false, "Container Ride", "10.00" ) &&
			                    is( 1, 1, true, false, "Portal Carousel", "18.33" ) &&
			                    is( 2, 1, false, false, "Demo 1", "5.00" ) &&
			                    is( 3, 2, false, true, "Demo 2", "3.33" ) && is( 4, 3, true, false, "Portal Gun", "" );

			// a map's single demo is its row; rows past the room are left out.
			const bool single = boards::list_rows( demos, 4, 3, rows, 3 ) == 3 &&
			                    is( 0, 0, true, false, "Container Ride", "10.00" ) &&
			                    is( 2, 1, false, false, "Demo 1", "5.00" ) &&
			                    boards::list_rows( demos, 1, 0, rows, 8 ) == 1 && rows[ 0 ].m_current;
			if( !listed || !single )
				std::printf( "  list rows: %zu, %s %s / %s %s\n", count, rows[ 0 ].m_name, rows[ 0 ].m_time,
				             rows[ 1 ].m_name, rows[ 1 ].m_time );

			return listed && single;
		}

		// whether the menu was up when the watch came back.
		struct order_t {
			Ui*  m_ui;
			bool m_back{ };
			bool m_menu_first{ };
		};

		void note_order( void* context ) {
			auto* out         = static_cast< order_t* >( context );
			out->m_back       = true;
			out->m_menu_first = out->m_ui->showing( menu::MenuScreen::screen_id );
		}

		// the screen a watch brings back opens after the main menu,
		// so it sits above it, even when the watch hears each frame first.
		bool test_demo_watch_above_menu( ) {
			Ui                ui;
			Events            events;
			order_t           order{ &ui };
			boards::DemoWatch watch;
			watch.install( { &events, play_any, note_order, &order } );

			// the watch's frame listener comes before the menu's.
			const bool                  played = watch.play( "/x/a.dem", "A" );
			menu::MenuScreen            menu;
			menu::MenuScreen::sources_t sources{ };
			sources.m_ui     = &ui;
			sources.m_events = &events;

			if( !played || !menu.install( sources ) )
				return false;

			// the demo plays, ends, and a few frames pass.
			game_state_t state{ };
			copy_text( state.m_map, "sp_a1_intro3" );
			state.m_demo_playback = true;
			events.dispatch( frame_event_t{ 1, 0.0f, &state } );
			state.m_demo_playback = false;
			state.m_map[ 0 ]      = '\0';

			for( int index = 0; index < 3; ++index )
				events.dispatch( frame_event_t{ 2, 0.0f, &state } );

			return order.m_back && order.m_menu_first && menu.showing( ) && !watch.waiting( );
		}

		// a demo file that is only a header, saying how many ticks it is long.
		std::string write_demo_header( const TempFolder& folder, const char* name, std::int32_t ticks ) {
			std::string header( demos::header_size, '\0' );
			std::memcpy( &header[ 0 ], demos::demo_magic, sizeof( demos::demo_magic ) );
			std::memcpy( &header[ 8 + 4 + 4 + 4 * 260 + 4 ], &ticks, sizeof( ticks ) );
			const std::string path = folder.file( name );
			write_file( path, header );

			return path;
		}

		// what the controls ask of the game in the test of paired ticks.
		struct aligned_game_t {
			std::string  m_commands;
			std::int32_t m_parity{ 0 };
			std::int32_t m_demo_tick{ 0 };
			std::int32_t m_jumped{ -1 };
		};

		bool note_aligned_command( void* context, const char* command ) {
			static_cast< aligned_game_t* >( context )->m_commands += std::string( command ) + ";";
			return true;
		}

		std::int32_t aligned_parity( void* context ) {
			return static_cast< aligned_game_t* >( context )->m_parity;
		}

		std::int32_t aligned_demo_tick( void* context ) {
			return static_cast< aligned_game_t* >( context )->m_demo_tick;
		}

		void note_jump( void* context, std::int32_t tick ) {
			static_cast< aligned_game_t* >( context )->m_jumped = tick;
		}

		// in a demo that plays its ticks in pairs every jump (skip, seek bar, go to tick, restart, frame step)
		// seeks to the parity DemoStart gives, and the position shows where it lands.
		bool test_playback_aligned_jumps( ) {
			aligned_game_t                      context;
			Ui                                  ui;
			Events                              events;
			boards::PlaybackControls            controls;
			boards::PlaybackControls::sources_t sources{ };
			sources.m_ui          = &ui;
			sources.m_events      = &events;
			sources.m_context     = &context;
			sources.m_command     = note_aligned_command;
			sources.m_seek_parity = aligned_parity;
			sources.m_demo_tick   = aligned_demo_tick;
			sources.m_jumping     = note_jump;

			if( !controls.install( sources ) )
				return false;

			// a demo 601 ticks long, at its tick 121.
			TempFolder        folder{ "playback_aligned" };
			const std::string path = write_demo_header( folder, "run.dem", 601 );
			controls.set_demo( path.c_str( ), "Portal Gun" );
			game_state_t state{ };
			copy_text( state.m_map, "sp_a1_intro3" );
			state.m_demo_playback = true;
			state.m_tick          = 1121;
			context.m_demo_tick   = 121;
			events.dispatch( frame_event_t{ 0, 0.0f, &state } );
			const bool shown = controls.showing( ) && controls.position( ) == 121;

			// Right from 121 is 421 forward: 422. Left from there 122 back: 122.
			context.m_commands.clear( );
			controls.key( ui_key::right );
			const bool ahead = context.m_commands == "demo_gototick 422 0 0;" && controls.position( ) == 422 &&
			                   context.m_jumped == 422;
			controls.key( ui_key::left );
			const bool back = context.m_commands == "demo_gototick 422 0 0;demo_gototick 122 0 0;" &&
			                  controls.position( ) == 122;

			// the seek bar's step 21 (315) forward: 316; go to 301 back from there: 300;
			// back to the start: 0; past the end: 600.
			context.m_commands.clear( );
			const bool bar =
			    controls.seek_segment( 21 ) && controls.position( ) == 316 && controls.seek_to( 301 ) &&
			    controls.position( ) == 300 && controls.restart( ) && controls.position( ) == 0 &&
			    controls.seek_to( 900 ) && controls.position( ) == 600 &&
			    context.m_commands ==
			        "demo_gototick 316 0 0;demo_gototick 300 0 0;demo_gototick 0 0 0;demo_gototick 600 0 0;";

			// odd ticks: back to the start is 1; a frame step from 1 is 3, paused.
			context.m_parity = 1;
			context.m_commands.clear( );
			const bool odd = controls.restart( ) && controls.position( ) == 1 && controls.step( ) &&
			                 controls.paused( ) && context.m_commands == "demo_gototick 1 0 0;demo_gototick 3 0 1;";

			// the pause took effect after the frame that read 5: the demo played to 8, so the step goes to 9.
			state.m_tick        = 1005;
			context.m_demo_tick = 5;
			events.dispatch( frame_event_t{ 1, 0.0f, &state } );
			context.m_demo_tick = 8;
			context.m_commands.clear( );
			const bool late = controls.position( ) == 5 && controls.step( ) && controls.position( ) == 9 &&
			                  context.m_commands == "demo_gototick 9 0 1;";

			// a demo without pairs: the steps stay relative, the frame step one tick.
			context.m_parity = -1;
			context.m_commands.clear( );
			const bool pairless = controls.seek( 300 ) && controls.step( ) && controls.seek_to( 301 ) &&
			                      context.m_commands ==
			                          "demo_gototick 300 1 1;demo_gototick 1 1 1;demo_gototick 301 0 1;";
			controls.remove( );

			if( !( shown && ahead && back && bar && odd && late && pairless ) )
				std::printf( "  shown=%d ahead=%d back=%d bar=%d odd=%d late=%d pairless=%d commands=%s\n", shown,
				             ahead, back, bar, odd, late, pairless, context.m_commands.c_str( ) );

			return shown && ahead && back && bar && odd && late && pairless;
		}

		// a demo player that says where it is and how many stop frames it read.
		struct ending_game_t {
			std::int32_t  m_demo_tick{ };
			std::uint32_t m_ends{ };
		};

		bool accept_command( void*, const char* ) {
			return true;
		}

		std::int32_t ending_demo_tick( void* context ) {
			return static_cast< ending_game_t* >( context )->m_demo_tick;
		}

		std::uint32_t ending_demo_ends( void* context ) {
			return static_cast< ending_game_t* >( context )->m_ends;
		}

		// plays the demo to its end or leaves it before, and returns where the bar stands then.
		std::int32_t play_to( Events& events, boards::PlaybackControls& controls, ending_game_t& game,
		                      const std::string& path, std::int32_t ticks, bool to_end ) {
			game_state_t state{ };
			controls.set_demo( path.c_str( ), "Run" );
			copy_text( state.m_map, "mp_coop_start" );
			state.m_demo_playback = true;

			for( game.m_demo_tick = 0; game.m_demo_tick < ticks; game.m_demo_tick += 33 ) {
				state.m_tick = 1000 + game.m_demo_tick;
				events.dispatch( frame_event_t{ 0, 0.0f, &state } );
			}

			game.m_ends += to_end ? 1 : 0;
			state.m_demo_playback = false;
			state.m_map[ 0 ]      = '\0';
			events.dispatch( frame_event_t{ 0, 0.0f, &state } );

			return controls.position( );
		}

		// the demo's last tick is never seen playing; one that ran to
		// its stop frame fills the bar, one the player left stays where it was.
		bool test_playback_full_at_end( ) {
			ending_game_t                       context;
			Ui                                  ui;
			Events                              events;
			boards::PlaybackControls            controls;
			boards::PlaybackControls::sources_t sources{ };
			sources.m_ui        = &ui;
			sources.m_events    = &events;
			sources.m_context   = &context;
			sources.m_command   = accept_command;
			sources.m_demo_tick = ending_demo_tick;
			sources.m_demo_ends = ending_demo_ends;

			if( !controls.install( sources ) )
				return false;

			// a demo 600 ticks long, played to its end, then left before it.
			TempFolder         folder{ "playback_end" };
			const std::int32_t ticks = 600;
			const std::string  path  = write_demo_header( folder, "run.dem", ticks );
			const std::int32_t ended = play_to( events, controls, context, path, ticks, true );
			const std::int32_t left  = play_to( events, controls, context, path, ticks, false );
			controls.remove( );

			if( ended != ticks || left != 594 )
				std::printf( "  ended at %d, left at %d\n", ended, left );

			return ended == ticks && left == 594;
		}

		bool append_command( void* context, const char* command ) {
			*static_cast< std::string* >( context ) += std::string( command ) + ";";
			return true;
		}

		// the playback controls over a fake game whose commands are logged.
		struct playback_rig_t {
			Ui                       m_ui;
			Events                   m_events;
			std::string              m_commands;
			boards::PlaybackControls m_controls;
			hud::HudRegistry         m_registry;
			game_state_t             m_state{ };

			bool install( ) {
				boards::PlaybackControls::sources_t sources{ };
				m_registry.install( m_ui, nullptr );
				sources.m_ui      = &m_ui;
				sources.m_events  = &m_events;
				sources.m_hud     = &m_registry;
				sources.m_context = &m_commands;
				sources.m_command = append_command;

				return m_controls.install( sources );
			}

			void frame( ) {
				m_events.dispatch( frame_event_t{ 0, 0.0f, &m_state } );
			}
		};

		// nothing shows until a demo plays; then the position follows its ticks and the keys drive it.
		bool controls_follow_the_demo( playback_rig_t& rig, const TempFolder& folder ) {
			auto& [ ui, events, commands, controls, registry, state ] = rig;

			// a demo with a header: 600 ticks long.
			const std::string path = write_demo_header( folder, "run.dem", 600 );
			controls.set_demo( path.c_str( ), "Portal Gun \xC2\xB7 i spider" );

			// nothing plays: nothing shows, nothing is run.
			rig.frame( );
			const bool idle = !controls.showing( ) && commands.empty( );

			copy_text( state.m_map, "sp_a1_intro3" );

			// a demo plays: the controls show, at its length.
			state.m_demo_playback = true;
			state.m_tick          = 1000;
			rig.frame( );
			const bool shown = controls.showing( ) && ui.showing( boards::PlaybackControls::screen_id ) &&
			                   controls.length( ) == 600 && commands == "demo_timescale 1;";

			state.m_tick = 1120;
			rig.frame( );
			const bool moved = controls.position( ) == 120;

			// each key runs its command.
			commands.clear( );
			controls.key( ui_key::space );
			controls.key( ui_key::right );
			controls.key( ui_key::f );
			controls.key( ui_key::up );
			controls.key( ui_key::down );
			controls.key( ui_key::down );
			const bool keys = commands == "demo_togglepause;demo_gototick 300 1 1;demo_gototick 1 1 1;demo_timescale "
			                              "2;demo_timescale 1;demo_timescale 0.5;" &&
			                  controls.paused( ) && controls.speed( ) == boards::normal_speed - 1;

			// the seek bar jumps to its step's share; the position follows once the tick moves.
			commands.clear( );
			const bool segment = controls.seek_segment( 20 ) && commands == "demo_gototick 300 0 1;";
			state.m_tick       = 5000;
			rig.frame( );
			const bool rebased = controls.position( ) == 300;
			state.m_tick       = 5900;
			rig.frame( );
			const bool capped = controls.position( ) == 600;

			return idle && shown && moved && keys && segment && rebased && capped;
		}

		// a seek back reloads the demo's map, and the run's other side takes over, with the controls staying up.
		bool controls_outlast_reloads( playback_rig_t& rig, const TempFolder& folder ) {
			auto& [ ui, events, commands, controls, registry, state ] = rig;

			// a seek back: the game stops the demo
			// and skips to the tick, its own. the controls stay up through
			// that, the same demo with its length, at the new position at once.
			commands.clear( );
			const bool back = controls.seek( -300 ) && controls.position( ) == 300 &&
			                  commands == "demo_gototick -300 1 1;";
			state.m_demo_playback = false;
			rig.frame( );
			state.m_loading       = true;
			state.m_demo_playback = true;
			rig.frame( );
			const bool kept = controls.showing( ) && ui.showing( boards::PlaybackControls::screen_id ) &&
			                  controls.length( ) == 600 && controls.length_known( ) && controls.position( ) == 300;
			state.m_loading = false;
			state.m_tick    = 5010;
			rig.frame( );
			const bool rewound = controls.showing( ) && controls.length( ) == 600 && controls.position( ) == 310;

			// the run's other demo plays on from the moment it is told.
			const std::string side = write_demo_header( folder, "side.dem", 510 );
			commands.clear( );
			controls.switch_demo( side.c_str( ), "Orange", 220 );
			const bool switched = commands.empty( ) && controls.length( ) == 510 && controls.position( ) == 220 &&
			                      controls.paused( ) && controls.speed( ) == boards::normal_speed - 1;
			state.m_demo_playback = false;
			rig.frame( );
			state.m_demo_playback = true;
			state.m_tick          = 5011;
			rig.frame( );

			if( !switched )
				return false;

			const bool goes_on = commands == "demo_gototick 220 0 1;" && controls.showing( ) &&
			                     controls.position( ) == 220 && controls.paused( );
			rig.frame( );

			if( !goes_on )
				return false;

			commands.clear( );
			const bool console = controls.command( "seek", "-60" ) && controls.command( "stop", "" ) &&
			                     !controls.command( "dance", "" ) && commands == "demo_gototick -60 1 1;stopdemo;";

			return back && kept && rewound && console;
		}

		// H hides the whole demo UI and C only the bar; both come back.
		bool controls_hide_and_show( playback_rig_t& rig ) {
			auto& [ ui, events, commands, controls, registry, state ] = rig;

			// H fades the whole demo UI
			// it is back once playback ends.
			commands.clear( );
			controls.key( ui_key::h );
			const bool clean = controls.clean( ) && controls.showing( ) &&
			                   ui.showing( boards::PlaybackControls::screen_id ) && commands.empty( );
			controls.key( ui_key::space );

			const bool still = commands == "demo_togglepause;" && controls.command( "hide", "" ) &&
			                   !controls.clean( ) && controls.set_clean( true );
			if( !clean || !still )
				return false;

			// C fades only the bar, out of sight and unclickable at once; the HUD stays, lifted only while the
			// bar shows, and keys work. hiding the whole UI and showing it again keeps the bar hidden.
			controls.set_clean( false );
			const bool lifted_up = registry.lifted( );
			commands.clear( );
			controls.key( ui_key::c );
			const bool bar = controls.bar_hidden( ) && !controls.clean( ) &&
			                 ui.showing( boards::PlaybackControls::screen_id ) && commands.empty( );
			const bool nothing = controls.bar_out_of_sight( ) && !registry.lifted( );
			controls.key( ui_key::c );

			const bool shown_again = !controls.bar_hidden( ) && !controls.bar_out_of_sight( ) && registry.lifted( );
			if( !lifted_up || !nothing || !shown_again )
				return false;

			// both hidden, then only the whole UI back.
			controls.key( ui_key::c );
			controls.key( ui_key::h );
			const bool both = controls.clean( ) && controls.bar_hidden( ) && controls.bar_out_of_sight( ) &&
			                  !registry.lifted( );
			controls.key( ui_key::h );
			const bool rest = !controls.clean( ) && controls.bar_hidden( ) && controls.bar_out_of_sight( ) &&
			                  !registry.lifted( );

			const bool back_bar = controls.command( "bar", "" ) && !controls.bar_hidden( ) &&
			                      !controls.bar_out_of_sight( ) && !controls.set_bar_hidden( false ) &&
			                      controls.set_bar_hidden( true ) && controls.set_clean( true );
			if( !bar || !both || !rest || !back_bar )
				return false;

			// playback ended: the controls close.
			state.m_demo_playback = false;
			state.m_map[ 0 ]      = '\0';
			rig.frame( );
			const bool hidden = !controls.clean( ) && !controls.bar_hidden( ) && !controls.showing( ) &&
			                    !ui.showing( boards::PlaybackControls::screen_id ) && !registry.lifted( );

			return hidden;
		}

		// the screen's page and the speed it asks for.
		bool playback_page_is_only_the_bar( ) {
			// the screen has nothing but the bar
			// place, and the mouse moving over the demo calls nothing.
			const std::string page    = read_text( fixture_path( "../src/ui/screens/playback/playback.rml" ) );
			const bool        no_hint = !page.empty( ) && page.find( "hint" ) == std::string::npos &&
			                     page.find( "show_bar" ) == std::string::npos &&
			                     page.find( "mousemove" ) == std::string::npos &&
			                     page.find( "data-class-hidden=\"clean || bar_hidden\"" ) != std::string::npos;

			char text[ 64 ];
			boards::format_speed_command( 0, text, sizeof( text ) );
			const bool speed_line = std::strcmp( text, "demo_timescale 0.25" ) == 0;

			return no_hint && speed_line;
		}

		bool test_playback_controls( ) {
			playback_rig_t rig;
			TempFolder     folder{ "playback" };

			if( !rig.install( ) )
				return false;

			const bool checked = controls_follow_the_demo( rig, folder ) && controls_outlast_reloads( rig, folder ) &&
			                     controls_hide_and_show( rig ) && playback_page_is_only_the_bar( );
			rig.m_controls.remove( );
			rig.m_registry.remove( );

			return checked && rig.m_events.listener_count( event_t::frame ) == 0;
		}

		// Escape asks and pauses, Escape again plays on, Enter leaves.
		bool leave_is_asked_and_answered( playback_rig_t& rig ) {
			auto& [ ui, events, commands, controls, registry, state ] = rig;

			// no demo: nothing to ask.
			const bool idle = !controls.ask_leave( ) && !controls.asking( );

			// a demo at its tick 120.
			state.m_demo_playback = true;
			state.m_tick          = 1000;
			rig.frame( );
			state.m_tick = 1120;
			rig.frame( );

			// Escape asks and pauses the playing demo; the position holds.
			commands.clear( );
			controls.key( ui_key::escape );
			const bool asked = controls.asking( ) && controls.paused( ) && controls.showing( ) &&
			                   commands == "demo_togglepause;" && controls.position( ) == 120;

			// under the question the other keys do nothing.
			commands.clear( );
			controls.key( ui_key::space );
			controls.key( ui_key::right );
			controls.key( ui_key::r );
			const bool waited = commands.empty( ) && controls.asking( ) && controls.paused( ) && !controls.ask_leave( );

			// Escape again: Keep watching, playing on from the same tick.
			controls.key( ui_key::escape );
			const bool kept = !controls.asking( ) && !controls.paused( ) && commands == "demo_togglepause;" &&
			                  controls.position( ) == 120 && controls.showing( );

			// a demo the player paused stays paused after Keep watching.
			commands.clear( );
			controls.key( ui_key::space );
			controls.key( ui_key::escape );
			const bool paused_ask  = controls.asking( ) && controls.paused( ) && commands == "demo_togglepause;";
			const bool paused_kept = controls.cancel_leave( ) && !controls.asking( ) && controls.paused( ) &&
			                         commands == "demo_togglepause;" && !controls.cancel_leave( );

			// Enter leaves: the question's pause ends with it, then the demo stops; a paused demo just stops.
			commands.clear( );
			controls.key( ui_key::escape );
			controls.key( ui_key::enter );
			const bool left_paused = !controls.asking( ) && commands == "stopdemo;";

			// the stopped demo asks nothing more (Enter on a focused Stop clicks it after the key),
			// and the bar's controls wait under the question.
			const bool no_ask_again = !controls.ask_leave( ) && !controls.asking( );
			state.m_demo_playback   = false;
			rig.frame( );
			state.m_demo_playback = true;
			rig.frame( );
			commands.clear( );
			const bool console_ask = controls.command( "esc", "" ) && controls.asking( ) && controls.paused( );
			const bool held        = !controls.toggle_pause( ) && !controls.seek( 60 ) && !controls.seek_to( 0 ) &&
			                  !controls.step( ) && !controls.set_speed( 0 ) && !controls.set_clean( true ) &&
			                  !controls.set_bar_hidden( true ) && controls.paused( ) && commands == "demo_togglepause;";
			const bool left = controls.command( "enter", "" ) && !controls.asking( ) && !controls.paused( ) &&
			                  commands == "demo_togglepause;demo_togglepause;stopdemo;" &&
			                  !controls.command( "enter", "" );

			return idle && asked && waited && kept && paused_ask && paused_kept && left_paused && no_ask_again &&
			       console_ask && held && left;
		}

		// the question closes with the demo, and the page asks it as a dialog.
		bool leave_question_closes_with_the_demo( playback_rig_t& rig ) {
			auto& [ ui, events, commands, controls, registry, state ] = rig;

			// the question closes with the demo
			state.m_demo_playback = false;
			rig.frame( );
			state.m_demo_playback = true;
			rig.frame( );
			const bool reasked    = controls.ask_leave( ) && controls.asking( );
			state.m_demo_playback = false;
			rig.frame( );
			const bool closed     = reasked && !controls.asking( ) && !controls.showing( );
			state.m_demo_playback = true;
			rig.frame( );
			const bool fresh = controls.showing( ) && !controls.asking( ) && !controls.paused( );

			// the dialog fades with the asking binding, Stop asks, Leave and Keep watching answer.
			const std::string page   = read_text( fixture_path( "../src/ui/screens/playback/playback.rml" ) );
			const bool        dialog = page.find( "reveal\" data-class-hidden=\"!asking\"" ) != std::string::npos &&
			                    page.find( "data-event-click=\"ask_leave()\">Stop" ) != std::string::npos &&
			                    page.find( "data-event-click=\"stop()\">Leave" ) != std::string::npos &&
			                    page.find( "data-event-click=\"cancel()\">Keep watching" ) != std::string::npos;

			return reasked && closed && fresh && dialog;
		}

		// Escape asks "Leave the demo?" before it stops; other keys wait for the answer.
		bool test_playback_leave( ) {
			playback_rig_t rig;

			if( !rig.install( ) || !leave_is_asked_and_answered( rig ) || !leave_question_closes_with_the_demo( rig ) )
				return false;

			rig.m_controls.remove( );

			return true;
		}

		constexpr test_t tests[]{
		    { "boards watch", test_boards_watch },
		    { "boards watch friend", test_boards_watch_friend },
		    { "boards watch own pb", test_boards_watch_own },
		    { "boards demo watch", test_demo_watch },
		    { "boards demo watch opens above the menu", test_demo_watch_above_menu },
		    { "boards demo watch list", test_demo_watch_list },
		    { "boards demo watch jump", test_demo_watch_jump },
		    { "boards playback list rows", test_playback_list_rows },
		    { "boards playback controls", test_playback_controls },
		    { "boards playback full at its end", test_playback_full_at_end },
		    { "boards playback aligned jumps", test_playback_aligned_jumps },
		    { "boards playback leave question", test_playback_leave },
		};
	}

	test_table_t playback_tests( ) noexcept {
		return make_table( tests );
	}
}
