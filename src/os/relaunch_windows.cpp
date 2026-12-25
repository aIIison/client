#include "relaunch.h"

#include "text_windows.h"
#include "user_data.h"

#include <Windows.h>

#include <cwchar>

namespace p2sr::os {
	namespace {
		// what the boot step keeps for the core, and the game a restart's
		// new process waits for. process environment only: nothing is written.
		constexpr const wchar_t* boot_path_variable         = L"P2SR_BOOT_PATH";
		constexpr const wchar_t* boot_command_line_variable = L"P2SR_BOOT_COMMAND_LINE";
		constexpr const wchar_t* wait_variable              = L"P2SR_WAIT_FOR_GAME";

		std::wstring variable( const wchar_t* name ) {
			const DWORD length = GetEnvironmentVariableW( name, nullptr, 0 );
			if( length == 0 )
				return { };

			std::wstring value( length, L'\0' );
			value.resize( GetEnvironmentVariableW( name, value.data( ), length ) );

			return value;
		}
	}

	void remember_boot( const std::string& path, const std::string& command_line ) {
		SetEnvironmentVariableW( boot_path_variable, to_wide( path ).c_str( ) );
		SetEnvironmentVariableW( boot_command_line_variable, to_wide( command_line ).c_str( ) );
	}

	bool restarted_in_container( ) {
		return false;
	}

	bool can_relaunch( ) {
		return !variable( boot_path_variable ).empty( ) && !variable( boot_command_line_variable ).empty( );
	}

	bool relaunch_after_exit( std::uint32_t& id, std::string& problem ) {
		const std::wstring path         = variable( boot_path_variable );
		std::wstring       command_line = variable( boot_command_line_variable );
		if( path.empty( ) || command_line.empty( ) ) {
			problem = "the game wasn't started through p2sr.exe";
			return false;
		}

		// the new process inherits the variable naming this one, and only it:
		// it goes again at once.
		wchar_t own[ 16 ];
		std::swprintf( own, sizeof( own ) / sizeof( own[ 0 ] ), L"%lu", GetCurrentProcessId( ) );
		SetEnvironmentVariableW( wait_variable, own );

		// the game's own window state, as run_updated gives its new p2sr.exe.
		STARTUPINFOW current{ };
		GetStartupInfoW( &current );
		STARTUPINFOW startup{ };
		startup.cb          = sizeof( startup );
		startup.dwFlags     = current.dwFlags & STARTF_USESHOWWINDOW;
		startup.wShowWindow = current.wShowWindow;

		// out of a job that ends with this process (an updated p2sr.exe's
		// parent holds one), where the job allows it.
		PROCESS_INFORMATION process{ };

		BOOL started = CreateProcessW( path.c_str( ), command_line.data( ), nullptr, nullptr, FALSE,
		                               CREATE_BREAKAWAY_FROM_JOB, nullptr, nullptr, &startup, &process );
		if( !started && GetLastError( ) == ERROR_ACCESS_DENIED )
			started = CreateProcessW( path.c_str( ), command_line.data( ), nullptr, nullptr, FALSE, 0, nullptr, nullptr,
			                          &startup, &process );

		const DWORD error = started ? ERROR_SUCCESS : GetLastError( );
		SetEnvironmentVariableW( wait_variable, nullptr );

		if( !started ) {
			problem = "p2sr.exe couldn't start: " + system_error_text( error );
			return false;
		}

		id = process.dwProcessId;
		CloseHandle( process.hThread );
		CloseHandle( process.hProcess );

		return true;
	}

	bool wait_for_previous_game( std::uint32_t timeout_ms, std::string& problem ) {
		const std::wstring named = variable( wait_variable );
		if( named.empty( ) )
			return true;

		// once: the game this process starts doesn't inherit it.
		SetEnvironmentVariableW( wait_variable, nullptr );
		const DWORD  id      = std::wcstoul( named.c_str( ), nullptr, 10 );
		const HANDLE process = id ? OpenProcess( SYNCHRONIZE, FALSE, id ) : nullptr;

		// gone already (or never a process): nothing to wait for.
		if( !process )
			return true;

		const DWORD waited = WaitForSingleObject( process, timeout_ms );
		CloseHandle( process );

		if( waited == WAIT_OBJECT_0 )
			return true;

		problem = "the game before the restart didn't close within " + std::to_string( timeout_ms / 1000 ) + " seconds";
		return false;
	}
}
