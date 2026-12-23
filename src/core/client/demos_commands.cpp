#include "demos_part.h"

#include "command_arguments.h"
#include "console.h"
#include "demos/stamp_summary.h"
#include "game_part.h"
#include "hud_part.h"
#include "menus_part.h"
#include "mod_loader.h"
#include "run_part.h"

#include <algorithm>
#include <cstddef>
#include <cstdlib>
#include <string>
#include <vector>

namespace p2sr {

	namespace {
		// -- a demo's verification data --

		// p2sr_demo_verify [file]: players see the summary on the Demos screen. a path that
		// isn't absolute is in the demos folder; without one, it is the newest demo.
		void P2SR_CDECL demo_verify_command( const sdk::CCommand& command ) {
			const char* file = command.Arg( 1 );
			demo_t      newest{ };

			// no file given: take the newest.
			if( !file[ 0 ] ) {
				if( g_client.store( ).demos( nullptr, &newest, 1 ) != 1 ) {
					console_print( "[p2sr] demo verify: no recorded demo\n" );
					return;
				}

				file = newest.m_file;
			}

			// read it.
			const std::string      path = path_in( g_client.demos( ).m_demo_folder, file );
			demos::stamp::report_t report;

			if( !demos::stamp::read_file( path, report ) ) {
				console_print( "[p2sr] demo verify: %s couldn't be read as a demo\n", path.c_str( ) );
				return;
			}

			// say what it holds.
			console_print( "[p2sr] demo verify: %s\n", path.c_str( ) );
			demos::print_report(
			    report, []( void*, const char* line ) { console_print( "[p2sr]   %s\n", line ); }, nullptr );
		}

		// p2sr_demo_settings: the settings outside the console that a demo starting now
		// records, with each picture's BLAKE3; the Settings page shows them to players.
		void P2SR_CDECL demo_settings_command( const sdk::CCommand& ) {
			g_client.demos( ).m_demo_stamps.print_settings(
			    []( void*, const char* line ) { console_print( "[p2sr] demo setting: %s\n", line ); }, nullptr );
		}

		// -- playing one demo --

		// p2sr_demos_play <file>: the Demos screen's Play, for one demo of the index.
		void P2SR_CDECL demos_play_command( const sdk::CCommand& command ) {
			const char* file   = command.Arg( 1 );
			const bool  played = g_client.demos( ).m_demos_screen.play_file( file );

			console_print( played ? "[p2sr] demos screen: playing %s\n" : "[p2sr] demos screen: %s couldn't play\n",
			               file );
		}

		// p2sr_cm_watch_latest: the newest demo, watched as from the challenge mode browser.
		void P2SR_CDECL cm_watch_latest_command( const sdk::CCommand& ) {
			DemosPart& demos = g_client.demos( );
			demo_t     newest{ };

			// is there one?
			const bool        found = g_client.store( ).demos( nullptr, &newest, 1 ) == 1;
			const std::string path  = demos.m_demo_folder + "/" + newest.m_file;

			// watch it.
			if( found && demos.m_cm_watch.play( path.c_str( ), newest.m_file ) )
				console_print( "[p2sr] cm browser: watching %s\n", newest.m_file );
			else
				console_print( "[p2sr] cm browser: no demo to watch\n" );
		}

		// p2sr_demo_watch <file>: any demo file, with its run on the timer, as the
		// Demos screen plays one (tests/game/demo_entity_splits.cfg).
		void P2SR_CDECL demo_watch_command( const sdk::CCommand& command ) {
			const char*       file = command.Arg( 1 );
			const std::string path = path_in( g_client.user_data( ), file );

			const bool played = file[ 0 ] && g_client.demos( ).m_cm_watch.play( path.c_str( ), file );

			console_print( played ? "[p2sr] demo watch: playing %s\n" : "[p2sr] demo watch: %s couldn't play\n", file );
		}

		// -- the playback controls --

		// what the controls show, with the game's tick.
		void print_playback( const boards::PlaybackControls& playback ) {
			const game_state_t& state = g_client.game_state( );

			// the controls.
			const char* controls = playback.showing( ) ? "showing" : "hidden";
			const char* seek_bar = playback.length_known( ) ? "shown" : "hidden";
			const char* ui       = playback.clean( ) ? "hidden" : "shown";
			const char* bar      = playback.bar_hidden( ) ? "hidden" : "shown";
			const char* paused   = playback.paused( ) ? "paused" : "playing";
			const char* question = playback.asking( ) ? "open" : "closed";

			// where they are.
			const int  position = static_cast< int >( playback.position( ) );
			const int  length   = static_cast< int >( playback.length( ) );
			const auto lift     = static_cast< double >( g_client.hud( ).m_hud.registry( ).lift( ) );

			// the game.
			const int   tick    = static_cast< int >( state.m_tick );
			const char* demo    = state.m_demo_playback ? "plays" : "stopped";
			const char* loading = state.m_loading ? "yes" : "no";

			console_print( "[p2sr] playback: %s, position %d of %d ticks, seek bar %s, UI %s, bar %s, HUD lift "
			               "%.2f; game tick %d, demo %s, loading %s; %s, leave question %s\n",
			               controls, position, length, seek_bar, ui, bar, lift, tick, demo, loading, paused, question );
		}

		// p2sr_playback state, or <control> [value] (tests/game/demo_menu.cfg, cm_finish_watch.cfg).
		void P2SR_CDECL playback_command( const sdk::CCommand& command ) {
			boards::PlaybackControls& playback = g_client.demos( ).m_playback;

			// only asked how they are?
			if( argument_is( command, 1, "state" ) ) {
				print_playback( playback );
				return;
			}

			// press one.
			const char* control = command.Arg( 1 );
			const char* value   = command.Arg( 2 );

			if( !playback.command( control, value ) ) {
				console_print( "[p2sr] playback: %s %s didn't run\n", control, value );
				return;
			}

			// where it went: a seek lands on an aligned tick.
			console_print( "[p2sr] playback: %s %s, at %d\n", control, value,
			               static_cast< int >( playback.position( ) ) );
		}

		// -- playing demos one after another --

		// the newest demos of the index, oldest first.
		std::vector< std::string > newest_paths( const char* wanted ) {
			const int             count = std::clamp( std::atoi( wanted ), 1, 32 );
			std::vector< demo_t > newest( static_cast< std::size_t >( count ) );

			// there may be fewer.
			const std::size_t found = g_client.store( ).demos( nullptr, newest.data( ), newest.size( ) );
			newest.resize( found );

			// the index has the newest first.
			std::vector< std::string > paths;

			for( auto demo = newest.rbegin( ); demo != newest.rend( ); ++demo )
				paths.push_back( g_client.demos( ).m_demo_folder + "/" + demo->m_file );

			return paths;
		}

		// a list command's demos: newest <count>, or <file> <file>... (a path
		// that isn't absolute is in the user data folder).
		std::vector< std::string > watch_list_paths( const sdk::CCommand& command ) {
			if( argument_is( command, 1, "newest" ) )
				return newest_paths( command.Arg( 2 ) );

			std::vector< std::string > paths;

			for( int index = 1; index < command.ArgC( ); ++index )
				paths.push_back( path_in( g_client.user_data( ), command.Arg( index ) ) );

			return paths;
		}

		// p2sr_demo_watch_list: the demos as one watch (tests/game/watch_demo_list.cfg).
		void P2SR_CDECL demo_watch_list_command( const sdk::CCommand& command ) {
			const std::vector< std::string > paths  = watch_list_paths( command );
			const bool                       played = g_client.demos( ).m_cm_watch.play_list( paths, "Demo list" );

			console_print( played ? "[p2sr] demo watch list: playing %zu demos\n"
			                      : "[p2sr] demo watch list: none of %zu played\n",
			               paths.size( ) );
		}

		// p2sr_fullgame_watch_list: the demos as the Full game board plays a run's, on
		// the fullgame timer (tests/game/fullgame_watch.cfg).
		void P2SR_CDECL fullgame_watch_list_command( const sdk::CCommand& command ) {
			const std::vector< std::string > paths = watch_list_paths( command );

			// where the run starts and ends. this reads the demos on the game thread, which a test may.
			const auto&                    category = g_client.run( ).m_fullgame.category( );
			const fullgame::watch_bounds_t bounds   = fullgame::watch_bounds( category, paths, Client::game_root( ) );

			console_print( "[p2sr] fullgame watch list: starts at %d ticks, ends on demo %d tick %d\n",
			               static_cast< int >( bounds.m_start_ticks ), static_cast< int >( bounds.m_end_demo ),
			               static_cast< int >( bounds.m_end_tick ) );

			// play them.
			const bool played = g_client.menus( ).m_fullgame_menu.watch_list( paths, "Run", bounds );

			console_print( played ? "[p2sr] fullgame watch list: playing %zu demos\n"
			                      : "[p2sr] fullgame watch list: none of %zu played\n",
			               paths.size( ) );
		}

		void print_watch( const char* name, const boards::DemoWatch& watch ) {
			// the demo that plays, counted from 1; 0 without a list.
			const std::size_t demo = watch.list_index( ) + ( watch.list_size( ) ? 1 : 0 );

			console_print( "[p2sr] %s watch: waiting %d, demo %zu of %zu\n", name, watch.waiting( ) ? 1 : 0, demo,
			               watch.list_size( ) );
		}

		// p2sr_demo_watch_state: where a list is, the browser's and the Full game board's.
		void P2SR_CDECL demo_watch_state_command( const sdk::CCommand& ) {
			print_watch( "demo", g_client.demos( ).m_cm_watch );
			print_watch( "fullgame", g_client.menus( ).m_fullgame_menu.watch( ) );
		}
	}

	void DemosPart::add_commands( ) {
		EngineBridge& engine = m_client->game( ).m_engine;

		// one demo, and what it holds.
		engine.add_command( "p2sr_demos_play", "Play a recorded demo through the Demos screen: p2sr_demos_play <file>.",
		                    &demos_play_command );

		engine.add_command(
		    "p2sr_demo_verify",
		    "Check a demo's signature and demo data format and print its verification data: p2sr_demo_verify [file], "
		    "the newest demo without one.",
		    &demo_verify_command );

		engine.add_command(
		    "p2sr_demo_settings",
		    "Print the crosshair and portal indicator settings a demo records, with each picture's file and BLAKE3.",
		    &demo_settings_command );

		engine.add_word_command( "p2sr_playback", "Use the demo playback controls",
		                         "pause|seek <ticks>|seek_to <tick>|step|restart|speed <0-4>|side|hide|bar|previous|"
		                         "next|demo <index>|maps|stop|esc|enter|state",
		                         &playback_command );

		engine.add_command( "p2sr_cm_watch_latest",
		                    "Watch the newest recorded demo through the challenge mode browser's watch flow.",
		                    &cm_watch_latest_command );

		engine.add_command(
		    "p2sr_demo_watch",
		    "Watch a demo file through the client's playback: p2sr_demo_watch <file>, a path that isn't absolute in "
		    "the user data folder.",
		    &demo_watch_command );

		// demos one after another.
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
