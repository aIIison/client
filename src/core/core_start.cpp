#include "core_start.h"

#include "client.h"
#include "clock.h"
#include "loading/instant_launch.h"
#include "loading/resume.h"
#include "os.h"
#include "test_mode.h"
#include "ui_backend.h"
#include "user_data.h"

#include <cstdarg>
#include <filesystem>
#include <string>
#include <system_error>

namespace p2sr {
	namespace {
		// the user data folder this run uses (use_user_data). a function's
		// static, as the library entries log before the core's globals are
		// constructed.
		std::string& user_data_in_use( ) {
			static std::string folder;
			return folder;
		}

		// -p2sr_test <script>: its result goes to <user data>/logs/test.log,
		// which scripts/game_test.ps1 reads, and to the early log.
		std::string g_test_log;
		TestMode    g_test_mode;

		void test_log( const char* line ) {
			early_log( "%s", line );
			const std::string text = std::string( line ) + "\n";
			os::append_file( g_test_log, text.data( ), text.size( ) );
		}

		bool run_command( const char* command ) {
			return g_client.run_command( command );
		}
	}

	void early_log( const char* format, ... ) {
		char         line[ 1024 ]{ };
		std::va_list arguments;
		va_start( arguments, format );
		const std::size_t length = os::format_log_line( line, sizeof( line ), format, arguments );
		va_end( arguments );

		os::debug_print( line );
		const std::string& folder = user_data_in_use( );
		if( !folder.empty( ) )
			os::append_file( folder + "/logs/p2sr.log", line, length );
	}

	void use_user_data( const boot::launch_options_t& options ) {
		user_data_in_use( ) = os::user_data_folder( options.m_data );
	}

	bool start_core( const boot::launch_options_t& options ) {
		use_user_data( options );
		const std::string user_data = user_data_in_use( );

		// a restart from the game: its resume file, read once, before
		// the client decides on instant savestates. a test run's restart
		// names the script the new start runs.
		game_restart::resume_t resume;
		const bool             resumed = game_restart::take( user_data, unix_time( ), resume );
		if( resumed ) {
			g_client.resume_after_restart( resume );
			early_log( "[p2sr] restart: back from a restart, %s instant savestates",
			           resume.m_instant ? "with" : "without" );
		}

		// else the boot step's answer, which only it gives: taken
		// out of the environment, so a restart's new boot step speaks anew.
		const bool asked_instant = os::environment_variable( game_restart::instant_variable ) == "1";
		os::set_environment_variable( game_restart::instant_variable, "" );
		g_client.start_instant( resumed ? resume.m_instant : asked_instant );
		const std::string test_script = resumed && !options.m_test_script.empty( ) && !resume.m_test_script.empty( )
		                                    ? resume.m_test_script
		                                    : options.m_test_script;
		const bool        started = g_client.startup( { user_data.c_str( ), options.m_safe, !test_script.empty( ) } );
		early_log( started ? "[p2sr] client started" : "[p2sr] client couldn't start: no user data folder" );

		if( !started )
			return false;

		// a background game the scripts started (scripts/lib/game_process.ps1)
		// runs at full speed although it never has focus: the row is
		// on from the start, through its setting, as the fixes only install at
		// the first frame. such a game's data folder is the run's own.
		if( options.m_no_focus_sleep ) {
			Config& config = g_client.config( );
			config.set_toggle( config.find( "feature_no_focus_sleep" ), true );
		}

		// a scripted in-game check, run from the frame event. the client's
		// start-up made the logs folder.
		if( !test_script.empty( ) ) {
			std::error_code error;
			g_test_log = user_data + "/logs/test.log";
			std::filesystem::remove( std::filesystem::u8path( g_test_log ), error );
			g_test_mode.install( g_client.events( ), test_script.c_str( ), &test_log, &run_command );
		}

		if( options.m_ui_test ) {
			g_client.ui( ).add_screen( "ui_test", "test/test.rml" );
			g_client.ui( ).open( "ui_test" );

			// 5 seconds after the UI starts drawing, and 45 seconds after
			// that, the back buffer goes to logs/ui_test_1.bmp and
			// ui_test_2.bmp, so a test run can check the UI without looking
			// at the screen. the gap leaves time for a video mode change, to
			// see the UI survive it.
			UiBackend::instance( ).request_capture( ( user_data + "/logs/ui_test_1.bmp" ).c_str( ), 5000 );
			UiBackend::instance( ).request_capture( ( user_data + "/logs/ui_test_2.bmp" ).c_str( ), 45000 );
		}

		return true;
	}
}
