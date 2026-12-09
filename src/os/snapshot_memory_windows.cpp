#include "snapshot_memory.h"

#include <Windows.h>

#include <atomic>
#include <cwctype>

namespace p2sr::os {

	namespace {

		bool writable_protection( DWORD protection ) noexcept {
			const DWORD base = protection & 0xff;
			return !( protection & PAGE_GUARD ) &&
			       ( base == PAGE_READWRITE || base == PAGE_EXECUTE_READWRITE || base == PAGE_WRITECOPY || base == PAGE_EXECUTE_WRITECOPY );
		}

		// the threads suspend_other_threads stopped, until they are resumed.
		constexpr std::size_t max_suspended{ 1024 };
		HANDLE                g_suspended[ max_suspended ]{ };
		std::size_t           g_suspended_count{ };

		// NtGetNextThread walks the threads of one process. toolhelp walks
		// every thread of the system and remaps its snapshot at each step,
		// which takes tens of milliseconds with Steam and a browser open.
		using next_thread_fn_t = LONG( NTAPI* )( HANDLE process, HANDLE thread, ACCESS_MASK access, ULONG attributes, ULONG flags, PHANDLE next );

		// ntdll's module load notifications (LdrRegisterDllNotification), as
		// boot_log_windows.cpp reads them.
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
		constexpr ULONG dll_loaded{ 1 };

		// everyone watching, in the order they asked. they all ask before the
		// engine loads, on the thread that starts the client.
		struct library_watch_t {
			library_loaded_fn_t m_loaded;
			void*               m_context;
		};

		constexpr std::size_t      max_library_watches{ 4 };
		library_watch_t            g_library_watches[ max_library_watches ]{ };
		std::atomic< std::size_t > g_library_watch_count{ };

		VOID CALLBACK on_dll_notification( ULONG reason, const dll_notification_t* data, PVOID ) {
			const std::size_t watches = g_library_watch_count.load( std::memory_order_acquire );
			if( reason != dll_loaded || !data || !data->m_base_name || !data->m_base_name->m_buffer || !watches )
				return;

			// module names are ASCII; anything else can't be one we look for.
			char              name[ 64 ]{ };
			const std::size_t length = data->m_base_name->m_length / sizeof( wchar_t );
			if( length >= sizeof( name ) )
				return;

			for( std::size_t index = 0; index < length; ++index ) {
				const wchar_t character = data->m_base_name->m_buffer[ index ];
				if( character > 0x7f )
					return;
				name[ index ] = static_cast< char >( std::towlower( character ) );
			}

			for( std::size_t index = 0; index < watches; ++index )
				g_library_watches[ index ].m_loaded( name, reinterpret_cast< std::uintptr_t >( data->m_base ), data->m_size, g_library_watches[ index ].m_context );
		}

	}

	bool query_pages( const void* address, pages_t& pages ) noexcept {
		MEMORY_BASIC_INFORMATION info{ };
		if( !VirtualQuery( address, &info, sizeof( info ) ) )
			return false;

		pages.m_base       = reinterpret_cast< std::uintptr_t >( info.BaseAddress );
		pages.m_size       = info.RegionSize;
		pages.m_allocation = reinterpret_cast< std::uintptr_t >( info.AllocationBase );
		pages.m_state      = info.State == MEM_COMMIT ? page_state_t::committed : info.State == MEM_RESERVE ? page_state_t::reserved
		                                                                                                    : page_state_t::free;
		pages.m_image      = info.Type == MEM_IMAGE;
		pages.m_writable   = info.State == MEM_COMMIT && writable_protection( info.Protect );
		return true;
	}

	bool commit_pages( void* address, std::size_t size ) noexcept {
		return VirtualAlloc( address, size, MEM_COMMIT, PAGE_READWRITE ) != nullptr;
	}

	void* reserve_watched( std::size_t size ) noexcept {
		return VirtualAlloc( nullptr, size, MEM_RESERVE | MEM_WRITE_WATCH, PAGE_READWRITE );
	}

	bool writes_watched( ) noexcept {
		return true;
	}

	std::size_t written_pages( const void* start, std::size_t size, std::uintptr_t* out, std::size_t max, bool& overflow ) noexcept {
		ULONG_PTR count{ max };
		DWORD     granularity{ };
		overflow = false;
		if( GetWriteWatch( 0, const_cast< void* >( start ), size, reinterpret_cast< PVOID* >( out ), &count, &granularity ) != 0 ) {
			overflow = true;
			return 0;
		}

		// a full list may have been cut short.
		overflow = count == max;
		return count;
	}

	void reset_written( const void* start, std::size_t size ) noexcept {
		ResetWriteWatch( const_cast< void* >( start ), size );
	}

	void* create_store( std::size_t size ) noexcept {
		return CreateFileMappingA( INVALID_HANDLE_VALUE, nullptr, PAGE_READWRITE, 0, static_cast< DWORD >( size ), nullptr );
	}

	void close_store( void* store ) noexcept {
		if( store )
			CloseHandle( store );
	}

	void* map_store( void* store, std::size_t offset, std::size_t size, bool write ) noexcept {
		return MapViewOfFile( store, write ? FILE_MAP_WRITE : FILE_MAP_READ, 0, static_cast< DWORD >( offset ), size );
	}

	void unmap_store( void* view ) noexcept {
		if( view )
			UnmapViewOfFile( view );
	}

	std::uint64_t available_commit( ) noexcept {
		MEMORYSTATUSEX status{ };
		status.dwLength = sizeof( status );
		return GlobalMemoryStatusEx( &status ) ? status.ullAvailPageFile : 0;
	}

	std::size_t suspend_other_threads( const std::uint32_t* keep, std::size_t keep_count ) noexcept {
		static const auto next_thread = reinterpret_cast< next_thread_fn_t >( GetProcAddress( GetModuleHandleA( "ntdll.dll" ), "NtGetNextThread" ) );
		g_suspended_count             = 0;
		if( !next_thread )
			return 0;

		const DWORD       self   = GetCurrentThreadId( );
		const ACCESS_MASK access = THREAD_SUSPEND_RESUME | THREAD_GET_CONTEXT | THREAD_QUERY_LIMITED_INFORMATION;
		HANDLE            current{ };
		HANDLE            next{ };
		bool              current_kept{ };  // current is in g_suspended, and the walk still needs it
		while( next_thread( GetCurrentProcess( ), current, access, 0, 0, &next ) >= 0 ) {
			if( current && !current_kept )
				CloseHandle( current );
			current      = next;
			current_kept = false;

			const DWORD id   = GetThreadId( current );
			bool        skip = id == self;
			for( std::size_t index = 0; index < keep_count && !skip; ++index )
				skip = keep[ index ] == id;
			if( skip || g_suspended_count >= max_suspended || SuspendThread( current ) == static_cast< DWORD >( -1 ) )
				continue;

			g_suspended[ g_suspended_count++ ] = current;
			current_kept                       = true;
		}

		if( current && !current_kept )
			CloseHandle( current );

		// SuspendThread only queues the suspension; GetThreadContext returns
		// once the thread really stopped. asking after every suspension was
		// queued lets their waits overlap.
		for( std::size_t index = 0; index < g_suspended_count; ++index ) {
			CONTEXT context{ };
			context.ContextFlags = CONTEXT_CONTROL;
			GetThreadContext( g_suspended[ index ], &context );
		}

		return g_suspended_count;
	}

	void resume_other_threads( ) noexcept {
		for( std::size_t index = 0; index < g_suspended_count; ++index ) {
			ResumeThread( g_suspended[ index ] );
			CloseHandle( g_suspended[ index ] );
		}

		g_suspended_count = 0;
	}

	bool watch_library_loads( library_loaded_fn_t loaded, void* context ) noexcept {
		const std::size_t count = g_library_watch_count.load( std::memory_order_relaxed );
		if( !loaded || count == max_library_watches )
			return false;

		// one notification for the life of the process, taken by the first
		// watch; the later ones join its list.
		if( !count ) {
			const auto register_notification = reinterpret_cast< register_dll_notification_fn_t >( GetProcAddress( GetModuleHandleA( "ntdll.dll" ), "LdrRegisterDllNotification" ) );
			PVOID      cookie{ };
			if( !register_notification || register_notification( 0, &on_dll_notification, nullptr, &cookie ) != 0 )
				return false;
		}

		g_library_watches[ count ] = { loaded, context };
		g_library_watch_count.store( count + 1, std::memory_order_release );
		return true;
	}

	std::size_t capture_stack( void** frames, std::size_t max ) noexcept {
		return RtlCaptureStackBackTrace( 0, static_cast< DWORD >( max ), frames, nullptr );
	}

	void image_name( std::uintptr_t base, char* out, std::size_t size ) noexcept {
		if( !out || !size )
			return;

		out[ 0 ] = '\0';
		__try {
			const auto* dos = reinterpret_cast< const IMAGE_DOS_HEADER* >( base );
			if( dos->e_magic != IMAGE_DOS_SIGNATURE )
				return;

			const auto* nt = reinterpret_cast< const IMAGE_NT_HEADERS* >( base + dos->e_lfanew );
			if( nt->Signature != IMAGE_NT_SIGNATURE )
				return;

			const IMAGE_DATA_DIRECTORY directory = nt->OptionalHeader.DataDirectory[ IMAGE_DIRECTORY_ENTRY_EXPORT ];
			if( !directory.VirtualAddress )
				return;

			const auto* exports = reinterpret_cast< const IMAGE_EXPORT_DIRECTORY* >( base + directory.VirtualAddress );
			const char* name    = reinterpret_cast< const char* >( base + exports->Name );
			std::size_t index   = 0;
			for( ; index + 1 < size && name[ index ]; ++index ) {
				const char character = name[ index ];
				out[ index ]         = character >= 'A' && character <= 'Z' ? static_cast< char >( character + 32 ) : character;
			}
			out[ index ] = '\0';
		} __except( EXCEPTION_EXECUTE_HANDLER ) {
			out[ 0 ] = '\0';
		}
	}

	bool file_position( std::uintptr_t file, std::int64_t& position, std::int64_t& size ) noexcept {
		const auto    handle = reinterpret_cast< HANDLE >( file );
		LARGE_INTEGER zero{ };
		LARGE_INTEGER at{ };
		LARGE_INTEGER length{ };
		if( GetFileType( handle ) != FILE_TYPE_DISK || !GetFileSizeEx( handle, &length ) || !SetFilePointerEx( handle, zero, &at, FILE_CURRENT ) )
			return false;

		position = at.QuadPart;
		size     = length.QuadPart;
		return true;
	}

	bool set_file_position( std::uintptr_t file, std::int64_t position ) noexcept {
		LARGE_INTEGER to{ };
		to.QuadPart = position;
		return SetFilePointerEx( reinterpret_cast< HANDLE >( file ), to, nullptr, FILE_BEGIN ) != 0;
	}

	bool truncate_file( std::uintptr_t file, std::int64_t size ) noexcept {
		const auto    handle = reinterpret_cast< HANDLE >( file );
		LARGE_INTEGER length{ };
		if( !GetFileSizeEx( handle, &length ) || length.QuadPart <= size )
			return false;

		return set_file_position( file, size ) && SetEndOfFile( handle );
	}

}
