#include "process_windows.h"

namespace p2sr::os {
	DWORD start_process( const std::wstring& program, std::wstring command_line, DWORD& process ) {
		STARTUPINFOW current{ };
		GetStartupInfoW( &current );
		STARTUPINFOW startup{ };
		startup.cb          = sizeof( startup );
		startup.dwFlags     = current.dwFlags & STARTF_USESHOWWINDOW;
		startup.wShowWindow = current.wShowWindow;

		// out of a job that ends with this process (an updated p2sr.exe's parent holds one), where the job allows it.
		PROCESS_INFORMATION started{ };
		for( const DWORD flags : { static_cast< DWORD >( CREATE_BREAKAWAY_FROM_JOB ), DWORD{ 0 } } ) {
			if( CreateProcessW( program.c_str( ), command_line.data( ), nullptr, nullptr, FALSE, flags, nullptr, nullptr,
			                    &startup, &started ) ) {
				process = started.dwProcessId;
				CloseHandle( started.hThread );
				CloseHandle( started.hProcess );
				return ERROR_SUCCESS;
			}

			if( GetLastError( ) != ERROR_ACCESS_DENIED )
				break;
		}

		return GetLastError( );
	}
}
