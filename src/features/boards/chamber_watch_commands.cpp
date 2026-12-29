#include "chamber_watch.h"

#include "bridge/engine_bridge.h"
#include "client.h"
#include "client/command_arguments.h"
#include "console.h"
#include "demos/demos.h"
#include "fullgame/fullgame.h"
#include "fullgame/fullgame_screen.h"
#include "store.h"

#include <algorithm>
#include <cstddef>
#include <cstdlib>
#include <string>
#include <vector>

// watching any demo, or a few one after another, from the console.
namespace p2sr::boards {
	namespace {
		// the demo's file of the index, whole.
		std::string demo_path( const demo_t& demo ) {
			return g_client.get< demos::Demos >( ).folder( ) + "/" + demo.m_file;
		}

		// -- one demo --

		// p2sr_cm_watch_latest: the newest demo, watched as from the challenge mode browser.
		void cm_watch_latest_command( const sdk::CCommand& ) {
			DemoWatch& watch = g_client.get< ChamberWatch >( ).watch( );
			demo_t     newest{ };

			// is there one?
			const bool found = g_client.store( ).demos( nullptr, &newest, 1 ) == 1;

			// watch it.
			if( found && watch.play( demo_path( newest ).c_str( ), newest.m_file ) )
				console_print( "[p2sr] cm browser: watching %s\n", newest.m_file );
			else
				console_print( "[p2sr] cm browser: no demo to watch\n" );
		}

		// p2sr_demo_watch <file>: any demo file, with its run on the timer, as the
		// Demos screen plays one (tests/game/demo_entity_splits.cfg).
		void demo_watch_command( const sdk::CCommand& command ) {
			const char*       file = command.Arg( 1 );
			const std::string path = path_in( g_client.user_data( ), file );

			const bool played = file[ 0 ] && g_client.get< ChamberWatch >( ).watch( ).play( path.c_str( ), file );

			console_print( played ? "[p2sr] demo watch: playing %s\n" : "[p2sr] demo watch: %s couldn't play\n", file );
		}

		// -- demos one after another --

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
				paths.push_back( demo_path( *demo ) );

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
		void demo_watch_list_command( const sdk::CCommand& command ) {
			const std::vector< std::string > paths  = watch_list_paths( command );
			const bool                       played = g_client.get< ChamberWatch >( ).watch( ).play_list( paths, "Demo list" );

			console_print( played ? "[p2sr] demo watch list: playing %zu demos\n"
			                      : "[p2sr] demo watch list: none of %zu played\n",
			               paths.size( ) );
		}

		// p2sr_fullgame_watch_list: the demos as the Full game board plays a run's, on
		// the fullgame timer (tests/game/fullgame_watch.cfg).
		void fullgame_watch_list_command( const sdk::CCommand& command ) {
			const std::vector< std::string > paths = watch_list_paths( command );

			// where the run starts and ends. this reads the demos on the game thread, which a test may.
			const auto&                    category = g_client.get< fullgame::Timer >( ).category( );
			const fullgame::watch_bounds_t bounds   = fullgame::watch_bounds( category, paths, Client::game_root( ) );

			console_print( "[p2sr] fullgame watch list: starts at %d ticks, ends on demo %d tick %d\n",
			               static_cast< int >( bounds.m_start_ticks ), static_cast< int >( bounds.m_end_demo ),
			               static_cast< int >( bounds.m_end_tick ) );

			// play them.
			const bool played = g_client.get< fullgame::FullgameScreen >( ).watch_list( paths, "Run", bounds );

			console_print( played ? "[p2sr] fullgame watch list: playing %zu demos\n"
			                      : "[p2sr] fullgame watch list: none of %zu played\n",
			               paths.size( ) );
		}

		void print_watch( const char* name, const DemoWatch& watch ) {
			// the demo that plays, counted from 1; 0 without a list.
			const std::size_t demo = watch.list_index( ) + ( watch.list_size( ) ? 1 : 0 );

			console_print( "[p2sr] %s watch: waiting %d, demo %zu of %zu\n", name, watch.waiting( ) ? 1 : 0, demo,
			               watch.list_size( ) );
		}

		// p2sr_demo_watch_state: where a list is, the browser's and the Full game board's.
		void demo_watch_state_command( const sdk::CCommand& ) {
			print_watch( "demo", g_client.get< ChamberWatch >( ).watch( ) );
			print_watch( "fullgame", g_client.get< fullgame::FullgameScreen >( ).watch( ) );
		}
	}

	void ChamberWatch::first_frame( ) {
		// one demo.
		game( ).add_command( "p2sr_cm_watch_latest",
		                     "Watch the newest recorded demo through the challenge mode browser's watch flow.",
		                     &cm_watch_latest_command );

		game( ).add_command(
		    "p2sr_demo_watch",
		    "Watch a demo file through the client's playback: p2sr_demo_watch <file>, a path that isn't absolute in "
		    "the user data folder.",
		    &demo_watch_command );

		// demos one after another.
		game( ).add_command( "p2sr_demo_watch_list",
		                     "Watch demos one after another: p2sr_demo_watch_list <file> <file>... (paths that "
		                     "aren't absolute in the user data folder) or newest <count>.",
		                     &demo_watch_list_command );

		game( ).add_command(
		    "p2sr_fullgame_watch_list",
		    "Watch demos as a full game run's, on the full game timer: p2sr_fullgame_watch_list <file> <file>... or "
		    "newest <count>.",
		    &fullgame_watch_list_command );

		game( ).add_command( "p2sr_demo_watch_state", "Print the demo watches' state.", &demo_watch_state_command );
	}
}
