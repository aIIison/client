#include "snapshot_memory.h"

#include "dll_notification_windows.h"
#include "text_windows.h"

#include <Windows.h>

#include <atomic>
#include <cwctype>
#include <string>
#include <vector>

namespace p2sr::os {

	namespace {

		bool writable_protection( DWORD protection ) noexcept {
			if( protection & PAGE_GUARD )
				return false;

			const DWORD base          = protection & 0xff;
			const bool  writable      = base == PAGE_READWRITE || base == PAGE_EXECUTE_READWRITE;
			const bool  copy_on_write = base == PAGE_WRITECOPY || base == PAGE_EXECUTE_WRITECOPY;

			return writable || copy_on_write;
		}

		page_state_t state_of( DWORD state ) noexcept {
			switch( state ) {
			case MEM_COMMIT:
				return page_state_t::committed;
			case MEM_RESERVE:
				return page_state_t::reserved;
			default:
				return page_state_t::free;
			}
		}

		// null when this Windows' ntdll has none of that name.
		template < typename function_t >
		function_t ntdll_function( const char* name ) noexcept {
			return reinterpret_cast< function_t >( GetProcAddress( GetModuleHandleA( "ntdll.dll" ), name ) );
		}

		// the threads suspend_other_threads stopped, until they are resumed.
		constexpr std::size_t max_suspended{ 1024 };
		HANDLE                g_suspended[ max_suspended ]{ };
		std::size_t           g_suspended_count{ };

		// NtGetNextThread walks the threads of one process. toolhelp walks
		// every thread of the system and remaps its snapshot at each step,
		// which takes tens of milliseconds with Steam and a browser open.
		using next_thread_fn_t = LONG( NTAPI* )( HANDLE process, HANDLE thread, ACCESS_MASK access, ULONG attributes,
		                                         ULONG flags, PHANDLE next );

		// where a thread's thread-local slots are (TlsAlloc): 64 in its TEB,
		// the rest in a block made when one of them is first set. winternl.h
		// names the first of both and leaves the offsets of the 32-bit TEB out.
		constexpr std::size_t teb_slots{ 0xe10 };
		constexpr std::size_t teb_slot_count{ 64 };
		constexpr std::size_t teb_more_slots{ 0xf94 };
		constexpr std::size_t more_slot_count{ 1024 };
		static_assert( sizeof( void* ) == 4 );

		struct thread_basic_information_t {
			LONG          m_exit_status;
			std::uint8_t* m_teb;
			HANDLE        m_process;
			HANDLE        m_thread;
			ULONG_PTR     m_affinity;
			LONG          m_priority;
			LONG          m_base_priority;
		};

		using query_thread_fn_t = LONG( NTAPI* )( HANDLE thread, ULONG information, PVOID out, ULONG size,
		                                          PULONG written );

		std::uint8_t* teb_of( HANDLE thread ) noexcept {
			static const auto query = ntdll_function< query_thread_fn_t >( "NtQueryInformationThread" );

			thread_basic_information_t information{ };
			if( !query || query( thread, 0, &information, sizeof( information ), nullptr ) < 0 )
				return nullptr;

			return information.m_teb;
		}

		// some of one thread's slots.
		struct thread_slots_t {
			std::uint32_t   m_thread;
			std::uintptr_t* m_slots;
			std::size_t     m_count;
			std::size_t     m_first;  // the first one's index
		};

		// visit( thread id, slot index, slot ) for each that points into [start, end).
		template < typename visit_t >
		void visit_slots( const thread_slots_t& slots, std::uintptr_t start, std::uintptr_t end,
		                  visit_t& visit ) noexcept {
			for( std::size_t index = 0; index < slots.m_count; ++index ) {
				std::uintptr_t& slot = slots.m_slots[ index ];
				if( slot >= start && slot < end )
					visit( slots.m_thread, static_cast< std::uint32_t >( slots.m_first + index ), slot );
			}
		}

		// the same for every slot of the caller and the stopped threads.
		template < typename visit_t >
		void each_thread_pointer( std::uintptr_t start, std::uintptr_t end, visit_t& visit ) noexcept {
			for( std::size_t index = 0; index <= g_suspended_count; ++index ) {
				// the caller comes last.
				const bool          self = index == g_suspended_count;
				std::uint8_t* const teb  = teb_of( self ? GetCurrentThread( ) : g_suspended[ index ] );
				if( !teb )
					continue;

				thread_slots_t slots{ };
				slots.m_thread = self ? GetCurrentThreadId( ) : GetThreadId( g_suspended[ index ] );
				slots.m_slots  = reinterpret_cast< std::uintptr_t* >( teb + teb_slots );
				slots.m_count  = teb_slot_count;
				visit_slots( slots, start, end, visit );

				// the rest, once the thread has set one of them.
				slots.m_slots = *reinterpret_cast< std::uintptr_t** >( teb + teb_more_slots );
				slots.m_count = more_slot_count;
				slots.m_first = teb_slot_count;

				if( slots.m_slots )
					visit_slots( slots, start, end, visit );
			}
		}

		// notes each pointer, as long as there is room.
		struct pointer_list_t {
			thread_pointer_t* m_out;
			std::size_t       m_max;
			std::size_t       m_count;

			void operator( )( std::uint32_t thread, std::uint32_t slot, std::uintptr_t& value ) noexcept {
				if( m_count < m_max )
					m_out[ m_count++ ] = { thread, slot, value };
			}
		};

		// puts back what each was when the list was made; null when it isn't in it.
		struct pointer_restore_t {
			const thread_pointer_t* m_saved;
			std::size_t             m_count;

			void operator( )( std::uint32_t thread, std::uint32_t slot, std::uintptr_t& value ) const noexcept {
				std::uintptr_t then = 0;

				for( std::size_t index = 0; index < m_count; ++index )
					if( m_saved[ index ].m_thread == thread && m_saved[ index ].m_slot == slot )
						then = m_saved[ index ].m_value;

				value = then;
			}
		};

		// the caller itself, and those that go on.
		bool kept( DWORD thread, const std::uint32_t* keep, std::size_t keep_count ) noexcept {
			if( thread == GetCurrentThreadId( ) )
				return true;

			for( std::size_t index = 0; index < keep_count; ++index )
				if( keep[ index ] == thread )
					return true;

			return false;
		}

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
			if( reason != dll_loaded || !watches )
				return;

			if( !data || !data->m_base_name || !data->m_base_name->m_buffer )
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
				g_library_watches[ index ].m_loaded( name, reinterpret_cast< std::uintptr_t >( data->m_base ),
				                                     data->m_size, g_library_watches[ index ].m_context );
		}

	}

	bool query_pages( const void* address, pages_t& pages ) noexcept {
		MEMORY_BASIC_INFORMATION info{ };
		if( !VirtualQuery( address, &info, sizeof( info ) ) )
			return false;

		pages.m_base       = reinterpret_cast< std::uintptr_t >( info.BaseAddress );
		pages.m_size       = info.RegionSize;
		pages.m_allocation = reinterpret_cast< std::uintptr_t >( info.AllocationBase );
		pages.m_state      = state_of( info.State );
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

	std::size_t written_pages( const void* start, std::size_t size, std::uintptr_t* out, std::size_t max,
	                           bool& overflow ) noexcept {
		ULONG_PTR count{ max };
		DWORD     granularity{ };
		overflow = false;

		if( GetWriteWatch( 0, const_cast< void* >( start ), size, reinterpret_cast< PVOID* >( out ), &count,
		                   &granularity ) != 0 ) {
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
		return CreateFileMappingA( INVALID_HANDLE_VALUE, nullptr, PAGE_READWRITE, 0, static_cast< DWORD >( size ),
		                           nullptr );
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
		static const auto next_thread = ntdll_function< next_thread_fn_t >( "NtGetNextThread" );

		g_suspended_count = 0;

		if( !next_thread )
			return 0;

		// the walk goes on from the handle before, so each one is closed only after the
		// next was asked for; those of the stopped threads stay open.
		const ACCESS_MASK access = THREAD_SUSPEND_RESUME | THREAD_GET_CONTEXT | THREAD_QUERY_LIMITED_INFORMATION;
		HANDLE            current{ };
		HANDLE            next{ };
		bool              current_kept{ };  // current is in g_suspended, and the walk still needs it
		while( next_thread( GetCurrentProcess( ), current, access, 0, 0, &next ) >= 0 ) {
			if( current && !current_kept )
				CloseHandle( current );

			current      = next;
			current_kept = false;

			if( kept( GetThreadId( current ), keep, keep_count ) || g_suspended_count >= max_suspended )
				continue;

			if( SuspendThread( current ) == static_cast< DWORD >( -1 ) )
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

	std::size_t thread_pointers( std::uintptr_t start, std::uintptr_t end, thread_pointer_t* out,
	                             std::size_t max ) noexcept {
		pointer_list_t list{ };
		list.m_out = out;
		list.m_max = max;
		each_thread_pointer( start, end, list );

		return list.m_count;
	}

	void restore_thread_pointers( std::uintptr_t start, std::uintptr_t end, const thread_pointer_t* saved,
	                              std::size_t count ) noexcept {
		pointer_restore_t restore{ };
		restore.m_saved = saved;
		restore.m_count = count;
		each_thread_pointer( start, end, restore );
	}

	bool watch_library_loads( library_loaded_fn_t loaded, void* context ) noexcept {
		const std::size_t count = g_library_watch_count.load( std::memory_order_relaxed );
		if( !loaded || count == max_library_watches )
			return false;

		// one notification for the life of the process, taken by the first
		// watch; the later ones join its list.
		if( !count && !register_dll_notification( &on_dll_notification ) )
			return false;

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
			// the headers, then the export directory, which names the file.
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

			std::size_t index = 0;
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
		const auto handle = reinterpret_cast< HANDLE >( file );
		if( GetFileType( handle ) != FILE_TYPE_DISK )
			return false;

		// moving it by 0 says where it is.
		LARGE_INTEGER zero{ };
		LARGE_INTEGER at{ };

		LARGE_INTEGER length{ };
		if( !GetFileSizeEx( handle, &length ) || !SetFilePointerEx( handle, zero, &at, FILE_CURRENT ) )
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

	namespace {
		// what the file holds from its start, written to a new file at path.
		bool write_copy( HANDLE file, const std::wstring& path ) {
			const HANDLE copy = CreateFileW( path.c_str( ), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS,
			                                 FILE_ATTRIBUTE_NORMAL, nullptr );
			if( copy == INVALID_HANDLE_VALUE )
				return false;

			std::vector< char > bytes( std::size_t{ 1 } << 20 );
			LARGE_INTEGER       zero{ };
			DWORD               read{ };
			DWORD               written{ };
			bool                good = SetFilePointerEx( file, zero, nullptr, FILE_BEGIN ) != 0;

			do {
				good = good && ReadFile( file, bytes.data( ), static_cast< DWORD >( bytes.size( ) ), &read, nullptr ) &&
				       WriteFile( copy, bytes.data( ), read, &written, nullptr ) && written == read;
			} while( good && read );

			CloseHandle( copy );
			return good;
		}
	}

	bool copy_file_to( std::uintptr_t file, const char* path ) {
		std::int64_t position{ };
		std::int64_t size{ };
		if( !file_position( file, position, size ) )
			return false;

		// the handle keeps its place in the file.
		const std::wstring to     = to_wide_path( path );
		const std::wstring copy   = to + L".copy";
		const std::wstring old    = to + L".old";
		const bool         copied = write_copy( reinterpret_cast< HANDLE >( file ), copy );
		set_file_position( file, position );

		// a name can't be taken from an open file, but the file can be renamed.
		const bool there = copied && GetFileAttributesW( to.c_str( ) ) != INVALID_FILE_ATTRIBUTES;
		const bool moved = copied && ( !there || MoveFileExW( to.c_str( ), old.c_str( ), MOVEFILE_REPLACE_EXISTING ) );

		if( !moved || !MoveFileExW( copy.c_str( ), to.c_str( ), 0 ) ) {
			DeleteFileW( copy.c_str( ) );
			if( there && moved )
				MoveFileExW( old.c_str( ), to.c_str( ), 0 );

			return false;
		}

		// it stays for whoever has it open, without a name.
		if( there )
			DeleteFileW( old.c_str( ) );

		return true;
	}

}
