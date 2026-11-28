#include "version.h"

#include <Windows.h>

#include <cstdio>
#include <cstring>

namespace p2sr {
	namespace {
		// the engine console doesn't exist yet when the core loads, so the
		// first lines go to the debugger and to the boot log,
		// %APPDATA%\P2SR Client\logs\p2sr.log, which p2sr.exe opened. the
		// core's own logging replaces this once os/ (#17) and the engine
		// bridge (#8) are in.
		void early_log( const char* text ) {
			SYSTEMTIME time{ };
			GetLocalTime( &time );
			char line[ 256 ]{ };
			std::snprintf( line, sizeof( line ), "%02u:%02u:%02u.%03u %s\n", time.wHour, time.wMinute, time.wSecond, time.wMilliseconds, text );
			OutputDebugStringA( line );

			wchar_t     path[ MAX_PATH ]{ };
			const DWORD length = GetEnvironmentVariableW( L"APPDATA", path, MAX_PATH );
			if( length == 0 || length + 32 >= MAX_PATH )
				return;
			wcscat_s( path, L"\\P2SR Client\\logs\\p2sr.log" );

			// append-only and shared, like p2sr.exe's own handle on the file.
			const HANDLE file = CreateFileW( path, FILE_APPEND_DATA, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr );
			if( file == INVALID_HANDLE_VALUE )
				return;

			DWORD written{ };
			WriteFile( file, line, static_cast< DWORD >( std::strlen( line ) ), &written, nullptr );
			CloseHandle( file );
		}
	}
}

// lets p2sr.exe check that it loaded the core from the same build.
extern "C" __declspec( dllexport ) const char* p2sr_core_version( ) {
	return p2sr::version( );
}

// the real start-up (Client::install_features) arrives with a later task;
// for now the core proves it is in the process before the engine.
BOOL WINAPI DllMain( HINSTANCE instance, DWORD reason, LPVOID reserved ) {
	static_cast< void >( reserved );
	if( reason == DLL_PROCESS_ATTACH ) {
		DisableThreadLibraryCalls( instance );
		// p2sr.exe loads the core before launcher.dll; if engine.dll is
		// already here, something else loaded us and the log says so.
		p2sr::early_log( GetModuleHandleW( L"engine.dll" ) ? "[p2sr] loaded after engine" : "[p2sr] loaded before engine" );
	}

	return TRUE;
}
