#include "bridge/engine_bridge.h"
#include "client.h"
#include "events.h"
#include "game_state.h"
#include "report.h"
#include "test_support.h"
#include "tests.h"

#include <cstdio>
#include <regex>
#include <set>
#include <string>

// the real bridge to the game, in a process without one. every other test has a fake in its place (fake_game.h).
namespace p2sr::tests {
	namespace {
		// before the engine is up the bridge has no console to give, and this process loads no server plugin.
		bool test_bridge_offline( ) {
			EngineBridge bridge;
			const auto   command = []( const sdk::CCommand& ) {};

			// a level whose start nobody can read counts as one from a save, which is never kept.
			const bool level = bridge.level_from_save( ) && !bridge.server_has( "info_coop_spawn" );

			return !bridge.add_command( "p2sr_test_command", "", command ) && !bridge.find_variable( "sv_cheats" ) &&
			       !bridge.server_plugins_loaded( ) && level;
		}

		// it waits for the game on a thread of its own, and the events of a game that isn't there can't be heard.
		bool test_bridge_waits( ) {
			Events       events;
			game_state_t state{ };
			EngineBridge bridge;
			EngineBridge second;

			const bool started = bridge.install( events, state, nullptr, nullptr ) &&
			                     bridge.state( ) == bridge_state_t::waiting && !events.available( event_t::frame );
			const bool alone = !second.install( events, state, nullptr, nullptr );

			std::string status;
			bridge.print_status( &append_line, &status );
			bridge.remove( );

			return started && alone && status == "[p2sr]   engine bridge  waiting for the game to load\n" &&
			       bridge.state( ) == bridge_state_t::off;
		}

		// -- what it reports --

		void keep_name( void* context, const char* name, const char* ) {
			static_cast< std::set< std::string >* >( context )->insert( name );
		}

		// what every part of a client that hasn't started calls its states.
		std::set< std::string > reported_names( ) {
			std::set< std::string > names;
			Client                  client;
			Report                  report;

			report.start( &keep_name, &names );
			client.report( report );
			report.finish( );

			return names;
		}

		// the states that docs/verification.md's table names as `0x37 name`.
		std::set< std::string > documented_names( ) {
			const std::string       text = read_text( fixture_path( "../docs/verification.md" ) );
			const std::regex        state{ "`0x37 (\\w+)`" };
			std::set< std::string > names;

			for( auto match = std::sregex_iterator{ text.begin( ), text.end( ), state }; match != std::sregex_iterator{ };
			     ++match )
				names.insert( ( *match )[ 1 ] );

			return names;
		}

		bool all_in( const std::set< std::string >& names, const std::set< std::string >& others, const char* missing ) {
			bool all = true;

			for( const std::string& name : names ) {
				if( others.count( name ) )
					continue;

				std::printf( "  %s: %s\n", missing, name.c_str( ) );
				all = false;
			}

			return all;
		}

		bool test_report_documented( ) {
			const std::set< std::string > reported   = reported_names( );
			const std::set< std::string > documented = documented_names( );

			const bool written = all_in( reported, documented, "not in docs/verification.md" );
			const bool real    = all_in( documented, reported, "no class reports it" );

			return !reported.empty( ) && written && real;
		}

		constexpr test_t tests[]{
		    { "bridge without the game", test_bridge_offline },
		    { "bridge waits for the game", test_bridge_waits },
		    { "report states are documented", test_report_documented },
		};
	}

	const add_tests_t add{ tests };
}
