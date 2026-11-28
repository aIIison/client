#include "boot_log.h"
#include "boot_text.h"

#include <Windows.h>

#include <cstdarg>
#include <cstdio>

namespace p2sr::boot {
	namespace {
		HANDLE      g_log{ INVALID_HANDLE_VALUE };
		std::string g_log_path;

		// ntdll's module load notifications (documented as
		// LdrRegisterDllNotification); the loaded and unloaded payloads share
		// this layout.
		struct unicode_string_t {
			USHORT m_length;
			USHORT m_maximum_length;
			PWSTR  m_buffer;
		};

		struct dll_notification_t {
			ULONG                   m_flags;
			const unicode_string_t* m_full_name;
			const unicode_string_t* m_base_name;
			PVOID                   m_base;
			ULONG                   m_size;
		};

		using dll_notification_fn_t          = VOID( CALLBACK* )( ULONG reason, const dll_notification_t* data, PVOID context );
		using register_dll_notification_fn_t = LONG( NTAPI* )( ULONG flags, dll_notification_fn_t callback, PVOID context, PVOID* cookie );

		constexpr ULONG dll_loaded = 1;

		// runs under the loader lock: only kernel32 calls that never load a module.
		VOID CALLBACK on_dll_notification( ULONG reason, const dll_notification_t* data, PVOID context ) {
			static_cast< void >( context );
			if( !data || !data->m_full_name || !data->m_full_name->m_buffer )
				return;

			const std::wstring name( data->m_full_name->m_buffer, data->m_full_name->m_length / sizeof( wchar_t ) );
			write_log( "[p2sr] module %s: %s", reason == dll_loaded ? "loaded" : "unloaded", to_utf8( name ).c_str( ) );
		}
	}

	std::string user_data_folder( ) {
		wchar_t     buffer[ MAX_PATH ]{ };
		const DWORD length = GetEnvironmentVariableW( L"APPDATA", buffer, MAX_PATH );
		if( length == 0 || length >= MAX_PATH )
			return { };

		return to_utf8( std::wstring( buffer, length ) ) + "\\P2SR Client";
	}

	void open_log( ) {
		const std::string folder = user_data_folder( );
		if( folder.empty( ) )
			return;

		const std::wstring logs = to_wide( folder + "\\logs" );
		CreateDirectoryW( to_wide( folder ).c_str( ), nullptr );
		CreateDirectoryW( logs.c_str( ), nullptr );

		// keep the previous run for bug reports. a log another running copy
		// still holds stays where it is, and this run appends to it.
		const std::wstring current  = logs + L"\\p2sr.log";
		const std::wstring previous = logs + L"\\p2sr.previous.log";
		MoveFileExW( current.c_str( ), previous.c_str( ), MOVEFILE_REPLACE_EXISTING );

		// append-only, so the core's own handle on the same file never
		// overwrites our lines or we its.
		g_log = CreateFileW( current.c_str( ), FILE_APPEND_DATA, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr );
		if( g_log != INVALID_HANDLE_VALUE )
			g_log_path = to_utf8( current );
	}

	const std::string& log_path( ) {
		return g_log_path;
	}

	void write_log( const char* format, ... ) {
		SYSTEMTIME time{ };
		GetLocalTime( &time );

		char      line[ 4096 ]{ };
		const int prefix = std::snprintf( line, sizeof( line ), "%02u:%02u:%02u.%03u ", time.wHour, time.wMinute, time.wSecond, time.wMilliseconds );

		std::va_list arguments;
		va_start( arguments, format );
		const int written = std::vsnprintf( line + prefix, sizeof( line ) - prefix - 1, format, arguments );
		va_end( arguments );

		// a line that didn't fit is cut, never dropped.
		std::size_t length = static_cast< std::size_t >( prefix ) + ( written < 0 ? 0 : static_cast< std::size_t >( written ) );
		if( length > sizeof( line ) - 2 )
			length = sizeof( line ) - 2;
		line[ length++ ] = '\n';
		line[ length ]   = '\0';

		OutputDebugStringA( line );
		if( g_log == INVALID_HANDLE_VALUE )
			return;

		DWORD unused{ };
		WriteFile( g_log, line, static_cast< DWORD >( length ), &unused, nullptr );
	}

	void log_module_loads( ) {
		const HMODULE ntdll                 = GetModuleHandleW( L"ntdll.dll" );
		const auto    register_notification = ntdll ? reinterpret_cast< register_dll_notification_fn_t >( GetProcAddress( ntdll, "LdrRegisterDllNotification" ) ) : nullptr;
		if( !register_notification ) {
			write_log( "[p2sr] module loads aren't logged: LdrRegisterDllNotification is missing" );
			return;
		}

		// registered for the life of the process; it costs one log line per module load.
		PVOID cookie{ };
		if( register_notification( 0, &on_dll_notification, nullptr, &cookie ) != 0 )
			write_log( "[p2sr] module loads aren't logged: LdrRegisterDllNotification failed" );
	}
}
