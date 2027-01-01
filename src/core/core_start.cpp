#include "core_start.h"

#include "bridge/engine_bridge.h"
#include "client.h"
#include "clock.h"
#include "loading/game_restart.h"
#include "loading/instant_launch.h"
#include "loading/resume.h"
#include "log_file.h"
#include "match_lobby.h"
#include "os.h"
#include "practice/practice_rows.h"
#include "test_mode.h"
#include "ui_backend.h"
#include "user_data.h"
#include "vulkan_layer.h"

#include <cstdarg>
#include <filesystem>
#include <string>
#include <system_error>

namespace p2sr {
	namespace {
		// the user data folder this run uses (use_user_data). a function's static, as the library entries log before
		// the core's globals are constructed.
		std::string& user_data_in_use( ) {
			static std::string folder;
			return folder;
		}

		// the boot log, once the folder is known.
		os::LogFile g_log;

		// -- what a restart or the boot step chose for this start --

		// a restart from the game: its resume file, read once, before the client decides on instant savestates.
		bool take_resume( const std::string& user_data, game_restart::resume_t& resume ) {
			if( !game_restart::take( user_data, unix_time( ), resume ) )
				return false;

			g_client.get< game_restart::GameRestart >( ).came_from( resume );
			early_log( "[p2sr] restart: back from a restart, %s instant savestates",
			           resume.m_instant ? "with" : "without" );

			return true;
		}

		// the boot step's answer, which only it gives: taken out of the environment, so a restart's new boot step
		// speaks anew.
		bool take_instant_answer( ) {
			const bool asked = os::environment_variable( game_restart::instant_variable ) == "1";
			os::set_environment_variable( game_restart::instant_variable, "" );

			return asked;
		}

		// -- the tests --

		// -p2sr_test <script>: its result goes to <user data>/logs/test.log, which scripts/game_test.ps1 reads, and to
		// the early log.
		os::LogFile g_test_log;
		TestMode    g_test_mode;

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

		// a scripted in-game check, run from the frame event. the client's start-up made the logs folder.
		void start_test( const std::string& user_data, const std::string& script ) {
			const std::string log = user_data + "/logs/test.log";

			std::error_code error;
			std::filesystem::remove( std::filesystem::u8path( log ), error );
			g_test_log.open( log );

			g_test_mode.set_state_source( &test_state );
			g_test_mode.install( g_client.events( ), script.c_str( ), &test_log, &run_command );
		}

		// the back buffer goes to logs/ui_test_1.bmp 5 seconds after the UI starts drawing and to ui_test_2.bmp 45
		// seconds after that, so a test run can check the UI without looking at the screen. the gap leaves time for a
		// video mode change, to see the UI survive it.
		void start_ui_test( const std::string& user_data ) {
			g_client.ui( ).add_screen( "ui_test", "test/test.rml" );
			g_client.ui( ).open( "ui_test" );

			UiBackend::instance( ).request_capture( ( user_data + "/logs/ui_test_1.bmp" ).c_str( ), 5000 );
			UiBackend::instance( ).request_capture( ( user_data + "/logs/ui_test_2.bmp" ).c_str( ), 45000 );
		}
	}

	void early_log( const char* format, ... ) {
		char         line[ 1024 ]{ };
		std::va_list arguments;

		va_start( arguments, format );
		const std::size_t length = os::format_log_line( line, sizeof( line ), format, arguments );
		va_end( arguments );

		os::debug_print( line );
		g_log.write( line, length );
	}

	void use_user_data( const boot::launch_options_t& options ) {
		user_data_in_use( ) = os::user_data_folder( options.m_data );

		if( !user_data_in_use( ).empty( ) )
			g_log.open( user_data_in_use( ) + "/logs/p2sr.log" );
	}

	bool start_core( const boot::launch_options_t& options ) {
		use_user_data( options );
		const std::string user_data = user_data_in_use( );

		// with instant savestates or without: a restart's choice, else the boot step's answer.
		game_restart::resume_t resume;
		const bool             resumed = take_resume( user_data, resume );
		const bool             asked   = take_instant_answer( );

		g_client.get< practice::Savestates >( ).ask_for( resumed ? resume.m_instant : asked );

		// a test run's restart names the script the new start runs.
		std::string test_script = options.m_test_script;

		if( resumed && !test_script.empty( ) && !resume.m_test_script.empty( ) )
			test_script = resume.m_test_script;

		// start the client.
		if( !g_client.startup( { user_data.c_str( ), options.m_safe, !test_script.empty( ) } ) ) {
			early_log( "[p2sr] client couldn't start: no user data folder" );
			return false;
		}

		early_log( "[p2sr] client started" );

		// a background game the scripts started (scripts/lib/game_process.ps1) runs at full speed although it never has
		// focus: the row is on from the start, through its setting, as the fixes only install at the first frame. such
		// a game's data folder is the run's own.
		if( options.m_no_focus_sleep ) {
			Config& config = g_client.config( );
			config.set_toggle( config.find( "feature_no_focus_sleep" ), true );
		}

		if( !test_script.empty( ) )
			start_test( user_data, test_script );

		if( options.m_ui_test )
			start_ui_test( user_data );

		return true;
	}

	void stop_core( ) {
		// on Linux the graphics device has to end with the game, before the connection to the X server closes
		// (docs/re/renderer.md). tests/game/quit.ps1 looks for this line.
		if( const VulkanLayer& layer = vulkan_layer( ); layer.loaded( ) )
			early_log( layer.device_alive( ) ? "[p2sr] the graphics device outlived the game"
			                                 : "[p2sr] the graphics device went with the game" );

		g_client.shutdown( );
		g_client.config( ).finish_saves( );
		early_log( "[p2sr] client stopped: everything is saved" );
	}
}
