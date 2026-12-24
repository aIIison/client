#include "snapshot_memory.h"

#include "opcodes.h"

#include <dirent.h>
#include <dlfcn.h>
#include <fcntl.h>
#include <link.h>
#include <linux/futex.h>
#include <sched.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <sys/time.h>
#include <unistd.h>
#include <unwind.h>

#include <algorithm>
#include <atomic>
#include <cerrno>
#include <climits>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <filesystem>
#include <iterator>
#include <string>
#include <system_error>

namespace p2sr::os {

	namespace {

		constexpr std::size_t page_size{ 0x1000 };

		// ---- the process' memory map -------------------------------------------

		// read whole, without the C library's streams, and used again for a
		// moment: a savestate asks about every module section in a row. the
		// table grows: software rendering alone maps thousands of runs.
		constexpr std::size_t first_runs{ 16384 };
		constexpr long        runs_fresh_ns{ 20'000'000 };
		pages_t*              g_runs{ };
		std::size_t           g_run_room{ };
		std::size_t           g_run_count{ };
		timespec              g_runs_read{ };

		std::uintptr_t hexadecimal( const char*& cursor ) noexcept {
			std::uintptr_t value = 0;

			for( ;; ++cursor ) {
				const char character = *cursor;
				if( character >= '0' && character <= '9' )
					value = value * 16 + static_cast< std::uintptr_t >( character - '0' );
				else if( character >= 'a' && character <= 'f' )
					value = value * 16 + static_cast< std::uintptr_t >( character - 'a' + 10 );
				else
					return value;
			}
		}

		// room for twice as many runs, from the OS: a stopped thread may hold the heap's lock.
		bool grow_runs( ) noexcept {
			const std::size_t size = g_run_room * sizeof( pages_t );
			const std::size_t more = size ? size * 2 : first_runs * sizeof( pages_t );

			void* const room = size ? mremap( g_runs, size, more, MREMAP_MAYMOVE )
			                        : mmap( nullptr, more, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0 );
			if( room == MAP_FAILED )
				return false;

			g_runs     = static_cast< pages_t* >( room );
			g_run_room = more / sizeof( pages_t );

			return true;
		}

		// "start-end rwxp offset ..."; false when there is no room for it.
		bool add_run( const char* line ) noexcept {
			if( g_run_count == g_run_room && !grow_runs( ) )
				return false;

			const std::uintptr_t start = hexadecimal( line );
			const std::uintptr_t end   = hexadecimal( ++line );
			const bool           held  = line[ 1 ] == 'r' || line[ 2 ] == 'w' || line[ 3 ] == 'x';

			// a module's zeroed data isn't told from other memory here, so
			// every private run counts as a module's.
			pages_t& run     = g_runs[ g_run_count++ ];
			run.m_base       = start;
			run.m_size       = end - start;
			run.m_allocation = start;
			run.m_state      = held ? page_state_t::committed : page_state_t::reserved;
			run.m_image      = line[ 4 ] == 'p';
			run.m_writable   = line[ 2 ] == 'w';

			return true;
		}

		// adds every whole line of text; returns where the unfinished last one
		// starts, or null when they don't all fit.
		char* add_runs( char* text, const char* end ) noexcept {
			for( ;; ) {
				void* const line_end = std::memchr( text, '\n', static_cast< std::size_t >( end - text ) );
				if( !line_end )
					return text;

				if( !add_run( text ) )
					return nullptr;

				text = static_cast< char* >( line_end ) + 1;
			}
		}

		bool read_runs( ) noexcept {
			// the map read a moment ago still holds.
			timespec now{ };
			clock_gettime( CLOCK_MONOTONIC, &now );

			if( g_run_count && now.tv_sec == g_runs_read.tv_sec && now.tv_nsec - g_runs_read.tv_nsec < runs_fresh_ns )
				return true;

			const int file = ::open( "/proc/self/maps", O_RDONLY | O_CLOEXEC );
			if( file < 0 )
				return false;

			// a line cut off by the buffer's end goes to its start, before the next read.
			static char buffer[ 0x10000 ];
			std::size_t kept = 0;
			g_run_count      = 0;

			for( ssize_t got; ( got = ::read( file, buffer + kept, sizeof( buffer ) - kept - 1 ) ) > 0; ) {
				char* const end = buffer + kept + got;
				*end            = '\0';

				// half a map is no map.
				const char* const rest = add_runs( buffer, end );
				if( !rest ) {
					g_run_count = 0;
					break;
				}

				kept = static_cast< std::size_t >( end - rest );
				std::memmove( buffer, rest, kept );
			}

			::close( file );
			g_runs_read = now;

			return g_run_count != 0;
		}

		// ---- stopping the other threads -------------------------------------------

		// a signal nothing else uses stops a thread in its handler until
		// g_stop is 0 again.
		int                g_signal{ };
		std::atomic< int > g_stop{ };
		std::atomic< int > g_stopped{ };
		constexpr long     stop_wait_ns{ 100'000 };
		constexpr int      stop_tries{ 5000 };  // half a second

		// the stopped threads, each noted by itself: its id and its control
		// block, which leads to its thread-local memory.
		struct stopped_thread_t {
			std::uint32_t  m_id;
			std::uintptr_t m_control;
		};

		constexpr std::size_t      max_noted{ 512 };
		stopped_thread_t           g_noted[ max_noted ]{ };
		std::atomic< std::size_t > g_noted_count{ };

		stopped_thread_t this_thread( ) noexcept {
			std::uintptr_t control{ };
			__asm__( "movl %%gs:0, %0" : "=r"( control ) );

			return { static_cast< std::uint32_t >( syscall( SYS_gettid ) ), control };
		}

		void on_stop( int ) {
			const int error = errno;
			const int stop  = g_stop.load( );

			// 0: a late signal, the copy is over.
			if( stop ) {
				const std::size_t index = g_noted_count.fetch_add( 1 );
				if( index < max_noted )
					g_noted[ index ] = this_thread( );

				// last: whoever counts the stopped threads then reads the note.
				g_stopped.fetch_add( 1 );
				while( g_stop.load( ) == stop )
					syscall( SYS_futex, &g_stop, FUTEX_WAIT_PRIVATE, stop, nullptr, nullptr, 0 );

				g_stopped.fetch_sub( 1 );
			}

			errno = error;
		}

		bool take_signal( ) noexcept {
			for( int number = SIGRTMAX; !g_signal && number > SIGRTMIN; --number ) {
				struct sigaction current{ };
				if( sigaction( number, nullptr, &current ) != 0 || current.sa_handler != SIG_DFL )
					continue;

				struct sigaction wanted{ };
				wanted.sa_handler = &on_stop;
				wanted.sa_flags   = SA_RESTART;
				sigfillset( &wanted.sa_mask );

				if( sigaction( number, &wanted, nullptr ) == 0 )
					g_signal = number;
			}

			return g_signal != 0;
		}

		// the graphics driver's threads block every signal; they never touch
		// the game's memory, so they go on.
		bool blocks_signal( const char* thread ) noexcept {
			char path[ 64 ];
			std::snprintf( path, sizeof( path ), "/proc/self/task/%s/status", thread );

			const int file = ::open( path, O_RDONLY | O_CLOEXEC );
			if( file < 0 )
				return true;  // gone already

			char          buffer[ 2048 ];
			const ssize_t got = ::read( file, buffer, sizeof( buffer ) - 1 );
			::close( file );

			if( got <= 0 )
				return true;

			// "SigBlk:" and the blocked signals as hexadecimal bits.
			buffer[ got ]               = '\0';
			const char* const   at      = std::strstr( buffer, "SigBlk:" );
			const std::uint64_t blocked = at ? std::strtoull( at + 7, nullptr, 16 ) : 0;

			return ( blocked >> ( g_signal - 1 ) ) & 1;
		}

		// one entry of a directory, as the kernel hands them out.
		struct directory_entry_t {
			std::uint64_t  m_inode;
			std::int64_t   m_offset;
			unsigned short m_length;
			unsigned char  m_type;
			char           m_name[ 1 ];
		};

		// the threads that go on.
		struct kept_threads_t {
			const std::uint32_t* m_ids;
			std::size_t          m_count;

			bool has( std::uint32_t thread ) const noexcept {
				for( std::size_t index = 0; index < m_count; ++index )
					if( m_ids[ index ] == thread )
						return true;

				return false;
			}
		};

		// sends the stop signal to the thread of that name in /proc/self/task; false
		// for one that goes on, and for "." and "..".
		bool ask_to_stop( const char* name, const kept_threads_t& kept ) noexcept {
			const auto id   = static_cast< std::uint32_t >( std::strtoul( name, nullptr, 10 ) );
			const auto self = static_cast< std::uint32_t >( syscall( SYS_gettid ) );
			if( !id || id == self || kept.has( id ) || blocks_signal( name ) )
				return false;

			return syscall( SYS_tgkill, getpid( ), id, g_signal ) == 0;
		}

		// returns how many were asked.
		int ask_every_thread( int directory, const kept_threads_t& kept ) noexcept {
			alignas( 8 ) char buffer[ 4096 ];
			int               asked = 0;

			for( long got; ( got = syscall( SYS_getdents64, directory, buffer, sizeof( buffer ) ) ) > 0; ) {
				for( long at = 0; at < got; ) {
					const auto& entry = *reinterpret_cast< const directory_entry_t* >( buffer + at );
					at += entry.m_length;

					if( ask_to_stop( entry.m_name, kept ) )
						++asked;
				}
			}

			return asked;
		}

		// ---- thread-local memory ---------------------------------------------------

		// a module's __thread variables: each thread has its own copy, which it
		// gets when it first uses one of them.
		struct thread_storage_t {
			std::size_t m_module;  // the loader's number for it, from 1.
			std::size_t m_words;
		};

		constexpr std::size_t max_storages{ 256 };
		thread_storage_t      g_storages[ max_storages ]{ };
		std::size_t           g_storage_count{ };

		int add_storage( dl_phdr_info* module, std::size_t, void* ) {
			for( int index = 0; index < module->dlpi_phnum && g_storage_count < max_storages; ++index ) {
				const ElfW( Phdr )& part = module->dlpi_phdr[ index ];

				if( part.p_type == PT_TLS && module->dlpi_tls_modid )
					g_storages[ g_storage_count++ ] = { module->dlpi_tls_modid,
					                                    part.p_memsz / sizeof( std::uintptr_t ) };
			}

			return 0;
		}

		// takes the loader's lock: only while every thread runs.
		void find_storages( ) noexcept {
			g_storage_count = 0;
			dl_iterate_phdr( &add_storage, nullptr );
		}

		// glibc's table of a thread's copies, the second word of its control
		// block. entry 0 is a counter, the one before it holds the last index.
		struct storage_entry_t {
			std::uintptr_t m_value;
			std::uintptr_t m_to_free;
		};
		static_assert( sizeof( storage_entry_t ) == 8 );
		constexpr std::uintptr_t no_storage{ ~std::uintptr_t{} };

		// a word of thread-local memory that points into the range asked for.
		struct found_pointer_t {
			std::uint32_t   m_thread;
			std::uint32_t   m_slot;
			std::uintptr_t* m_where;
		};

		constexpr std::size_t max_found{ 1024 };
		found_pointer_t       g_found[ max_found ]{ };
		std::size_t           g_found_count{ };

		// a thread's copy of a module's variables; null when it has none yet.
		// asking the loader instead could wait for a lock a stopped thread holds.
		std::uintptr_t* storage_of( const stopped_thread_t& thread, const thread_storage_t& storage ) noexcept {
			// a thread that didn't stop in time hasn't noted itself.
			if( !thread.m_control )
				return nullptr;

			const auto* const entries = reinterpret_cast< const storage_entry_t* const* >( thread.m_control )[ 1 ];
			if( !entries || storage.m_module > entries[ -1 ].m_value )
				return nullptr;

			const std::uintptr_t memory = entries[ storage.m_module ].m_value;
			return memory == no_storage ? nullptr : reinterpret_cast< std::uintptr_t* >( memory );
		}

		void find_in_storage( const stopped_thread_t& thread, const thread_storage_t& storage, std::uintptr_t start,
		                      std::uintptr_t end ) noexcept {
			std::uintptr_t* const words = storage_of( thread, storage );
			if( !words )
				return;

			for( std::size_t word = 0; word < storage.m_words; ++word ) {
				if( words[ word ] < start || words[ word ] >= end || g_found_count == max_found )
					continue;

				const auto slot            = static_cast< std::uint32_t >( storage.m_module << 16 | word );
				g_found[ g_found_count++ ] = { thread.m_id, slot, &words[ word ] };
			}
		}

		// g_found: every pointer into [start, end) in the thread-local memory of
		// the caller and the stopped threads.
		void find_thread_pointers( std::uintptr_t start, std::uintptr_t end ) noexcept {
			g_found_count = 0;

			const stopped_thread_t self  = this_thread( );
			const std::size_t      noted = std::min( g_noted_count.load( ), max_noted );

			for( std::size_t which = 0; which < g_storage_count; ++which ) {
				find_in_storage( self, g_storages[ which ], start, end );

				for( std::size_t index = 0; index < noted; ++index )
					find_in_storage( g_noted[ index ], g_storages[ which ], start, end );
			}
		}

		// what the pointer was when saved was read; 0: it wasn't there.
		std::uintptr_t saved_value( const found_pointer_t& found, const thread_pointer_t* saved,
		                            std::size_t count ) noexcept {
			for( std::size_t index = 0; index < count; ++index )
				if( saved[ index ].m_thread == found.m_thread && saved[ index ].m_slot == found.m_slot )
					return saved[ index ].m_value;

			return 0;
		}

		// ---- module loads ----------------------------------------------------------

		// everyone watching, in the order they asked. they all ask before the
		// engine loads, on the thread that starts the client.
		struct library_watch_t {
			library_loaded_fn_t m_loaded;
			void*               m_context;
		};

		constexpr std::size_t      max_library_watches{ 4 };
		library_watch_t            g_library_watches[ max_library_watches ]{ };
		std::atomic< std::size_t > g_library_watch_count{ };
		const r_debug*             g_debug{ };
		constexpr std::size_t      max_objects{ 1024 };
		const link_map*            g_seen[ max_objects ]{ };
		std::size_t                g_seen_count{ };

		bool seen( const link_map* object ) noexcept {
			for( std::size_t index = 0; index < g_seen_count; ++index )
				if( g_seen[ index ] == object )
					return true;

			return false;
		}

		void report( const link_map& object ) {
			const char* path = object.l_name;
			if( !path || !path[ 0 ] )
				return;

			const char* const slash = std::strrchr( path, '/' );
			char              name[ 64 ]{ };
			std::snprintf( name, sizeof( name ), "%s", slash ? slash + 1 : path );

			const std::size_t watches = g_library_watch_count.load( std::memory_order_acquire );
			for( std::size_t index = 0; index < watches; ++index )
				g_library_watches[ index ].m_loaded( name, object.l_addr, 0, g_library_watches[ index ].m_context );
		}

		// the dynamic loader calls its debugger hook whenever its list of
		// modules changed, before a new one runs.
		void on_modules_changed( ) {
			if( !g_library_watch_count.load( std::memory_order_acquire ) || g_debug->r_state != r_debug::RT_CONSISTENT )
				return;

			static const link_map* fresh[ max_objects ];
			std::size_t            fresh_count = 0;
			static const link_map* now[ max_objects ];

			std::size_t count = 0;
			for( const link_map* object = g_debug->r_map; object && count < max_objects; object = object->l_next ) {
				now[ count++ ] = object;

				if( !seen( object ) )
					fresh[ fresh_count++ ] = object;
			}

			std::memcpy( g_seen, now, count * sizeof( now[ 0 ] ) );
			g_seen_count = count;

			// a module's dependencies come after it: they are reported first.
			while( fresh_count )
				report( *fresh[ --fresh_count ] );
		}

		// the hook is an empty function; the jump to ours takes its padding.
		bool take_debugger_hook( ) noexcept {
			auto* const code = reinterpret_cast< std::uint8_t* >( g_debug->r_brk );
			if( !code )
				return false;

			// it must do nothing but return, after the mark for indirect jumps if it has
			// one: "ret", or "rep ret".
			static constexpr std::uint8_t endbr[]{ 0xf3, 0x0f, 0x1e, 0xfb };
			const bool                    marked = std::memcmp( code, endbr, sizeof( endbr ) ) == 0;

			const std::uint8_t* const body    = code + ( marked ? sizeof( endbr ) : 0 );
			const bool                returns = body[ 0 ] == x86::ret || ( body[ 0 ] == x86::rep_prefix && body[ 1 ] == x86::ret );
			if( !returns )
				return false;

			const std::uintptr_t page = reinterpret_cast< std::uintptr_t >( code ) & ~( page_size - 1 );
			if( mprotect( reinterpret_cast< void* >( page ), page_size * 2, PROT_READ | PROT_WRITE | PROT_EXEC ) != 0 )
				return false;

			// jmp on_modules_changed
			const auto         from     = reinterpret_cast< std::uintptr_t >( code );
			const auto         to       = reinterpret_cast< std::uintptr_t >( &on_modules_changed );
			const std::int32_t relative = static_cast< std::int32_t >( to - from - 5 );
			code[ 0 ]                   = x86::jmp_rel32;
			std::memcpy( code + 1, &relative, sizeof( relative ) );
			mprotect( reinterpret_cast< void* >( page ), page_size * 2, PROT_READ | PROT_EXEC );

			return true;
		}

		struct frames_t {
			void**      m_out;
			std::size_t m_max;
			std::size_t m_count;
		};

		_Unwind_Reason_Code add_frame( _Unwind_Context* context, void* data ) {
			auto& frames = *static_cast< frames_t* >( data );
			if( frames.m_count == frames.m_max )
				return _URC_END_OF_STACK;

			frames.m_out[ frames.m_count++ ] = reinterpret_cast< void* >( _Unwind_GetIP( context ) );
			return _URC_NO_REASON;
		}

		// a store is a memory file; its handle is never null.
		int store_file( void* store ) noexcept {
			return static_cast< int >( reinterpret_cast< std::intptr_t >( store ) ) - 1;
		}

		std::uint64_t memory_line( const char* text, const char* name ) noexcept {
			const char* const at = std::strstr( text, name );
			return at ? std::strtoull( at + std::strlen( name ), nullptr, 10 ) * 1024 : 0;
		}

	}

	bool query_pages( const void* address, pages_t& pages ) noexcept {
		if( !read_runs( ) )
			return false;

		const std::uintptr_t wanted = reinterpret_cast< std::uintptr_t >( address );
		std::size_t          low = 0, high = g_run_count;
		while( low < high ) {
			const std::size_t middle = ( low + high ) / 2;
			if( g_runs[ middle ].m_base + g_runs[ middle ].m_size <= wanted )
				low = middle + 1;
			else
				high = middle;
		}

		if( low == g_run_count || g_runs[ low ].m_base > wanted )
			return false;

		pages = g_runs[ low ];
		return true;
	}

	bool commit_pages( void* address, std::size_t size ) noexcept {
		return mprotect( address, size, PROT_READ | PROT_WRITE ) == 0;
	}

	void* reserve_watched( std::size_t size ) noexcept {
		void* const pages = mmap( nullptr, size, PROT_NONE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE, -1, 0 );
		return pages == MAP_FAILED ? nullptr : pages;
	}

	bool writes_watched( ) noexcept {
		return false;
	}

	std::size_t written_pages( const void*, std::size_t, std::uintptr_t*, std::size_t, bool& overflow ) noexcept {
		overflow = true;
		return 0;
	}

	void reset_written( const void*, std::size_t ) noexcept {
	}

	void* create_store( std::size_t size ) noexcept {
		// memfd_create's MFD_CLOEXEC (1): the file is closed across exec.
		const int file = static_cast< int >( syscall( SYS_memfd_create, "p2sr savestate", 1u ) );
		if( file < 0 )
			return nullptr;

		if( ftruncate64( file, static_cast< off64_t >( size ) ) != 0 ) {
			::close( file );
			return nullptr;
		}

		return reinterpret_cast< void* >( static_cast< std::intptr_t >( file ) + 1 );
	}

	void close_store( void* store ) noexcept {
		if( store )
			::close( store_file( store ) );
	}

	// munmap wants the size, which only the caller of map_store knows: it is
	// kept for the few views there are at once.
	namespace {

		struct view_t {
			std::atomic< void* > m_view;
			std::size_t          m_size;
		};

		view_t g_views[ 64 ]{ };

	}

	void* map_store( void* store, std::size_t offset, std::size_t size, bool write ) noexcept {
		if( !store )
			return nullptr;

		void* const view = mmap64( nullptr, size, write ? PROT_READ | PROT_WRITE : PROT_READ, MAP_SHARED | MAP_POPULATE,
		                           store_file( store ), static_cast< off64_t >( offset ) );
		if( view == MAP_FAILED )
			return nullptr;

		for( view_t& entry : g_views ) {
			void* none = nullptr;
			if( entry.m_view.compare_exchange_strong( none, view ) ) {
				entry.m_size = size;
				return view;
			}
		}

		munmap( view, size );
		return nullptr;
	}

	void unmap_store( void* view ) noexcept {
		for( view_t& entry : g_views ) {
			if( view && entry.m_view.load( ) == view ) {
				const std::size_t size = entry.m_size;
				entry.m_view.store( nullptr );
				munmap( view, size );

				return;
			}
		}
	}

	std::uint64_t available_commit( ) noexcept {
		const int file = ::open( "/proc/meminfo", O_RDONLY | O_CLOEXEC );
		if( file < 0 )
			return 0;

		char          buffer[ 4096 ];
		const ssize_t got = ::read( file, buffer, sizeof( buffer ) - 1 );
		::close( file );

		if( got <= 0 )
			return 0;

		buffer[ got ] = '\0';
		return memory_line( buffer, "MemAvailable:" ) + memory_line( buffer, "SwapFree:" );
	}

	std::size_t suspend_other_threads( const std::uint32_t* keep, std::size_t keep_count ) noexcept {
		find_storages( );
		std::fill( std::begin( g_noted ), std::end( g_noted ), stopped_thread_t{ } );
		g_noted_count.store( 0 );

		if( !take_signal( ) )
			return 0;

		const int directory = ::open( "/proc/self/task", O_RDONLY | O_DIRECTORY | O_CLOEXEC );
		if( directory < 0 )
			return 0;

		// each stop has its own number, so a thread that wakes late from the one before
		// doesn't wait for this one.
		static int stops{ };
		stops = stops == INT_MAX ? 1 : stops + 1;
		g_stop.store( stops );

		kept_threads_t kept{ };
		kept.m_ids      = keep;
		kept.m_count    = keep_count;
		const int asked = ask_every_thread( directory, kept );
		::close( directory );

		// until each one is in its handler.
		for( int attempt = 0; g_stopped.load( ) < asked && attempt < stop_tries; ++attempt ) {
			const timespec pause{ 0, stop_wait_ns };
			nanosleep( &pause, nullptr );
		}

		return static_cast< std::size_t >( asked );
	}

	void resume_other_threads( ) noexcept {
		g_stop.store( 0 );
		syscall( SYS_futex, &g_stop, FUTEX_WAKE_PRIVATE, INT_MAX, nullptr, nullptr, 0 );

		// each one has left its handler before the next stop counts them.
		for( int attempt = 0; g_stopped.load( ) > 0 && attempt < stop_tries; ++attempt )
			sched_yield( );
	}

	std::size_t thread_pointers( std::uintptr_t start, std::uintptr_t end, thread_pointer_t* out,
	                             std::size_t max ) noexcept {
		find_thread_pointers( start, end );

		const std::size_t count = std::min( g_found_count, max );
		for( std::size_t index = 0; index < count; ++index )
			out[ index ] = { g_found[ index ].m_thread, g_found[ index ].m_slot, *g_found[ index ].m_where };

		return count;
	}

	void restore_thread_pointers( std::uintptr_t start, std::uintptr_t end, const thread_pointer_t* saved,
	                              std::size_t count ) noexcept {
		find_thread_pointers( start, end );

		for( std::size_t index = 0; index < g_found_count; ++index )
			*g_found[ index ].m_where = saved_value( g_found[ index ], saved, count );
	}

	bool watch_library_loads( library_loaded_fn_t loaded, void* context ) noexcept {
		const std::size_t count = g_library_watch_count.load( std::memory_order_relaxed );
		if( !loaded || count == max_library_watches )
			return false;

		// the loader's debugger hook is taken once, by the first watch; the
		// later ones join its list.
		if( !count ) {
			g_debug = static_cast< const r_debug* >( dlsym( RTLD_DEFAULT, "_r_debug" ) );
			if( !g_debug )
				return false;

			// the modules that are loaded already aren't news.
			const link_map* object = g_debug->r_map;
			for( ; object && g_seen_count < max_objects; object = object->l_next )
				g_seen[ g_seen_count++ ] = object;

			if( !take_debugger_hook( ) ) {
				g_seen_count = 0;
				return false;
			}
		}

		g_library_watches[ count ] = { loaded, context };
		g_library_watch_count.store( count + 1, std::memory_order_release );

		return true;
	}

	std::size_t capture_stack( void** frames, std::size_t max ) noexcept {
		frames_t out{ frames, max, 0 };
		_Unwind_Backtrace( &add_frame, &out );

		return out.m_count;
	}

	void image_name( std::uintptr_t, char* out, std::size_t size ) noexcept {
		if( out && size )
			out[ 0 ] = '\0';
	}

	// a file is the C library's stream, which is what the game opens.
	bool file_position( std::uintptr_t file, std::int64_t& position, std::int64_t& size ) noexcept {
		auto* const   stream = reinterpret_cast< FILE* >( file );
		struct stat64 information{ };
		std::fflush( stream );

		if( fstat64( fileno( stream ), &information ) != 0 || !S_ISREG( information.st_mode ) )
			return false;

		position = ftello64( stream );
		size     = information.st_size;

		return position >= 0;
	}

	bool set_file_position( std::uintptr_t file, std::int64_t position ) noexcept {
		return fseeko64( reinterpret_cast< FILE* >( file ), position, SEEK_SET ) == 0;
	}

	bool truncate_file( std::uintptr_t file, std::int64_t size ) noexcept {
		auto* const stream = reinterpret_cast< FILE* >( file );
		std::fflush( stream );

		return ftruncate64( fileno( stream ), size ) == 0;
	}

	bool copy_file_to( std::uintptr_t file, const char* path ) {
		namespace fs = std::filesystem;

		auto* const   stream = reinterpret_cast< FILE* >( file );
		struct stat64 information{ };
		std::fflush( stream );

		if( fstat64( fileno( stream ), &information ) != 0 )
			return false;

		// the stream may be for writing only, and its file without a name by now: the link in /proc opens it anew.
		const fs::path  from = "/proc/self/fd/" + std::to_string( fileno( stream ) );
		std::error_code error;

		// a file with a name knows it best: the engine may have written it in lower case.
		fs::path to = information.st_nlink ? fs::read_symlink( from, error ) : fs::path{ path };
		if( error )
			return false;

		fs::path copy = to;
		copy += ".copy";

		if( !fs::copy_file( from, copy, fs::copy_options::overwrite_existing, error ) )
			return false;

		fs::rename( copy, to, error );
		return !error;
	}

}
