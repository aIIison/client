#include "boot_log.h"

#include "os.h"
#include "text_windows.h"
#include "user_data.h"

#include <Windows.h>

#include <cstdarg>
#include <cstdio>

namespace p2sr::boot {
	namespace {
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

		using dll_notification_fn_t = VOID( CALLBACK* )( ULONG reason, const dll_notification_t* data, PVOID context );
		using register_dll_notification_fn_t = LONG( NTAPI* )( ULONG flags, dll_notification_fn_t callback,
		                                                       PVOID context, PVOID* cookie );

		constexpr ULONG dll_loaded = 1;

		// runs under the loader lock: only kernel32 calls that never load a module.
		VOID CALLBACK on_dll_notification( ULONG reason, const dll_notification_t* data, PVOID context ) {
			static_cast< void >( context );

			if( !data || !data->m_full_name || !data->m_full_name->m_buffer )
				return;

			const std::wstring name( data->m_full_name->m_buffer, data->m_full_name->m_length / sizeof( wchar_t ) );
			write_log( "[p2sr] module %s: %s", reason == dll_loaded ? "loaded" : "unloaded",
			           os::to_utf8( name ).c_str( ) );
		}
	}

	void open_log( const std::string& folder ) {
		if( folder.empty( ) )
			return;

		const std::wstring logs = os::to_wide_path( folder + "/logs" );
		CreateDirectoryW( os::to_wide_path( folder ).c_str( ), nullptr );
		CreateDirectoryW( logs.c_str( ), nullptr );

		// keep the previous run for bug reports. the path keeps '\'
		// separators, as the error dialog shows it.
		const std::wstring current  = os::to_wide_path( folder + "/logs/p2sr.log" );
		const std::wstring previous = os::to_wide_path( folder + "/logs/p2sr.previous.log" );
		MoveFileExW( current.c_str( ), previous.c_str( ), MOVEFILE_REPLACE_EXISTING );

		const std::string path = os::to_utf8( current );
		if( os::append_file( path, nullptr, 0 ) )
			g_log_path = path;
	}

	const std::string& log_path( ) {
		return g_log_path;
	}

	void write_log( const char* format, ... ) {
		char         line[ 4096 ]{ };
		std::va_list arguments;
		va_start( arguments, format );
		const std::size_t length = os::format_log_line( line, sizeof( line ), format, arguments );
		va_end( arguments );

		os::debug_print( line );

		if( !g_log_path.empty( ) )
			os::append_file( g_log_path, line, length );
	}

	void log_module_loads( ) {
		const auto register_notification = reinterpret_cast< register_dll_notification_fn_t >(
		    os::module_export( os::find_module( "ntdll.dll" ), "LdrRegisterDllNotification" ) );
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
