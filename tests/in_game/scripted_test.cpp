#include "scripted_test.h"

#include "bridge/engine_bridge.h"
#include "client.h"
#include "core_start.h"
#include "log_file.h"
#include "match_lobby.h"

#include <filesystem>
#include <string>
#include <system_error>

namespace p2sr {
	namespace {
		// what the test says goes to <user data>/logs/test.log, which scripts/game_test.ps1 reads, and to the early log.
		os::LogFile g_test_log;

		void test_log( const char* line ) {
			early_log( "%s", line );

			const std::string text = std::string( line ) + "\n";
			g_test_log.write( text.data( ), text.size( ) );
		}

		bool run_command( const char* command ) {
			return g_client.run_command( command );
		}

		// what the game's state doesn't have (TestMode::set_state_source).
		std::string test_state( const std::string& field ) {
			if( field == "match_session" )
				return g_client.get< MatchLobby >( ).any_session( );

			if( field == "saved_maps" )
				return std::to_string( g_client.get< MatchLobby >( ).maps_complete( ) );

			return std::to_string( g_client.game( ).finished_courses( ) );
		}
	}

	ScriptedTest::ScriptedTest( ) : SelfAdding{ "scripted_test", stage_t::mods } {
	}

	void ScriptedTest::install( ) {
		if( !client( ).test_mode( ) )
			return;

		// a log of its own, without the last run's result. the client's start-up made the folder.
		const std::string log = client( ).user_data( ) + "/logs/test.log";

		std::error_code error;
		std::filesystem::remove( std::filesystem::u8path( log ), error );
		g_test_log.open( log );

		m_test.set_state_source( &test_state );

		if( !m_test.install( events( ), client( ).test_script( ).c_str( ), &test_log, &run_command ) )
			fail( "the script of -p2sr_test can't run; logs/test.log says why" );
	}

	void ScriptedTest::remove( ) {
		m_test.remove( );
	}
}
