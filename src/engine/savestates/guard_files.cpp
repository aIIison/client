// Adapted from ChocolateLoading (https://github.com/Blenderiste09/ChocolateLoading).
// Copyright (c) 2026 Blenderiste09. MIT License: see arena.h and
// THIRD_PARTY_NOTICES.md for the full notice.
#include "guards.h"

#include "abi.h"
#include "call_site.h"
#include "os.h"
#include "patches.h"
#include "pin_set.h"
#include "snapshot_memory.h"

#include <atomic>
#include <cstring>
#include <mutex>

namespace p2sr::savestates::guards::files {

	// the engine's file objects (pack files, the map's BSP, VPK chunks) are
	// in the arena, but their OS handles are not. a level change closes the
	// old map's BSP and opens the new one, which usually gets the same handle
	// value: after a restore the old pack file would read the new map through
	// it. so every file the game opens itself is tracked with the savestates
	// that refer to it: the game closing one a savestate still needs is
	// deferred (it sees a successful close, the handle stays open and its
	// value isn't reused), a restore gives the game back the restored
	// savestate's files with the file pointer and, for a file being written
	// (a demo), the size they had at save time, and closes the others.
	namespace {

		// ntdll's exports, NTAPI: NtCreateFile( handle*, access, attributes,
		// status block, allocation size, file attributes, share, disposition,
		// options, ea, ea length ), NtOpenFile( handle*, access, attributes,
		// status block, share, options ), NtClose( handle ).
		using create_fn_t = long( P2SR_STDCALL* )( void** file, unsigned long access, void* attributes, void* status, void* allocation, unsigned long file_attributes, unsigned long share, unsigned long disposition, unsigned long options, void* ea, unsigned long ea_length );
		using open_fn_t   = long( P2SR_STDCALL* )( void** file, unsigned long access, void* attributes, void* status, unsigned long share, unsigned long options );
		using close_fn_t  = long( P2SR_STDCALL* )( void* file );

		// FILE_WRITE_DATA, FILE_APPEND_DATA, GENERIC_ALL, GENERIC_WRITE.
		constexpr unsigned long write_access{ 0x2 | 0x4 | 0x10000000 | 0x40000000 };

		Detour     g_create;
		Detour     g_open;
		Detour     g_close;
		bool       g_installed{ };
		bool       g_overflow{ };
		std::mutex g_mutex;  // the writers; NtClose's fast path reads without it

		// the game's open files by handle value, open addressing. NtClose runs
		// for every handle of the process, also while the other threads are
		// stopped, so it looks a handle up without the lock: entries never
		// move. a removed one becomes a tombstone, and when they pile up the
		// live entries go to a fresh table. a reader may still be scanning the
		// old one, so it is freed only a few rebuilds later.
		constexpr std::uintptr_t empty{ 0 };
		constexpr std::uintptr_t tombstone{ 1 };  // handle values are multiples of 4

		struct entry_t {
			std::atomic< std::uintptr_t > m_handle;
			slot_mask_t                   m_mask;      // the savestates taken while it was open
			bool                          m_alive;     // the current timeline has it open
			bool                          m_writable;  // opened with write access
		};

		constexpr std::size_t capacity{ 8192 };  // a power of two
		constexpr std::size_t max_live{ capacity / 4 };
		constexpr std::size_t max_used{ capacity / 2 };  // live entries and tombstones
		constexpr std::size_t table_bytes{ capacity * sizeof( entry_t ) };
		constexpr std::size_t retired_tables{ 4 };

		std::atomic< entry_t* > g_table{ };
		std::size_t             g_live{ };
		std::size_t             g_used{ };
		entry_t*                g_retired[ retired_tables ]{ };  // oldest first

		std::size_t home( std::uintptr_t handle ) noexcept {
			return static_cast< std::size_t >( ( ( handle >> 2 ) * 2654435761u ) & ( capacity - 1 ) );
		}

		bool maybe_tracked( std::uintptr_t handle ) noexcept {
			// the game also closes null handles, which would match a free entry.
			const entry_t* const table = g_table.load( std::memory_order_acquire );
			if( !table || handle == empty || handle == tombstone )
				return false;
			for( std::size_t index = home( handle ), seen = 0; seen < capacity; index = ( index + 1 ) & ( capacity - 1 ), ++seen ) {
				const std::uintptr_t value = table[ index ].m_handle.load( std::memory_order_acquire );
				if( value == handle )
					return true;
				if( value == empty )
					return false;
			}
			return false;
		}

		// under g_mutex.
		entry_t* find( std::uintptr_t handle ) noexcept {
			entry_t* const table = g_table.load( );
			for( std::size_t index = home( handle ), seen = 0; seen < capacity; index = ( index + 1 ) & ( capacity - 1 ), ++seen ) {
				const std::uintptr_t value = table[ index ].m_handle.load( );
				if( value == handle )
					return &table[ index ];
				if( value == empty )
					return nullptr;
			}
			return nullptr;
		}

		void place( entry_t* table, std::uintptr_t handle, slot_mask_t mask, bool alive, bool writable ) noexcept {
			std::size_t index = home( handle );
			for( std::uintptr_t value; ( value = table[ index ].m_handle.load( ) ) != empty && value != tombstone; )
				index = ( index + 1 ) & ( capacity - 1 );
			table[ index ].m_mask     = mask;
			table[ index ].m_alive    = alive;
			table[ index ].m_writable = writable;
			table[ index ].m_handle.store( handle, std::memory_order_release );
		}

		// under g_mutex.
		void rebuild( ) {
			auto* const fresh = static_cast< entry_t* >( os::allocate_pages( table_bytes, os::protection_t::read_write ) );
			if( !fresh )
				return;

			entry_t* const old = g_table.load( );
			for( std::size_t index = 0; index < capacity; ++index ) {
				const std::uintptr_t handle = old[ index ].m_handle.load( );
				if( handle != empty && handle != tombstone )
					place( fresh, handle, old[ index ].m_mask, old[ index ].m_alive, old[ index ].m_writable );
			}
			g_table.store( fresh, std::memory_order_release );
			g_used = g_live;

			if( g_retired[ 0 ] )
				os::free_pages( g_retired[ 0 ], table_bytes );
			std::memmove( g_retired, g_retired + 1, ( retired_tables - 1 ) * sizeof( entry_t* ) );
			g_retired[ retired_tables - 1 ] = old;
		}

		void add( std::uintptr_t handle, unsigned long access ) {
			const bool                    writable = ( access & write_access ) != 0;
			std::lock_guard< std::mutex > guard{ g_mutex };
			if( entry_t* const entry = find( handle ) ) {
				// a stale entry, closed behind our back: this is a new file.
				entry->m_mask     = 0;
				entry->m_alive    = true;
				entry->m_writable = writable;
			} else if( g_live >= max_live ) {
				g_overflow = true;
			} else {
				if( g_used + 1 > max_used )
					rebuild( );
				place( g_table.load( ), handle, 0, true, writable );
				++g_live;
				++g_used;
			}
		}

		// under g_mutex.
		void remove( entry_t& entry ) noexcept {
			entry.m_handle.store( tombstone );
			--g_live;
		}

		template < typename function_t >
		void for_each_live( function_t function ) {
			entry_t* const table = g_table.load( );
			for( std::size_t index = 0; index < capacity; ++index ) {
				const std::uintptr_t handle = table[ index ].m_handle.load( );
				if( handle != empty && handle != tombstone )
					function( table[ index ] );
			}
		}

		// remove the entries test picks (it may change them) and close their
		// handles outside the lock.
		template < typename test_t >
		void close_where( test_t test ) {
			static std::uintptr_t doomed[ max_live ];
			std::size_t           count = 0;
			{
				std::lock_guard< std::mutex > guard{ g_mutex };
				for_each_live( [ & ]( entry_t& entry ) {
					if( test( entry ) ) {
						doomed[ count++ ] = entry.m_handle.load( );
						remove( entry );
					}
				} );
			}
			for( std::size_t index = 0; index < count; ++index )
				reinterpret_cast< close_fn_t >( g_close.trampoline( ) )( reinterpret_cast< void* >( doomed[ index ] ) );
		}

		// where each file was when a savestate was taken; size < 0: not a
		// file on disk.
		struct position_t {
			std::uintptr_t m_handle;
			std::int64_t   m_position;
			std::int64_t   m_size;
		};

		struct slot_t {
			position_t* m_files;
			std::size_t m_count;
		};
		slot_t g_slots[ max_slots ]{ };

		constexpr std::size_t slot_bytes{ max_live * sizeof( position_t ) };

		const position_t* saved_position( std::size_t slot, std::uintptr_t handle ) noexcept {
			for( std::size_t index = 0; index < g_slots[ slot ].m_count; ++index )
				if( g_slots[ slot ].m_files[ index ].m_handle == handle )
					return &g_slots[ slot ].m_files[ index ];
			return nullptr;
		}

		// the game's view of the file came back with its memory; the OS file
		// pointer, and what a file open for writing gained since (the demo
		// being recorded), are put back here.
		void put_back( const position_t& saved, bool writable ) noexcept {
			if( saved.m_size < 0 )
				return;
			if( writable )
				os::truncate_file( saved.m_handle, saved.m_size );
			os::set_file_position( saved.m_handle, saved.m_position );
		}

		long P2SR_STDCALL create( void** file, unsigned long access, void* attributes, void* status, void* allocation, unsigned long file_attributes, unsigned long share, unsigned long disposition, unsigned long options, void* ea, unsigned long ea_length ) {
			const long result = reinterpret_cast< create_fn_t >( g_create.trampoline( ) )( file, access, attributes, status, allocation, file_attributes, share, disposition, options, ea, ea_length );
			if( result >= 0 && file && *file && call_site::game_caller( ) )
				add( reinterpret_cast< std::uintptr_t >( *file ), access );
			return result;
		}

		long P2SR_STDCALL open( void** file, unsigned long access, void* attributes, void* status, unsigned long share, unsigned long options ) {
			const long result = reinterpret_cast< open_fn_t >( g_open.trampoline( ) )( file, access, attributes, status, share, options );
			if( result >= 0 && file && *file && call_site::game_caller( ) )
				add( reinterpret_cast< std::uintptr_t >( *file ), access );
			return result;
		}

		long P2SR_STDCALL close( void* file ) {
			const std::uintptr_t handle = reinterpret_cast< std::uintptr_t >( file );
			if( maybe_tracked( handle ) ) {
				std::unique_lock< std::mutex > guard{ g_mutex };
				if( entry_t* const entry = find( handle ) ) {
					if( entry->m_mask && ( !entry->m_alive || call_site::game_caller( ) ) ) {
						// a savestate still refers to it: keep it open, report success.
						entry->m_alive = false;
						return 0;
					}
					remove( *entry );
				}
			}
			return reinterpret_cast< close_fn_t >( g_close.trampoline( ) )( file );
		}

		bool valid( std::size_t slot ) noexcept {
			return g_installed && slot < max_slots;
		}

	}

	bool install( ) {
		if( g_installed )
			return true;

		const std::uintptr_t ntdll = os::find_module( "ntdll.dll" );
		if( !ntdll )
			return false;

		if( !g_table.load( ) ) {
			auto* const table = static_cast< entry_t* >( os::allocate_pages( table_bytes, os::protection_t::read_write ) );
			if( !table )
				return false;
			g_table.store( table );
		}

		void* const create_function = os::module_export( ntdll, "NtCreateFile" );
		void* const open_function   = os::module_export( ntdll, "NtOpenFile" );
		void* const close_function  = os::module_export( ntdll, "NtClose" );
		// NtClose first: until it is hooked nothing is tracked, so no close is missed.
		g_installed = create_function && open_function && close_function && detour( g_close, close_function, reinterpret_cast< void* >( &close ) ) &&
		              detour( g_create, create_function, reinterpret_cast< void* >( &create ) ) &&
		              detour( g_open, open_function, reinterpret_cast< void* >( &open ) );
		return g_installed;
	}

	bool intact( ) noexcept {
		return g_installed && !g_overflow;
	}

	void on_save( std::size_t slot ) {
		if( !valid( slot ) )
			return;

		slot_t& saved = g_slots[ slot ];
		if( !saved.m_files ) {
			saved.m_files = static_cast< position_t* >( os::allocate_pages( slot_bytes, os::protection_t::read_write ) );
			if( !saved.m_files ) {
				g_overflow = true;
				return;
			}
		}

		saved.m_count = 0;
		std::lock_guard< std::mutex > guard{ g_mutex };
		for_each_live( [ & ]( entry_t& entry ) {
			if( !entry.m_alive || saved.m_count == max_live )
				return;
			entry.m_mask |= slot_bit( slot );
			position_t& position = saved.m_files[ saved.m_count++ ];
			position.m_handle    = entry.m_handle.load( );
			if( !os::file_position( position.m_handle, position.m_position, position.m_size ) )
				position.m_size = -1;
		} );
	}

	void after_restore( std::size_t slot ) {
		if( !valid( slot ) || !g_slots[ slot ].m_files )
			return;

		{
			std::lock_guard< std::mutex > guard{ g_mutex };
			for_each_live( [ & ]( entry_t& entry ) {
				// not open in the restored timeline.
				if( !( entry.m_mask & slot_bit( slot ) ) ) {
					entry.m_alive = false;
					return;
				}
				entry.m_alive = true;
				if( const position_t* const saved = saved_position( slot, entry.m_handle.load( ) ) )
					put_back( *saved, entry.m_writable );
			} );
		}
		close_where( []( const entry_t& entry ) { return !entry.m_alive && !entry.m_mask; } );
	}

	void on_drop( std::size_t slot ) {
		if( !valid( slot ) )
			return;

		close_where( [ slot ]( entry_t& entry ) {
			entry.m_mask &= ~slot_bit( slot );
			return !entry.m_alive && !entry.m_mask;
		} );
		if( g_slots[ slot ].m_files )
			os::free_pages( g_slots[ slot ].m_files, slot_bytes );
		g_slots[ slot ] = slot_t{ };
	}

}
