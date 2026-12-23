#include "demos_part.h"

#include "console.h"
#include "coop/chat.h"
#include "coop/coop_lobby_screen.h"
#include "demos/stamp_summary.h"
#include "game_options/game_options_screen.h"
#include "game_part.h"
#include "hud_part.h"
#include "import/livesplit_import.h"
#include "import/sar_import_screen.h"
#include "loading/boot_screen.h"
#include "loading/loading_screen.h"
#include "menus_part.h"
#include "mod_loader.h"
#include "recorded_partner/recorded_partner.h"
#include "recorded_partner/test_drive.h"
#include "run_part.h"
#include "triggers/trigger_tools.h"
#include "ui.h"
#include "update_check/update_check.h"
#include "viewsnaps/viewsnaps.h"
#include "viewsnaps/viewsnaps_panel.h"
#include "vulkan_layer.h"

#include <algorithm>
#include <cstddef>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <string>
#include <vector>

namespace p2sr {

	namespace {
		// p2sr_demos_play <file>: the Demos screen's Play for one demo of the
		// index, for the game tests.
		void P2SR_CDECL demos_play_command( const sdk::CCommand& command ) {
			const char* file = command.Arg( 1 );
			console_print( g_client.demos( ).m_demos_screen.play_file( file )
			                   ? "[p2sr] demos screen: playing %s\n"
			                   : "[p2sr] demos screen: %s couldn't play\n",
			               file );
		}

		// p2sr_demo_verify [file]: a demo's verification data, for
		// development and the game tests; players see the summary on the
		// Demos screen. a path that isn't absolute is in the demos folder;
		// without one, the newest recorded demo.
		void P2SR_CDECL demo_verify_command( const sdk::CCommand& command ) {
			const char* file = command.Arg( 1 );
			demo_t      newest{ };
			if( !file[ 0 ] ) {
				if( g_client.store( ).demos( nullptr, &newest, 1 ) != 1 ) {
					console_print( "[p2sr] demo verify: no recorded demo\n" );
					return;
				}
				file = newest.m_file;
			}

			const std::filesystem::path given = std::filesystem::u8path( file );

			const std::string path =
			    given.is_absolute( )
			        ? given.u8string( )
			        : ( std::filesystem::u8path( g_client.demos( ).m_demo_folder ) / given ).u8string( );
			demos::stamp::report_t report;
			if( !demos::stamp::read_file( path, report ) ) {
				console_print( "[p2sr] demo verify: %s couldn't be read as a demo\n", path.c_str( ) );
				return;
			}
			console_print( "[p2sr] demo verify: %s\n", path.c_str( ) );
			demos::print_report(
			    report, []( void*, const char* line ) { console_print( "[p2sr]   %s\n", line ); }, nullptr );
		}

		// p2sr_playback <control> [value] and p2sr_cm_watch_latest: the
		// playback controls and the CM browser's watch flow, for the game
		// tests (tests/game/demo_menu.cfg, cm_finish_watch.cfg); "state"
		// prints what the controls show, with the game's tick.
		void P2SR_CDECL playback_command( const sdk::CCommand& command ) {
			const boards::PlaybackControls& playback = g_client.demos( ).m_playback;
			if( std::strcmp( command.Arg( 1 ), "state" ) == 0 ) {
				console_print( "[p2sr] playback: %s, position %d of %d ticks, seek bar %s, UI %s, bar %s, HUD lift "
				               "%.2f; game tick %d, demo %s, loading %s; %s, leave question %s\n",
				               playback.showing( ) ? "showing" : "hidden", static_cast< int >( playback.position( ) ),
				               static_cast< int >( playback.length( ) ), playback.has_length( ) ? "shown" : "hidden",
				               playback.clean( ) ? "hidden" : "shown", playback.bar_hidden( ) ? "hidden" : "shown",
				               static_cast< double >( g_client.hud( ).m_hud.registry( ).lift( ) ),
				               static_cast< int >( g_client.game_state( ).m_tick ),
				               g_client.game_state( ).m_demo_playback ? "plays" : "stopped",
				               g_client.game_state( ).m_loading ? "yes" : "no",
				               playback.paused( ) ? "paused" : "playing", playback.asking( ) ? "open" : "closed" );
				return;
			}
			// the position a control went to (a seek lands on an aligned tick).
			const bool done = g_client.demos( ).m_playback.command( command.Arg( 1 ), command.Arg( 2 ) );
			if( done )
				console_print( "[p2sr] playback: %s %s, at %d\n", command.Arg( 1 ), command.Arg( 2 ),
				               static_cast< int >( playback.position( ) ) );
			else
				console_print( "[p2sr] playback: %s %s didn't run\n", command.Arg( 1 ), command.Arg( 2 ) );
		}

		void P2SR_CDECL cm_watch_latest_command( const sdk::CCommand& ) {
			demo_t            newest{ };
			const std::size_t count  = g_client.store( ).demos( nullptr, &newest, 1 );
			const bool        played = count == 1 &&
			                    g_client.demos( ).m_cm_watch.play(
			                        ( g_client.demos( ).m_demo_folder + "/" + newest.m_file ).c_str( ), newest.m_file );
			if( played )
				console_print( "[p2sr] cm browser: watching %s\n", newest.m_file );
			else
				console_print( "[p2sr] cm browser: no demo to watch\n" );
		}

		// p2sr_demo_watch <file>: any demo file through the client's own
		// playback, as the Demos screen plays one (its run on the timer),
		// for the game tests (tests/game/demo_entity_splits.cfg).
		void P2SR_CDECL demo_watch_command( const sdk::CCommand& command ) {
			const std::filesystem::path file = std::filesystem::u8path( command.Arg( 1 ) );

			const std::string path = file.is_absolute( )
			                             ? file.u8string( )
			                             : ( std::filesystem::u8path( g_client.user_data( ) ) / file ).u8string( );
			console_print( command.Arg( 1 )[ 0 ] && g_client.demos( ).m_cm_watch.play( path.c_str( ), command.Arg( 1 ) )
			                   ? "[p2sr] demo watch: playing %s\n"
			                   : "[p2sr] demo watch: %s couldn't play\n",
			               command.Arg( 1 ) );
		}

		// a demo list command's files: <file> <file>... (paths that aren't
		// absolute in the user data folder) or newest <count>, the index's
		// newest demos, oldest first.
		std::vector< std::string > watch_list_paths( const sdk::CCommand& command ) {
			std::vector< std::string > paths;
			if( std::strcmp( command.Arg( 1 ), "newest" ) == 0 ) {
				std::vector< demo_t > newest(
				    static_cast< std::size_t >( std::clamp( std::atoi( command.Arg( 2 ) ), 1, 32 ) ) );
				newest.resize( g_client.store( ).demos( nullptr, newest.data( ), newest.size( ) ) );
				for( auto demo = newest.rbegin( ); demo != newest.rend( ); ++demo )
					paths.push_back( g_client.demos( ).m_demo_folder + "/" + demo->m_file );
				return paths;
			}
			for( int index = 1; index < command.ArgC( ); ++index ) {
				const std::filesystem::path file = std::filesystem::u8path( command.Arg( index ) );
				paths.push_back( file.is_absolute( )
				                     ? file.u8string( )
				                     : ( std::filesystem::u8path( g_client.user_data( ) ) / file ).u8string( ) );
			}
			return paths;
		}

		// p2sr_demo_watch_list <file> <file>... or newest <count>: demos
		// played one after another as one watch, for
		// tests/game/watch_demo_list.cfg.
		void P2SR_CDECL demo_watch_list_command( const sdk::CCommand& command ) {
			const std::vector< std::string > paths = watch_list_paths( command );
			console_print( g_client.demos( ).m_cm_watch.play_list( paths, "Demo list" )
			                   ? "[p2sr] demo watch list: playing %zu demos\n"
			                   : "[p2sr] demo watch list: none of %zu played\n",
			               paths.size( ) );
		}

		// p2sr_fullgame_watch_list, the same files: a run's demos as the Full
		// game board plays them, on the fullgame timer, for
		// tests/game/fullgame_watch.cfg.
		void P2SR_CDECL fullgame_watch_list_command( const sdk::CCommand& command ) {
			// the bounds read the demos here, on the game thread: a test command's.
			const std::vector< std::string > paths  = watch_list_paths( command );
			const fullgame::watch_bounds_t   bounds = fullgame::watch_bounds( g_client.run( ).m_fullgame.category( ),
			                                                                  paths, Client::game_root( ) );
			console_print( "[p2sr] fullgame watch list: starts at %d ticks, ends on demo %d tick %d\n",
			               static_cast< int >( bounds.m_start_ticks ), static_cast< int >( bounds.m_end_demo ),
			               static_cast< int >( bounds.m_end_tick ) );
			console_print( g_client.menus( ).m_fullgame_menu.watch_list( paths, "Run", bounds )
			                   ? "[p2sr] fullgame watch list: playing %zu demos\n"
			                   : "[p2sr] fullgame watch list: none of %zu played\n",
			               paths.size( ) );
		}

		// p2sr_demo_watch_state: where a list watch is, the CM browser's and
		// the Full game board's, for the same tests.
		void P2SR_CDECL demo_watch_state_command( const sdk::CCommand& ) {
			for( const boards::DemoWatch* watch :
			     { &g_client.demos( ).m_cm_watch, &g_client.menus( ).m_fullgame_menu.watch( ) } )
				console_print( "[p2sr] %s watch: waiting %d, demo %zu of %zu\n",
				               watch == &g_client.demos( ).m_cm_watch ? "demo" : "fullgame", watch->waiting( ) ? 1 : 0,
				               watch->list_index( ) + ( watch->list_size( ) ? 1 : 0 ), watch->list_size( ) );
		}
	}

	void DemosPart::add_commands( ) {
		EngineBridge& engine = m_client->game( ).m_engine;

		engine.add_command( "p2sr_demos_play", "Play a recorded demo through the Demos screen: p2sr_demos_play <file>.",
		                    &demos_play_command );

		engine.add_command(
		    "p2sr_demo_verify",
		    "Check a demo's signature and demo data format and print its verification data: p2sr_demo_verify [file], "
		    "the newest demo without one.",
		    &demo_verify_command );

		// p2sr_demo_settings: the client settings outside the console a demo
		// starting now records, with each picture's BLAKE3, for
		// verifiers and the game tests; the Settings page shows them to players.
		engine.add_command(
		    "p2sr_demo_settings",
		    "Print the crosshair and portal indicator settings a demo records, with each picture's file and BLAKE3.",
		    []( const sdk::CCommand& ) {
			    g_client.demos( ).m_demo_stamps.print_settings(
			        []( void*, const char* line ) { console_print( "[p2sr] demo setting: %s\n", line ); }, nullptr );
		    } );

		engine.add_command(
		    "p2sr_playback",
		    "Use the demo playback controls: p2sr_playback pause|seek <ticks>|seek_to <tick>|step|restart|speed "
		    "<0-4>|side|hide|bar|previous|next|demo <index>|maps|stop|esc|enter|state.",
		    &playback_command );

		engine.add_command( "p2sr_cm_watch_latest",
		                    "Watch the newest recorded demo through the challenge mode browser's watch flow.",
		                    &cm_watch_latest_command );

		engine.add_command(
		    "p2sr_demo_watch",
		    "Watch a demo file through the client's playback: p2sr_demo_watch <file>, a path that isn't absolute in "
		    "the user data folder.",
		    &demo_watch_command );

		engine.add_command( "p2sr_demo_watch_list",
		                    "Watch demos one after another: p2sr_demo_watch_list <file> <file>... (paths that "
		                    "aren't absolute in the user data folder) or newest <count>.",
		                    &demo_watch_list_command );

		engine.add_command(
		    "p2sr_fullgame_watch_list",
		    "Watch demos as a fullgame run's, on the fullgame timer: p2sr_fullgame_watch_list <file> <file>... or "
		    "newest <count>.",
		    &fullgame_watch_list_command );

		engine.add_command( "p2sr_demo_watch_state", "Print the demo watches' state.", &demo_watch_state_command );
	}
}
